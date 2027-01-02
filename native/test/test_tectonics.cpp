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
static Test lasting("tect.long", [](Check& c) {                          // 長い計算の統計を、同じ種の Python と比べる。1つずつは発散するので、種ごとの平均とばらつきを並べ、全部の種での差を見る
    struct Both { std::vector<double> mine, his; };
    std::vector<std::string> keys;
    std::map<std::string, Both> mean_of, spread_of, events;
    auto mean = [](const std::vector<double>& v) { return std::accumulate(v.begin(), v.end(), 0.0) / v.size(); };
    auto sd = [&](const std::vector<double>& v) { double m = mean(v), q = 0; for (double x : v) q += (x - m) * (x - m); return std::sqrt(q / v.size()); };
    int runs = 0;
    for (auto& f : files("tect_long_")) {
        Store g = load_store(f);
        const auto& shape = g["rows"].shape;
        auto lines = [&](const char* k) {
            const std::string s(g[k].bytes.begin(), g[k].bytes.end());
            std::vector<std::string> r;
            for (size_t i = 0, j; i < s.size(); i = j + 1) j = std::min(s.find('\n', i), s.size()), r.push_back(s.substr(i, j - i));
            return r;
        };
        keys = lines("names");
        const std::string name = name_of(f);
        Tectonics T({.f = std::stoi(name.substr(10, 3)), .seed = (uint64_t)std::stoi(name.substr(14))});
        std::vector<Both> v(keys.size());
        for (int64_t r = 0; r < shape[0]; r++) {
            for (int k = 0; k < 10; k++) T.step();
            Json j = T.stats();
            j["closure"] = T.closure();
            for (size_t k = 0; k < keys.size() && r >= shape[0] / 3; k++) v[k].mine.push_back(j.find(keys[k])->number()), v[k].his.push_back(g["rows"].at(r * shape[1] + k));
        }
        for (size_t k = 0; k < keys.size(); k++) {
            auto &a = mean_of[keys[k]], &b = spread_of[keys[k]];
            a.mine.push_back(mean(v[k].mine)), a.his.push_back(mean(v[k].his)), b.mine.push_back(sd(v[k].mine)), b.his.push_back(sd(v[k].his));
        }
        for (auto& e : T.events) events[e.kind].mine.resize(runs + 1), events[e.kind].mine[runs]++;
        for (auto& k : lines("events")) events[k].his.resize(runs + 1), events[k].his[runs]++;
        runs++;
    }
    if (!runs) return;
    for (auto& [k, v] : events) keys.push_back("出来事 " + k), v.mine.resize(runs), v.his.resize(runs), mean_of[keys.back()] = v;
    printf("    %d 個の種の平均          C++        Python   差÷標準誤差 | 1つの計算の中のばらつき C++    Python   差÷標準誤差\n", runs);
    for (auto& k : keys) {
        printf("    %-12s", k.c_str());
        for (auto* q : {&mean_of, &spread_of}) {
            if (!q->count(k)) continue;
            const Both& b = (*q)[k];
            const double se = std::sqrt((std::pow(sd(b.mine), 2) + std::pow(sd(b.his), 2)) / std::max(runs - 1, 1)), z = se > 0 ? (mean(b.mine) - mean(b.his)) / se : 0;
            printf(" %16.5g %12.5g %8.1f   %s", mean(b.mine), mean(b.his), z, q == &mean_of ? "|        " : "");
            c.seen++, c.bad += runs >= 8 && std::abs(z) > 4;
        }
        printf("\n");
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

// ---- 見本のいらない、性質の試験（tests/test_plates.py, test_mantle.py） ----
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
