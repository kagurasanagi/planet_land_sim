// プレートの計算。見本は tools/golden_a.py step long。プレートの歴史は丸めの違いで発散するので、Python の状態から1ステップだけ進めて比べる
#include <chrono>
#include <map>
#include <numeric>

#include "gold.h"
#include "tectonics.h"

struct Peek {                                                          // Tectonics の状態を、見本（golden_a.py の state）の値にする・見本の形で返す
    Tectonics& T;
    void load(const Store& g, const std::string& in) {
        auto get = [&](const char* k) -> const Array& { return g.at(in + k); };
        auto put = [&](const char* k, const Gpu::Buf& b) { gpu().write(b, get(k).bytes.data()); };
        auto& p = T.p;
        put("p_pos", p.pos), put("p_cell", p.cell), put("p_plate", p.plate), put("p_kind", p.kind), put("p_hc", p.hc), put("p_sed", p.sed), put("p_age", p.age), put("p_orog", p.orog), put("p_orogt", p.orogt), put("p_hard", p.hard), put("p_fdir", p.fdir), put("p_prov", p.prov);
        T.plate.set(as_list<int32_t>(get("plate"))), T.kind.set(as_list<int32_t>(get("kind"))), T.btype.set(as_list<int32_t>(get("btype"))), T.prov.set(as_list<int32_t>(get("prov")));
        T.hc.set(as_list<float>(get("hc"))), T.sed.set(as_list<float>(get("sed"))), T.age.set(as_list<float>(get("age"))), T.hard.set(as_list<float>(get("hard"))), T.orog.set(as_list<float>(get("orog"))), T.vn.set(as_list<float>(get("vn"))), T.z.set(as_list<float>(get("z")));
        put("own", T.own), put("slab", T.slab_), put("left", T.left_), put("tow", T.tow_), put("nrm", T.nrm_), put("g_w", T.g_w_), put("g_pol", T.g_pol_), put("g_young", T.g_young_);
        T.heat = as_list<float>(get("heat")), T.warm = as_list<float>(get("warm")), T.under.at = as_list<int32_t>(get("drag_at"));
        T.w = vec(get("w")), T.pol = as_list<int32_t>(get("pol")), T.young = as_list<float>(get("young")), T.since = as_list<float>(get("since")), T.born = as_list<float>(get("born")), T.size = as_list<double>(get("size")), T.csize = as_list<double>(get("csize"));
        T.s_ = as_list<int32_t>(get("stat")), T.hot_pos = vec(get("hot_pos")), T.hot_flux = as_list<double>(get("hot_flux")), T.hot_age = as_list<double>(get("hot_age")), T.hot_life = as_list<double>(get("hot_life")), T.hot_head = as_list<double>(get("hot_head"));
        T.t = get("t").at(0), T.step_no = (int)get("step_no").at(0), T.sea = get("sea").at(0), T.old_ocean_ = get("old_ocean").at(0), T.share = get("share").at(0), T.gather = get("gather").at(0), T.super = get("super").at(0) != 0, T.tpw = mat(get("tpw"), 0), T.tpw_rate = get("tpw_rate").at(0);
        T.rng.load(get("rng").as<uint64_t>()), T.rng_lip.load(get("rng_lip").as<uint64_t>());
        Mantle& M = T.mantle;
        M.R = mat(get("m_R"), 0), M.hot = as_list<double>(get("m_hot")), M.warm = as_list<double>(get("m_warm")), M.I = mat(get("m_I"), 0), M.I_slab = mat(get("m_I_slab"), 0), M.I_hot = mat(get("m_I_hot"), 0), M.lag = mat(get("m_lag"), 0);
        M.fossil.reset();
        if (get("m_fossil").size()) M.fossil = mat(get("m_fossil"), 0);
        auto t = as_list<double>(get("m_slab_t")), kg = as_list<double>(get("m_slab"));
        M.slab.clear(), M.track.clear();
        for (size_t i = 0; i < t.size(); i++) M.slab.push_back({t[i], {kg.begin() + i * M.m.n, kg.begin() + (i + 1) * M.m.n}});
        auto at = vec(get("m_track"));
        for (size_t i = 0; i < at.size(); i++) M.track.push_back({get("m_track_t").at(i), at[i]});
        T.pull_log_.clear();
        for (int64_t i = 0; i < get("pull_t").size(); i++) T.pull_log_.push_back({get("pull_t").at(i), {mat(get("pull"), i * 2), mat(get("pull"), i * 2 + 1)}});
        auto& e = get("events").bytes;
        const Json ev = Json::parse({e.begin(), e.end()});
        T.events.clear();
        for (size_t i = 0; i < ev.arr.size(); i++) {
            const Json& j = ev.arr[i];
            Happening h{j.find("t")->number(), j.find("kind")->s, j.find("text")->s};
            if (std::isfinite(get("ev_x").at(i * 3))) h.x = vec(get("ev_x"))[i];
            h.why = j.find("why")->s, h.luck = (int)j.find("luck")->i;
            if (auto* r = j.find("rate")) h.rate = r->number();
            if (auto* r = j.find("deg")) h.deg = r->number();
            T.events.push_back(h);
        }
        const Array& w = get("tp");
        T.tp_ = {w.at(0) != 0, w.at(1), w.at(2), w.at(3), w.at(4) < 0 ? nullptr : &T.events[(size_t)w.at(4)], {get("tp_why").bytes.begin(), get("tp_why").bytes.end()}, {w.at(5), {mat(get("tp_old"), 0), mat(get("tp_old"), 1)}}};
    }
    // 出た後の、格子に写した値のほかの状態。次のステップへ持ちこすもの全部
    void rest(Check& c, const Store& g, const std::string& out);
    static std::vector<Vec3> vec(const Array& a) {
        std::vector<Vec3> r(a.size() / 3);
        for (size_t i = 0; i < r.size(); i++) r[i] = {a.at(i * 3), a.at(i * 3 + 1), a.at(i * 3 + 2)};
        return r;
    }
    static Mat3 mat(const Array& a, int64_t k) { return each([&](int i, int j) { return a.at(k * 9 + i * 3 + j); }); }
};

namespace {
// 同じマスの値を比べる。境目のマスは、丸めで持ち主の粒子が入れ替わることがあるので、違うマスの割合が part 以下ならよい
template <class T> void cells(Check& c, const std::string& what, const std::vector<T>& a, const Array& b, double tol, double part, bool show) {
    int64_t n = (int64_t)a.size(), bad = 0;
    std::vector<double> e(n);
    for (int64_t i = 0; i < n; i++) e[i] = std::abs((double)a[i] - b.at(i)), bad += !(e[i] <= tol);
    std::sort(e.begin(), e.end());
    c.seen += n;
    const bool ok = n == b.size() && bad <= part * n;
    c.bad += !ok;
    if (!ok || show) printf("    %-8s 違うマス %5lld / %lld（許す差 %g）、差の中央 %.2e、99%% %.2e、最大 %.2e%s\n", what.c_str(), (long long)bad, (long long)n, tol, e[n / 2], e[n * 99 / 100], e[n - 1], ok ? "" : "  ←");
}
std::vector<double> flat(const std::vector<Vec3>& v) { return {&v.data()->x, &v.data()->x + v.size() * 3}; }
std::vector<double> flat(const Mat3& m) { return {&m.a[0][0], &m.a[0][0] + 9}; }
void compare(Check& c, Tectonics& T, const Store& g, const std::string& out, double part, bool show) {
    auto get = [&](const char* k) -> const Array& { return g.at(out + k); };
    fetch(T.plate, T.kind, T.btype, T.prov, T.hc, T.sed, T.age, T.hard, T.orog, T.vn, T.z);
    cells(c, "plate", T.plate.cpu, get("plate"), 0, part, show), cells(c, "kind", T.kind.cpu, get("kind"), 0, part, show), cells(c, "btype", T.btype.cpu, get("btype"), 0, part * 2, show), cells(c, "prov", T.prov.cpu, get("prov"), 0, part, show);
    cells(c, "hc", T.hc.cpu, get("hc"), 1e-2, part, show), cells(c, "sed", T.sed.cpu, get("sed"), 1e-3, part, show), cells(c, "age", T.age.cpu, get("age"), 1e-2, part, show), cells(c, "hard", T.hard.cpu, get("hard"), 1e-4, part, show), cells(c, "orog", T.orog.cpu, get("orog"), 1e-3, part, show);
    cells(c, "vn", T.vn.cpu, get("vn"), 0.05, part * 3, show), cells(c, "z", T.z.cpu, get("z"), 1, part * 2, show);
    cells(c, "w", flat(T.w), get("w"), 2e-5, 0, show), cells(c, "pol", T.pol, get("pol"), 0, 0.001, show), cells(c, "loss", T.loss, get("loss"), 2, 0.001, false), cells(c, "since", T.since, get("since"), 1e-4, 0.001, false), cells(c, "young", T.young, get("young"), 1e-5, 0.001, false), cells(c, "born", T.born, get("born"), 0, 0, false);
    cells(c, "size", T.size, get("size"), 4, 0, show), cells(c, "hot_pos", flat(T.hot_pos), get("hot_pos"), 1e-6, 0, show), cells(c, "hot_age", T.hot_age, get("hot_age"), 1e-9, 0, false), cells(c, "slab_t", T.mantle.warm, get("m_warm"), 1e-6, 0, show), cells(c, "hot", T.mantle.hot, get("m_hot"), 1e-6, 0, show);
    c.number("海面", T.sea, get("sea").at(0), 1e-3);
    auto& e = get("events").bytes;
    const Json a = T.event_list(), b = Json::parse({e.begin(), e.end()});
    c.number("出来事の数", (double)a.arr.size(), (double)b.arr.size(), 0);
    for (size_t i = 0; i < std::min(a.arr.size(), b.arr.size()); i++)
        for (const char* k : {"text", "why"})
            if (c.seen++; a.arr[i].find(k)->s != b.arr[i].find(k)->s) c.bad++, printf("    出来事: %s\n    Python: %s\n", a.arr[i].find(k)->s.c_str(), b.arr[i].find(k)->s.c_str());
    uint64_t r[6];
    T.rng.save(r);
    for (int i = 0; i < 4; i++) c.seen++, c.bad += r[i] != get("rng").as<uint64_t>()[i];
}
}  // namespace
void Peek::rest(Check& c, const Store& g, const std::string& out) {
    auto get = [&](const char* k) -> const Array& { return g.at(out + k); };
    const bool show = std::getenv("SHOW") != nullptr;
    const double part = 0.005;
    auto& p = T.p;
    for (auto& [k, b] : std::map<const char*, Gpu::Buf>{{"p_cell", p.cell}, {"p_plate", p.plate}, {"p_kind", p.kind}, {"p_prov", p.prov}, {"own", T.own}, {"g_pol", T.g_pol_}}) cells(c, k, gpu().list<int32_t>(b), get(k), 0, part, show);
    for (auto& [k, b] : std::map<const char*, Gpu::Buf>{{"p_pos", p.pos}, {"p_hc", p.hc}, {"p_sed", p.sed}, {"p_age", p.age}, {"p_orog", p.orog}, {"p_orogt", p.orogt}, {"p_hard", p.hard}, {"p_fdir", p.fdir}, {"tow", T.tow_}, {"nrm", T.nrm_}, {"g_w", T.g_w_}, {"g_young", T.g_young_}}) cells(c, k, gpu().list<float>(b), get(k), 1e-2, part, show);
    for (auto& [k, b] : std::map<const char*, Gpu::Buf>{{"slab", T.slab_}, {"left", T.left_}}) cells(c, k, gpu().list<int64_t>(b), get(k), 16777, part, show);
    const Mantle& M = T.mantle;
    std::vector<double> t, kg, at, pt, pull;
    for (auto& s : M.slab) t.push_back(s.t), kg.insert(kg.end(), s.kg.begin(), s.kg.end());
    for (auto& [a, x] : M.track) at.insert(at.end(), {x.x, x.y, x.z});
    for (auto& e : T.pull_log_)
        for (auto& I : {e.I.slab, e.I.hot})
            for (double v : flat(I)) pull.push_back(v);
    cells(c, "m_slab_t", t, get("m_slab_t"), 0, 0, show), cells(c, "m_slab", kg, get("m_slab"), 1e14, 0.001, show), cells(c, "m_track", at, get("m_track"), 1e-9, 0, show), cells(c, "pull", pull, get("pull"), 1e-12, 0, show);
    cells(c, "m_R", flat(M.R), get("m_R"), 1e-9, 0, show), cells(c, "m_I", flat(M.I), get("m_I"), 1e-12, 0, show), cells(c, "m_lag", flat(M.lag), get("m_lag"), 1e-9, 0, show), cells(c, "m_fossil", M.fossil ? flat(*M.fossil) : std::vector<double>(), get("m_fossil"), 1e-9, 0, show);
    cells(c, "heat", T.heat, get("heat"), 1e-5, 0, show), cells(c, "warm", T.warm, get("warm"), 1e-5, 0, show), cells(c, "csize", T.csize, get("csize"), 4, 0, show), cells(c, "hot_life", T.hot_life, get("hot_life"), 1e-9, 0, show), cells(c, "hot_flux", T.hot_flux, get("hot_flux"), 1e-9, 0, show), cells(c, "hot_head", T.hot_head, get("hot_head"), 1e-9, 0, show);
    c.number("old_ocean", T.old_ocean_, get("old_ocean").at(0), 1e-3), c.number("share", T.share, get("share").at(0), 1e-3), c.number("gather", T.gather, get("gather").at(0), 1e-3), c.number("tpw_rate", T.tpw_rate, get("tpw_rate").at(0), 1e-6);
}
namespace {
const bool show = std::getenv("SHOW") != nullptr;                        // 違いの表を全部出す
}  // namespace

static Test first("tect.init", [](Check& c) {
    for (auto& f : files("tect_init_")) {
        Store g = load_store(f);
        Tectonics T({.f = (int)g["f"].at(0), .seed = (uint64_t)g["seed"].at(0)});
        compare(c, T, g, "", 0.002, show);
    }
});
static Test one("tect.step", [](Check& c) {
    for (auto& f : files("tect_step_")) {
        Store g = load_store(f);
        printf("    %s\n", name_of(f).c_str());
        Tectonics T({.f = (int)g["f"].at(0), .seed = (uint64_t)g["seed"].at(0)});
        Peek{T}.load(g, "in/");
        T.step();
        compare(c, T, g, "out/", 0.005, show), Peek{T}.rest(c, g, "out/");
    }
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
static Test lasting("tect.long", [](Check& c) {                          // 長い計算の統計を、同じ種の Python と並べる（発散するので、大きくずれていないかだけを見る）
    for (auto& f : files("tect_long_")) {
        Store g = load_store(f);
        const auto& shape = g["rows"].shape;
        std::string s(g["names"].bytes.begin(), g["names"].bytes.end());
        std::vector<std::string> names;
        for (size_t i = 0, j; i <= s.size(); i = j + 1) j = std::min(s.find('\n', i), s.size()), names.push_back(s.substr(i, j - i));
        const std::string name = name_of(f);
        Tectonics T({.f = std::stoi(name.substr(10, 3)), .seed = (uint64_t)std::stoi(name.substr(14))});
        std::vector<std::vector<double>> mine(names.size()), his(names.size());
        for (int64_t r = 0; r < shape[0]; r++) {
            for (int k = 0; k < 10; k++) T.step();
            Json j = T.stats();
            j["closure"] = T.closure();
            for (size_t k = 0; k < names.size(); k++) {
                if (r < shape[0] / 3) continue;
                const Json* v = j.find(names[k]);
                mine[k].push_back(v ? v->number() : NAN), his[k].push_back(g["rows"].at(r * shape[1] + k));
            }
        }
        printf("    %s\n", name.c_str());
        auto mean = [](const std::vector<double>& v) { return std::accumulate(v.begin(), v.end(), 0.0) / v.size(); };
        auto sd = [&](const std::vector<double>& v) { double m = mean(v), q = 0; for (double x : v) q += (x - m) * (x - m); return std::sqrt(q / v.size()); };
        for (size_t k = 0; k < names.size(); k++) printf("      %-10s C++ %11.4f ± %-10.4f Python %11.4f ± %.4f\n", names[k].c_str(), mean(mine[k]), sd(mine[k]), mean(his[k]), sd(his[k]));
        std::map<std::string, std::pair<int, int>> n;
        for (auto& e : T.events) n[e.kind].first++;
        std::string ev(g["events"].bytes.begin(), g["events"].bytes.end());
        for (size_t i = 0, j; i < ev.size(); i = j + 1) j = std::min(ev.find('\n', i), ev.size()), n[ev.substr(i, j - i)].second++;
        printf("      出来事");
        for (auto& [k, v] : n) printf("  %s %d/%d", k.c_str(), v.first, v.second);
        printf("\n");
        c.seen += (int64_t)names.size();
    }
});
static Test go_on("tect.goon", [](Check& c) {                            // はじめから続けて計算し、Python とのずれの広がり方を見る
    for (auto& f : files("tect_step_064_0")) {
        Store g = load_store(f);
        Tectonics T({.f = 64, .seed = (uint64_t)g["seed"].at(0)});
        const int n = (int)g["in/step_no"].at(0);
        while (T.step_no < n) T.step();
        printf("    %d ステップ\n", n);
        if (n < 10) compare(c, T, g, "in/", 0.02, show), Peek{T}.rest(c, g, "in/");
        else {
            Check loose;
            compare(loose, T, g, "in/", 1, true);
        }
    }
});
