// プレートの計算
#include <chrono>
#include <map>
#include <numeric>

#include "check.h"
#include "tectonics.h"

namespace {
void ok(Check& c, const char* what, bool v) { c.seen++; if (!v) c.bad++, printf("    %s\n", what); }
bool close(double a, double b, double rel) { return std::abs(a - b) <= rel * std::abs(b); }
Vec3 at(const Mesh& m, int64_t c) { return {m.pos[c * 3], m.pos[c * 3 + 1], m.pos[c * 3 + 2]}; }
std::vector<double> inland(const Mesh& m, const std::vector<int32_t>& land, double most) {            // 海岸からの距離 km
    std::vector<double> d(m.n), e(m.n);
    for (int64_t c = 0; c < m.n; c++) d[c] = land[c] ? 1e9 : 0;
    for (int i = 0; i < (int)(most / m.dx_km); i++, d.swap(e))
        for (int64_t c = 0; c < m.n; c++) {
            e[c] = d[c];
            for (int k = 0; k < 6; k++)
                if (int32_t q = m.nb[c * 6 + k]; q >= 0) e[c] = std::min(e[c], d[q] + m.dx_km);
        }
    return d;
}
}  // namespace

static Test boundary("tect.boundary", [](Check& c) {                     // マスの辺ごとに足した力の合計は、格子の細かさによらず、境界の長さに比例する。向きによる差は、格子のゆがみの分（6%）だけ
    for (int f : {32, 64}) {
        const Mesh& m = get_mesh(f);
        Rng g({0});
        double sum = 0;
        for (int i = 0; i < 12; i++) {
            Vec3 n;
            n.x = g.normal(), n.y = g.normal(), n.z = g.normal(), n = n / norm(n);
            double s = 0;                                                // 大円で2つに分けたプレート
            for (int64_t a = 0; a < m.n; a++)
                for (int k = 0; k < 6 && dot(at(m, a), n) > 0; k++)
                    if (int32_t b = m.nb[a * 6 + k]; b >= 0 && !(dot(at(m, b), n) > 0)) {
                        const Vec3 d = at(m, b) - at(m, a);
                        s -= dot(d, n) / norm(d);
                    }
            const double r = s / SIDES * m.dx / (2 * M_PI);
            ok(c, "境界の長さ", std::abs(r - 1) < 0.08), sum += r;
        }
        ok(c, "境界の長さの平均", std::abs(sum / 12 - 1) < 0.02);
    }
    // 海嶺の押しは、海底の年齢の傾きに、マスの広さ（六角形なので 0.866 × 間隔²）をかけた大きさになる
    Tectonics T({.f = 64, .seed = 1});
    const Mesh& m = T.m;
    double push = 0, want = 0;
    for (int64_t a = 0; a < m.n; a++) {
        const Vec3 x = at(m, a);
        Vec3 s;
        for (int k = 0; k < 6; k++)
            if (int32_t b = m.nb[a * 6 + k]; b >= 0) {
                Vec3 d = at(m, b) - x;
                d = d - x * dot(d, x), s = s + d / norm(d) * (30 * (at(m, b).z - x.z));
            }
        push += norm(s) / 3 * T.f_ridge, want += 9.8 * RHO_M * 3e-5 * 1300 * 1.035e-6 * 3.156e13 * 30 / (R_KM * 1e3) * std::sqrt(1 - x.z * x.z) / (UNIT * 1e3 / 3.156e13);
    }
    ok(c, "海嶺の押し", close(push, want, 0.02));
});

static Test crust("tect.crust", [](Check& c) {
    // 火山弧、削り取り、止まった裂け目の埋め立てを止めれば、大陸地殻の総量は変わらない（衝突、海溝の背後の縮み、分裂では、場所が移るだけ）
    TectParams p{.f = 64, .seed = 2};
    p.arc_rate = p.eat = p.sink = p.keep_sed = p.fill = 0;               // 海底の土砂が大陸に付く分も止める
    Tectonics T(p);
    std::fill(T.hot_flux.begin(), T.hot_flux.end(), 0.0);
    auto total = [&] {
        const auto on = gpu().list<int32_t>(T.p.plate), kind = gpu().list<int32_t>(T.p.kind);
        const auto hc = gpu().list<float>(T.p.hc), sed = gpu().list<float>(T.p.sed);
        std::pair<double, int> r;
        for (size_t i = 0; i < on.size(); i++)
            if (on[i] >= 0 && kind[i] == 1) r.first += (double)hc[i] + sed[i], r.second++;
        return r;
    };
    const auto a = total();
    while (T.t < 60) T.step();
    const auto b = total();
    ok(c, "大陸地殻の総量は変わらない", close(b.first, a.first, 0.01) && b.second < a.second * 1.02);

    for (uint64_t seed : {2, 5}) {                                       // 初めの大陸の平均の厚さは crust_km。多すぎれば火山弧での生成が減って削り取りが増え、少なすぎればその逆になる
        Tectonics U({.f = 64, .seed = seed});
        const Json s = U.stats();
        ok(c, "初めの大陸の厚さと広さ", close(s.find("hc")->number(), U.par.crust_km, 0.01) && close(s.find("cont")->number(), U.par.cont_frac, 0.03));
    }
    double out[2][3];                                                    // 初めの大陸は、地球と同じように縁が薄く奥が厚い。格子の細かさによらない
    for (int i = 0; i < 2; i++) {
        Tectonics U({.f = i ? 128 : 64, .seed = 3});
        fetch(U.kind, U.hc, U.sed);
        const auto d = inland(U.m, U.kind.cpu, 2000);
        double s[3] = {}, w[3] = {};
        for (int64_t k = 0; k < U.m.n; k++) {
            const int z = !U.kind.cpu[k] ? -1 : d[k] <= 225 ? 0 : d[k] > 500 && d[k] < 1000 ? 1 : d[k] > 1300 ? 2 : -1;
            if (z >= 0) s[z] += (U.hc.cpu[k] + U.sed.cpu[k]) * U.m.area[k], w[z] += U.m.area[k];
        }
        for (int z = 0; z < 3; z++) out[i][z] = s[z] / w[z];
        ok(c, "縁が薄く奥が厚い", out[i][0] < 31 && out[i][0] + 5 < out[i][1] && out[i][1] < out[i][2] - 1);
    }
    for (int z = 0; z < 3; z++) ok(c, "格子の細かさによらない", std::abs(out[0][z] - out[1][z]) < 2);

    // 地殻の厚さから決まる標高が、厚いほど高く、地球の平均的な大陸（39km、うち堆積物1.6km）で約600m になる
    std::vector<double> h, z;
    for (auto& r : CRUST_HEIGHT) h.push_back(r[0]), z.push_back(r[1]);
    for (size_t i = 1; i < h.size(); i++) ok(c, "厚いほど高い", h[i] > h[i - 1] && z[i] > z[i - 1]);
    const double up = (RHO_M - RHO_S) / RHO_M * 1000;
    ok(c, "平均的な大陸の高さ", std::abs(interp(39 - 1.6, h, z) + up * 1.6 - 600) < 100);
    Tectonics V({.f = 32, .seed = 1});
    fetch(V.kind, V.btype, V.z, V.hc, V.sed);
    int dry = 0;
    for (int64_t k = 0; k < V.m.n; k++)
        if (V.kind.cpu[k] == 1 && V.btype.cpu[k] != 1 && V.z.cpu[k] > V.sea) dry++, ok(c, "標高の式", std::abs(V.z.cpu[k] - (interp((double)V.hc.cpu[k], h, z) + up * V.sed.cpu[k])) < 60);       // 残りは、自転軸の動きによる海面のずれ
    ok(c, "陸がある", dry > 100);

    double grew[2];                                                      // 地殻の凸凹のならされ方は、マスの大きさによらない。3億年で、幅の2乗が 2 × 拡散係数 × 時間 だけ増える（1方向あたり）
    for (int i = 0; i < 2; i++) {
        Tectonics U({.f = i ? 128 : 64, .seed = 1});
        const Mesh& m = U.m;
        U.kind.set(std::vector<int32_t>(m.n, 1));
        std::vector<double> x(m.n);
        std::vector<float> q(m.n);
        for (int64_t k = 0; k < m.n; k++) x[k] = std::acos(clip(dot(at(m, k), at(m, 1000)), -1, 1)) * R_KM, q[k] = (float)(35 + 10 * std::exp(-std::pow(x[k] / 500, 2) / 2));
        Gpu::Buf hc = gpu().array(q), a0 = m.zeros(), a1 = m.zeros();
        auto width2 = [&] {
            const auto v = gpu().list<float>(hc);
            double s = 0, w = 0;
            for (int64_t k = 0; k < m.n; k++)
                if (x[k] < 4000) s += (v[k] - 35.0) * x[k] * x[k] * m.area[k], w += (v[k] - 35.0) * m.area[k];
            return s / w / 2;
        };
        const double w0 = width2();
        for (int k = 0; k < 300; k++) gpu().copy(hc, U.relax(hc, a0, a1));
        grew[i] = width2() - w0;
        ok(c, "ならされる速さ", std::abs(grew[i] / (2 * U.par.smear * 300) - 1) < 0.15);
    }
    ok(c, "ならされ方は格子によらない", std::abs(grew[0] / grew[1] - 1) < 0.1);
});

static Test slabs("tect.slabs", [](Check& c) {                           // 沈み込める境目でも、その場所に板が沈んでいなければ引かれない。引く力の合計は、実際に沈んでいる板の重さを超えない
    Tectonics T({.f = 32, .seed = 4});
    ok(c, "計算の始め", T.hanging().all);
    while (T.t < 100) T.step();                                          // 沈み込みが一巡して落ち着くまで
    const auto e = T.slab_edges(T.plate.get());
    auto h = T.hanging();
    std::map<int32_t, float> share;
    for (size_t i = 0; i < h.cell.size(); i++) share[h.cell[i]] = h.share[i], ok(c, "割合の範囲", h.share[i] >= 0 && h.share[i] < 1 + 1e-5);
    double got = 0, full = 0, all = 0;
    for (size_t i = 0; i < e.cell.size(); i++) got += share[e.cell[i]] * e.kg[i], full += e.kg[i];
    for (double v : T.mantle.hanging(T.t)) all += v;
    ok(c, "平均の割合", !h.all && got / full > 0.2 && got / full < 1), ok(c, "沈んでいる板の重さを超えない", got < 1.1 * all);
    for (auto& s : T.mantle.slab) s.t -= 60;                             // すべての板が、深くへ落ちたあと
    h = T.hanging();
    ok(c, "板が落ちたら引かない", !h.all && std::all_of(h.share.begin(), h.share.end(), [](float v) { return v == 0; }));
});

static Test pieces("tect.dock", [](Check& c) {
    // 海のプレートに乗った小さな大陸は、ぶつかった大陸に付く。離れていくとき、大きいとき、触れていないときは、そのまま
    Tectonics T({.f = 32, .seed = 1});
    const Mesh& m = T.m;
    struct Case { double half, gap, speed; bool joins; };
    for (Case q : {Case{350, 0, 50, true}, {350, 0, -50, false}, {1200, 0, 50, false}, {350, 800, 50, false}}) {
        std::vector<int32_t> plate(m.n), kind(m.n), piece(m.n);
        for (int64_t k = 0; k < m.n; k++) {
            const Vec3 x = at(m, k);
            const double lon = std::atan2(x.y, x.x) * R_KM, lat = std::abs(std::asin(x.z) * R_KM);
            plate[k] = lon > 0;                                          // 東が大陸の側（1）、西が海の側（0）
            piece[k] = lon <= -q.gap && lon > -q.gap - 2 * q.half && lat < q.half;
            kind[k] = piece[k] || (lon > 0 && lon < 5000 && lat < 3000);
        }
        T.kind.set(kind);
        std::fill(T.w.begin(), T.w.end(), Vec3{});
        T.w[0] = {0, 0, q.speed / R_KM};                                 // 海のプレートが東へ動く
        auto p = plate;
        ok(c, "付くかどうか", T.dock(p) == q.joins);
        for (int64_t k = 0; k < m.n; k++) ok(c, "移るのは、かけらだけ", p[k] == (piece[k] && q.joins ? 1 : plate[k]));
    }

    // 慣らし期間の出来事は数えない。海の側が割れたり沈み込みが始まったりしても、大陸の割れやすさの時計は戻らない
    Tectonics U({.f = 32, .seed = 1, .t_start = -20});
    ok(c, "慣らし期間の出来事", !U.note({U.t, "lip", "慣らし中"}) && U.events.empty());
    U.t = 100;
    auto plate = U.plate.get();
    std::vector<int> count(NP);
    for (int32_t v : plate) count[v]++;
    const int big = (int)(std::max_element(count.begin(), count.end()) - count.begin());
    std::vector<uint8_t> side(U.m.n);
    for (int64_t k = 0, i = 0; k < U.m.n; k++)
        if (plate[k] == big) side[k] = i++ % 2 == 0;
    const int q = U.split(plate, big, side);
    ok(c, "割れやすさの時計", q >= 0 && U.born[big] == -20 && U.born[q] == -20);
});

static Test speed("tect.speed", [](Check&) {                             // 速さ。F で格子を変える。名前を書いたときだけでなく、いつも短く測る
    const char* f = std::getenv("F");
    const int n = f ? 60 : 20;
    auto now = [] { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
    double t0 = now();
    Tectonics T({.f = f ? std::atoi(f) : 64, .seed = 2});
    double t1 = now();
    for (int i = 0; i < n; i++) T.step();
    printf("    f=%d: はじめ %.2f 秒、1ステップ %.1f ミリ秒\n", T.par.f, t1 - t0, (now() - t1) / n * 1e3);
});
