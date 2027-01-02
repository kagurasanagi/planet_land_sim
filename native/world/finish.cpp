#include "finish.h"

#include <numeric>

#include "chronicle.h"
#include "cube.h"
#include "places.h"
#include "roadmap.h"
#include "territory.h"

namespace {
constexpr int CUBE_W = 2048, CUBE_C = 512;            // 立方体の1面の画素数: 地図と、気候

// 地図の上の小数を短く書く（Python の round と同じ）
double digits(double v, int n) {
    char s[64];
    snprintf(s, sizeof s, "%.*f", n, v);
    return strtod(s, nullptr);
}
double deg(double x) { return x * 180 / M_PI; }

// となりどうしが同じ色にならないように、12色から選ぶ
std::vector<uint8_t> pastel(const std::vector<int32_t>& ids, const Mesh& m, int64_t n) {
    static const uint8_t COLORS[12][3] = {{236, 176, 160}, {246, 214, 142}, {186, 210, 150}, {150, 200, 190}, {164, 190, 226}, {200, 178, 222}, {238, 188, 208}, {212, 196, 160}, {170, 214, 220}, {226, 226, 160}, {196, 170, 150}, {180, 184, 196}};
    std::vector<std::vector<int32_t>> near(n);
    for (int64_t i = 0; i < m.n * 6; i++) {
        const int32_t a = ids[i / 6], b = m.nb[i] >= 0 ? ids[m.nb[i]] : -1;
        if (a >= 0 && b >= 0 && a != b && (near[a].empty() || near[a].back() != b)) near[a].push_back(b);
    }
    for (auto& v : near) std::sort(v.begin(), v.end()), v.erase(std::unique(v.begin(), v.end()), v.end());
    std::vector<int> col(n, -1);
    int64_t count[12] = {};
    std::vector<uint8_t> r(n * 3);
    for (int64_t c : np_argsort(n, [&](int64_t k) { return -(int64_t)near[k].size(); })) {
        bool used[12] = {};
        for (int32_t x : near[c]) if (col[x] >= 0) used[col[x]] = true;
        int best = -1;
        for (int k = 0; k < 12; k++)
            if (!used[k] && (best < 0 || std::pair(k >= 9, count[k]) < std::pair(best >= 9, count[best]))) best = k;
        col[c] = std::max(best, 0), count[col[c]]++;
        std::copy(COLORS[col[c]], COLORS[col[c]] + 3, &r[c * 3]);
    }
    return r;
}

// 番号の図。海のマスの番号のない所は、となりの番号で埋めておく（海岸線のすき間を防ぐ）
std::vector<uint16_t> numbers(const Cube& C, const Fine& w, std::vector<int32_t> a) {
    for (int64_t i = 0; i < w.m.n; i++) if (a[i] < 0 && w.sea[i]) a[i] = -2;
    for (int step = 0; step < 3; step++) {
        std::vector<std::pair<int64_t, int32_t>> put;
        for (int64_t i = 0; i < w.m.n; i++) {
            if (a[i] != -2) continue;
            int32_t best = -2;
            for (int k = 0; k < 6; k++) if (const int32_t q = w.m.nb[i * 6 + k]; q >= 0) best = std::max(best, a[q]);
            if (best >= 0) put.push_back({i, best});
        }
        for (auto [i, v] : put) a[i] = v;
    }
    return C.nearest([&](int64_t i) { return (uint16_t)(a[i] < 0 ? 0 : a[i] + 1); });
}

// 川: 中点から中点へ、流れの向きに少しずつ太くなる線分（始まり、角、終わり、流量）
std::vector<float> rivers(const Fine& w) {
    using V = std::array<float, 3>;
    auto at = [&](int64_t i) { return V{(float)w.m.pos[i * 3], (float)w.m.pos[i * 3 + 1], (float)w.m.pos[i * 3 + 2]}; };
    auto mid = [&](int64_t i, int64_t j) {
        V a = at(i), b = at(j);
        for (int k = 0; k < 3; k++) a[k] += b[k];
        const float l = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
        for (float& v : a) v /= l;
        return a;
    };
    Ints ids;
    for (int64_t i = 0; i < w.m.n; i++) if (w.q[i] > 120 && !w.sea[i] && w.ice[i] <= 0 && w.rec[i] != i) ids.push_back(i);
    std::stable_sort(ids.begin(), ids.end(), [&](int64_t a, int64_t b) { return w.q[a] > w.q[b]; });
    std::vector<float> r;
    for (int64_t i : ids) {
        const int64_t n = w.rec[i], nn = w.rec[n];
        for (const V& v : {mid(i, n), at(n), w.sea[n] || nn == n ? at(n) : mid(n, nn)}) r.insert(r.end(), v.begin(), v.end());
        r.push_back(w.q[i]);
    }
    return r;
}

// 国の名前を置く場所（重心に一番近い、その国のマス）
Ints centers(const Mesh& m, const std::vector<int32_t>& ids, int64_t n) {
    Reals c(n * 3), best(n, -2.0);
    Ints r(n);
    for (int64_t i = 0; i < m.n; i++) if (ids[i] >= 0) for (int k = 0; k < 3; k++) c[ids[i] * 3 + k] += m.pos[i * 3 + k];
    for (int64_t j = 0; j < n; j++) {
        const double l = std::sqrt(dot3(&c[j * 3], &c[j * 3])) + 1e-12;
        for (int k = 0; k < 3; k++) c[j * 3 + k] /= l;
    }
    for (int64_t i = 0; i < m.n; i++)
        if (ids[i] >= 0)
            if (const double d = dot3(&m.pos[i * 3], &c[ids[i] * 3]); d > best[ids[i]]) best[ids[i]] = d, r[ids[i]] = i;
    return r;
}

// 12か月の平均
std::vector<float> yearly(const Array& a) {
    const float* p = a.as<float>();
    const int64_t n = a.size() / 12;
    std::vector<float> r(n);
    for (int mo = 0; mo < 12; mo++)
        for (int64_t i = 0; i < n; i++) r[i] += p[mo * n + i];
    for (float& v : r) v /= 12;
    return r;
}

// 人の着いた時の図。海岸の外側まで値をのばして、色のにじみを防ぐ
std::vector<float> widened(const Mesh& m, const Reals& arrive) {
    std::vector<float> v(m.n);
    Mask ok(m.n);
    for (int64_t i = 0; i < m.n; i++) ok[i] = arrive[i] > 0, v[i] = (float)std::max(arrive[i], 0.0);
    for (int step = 0; step < 4; step++) {
        const Mask old = ok;
        for (int64_t i = 0; i < m.n; i++) {
            if (old[i]) continue;
            float s = 0;
            int k = 0;
            for (int j = 0; j < 6; j++) if (const int32_t q = m.nb[i * 6 + j]; q >= 0 && old[q]) s += v[q], k++;
            if (k) v[i] = s / k, ok[i] = 1;
        }
    }
    return v;
}

Json point(const Mesh& m, int64_t c, int places) {
    Json o = Json::object();
    o["lon"] = digits(deg(m.lon[c]), places), o["lat"] = digits(deg(m.lat[c]), places);
    return o;
}
template <class T> Column plain(const char* name, const std::vector<T>& v) { return column(name, v, false); }
}  // namespace

void finish(Writer& out, const Store& tect, const Store& climate, const Store& world, uint32_t seed, const Hooks& on) {
    const Fine w(world);
    const Mesh& m = w.m;
    People P(w, seed, tect, climate, on.say, on.tick);
    P.run();
    Json features = places(P);
    on.say("地名 " + std::to_string(features.arr.size()));
    Chronicle& C = *P.C;
    const State& st = *P.st;

    // ---- 国の移り変わりと年表 ----
    Ints uids;
    for (auto& [u, h] : C.sname) uids.push_back(u);
    const Territory T = territory(st, P.S.m, P.keep, P.host, uids);
    auto [story, arrays] = C.pack(T.order);
    arrays.merge(roadmap(P));
    Json decades = Json::array();
    for (Decade d : st.eco_world.rows) {
        Json r = Json::array();
        d.each([&](const char*, auto v) { r.push(digits((double)v, 4)); });
        decades.push(std::move(r));
    }
    story["world"] = std::move(decades);
    on.say("歴史: 国 " + std::to_string(T.order.size()) + "、出来事 " + std::to_string(arrays.at("ev_y").size()) + "、街道 " + std::to_string(arrays.at("re_a").size()) + "区間");

    // ---- 最後の地図 ----
    on.note("世界地図を仕上げ中…");
    Cube::forget();                                   // 前の章で使った表は、もう要らない
    const int n = m.f >= 1024 ? CUBE_W : 2 * m.f;
    const Cube &big = Cube::get(m.f, n), &sky = Cube::get((int)climate.at("f").at(0), CUBE_C);
    Json meta = Json::object();
    meta["cube"] = n, meta["cubec"] = CUBE_C, meta["drop"] = w.drop, meta["population"] = P.pop_total;
    // 最後に話されている言語（番号の小さい順）
    std::map<int64_t, int32_t> tongue;
    for (int64_t k = 0; k < st.K; k++) tongue[st.folk_tongue[st.folk_dom[k]]] = 0;
    std::map<int64_t, std::string> called;            // 語族の呼び名（年表と同じ）
    const Json &tongues = *story.find("tongues"), &families = *story.find("families");
    Ints every;                                       // 年表の言語は、番号の小さい順に並ぶ
    for (auto& x : C.tongues.items) every.push_back(x.first);
    std::sort(every.begin(), every.end());
    for (size_t i = 0; i < every.size(); i++) called[C.tree.root[every[i]]] = families.arr[(size_t)tongues.arr[i].find("family")->number()].s;
    std::vector<uint16_t> family;
    Json langs = Json::array();
    for (auto& [l, no] : tongue) {
        no = (int32_t)family.size();
        family.push_back((uint16_t)C.tree.root[l]);
        Json o = Json::object();
        o["kana"] = C.tongues.find(l)->name, o["family"] = called.at(C.tree.root[l]), o["speakers"] = C.speak[l], o["age"] = std::nearbyint(C.tree.age[C.tree.root[l]]);
        langs.push(std::move(o));
    }
    Json countries = Json::array();
    const Ints at = centers(m, P.country, P.countries.size());
    for (size_t i = 0; i < P.countries.size(); i++) {
        const Country& c = P.countries[i];
        if (!c.ok) { countries.push({}); continue; }
        Json o = Json::object();
        std::string talk;
        for (const std::string& l : c.langs) talk += (talk.empty() ? "" : "、") + l;
        o["kana"] = c.kana, o["yomi"] = c.yomi, o["mean"] = c.mean, o["kind"] = c.kind, o["area"] = c.area, o["pop"] = c.pop, o["capital"] = c.capital, o["founded"] = c.founded, o["langs"] = talk, o["folk"] = c.folk, o["ruler"] = c.ruler;
        const Json p = point(m, at[i], 2);
        o["x"] = *p.find("lon"), o["y"] = *p.find("lat");
        countries.push(std::move(o));
    }
    Json cities = Json::array();
    for (const City& c : P.city) {
        Json o = point(m, c.cell, 3);
        o["kana"] = c.kana, o["yomi"] = c.yomi, o["mean"] = c.mean, o["kind"] = c.kind, o["pop"] = c.pop, o["capital"] = c.capital, o["country"] = c.country, o["lang"] = C.tongues.find(c.lang)->name, o["at"] = c.at;
        cities.push(std::move(o));
    }
    for (Json& o : features.arr)
        for (auto& [k, v] : o.obj) if (v.type == Json::Real) v.d = digits(v.d, 3);
    const auto line = rivers(w);
    meta["countries"] = std::move(countries), meta["cities"] = std::move(cities), meta["langs"] = std::move(langs), meta["features"] = std::move(features);
    meta["origin"] = point(P.L.m, P.origin, 3);
    Json farming = Json::array();
    for (auto [c, bp] : P.centers) {
        Json o = point(P.L.m, c, 3);
        o["bp"] = std::nearbyint(bp);
        farming.push(std::move(o));
    }
    meta["farming"] = std::move(farming), meta["rivers"] = line.size() / 10;
    meta["seacells"] = (double)std::count(w.sea, w.sea + m.n, 1) / m.n;

    auto part = [&](auto f) { return each(big.linear([&](int64_t i) { return (float)f(i); }), [](float v) { return u8(v, 255.0f); }); };       // はい・いいえの図
    std::vector<int32_t> lang(m.n);
    for (int64_t i = 0; i < m.n; i++) lang[i] = P.lang_fine[i] < 0 ? -1 : tongue.at(P.lang_fine[i]);
    const Cube& ground = Cube::get((int)tect.at("f").at(0), n);
    std::vector<int32_t> plate = as_list<int32_t>(tect.at("c_plate"));
    std::map<int32_t, int32_t> plates;
    for (int32_t p : plate) plates[p] = 0;
    int32_t k = 0;
    for (auto& [p, no] : plates) no = k++;
    for (int32_t& p : plate) p = plates[p];
    const std::vector<uint8_t> ccol(T.rgb.begin() + 3, T.rgb.begin() + 3 + P.keep.size() * 3);          // 同じ国は、国の移り変わりでも最後の地図でも同じ色
    const auto warm = yearly(climate.at("T_sl")), rain = yearly(climate.at("P")), came = widened(P.L.m, P.arrive);
    const Cube& people = Cube::get(P.L.m.f, CUBE_C);
    // 湖は水面の高さが底より上なので、標高はそのまま、湖の印を別に持つ
    out.add("WRLD", std::move(meta), {
        column("z", each(big.linear([&](int64_t i) { return w.z[i]; }), height)),
        column("sea", part([&](int64_t i) { return w.sea[i]; })), column("ice", part([&](int64_t i) { return w.ice[i] > 0; })), column("lake", part([&](int64_t i) { return w.lake[i] > 0 && !w.sea[i]; })),
        column("salt", big.nearest([&](int64_t i) { return (uint8_t)(w.salt[i] ? 255 : 0); })), column("wet", part([&](int64_t i) { return w.wet[i] && !w.sea[i] && w.lake[i] <= 0; })),
        plain("biome", big.nearest([&](int64_t i) { return w.biome[i]; })), plain("country", numbers(big, w, P.country)), plain("lang", numbers(big, w, lang)),
        plain("plate", ground.nearest([&](int64_t i) { return (uint16_t)(plate[i] + 1); })),
        column("dens", each(big.linear([&](int64_t i) { return w.dens[i]; }), [](float v) { return u8(std::sqrt(std::max(v, 0.0f)), 50.0f); })),
        column("temp", each(sky.linear([&](int64_t i) { return warm[i]; }), temp16)), column("rain", each(sky.linear([&](int64_t i) { return rain[i] * 0.365f; }), rain8<float>)),
        column("arrive", each(people.linear([&](int64_t i) { return came[i]; }), [](float v) { return u8(std::sqrt(v)); })),
        plain("ccol", ccol), column("fam", family), plain("pcol", pastel(plate, get_mesh((int)tect.at("f").at(0)), k)), plain("rivers", line)});

    meta = Json::object();
    meta["steps"] = T.states.size(), meta["dt"] = 1, meta["start"] = *story.find("start"), meta["cells"] = P.S.m.n, meta["cube"] = n;
    out.add("HIST", std::move(meta), {plain("map", numbers(big, w, P.cell)), plain("at", T.at), plain("cell", T.cell), plain("own", T.own), plain("mon", T.mon), plain("rgb", T.rgb), plain("states", T.states), plain("cities", T.cities), plain("top", T.top)});

    // 全球のマスごとに、町を置く場所の向き（単位ベクトルの32767倍）。町のないマスは、マスの中心
    std::vector<int16_t> spot;
    for (double v : P.S.m.pos) spot.push_back((int16_t)std::nearbyint((float)v * 32767));
    for (int64_t i = 0; i < st.K; i++)
        for (int j = 0; j < 3 && P.site[i] >= 0; j++) spot[st.cell[i] * 3 + j] = (int16_t)std::nearbyint((float)m.pos[P.site[i] * 3 + j] * 32767);
    std::vector<Column> all{plain("spot", spot)};
    for (auto& [name, a] : arrays) all.push_back({name, std::move(a), name != "text" && name != "fk_rgb" && name != "fm_rgb"});
    out.add("STOR", std::move(story), std::move(all));
    Cube::forget();
}
