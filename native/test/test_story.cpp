// 大地の歴史の全体（侵食、気候、生き物、大災害、回転の記録）。見本は tools/golden_a.py whole
#include <chrono>
#include <map>

#include "gold.h"
#include "history.h"
#include "motion.h"

namespace {
// マスごとの値。境目で値が飛ぶので、違うマスの割合が part 以下ならよい
template <class T> void cells(Check& c, const std::string& what, const std::vector<T>& a, const Array& b, double tol, double part) {
    const int64_t n = (int64_t)a.size();
    int64_t bad = 0;
    double sum = 0;
    for (int64_t i = 0; i < n; i++) {
        const double e = std::abs((double)a[i] - b.at(i));
        bad += !(e <= tol), sum += e;
    }
    c.seen += n;
    const bool ok = n == b.size() && bad <= part * n;
    c.bad += !ok;
    if (!ok || std::getenv("SHOW")) printf("    %-10s 違うマス %5lld / %lld（許す差 %g）、差の平均 %.2e%s\n", what.c_str(), (long long)bad, (long long)n, tol, sum / n, ok ? "" : "  ←");
}
std::string str(const Array& a) { return {a.bytes.begin(), a.bytes.end()}; }
}  // namespace

static Test whole("story", [](Check& c) {
    for (auto& f : files("tect_whole_")) {
        Store g = load_store(f);
        const std::string name = name_of(f);
        printf("    %s\n", name.c_str());
        auto H = make_tectonics(std::stoi(name.substr(11, 3)), std::stoi(name.substr(15)), std::stod(name.substr(name.rfind('_') + 1)), {.run_in = 0});
        Tectonics& T = H->T;
        Motion M(T);
        for (int i = 0; i < 8; i++) {
            H->step(), M.step();
            if (i % 2 == 0) continue;
            const std::string in = std::to_string(i) + "/";
            Json s = H->stats();
            const std::string names = str(g[in + "names"]);
            std::string mine;
            for (size_t k = 0; k < s.obj.size(); k++) {
                mine += (k ? "\n" : "") + s.obj[k].first;
                const double v = s.obj[k].second.number(), w = g[in + "stats"].at((int64_t)k), e = std::abs(v - w) / std::max(1e-9, std::max(std::abs(v), std::abs(w)));
                c.seen++;
                if (e > 2e-3 || std::getenv("SHOW")) printf("      %d %-10s %.8g  Python %.8g%s\n", i, s.obj[k].first.c_str(), v, w, e > 0.02 ? "  ←" : "");
                c.bad += e > 0.02;               // 海溝の長さは、1マスで1%くらい変わる
            }
            c.bad += mine != names;
            fetch(T.plate, T.kind, T.btype, T.prov, T.hc, T.sed, T.age, T.z);
            const double part = 0.002 * (i + 1);                         // 違いは少しずつ広がる
            cells(c, in + "plate", T.plate.cpu, g[in + "plate"], 0, part), cells(c, in + "kind", T.kind.cpu, g[in + "kind"], 0, part), cells(c, in + "hc", T.hc.cpu, g[in + "hc"], 0.05, part * 2), cells(c, in + "sed", T.sed.cpu, g[in + "sed"], 0.02, part * 2), cells(c, in + "z", T.z.cpu, g[in + "z"], 10, part * 2);
            std::vector<double> k = H->rain;
            k.insert(k.end(), H->t0.begin(), H->t0.end()), k.insert(k.end(), H->zonal.begin(), H->zonal.end());
            cells(c, in + "climate", k, g[in + "climate"], 0.05, 0.01);
            const double more[5] = {H->volcano, H->wear, T.ice_km3, H->perils.jolt, H->perils.puff};
            for (int j = 0; j < 5; j++) c.number("volcano, wear, ice_km3, jolt, puff", more[j], g[in + "more"].at(j), 5e-3);
            const Json a = T.event_list(), b = Json::parse(str(g[in + "events"]));
            c.number("出来事の数", (double)a.arr.size(), (double)b.arr.size(), 0);
            for (size_t j = 0; j < std::min(a.arr.size(), b.arr.size()); j++)
                if (c.seen++; a.arr[j].dump() != b.arr[j].dump()) c.bad++, printf("      %s\n      %s\n", a.arr[j].dump().c_str(), b.arr[j].dump().c_str());
        }
        auto q = M.take();
        cells(c, "rot_new", q.rot_new, g["rot_new"], 1e-4, 0), cells(c, "rot_old", q.rot_old, g["rot_old"], 1e-4, 0), cells(c, "rot_sum", q.rot_sum, g["rot_sum"], 1e-4, 0);
        Store s = H->save();                                             // tect.npz と、名前と型と形が同じか
        s.erase("events");
        int n = 0;
        for (auto& [k, v] : g) {
            if (!k.starts_with("npz/")) continue;
            n++;
            auto it = s.find(k.substr(4));
            if (c.seen++; it == s.end() || it->second.type != v.type || it->second.shape != v.shape) c.bad++, printf("    save: %s が違う（Python %s）\n", k.c_str(), v.type.c_str());
        }
        c.number("save の項目の数", (double)s.size(), n, 0);
    }
});
static Test fast("story.speed", [](Check&) {                             // 侵食も入れた速さ。F で格子を変える
    const char* f = std::getenv("F");
    auto now = [] { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
    const double t0 = now();
    auto H = make_tectonics(f ? std::atoi(f) : 64, 2, 1000, {.run_in = 0});
    const double t1 = now();
    for (int i = 0; i < 24; i++) H->step();
    printf("    f=%d: はじめ %.2f 秒、1ステップ %.1f ミリ秒\n", H->T.par.f, t1 - t0, (now() - t1) / 24 * 1e3);
});

// ---- 見本のいらない、性質の試験（tests/test_story.py, test_peril.py, test_plates.py, test_same.py） ----
static void ok(Check& c, const char* what, bool v) { c.seen++; if (!v) c.bad++, printf("    %s\n", what); }

static Test rules("story.rules", [](Check& c) {
    auto H = make_tectonics(32, 3, 120, {.run_in = 20});
    Tectonics& T = H->T;
    while (T.t < 50) H->step();
    // 海には出身がなく、大陸の粒子は、はじめのかけらの番号か「後からできた」のどちらかをもつ
    fetch(T.kind, T.prov);
    int later = 0, land = 0;
    for (int64_t i = 0; i < T.m.n; i++) {
        const int p = T.prov.cpu[i];
        ok(c, "大陸の出身", T.kind.cpu[i] ? (p >= 1 && p <= T.par.n_plates) || p == NEW_LAND : p == 0);
        later += p == NEW_LAND;
        if (T.kind.cpu[i] && !land) land = (int)i;
    }
    ok(c, "後からできた大陸がある", later > 0);
    // どの出来事にも、起きた理由と、乱数の関わり方が付いている
    const std::map<std::string, int> luck{{"rift", 1}, {"crack", 1}, {"trench", 1}, {"lip", 2}, {"life", 3}, {"impact", 2}, {"nova", 2}, {"burst", 2}, {"star", 2}};
    ok(c, "出来事がある", T.events.size() > 5);
    for (auto& e : T.events) ok(c, "出来事の理由", e.why.size() > 15 && e.why.find("nan") == std::string::npos && e.luck == (e.text.starts_with("彗星") ? 1 : luck.count(e.kind) ? luck.at(e.kind) : 0));
    // 出来事の印は、その下のプレートと同じだけ動く
    const Vec3 x{T.m.pos[land * 3ll], T.m.pos[land * 3ll + 1], T.m.pos[land * 3ll + 2]};
    Happening* e = T.note({T.t, "lip", "ためし", x});
    H->step();
    ok(c, "印がプレートと動く", std::abs(norm(*e->x) - 1) < 1e-9 && norm(*e->x - x) < 0.05 && norm(*e->x - x) > 0);
    const Json L = Json::parse(T.event_list().dump());
    for (size_t i = 0; i < L.arr.size(); i++) ok(c, "一覧の番号", L.arr[i].find("id")->i == (int64_t)i);
    // 氷床が増えると、その分だけ海面が下がる
    T.ice_km3 = 0, T.update_elevation();
    const double a = T.sea;
    T.ice_km3 = 3e7, T.update_elevation();
    ok(c, "氷床と海面", a - T.sea > 50 && a - T.sea < 120);
});

static Test same_seed("story.same", [](Check& c) {                       // 種が同じなら、全部のビットまで同じ惑星になる
    auto run = [] {
        auto H = make_tectonics(32, 3, 1000, {.run_in = 10});
        while (H->T.t < 6) H->step();
        Store s = H->save();
        s["rng"] = make_scalar(H->T.rng.random());
        for (auto& [k, b] : std::map<std::string, Gpu::Buf>{{"pos", H->T.p.pos}, {"plate", H->T.p.plate}, {"hc", H->T.p.hc}, {"sed", H->T.p.sed}, {"hard", H->T.p.hard}, {"orog", H->T.p.orog}}) s["p_" + k] = make_array(gpu().list<int32_t>(b));
        return s;
    };
    c.states("同じ種", run(), run(), true);
});

static Test calm("story.perils", [](Check& c) {                          // 大災害は、大陸の動きも、長期の気候も、その乱数も変えない
    auto run = [&](bool hit) {
        auto H = make_tectonics(32, 3, 400, {.run_in = 4});
        while (H->T.t < 4) H->step();
        if (hit) {
            const peril::Scene s{.t = 4, .total = 400, .co2 = H->ages.co2, .frozen = false, .probe = [&](double v) { return H->ages.probe(v); }, .at = [](const Vec3&) { return peril::Ground{100, true, 3}; }, .note = [&](Happening e) { return H->T.note(e); }};
            Perils P(1);                                                 // H のものとは別の乱数で起こす
            P.comets = {3.0, 3.5};
            P.impact(s, 3.9), P.nova(s, 3.9), P.burst(s, 3.9), P.visitor(s, 3.9), P.step(s, 2), P.erupt(s, 3.5, true, H->T.note({4, "lip", "噴火"}));
            ok(c, "気温と二酸化炭素の頂点", P.jolt != 0 && P.puff > H->ages.co2);
        }
        for (int i = 0; i < 4; i++) H->step();
        Store s = H->save();
        s.erase("events"), s["T"] = make_array(H->ages.T), s["rng"] = make_scalar(H->T.rng.random()), s["lip"] = make_scalar(H->T.rng_lip.random());
        return s;
    };
    c.states("大災害の前後", run(true), run(false), true);
});

static Test tune("story.tune", [](Check& c) {                            // 試すための係数は、計算の用意のときに使われるものにも効く
    auto a = make_tectonics(32, 1, 10, {.run_in = 0}), b = make_tectonics(32, 1, 10, {.run_in = 0, .tune = {{"slab_c", 0.26}, {"friction", 0}, {"deep", 0.1}, {"k_river", 1e-6}}});
    ok(c, "係数が入る", b->T.par.slab_c == 0.26 && b->T.rub == 0 && b->T.mantle.par.deep == 0.1 && a->T.rub > 0 && b->surface.par.k_river == 1e-6f);
    double most = 0;
    for (int i = 0; i < NP; i++) most = std::max(most, norm(a->T.w[i] - b->T.w[i]));
    ok(c, "速度が変わる", most > 0);
    bool threw = false;
    try {
        make_tectonics(32, 1, 10, {.run_in = 0, .tune = {{"nothing", 1}}});
    } catch (const std::runtime_error&) {
        threw = true;
    }
    ok(c, "知らない係数", threw);
});
