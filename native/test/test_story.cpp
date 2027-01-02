// 大地の歴史の全体（侵食、気候、生き物、大災害、回転の記録）
#include <chrono>
#include <map>

#include "check.h"
#include "history.h"
#include "motion.h"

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

static Test fast("story.speed", [](Check&) {                             // 侵食も入れた速さ。F で格子を変える
    const char* f = std::getenv("F");
    auto now = [] { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
    const double t0 = now();
    auto H = make_tectonics(f ? std::atoi(f) : 64, 2, 1000, {.run_in = 0});
    const double t1 = now();
    for (int i = 0; i < 24; i++) H->step();
    printf("    f=%d: はじめ %.2f 秒、1ステップ %.1f ミリ秒\n", H->T.par.f, t1 - t0, (now() - t1) / 24 * 1e3);
});

static Test turns("story.motion", [](Check& c) {                         // 記録した回転で、コマの間のプレートの動きを再現できるか
    const Vec3 n{1 / 3.0, 2 / 3.0, 2 / 3.0};
    for (double a : {0.3, 2.0, M_PI}) {                                  // 四元数（ちょうど半回転も）。向きは、逆さでも同じ回転
        const auto q = quat(rotation(n * a));
        const double s = std::sin(a / 2), d = std::abs(q[0] * n.x * s + q[1] * n.y * s + q[2] * n.z * s + q[3] * std::cos(a / 2));
        ok(c, "四元数", std::abs(d - 1) < 1e-9);
    }
    Tectonics T({.f = 32, .seed = 1});
    Motion M(T);
    std::vector<Mat3> all(NP, Mat3::eye());
    auto now = T.moved;
    T.moved = [&](const Mat3& S, double dt) {
        now(S, dt);
        for (int i = 0; i < NP; i++) all[i] = S * rotation(T.w[i] * dt) * all[i];
    };

    bool same = true;                                                    // 番号が変わらないあいだは、回転の合計がそのまま積み上がる
    for (int i = 0; i < 3; i++) T.step(), M.step(), same &= T.events.empty();
    ok(c, "まだ再編されていない", same);
    const auto t = M.take(), none = M.take();
    for (int i = 0; i < NP; i++) {
        const auto q = quat(all[i]);
        double a = 0, b = 0, d = 0;
        for (int k = 0; k < 4; k++) a += q[k] * t.rot_new[i * 4 + k], b += q[k] * t.rot_old[i * 4 + k], d += q[k] * t.rot_sum[i * 4 + k];
        ok(c, "回転の合計", std::abs(std::abs(a) - 1) < 1e-6 && std::abs(std::abs(b) - 1) < 1e-6 && std::abs(std::abs(d) - 1) < 1e-6);
        ok(c, "コマごとに数え直す", none.rot_new[i * 4 + 3] == 1 && none.rot_old[i * 4 + 3] == 1 && none.rot_sum[i * 4 + 3] == t.rot_sum[i * 4 + 3]);
    }
});
