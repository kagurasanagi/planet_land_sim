// マントルと自転軸、生き物を減らす出来事、理由の文
#include <deque>
#include <map>

#include "biota.h"
#include "gold.h"
#include "mantle.h"
#include "peril.h"
#include "why.h"

static void ok(Check& c, const char* what, bool v) { c.seen++; if (!v) c.bad++, printf("    %s\n", what); }
static bool close(double a, double b, double rel) { return std::abs(a - b) <= rel * std::abs(b); }

static Test rules("mantle.rules", [](Check& c) {
    using namespace flow4;
    // 地表と核の境では打ち消される。粘性がそろっていれば重い物は必ず極へ、下部マントルが硬いと、浅い所だけ赤道へ動かされる（Ricard et al. 1993: 入れ替わりは粘性の比が約30、深さ670km付近）
    const std::vector<double> d{0, 300, 670, 1500, 2400, (A - C) / 1e3};
    for (double low : {1, 10, 30, 100}) {
        const auto k = excitation(d, 1, low);
        ok(c, "地表と核の境で打ち消される", std::abs(k.front()) < 1e-6 && std::abs(k.back()) < 1e-6);
        for (size_t i = 0; i < k.size(); i++) ok(c, "重さの効き方の範囲", std::abs(k[i]) < 1.2 && (low > 10 || i == 0 || i + 1 == k.size() || k[i] < 0));
    }
    const auto k = excitation(d, 1, 100);
    ok(c, "下部マントルが硬いと、浅い所は赤道へ", k[1] > 0.2 && k[2] > 0.4 && k[4] < 0);

    // 赤道から45度の重い物は、自転軸から遠ざかる。速さは小さい角度の理論の指数と合う
    const std::vector<Vec3> x{{std::sqrt(.5), 0, std::sqrt(.5)}};
    const Mat3 I = tensor(x, {1e-5 * MASS});
    Vec3 n{0, 0, 1};
    for (int i = 0; i < 400; i++) n = advance(n, I, 0.1, 0.03);
    ok(c, "重い物は赤道へ", std::abs(dot(n, x[0])) < 1e-3);
    const Eigen3 e = eigh(I);                                            // 最大の向きのまわりの戻る速さ = (C3 - C1) / (ふくらみ × 時間)（Cambiotti 2011 式10）
    n = e.v[2] + e.v[0] * 1e-3;
    ok(c, "戻る速さ", close(std::abs(dot(advance(n / norm(n), I, 1, 0.03), e.v[0])), 1e-3 * std::exp(-(e.w[2] - e.w[0]) / (BULGE * 0.03)), 1e-3));

    // 重い板を1か所に沈めると極が動く。R は回転のままで、マントルから見た軸と、いまの座標の z が対応する
    MantleParams one;
    one.eta_low = 1;                                                     // 粘性がそろったマントルでは、板は極へ近づく
    Mantle P(one);
    const Vec3 q{std::cos(0.6), 0, std::sin(0.6)};
    std::vector<double> lat;
    for (int t = 0; t < 60; t++) {
        P.step(t, 1, std::vector<Vec3>(4, P.R * q), std::vector<double>(4, 2e18));
        lat.push_back(std::asin((P.R * q).z) * (180 / M_PI));
        const Mat3 u = P.R * P.R.T() - Mat3::eye();
        for (auto& r : u.a)
            for (double v : r) ok(c, "R は回転", std::abs(v) < 1e-9);
        ok(c, "軸と z", norm(P.R * P.axis() - Vec3{0, 0, 1}) < 1e-9);
    }
    ok(c, "板は極へ近づく", lat.back() > lat[0] + 5), ok(c, "道のりは、まっすぐの角度より長い", P.moved(0, 60) >= P.shift(0, 60) - 1e-6);
    MantleParams off;
    off.on = false;
    Mantle still(off);
    for (int t = 0; t < 5; t++) {
        const Mat3 S = still.step(t, 1, {q}, {1e19}) - Mat3::eye();
        for (auto& r : S.a)
            for (double v : r) ok(c, "極移動を止めた", std::abs(v) < 1e-9);
    }

    // 大陸の下の熱は、大きな大陸が長くとどまるほどたまる。マントルの場所にたまるので、大陸が去った所に残る
    Mantle big, small;
    std::vector<double> a, b;
    size_t top = 0, bottom = 0;
    for (size_t i = 0; i < big.x.size(); i++) {
        const double z = big.x[i].z;
        a.push_back(z > std::cos(6000.0 / 6371)), b.push_back(z > std::cos(1200.0 / 6371));
        if (z > big.x[top].z) top = i;
        if (z < big.x[bottom].z) bottom = i;
    }
    for (int i = 0; i < 200; i++) big.insulate(1, a), small.insulate(1, b);
    const double hot = big.warm[top];
    ok(c, "大きな大陸の下に熱がこもる", hot > 0.7 && big.warm[bottom] < 0.01 && small.warm[top] < 0.5 * hot);
    big.insulate(50, std::vector<double>(big.m.n));
    ok(c, "大陸が去った所に熱が残る", 0.6 * hot < big.warm[top] && big.warm[top] < hot);

    // 極から離れていく土地では海面が上がる（古い極の側は半径が小さいため）。平均は0
    Mantle S;
    S.step(0, 1, {}, {});
    S.fossil = S.lag = outer({0, 0, 1}, {0, 0, 1}), S.R = rotation({0, 20 * (M_PI / 180), 0}), S.par.remnant = 1;      // 古い極を x の側へ倒す
    const Mat3 Q = S.sea_shift();
    const Vec3 old = S.R * Vec3{0, 0, 1};
    ok(c, "海面のずれ", std::abs(Q.a[0][0] + Q.a[1][1] + Q.a[2][2]) < 1e-6 && dot(old, Q * old) > 0 && Q.a[2][2] < 0);

    // マントルの抵抗は、細かい動きほど大きい。粘性が一様で十分に細かい動きなら、平らな場所の理論値（2ηk と ηk）になる
    Resist r = resist(1, 1e21, 60);
    ok(c, "細かい動きの抵抗", close(r.pol[60], 2 * 1e21 * 60.5 / A, 0.03) && close(r.tor[60], 1e21 * 60.5 / A, 0.05));
    r = resist(30, 4e20, 20);
    for (int l = 2; l <= 20; l++) ok(c, "抵抗は次数とともに増える", r.pol[l] > r.pol[l - 1] && (l < 3 || r.tor[l] > r.tor[l - 1]));
    ok(c, "大きく広がった動きの抵抗は小さい", r.pol[2] < 0.5 * r.pol[10]);

    // プレートの抵抗の行列は、対称で、必ず動きを止める向きに働き、置く場所を変えても強さが変わらない。面積あたりでは、大きいプレートほど小さい
    const Mesh& m = get_mesh(64);
    const PlateDrag D(m, 30, 4e20, 3e15);
    double per[2];
    for (int s = 0; s < 2; s++) {
        std::vector<double> v;
        for (Vec3 at : {Vec3{0, 0, 1}, Vec3{1, 2, -1}, Vec3{-3, 1, 1}}) {
            std::vector<int32_t> plate(m.n);
            double area = 0, all = 0;
            for (int64_t i = 0; i < m.n; i++) plate[i] = dot({m.pos[i * 3], m.pos[i * 3 + 1], m.pos[i * 3 + 2]}, at / norm(at)) > 1 - 2 * (s ? 0.20 : 0.03), all += m.area[i], area += plate[i] * m.area[i];
            const auto M = D.matrix(plate, {0, 1});
            const Eigen3 w = eigh(each([&](int i, int j) { return M[(i + 3) * 6 + j + 3]; }));
            for (int i = 0; i < 36; i++) ok(c, "対称", std::abs(M[i] - M[i % 6 * 6 + i / 6]) < 1e-9 * std::abs(M[0]));
            ok(c, "動きを止める向き", w.w[0] > 0);
            v.push_back(w.w[2] / (area / all));
        }
        per[s] = (v[0] + v[1] + v[2]) / 3;
        ok(c, "置く場所によらない", *std::max_element(v.begin(), v.end()) - *std::min_element(v.begin(), v.end()) < 0.06 * per[s]);
    }
    ok(c, "大きいプレートほど、面積あたりの抵抗は小さい", per[1] < 0.8 * per[0]);

    // 深く沈んだ重さと、地表・核の境で支える力が釣り合う（次数1）。深い所の面積の縮みを数え忘れると合わない
    const Traction t = traction(30);
    const Mat4 full = carry(1, C, A, 1, 30);
    const double vis = 1e21;
    for (int i : {5, 15, 29}) {
        const double rs = std::max(A - t.d[i] * 1e3, C), load = rs * G0 / vis * (A / rs) * (A / rs);       // 地表の面積あたり 1 kg/m2
        const Mat4 up = carry(1, rs, A, 1, 30);
        const double det = full[0][1] * full[1][2] - full[0][2] * full[1][1], u0 = -up[0][2] * load, u1 = -up[1][2] * load;
        const double slip = (u0 * full[1][2] - full[0][2] * u1) / det, low = (full[0][1] * u1 - u0 * full[1][1]) / det;
        const double top_force = (full[2][1] * slip + full[2][2] * low + up[2][2] * load) * vis / A;
        ok(c, "重さと支える力の釣り合い", close(top_force + 2 * t.out[1][i] - (C / A) * (C / A) * low * vis / C, G0, 1e-3));
    }

    // 上部マントルにある板の重さは、1百万年ごとに記録しても5百万年ごとに記録しても同じ。古い板は数えない
    Mantle H;
    for (double step : {1.0, 5.0}) {
        H.slab.clear();
        for (double s = -40; s < 0; s += step) H.slab.push_back({s, std::vector<double>(H.m.n, step)});
        ok(c, "ぶら下がっている板", close(H.hanging(0)[0], 670 / H.par.v_slow, 1e-6));
    }
    H.slab = {{-5, std::vector<double>(H.m.n, 1.0)}};
    ok(c, "記録が足りない", H.hanging(0).empty());
});

static Test deaths("peril.rules", [](Check& c) {
    using namespace peril;
    // 消える割合は、原因が大きいほど増え、地球の実例に合う。小さい原因では何も起きない
    for (Rock rock : {Rock::thick, Rock::land, Rock::sea}) {
        double last = 0;
        ok(c, "5km の衝突では何も起きない", strike(5, rock) == 0);
        for (double d = 5; d <= 30; d += 0.5) ok(c, "大きいほど増える", strike(d, rock) >= last && strike(d, rock) <= 0.6), last = strike(d, rock);
    }
    ok(c, "衝突", std::abs(strike(10, Rock::thick) - 0.40) < 0.02 && strike(30, Rock::land) < Life::MASS && close(crater(11), 180, 1e-6));
    ok(c, "寒冷化", shiver(3) == 0 && close(shiver(7), 0.35, 1e-6) && shiver(10) >= 0.40 && shiver(10) <= 0.52);
    ok(c, "紫外線", close(ozone_nova(20), 0.62, 1e-6) && scorch(ozone_nova(50)) == 0 && scorch(ozone_burst(100)) == 0 && scorch(ozone_nova(20)) > 0 && scorch(ozone_nova(20)) < Life::MASS);
    ok(c, "デカン級が、大量絶滅の境目", extinction(1.7) >= Life::MASS && extinction(1.5) < Life::MASS);
    ok(c, "噴火の二酸化炭素", close(gas(3.4), 2507 - 426, 0.01) && (2000 + gas(2.8)) / 2000 > 1.5 && (2000 + gas(2.8)) / 2000 < 2.3);
    ok(c, "噴火の呼び名", rank(0.9).empty() && rank(1.7).starts_with("デカン") && rank(2.8).starts_with("中央大") && rank(3.4).starts_with("シベリ"));

    // 同じ時期に重なった原因は、合わせて効き、理由の文に並ぶ
    Perils P(0);
    P.hit(0.3, "噴火"), P.hit(0.2, "衝突"), P.hit(0, "なし");
    auto [lost, text] = P.take();
    ok(c, "重なった原因", close(lost, 0.44, 1e-9) && text == "噴火。衝突も重なった");
    std::tie(lost, text) = P.take();
    ok(c, "取り出すと空になる", lost == 0 && text.empty());

    // 宇宙からの出来事の回数が、論文の値に合う。大量絶滅になるのは、そのうちわずか。大陸の動かない、作りものの惑星で数える
    auto run = [&](uint64_t planet, uint64_t seed, int& dead, int& some) {
        Rng g({planet});
        std::vector<std::pair<Vec3, double>> land;
        for (int i = 0; i < 500; i++) land.push_back({{g.normal(), g.normal(), g.normal()}, g.random()});
        std::deque<Happening> ev;
        Perils Q(seed);
        Scene s{.t = 0, .total = 1000};
        s.probe = [](double) { return 5.0; };
        s.at = [&](const Vec3& x) {
            const auto& b = *std::max_element(land.begin(), land.end(), [&](auto& p, auto& q) { return dot(p.first, x) / norm(p.first) < dot(q.first, x) / norm(q.first); });
            return Ground{b.second < 0.3 ? 100.0 : -3000.0, b.second < 0.42, b.second < 0.14 ? 3.0 : 0.5};
        };
        s.note = [&](Happening h) { return ev.push_back(std::move(h)), &ev.back(); };
        for (int t = 2; t <= 1000; t += 2) {
            s.t = t, Q.step(s, 2);
            const auto [v, why] = Q.take();
            ok(c, "動物のいる時代だけ、理由つきで減る", v == 0 || (t >= 1000 - ANIMALS && !why.empty()));
            dead += v >= Life::MASS, some += v > 0.15 && v < Life::MASS;
        }
        return ev;
    };
    std::map<std::string, double> n;
    int dead = 0, some = 0;
    for (int s = 0; s < 120; s++)
        for (auto& e : run(s, s, dead, some)) n[e.kind] += 1 / 120.0, ok(c, "時刻と文", e.t >= 0 && e.t <= 1000 && !e.why.empty() && !e.then.empty());
    ok(c, "衝突・超新星・ガンマ線バースト・恒星の接近の回数", n["impact"] > 22 && n["impact"] < 30 && n["nova"] > 6.5 && n["nova"] < 10.5 && n["burst"] > 2 && n["burst"] < 4 && n["star"] > 3 && n["star"] < 5.5);
    ok(c, "大量絶滅の回数", dead / 120.0 > 0.03 && dead / 120.0 < 0.6 && some / 120.0 < 3.5);
    auto list = [&](uint64_t seed) {
        std::string s;
        for (auto& e : run(1, seed, dead, some)) s += std::to_string(e.t) + e.text + e.then;
        return s;
    };
    ok(c, "同じ種なら同じ空", list(5) == list(5) && list(5) != list(6));
});

static Test words("why", [](Check& c) {                                 // 理由の文。答えは、前の版（Python）の計算で出したもの
    using namespace why;
    auto is = [&](const std::string& got, const char* want) {
        if (c.seen++; got != want) c.bad++, printf("    %s\n    （正しくは %s）\n", got.c_str(), want);
    };
    is(span(222), "2億2200万年"), is(span(100), "1億年"), is(span(0.4), "40万年"), is(span(99.7), "9970万年"), is(span(1234), "12億3400万年");
    is(round2(1234), "1200"), is(round2(0.5), "0"), is(round2(99.6), "100"), is(round2(12345), "12000");
    ok(c, "round", rounded(0.25, 1) == 0.2 && rounded(0.35, 1) == 0.3 && rounded(2.675, 1) == 2.7 && rounded(1250, -2) == 1200);
    is(merge(4321, 27, -1.2), "大陸どうしが約4300kmにわたって接し、2700万年押し合った。近づく動きがほぼ止まり、縫い合わさった");
    is(merge(4321, 71, 12), "大陸どうしが約4300kmにわたって接し、7100万年押し合った。まだ年1.2cmで近づいている");
    is(rift(1.4, 0.3, 0.1, 0.8, 0.2, 11, 14, 2.7), "大陸の下のマントルに熱がたまっていた（割れやすくなる目安の5.6倍）。プレートが11枚と、目安の14枚より少なく、起きやすい時期（通常の2.7倍）。時期と割れ目の位置は乱数");
    is(rift(0.1, 0.7, 0.6, 0.1, 0.2, 17, 14, 0.4), "大陸が広く、割れやすかった（下の熱は少ない）。プレートが17枚と、目安の14枚より多く、起きにくい時期（通常の0.4倍）。時期と割れ目の位置は乱数");
    is(crack(0.5, 0.9, 0.2, 14, 14, 1.0), "プレートが広すぎた（地表の50%）。時期と割れ目の位置は乱数");
    is(trench(183.4, 0.113, 2.26), "約1億8000万年たって冷えた海底が、重くなって沈み始めた。古い海底が全体の11%あり、起きやすさは地球の2.3倍。時期と場所は乱数");
    is(plume(0.7), "前のホットスポットが消え、マントルの底の熱い塊の縁から新しい熱い柱が上がってきた。時期・場所・大きさは乱数");
    is(climate({.co2 = 300, .volcano = 0.8, .wear = 1.6, .polar = 0.5, .high = 900, .ice = 0.01, .pole = 12}, {.co2 = 700, .volcano = 1.3, .wear = 1.0, .polar = 0.1, .high = 300}),
       "高緯度の陸が10%から50%に増えた（極が12度移動）。二酸化炭素が約700から300ppmに減った（火山活動の低下、山の侵食と風化の増加）");
});
