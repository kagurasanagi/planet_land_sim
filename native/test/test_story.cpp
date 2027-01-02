// 大地の歴史の全体（侵食、気候、生き物、大災害、回転の記録）。見本は tools/golden_a.py whole
#include <chrono>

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
