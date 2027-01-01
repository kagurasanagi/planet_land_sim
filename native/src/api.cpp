// core.dll の窓口。Python（planet/native.py）から、国の歴史を計算するときと、部品を1つずつ C++ に差しかえて確かめるときに使う
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>

#include "graph.h"
#include "parts.h"

#define API extern "C" __declspec(dllexport)

struct Core {
    State w;
    std::vector<double> out;
    Store saved;
    std::vector<const Store::value_type*> items;
    explicit Core(const Store& s) : w(s) {}
    Core(int64_t k, int64_t s, int64_t e, int64_t n) : w(k, s, e, n) {}
};

API Core* core_new(int64_t k, int64_t s, int64_t e, int64_t n) { return new Core(k, s, e, n); }
API void core_free(Core* c) { delete c; }

// ---- 国の歴史 ----
// 状態を1項目ずつ渡して始め、1年ずつ進め、最後に状態を受け取る。途中で止まったときは 0（または空）を返し、理由を core_error で渡す
static std::string error;
template <class F> static auto guard(F f) -> decltype(f()) {
    try {
        return f();
    } catch (const std::exception& e) {
        error = e.what();
        return {};
    }
}
API const char* core_error() { return error.c_str(); }
API Store* core_store() { return new Store; }
API void core_put(Store* s, const char* name, const char* type, int64_t dims, const int64_t* shape, int64_t bytes, const char* p) { (*s)[name] = {type, {shape, shape + dims}, {p, p + bytes}}; }
API Core* core_open(Store* s) {                                            // s は、ここで片づける
    std::unique_ptr<Store> own(s);
    return guard([&]() -> Core* { return new Core(*own); });
}
API int core_step(Core* c, int64_t y) { return guard([&] { return nations::step(c->w, y), 1; }); }
API int core_finish(Core* c, int64_t y) { return guard([&] { return nations::close(c->w, y), 1; }); }
API int64_t core_save(Core* c) {                                           // 戻り値: 項目の数。中身は core_item で読む
    return guard([&]() -> int64_t {
        c->saved = c->w.save(), c->items.clear();
        for (auto& x : c->saved) c->items.push_back(&x);
        return c->items.size();
    });
}
API void core_item(Core* c, int64_t i, const char** name, const char** type, int64_t* dims, const int64_t** shape, int64_t* bytes, const void** p) {
    auto& [k, a] = *c->items.at(i);
    *name = k.c_str(), *type = a.type.c_str(), *dims = a.shape.size(), *shape = a.shape.data(), *bytes = a.bytes.size(), *p = a.bytes.data();
}

// ---- 部品 ----

// Python の配列を、そのまま使うようにつなぐ。型の名前と個数が fields.h と違えば 0 を返す
API int core_bind(Core* c, const char* path_, const char* type_, int64_t size, void* p) {
    const int64_t K = c->w.K, S = c->w.S, E = c->w.E, N = c->w.N;
#define F(type, name, path, ...)                                            \
    if (!strcmp(path_, path)) {                                             \
        int64_t m = 1;                                                      \
        for (int64_t x : std::initializer_list<int64_t>{__VA_ARGS__}) m *= x; \
        if (m != size || strcmp(type_, code<type>())) return 0;             \
        return c->w.name = (type*)p, 1;                                     \
    }
    FIELDS(F)
#undef F
    return 0;
}
API int core_number(Core* c, const char* path_, double v) {
#define F(type, name, path) \
    if (!strcmp(path_, path)) return c->w.name = (type)v, 1;
    NUMBERS(F)
#undef F
    return 0;
}

// 街道の1年。own, all は、街道の乱数と全体の乱数の状態（planet/state.py の rng と同じ並び）。進んだ後の状態を書きもどす
API void core_roads_year(Core* c, uint64_t* own, uint64_t* all, int64_t y) {
    State& w = c->w;
    w.roads_log = {}, w.roads_stat = {}, w.agenda = {};
    w.roads_rng.load(own), w.rng.load(all);
    roads::year(w, y);
    w.roads_rng.save(own), w.rng.save(all);
}
// 街道の1年で出てきた記録。log: 道の番号と段階、stat: まとめ、open: 開通の予定（月と、later の引数）。戻り値は数の個数
API int64_t core_roads_out(Core* c, const char* name, const double** p) {
    State& w = c->w;
    auto& v = c->out;
    v.clear();
    if (!strcmp(name, "log")) {
        auto& [edge, level] = w.roads_log.data;
        for (size_t i = 0; i < edge.size(); i++) v.push_back(edge[i]), v.push_back(level[i]);
    } else if (!strcmp(name, "stat")) {
        for (auto& r : w.roads_stat.rows) r.each([&](const char*, auto& x) { v.push_back((double)x); });
    } else {
        for (int m = 0; m < 12; m++)
            for (auto& a : w.agenda[m]) v.push_back(m), v.insert(v.end(), a.args.begin(), a.args.end());
    }
    *p = v.data();
    return v.size();
}
API void core_sea_links(Core* c) { sea_links(c->w); }
API int core_way(Core* c, const int8_t* side, int mine, int from, int goal, int most, int32_t* out) { return armies::way(c->w, side, mine, from, goal, most, out); }

API void core_shortest(int64_t n, int64_t m, const int32_t* a, const int32_t* b, const double* w, int64_t k, const int64_t* from, double* d, int32_t* up) {
    Paths p = shortest(Graph(n, {a, a + m}, {b, b + m}), {w, w + m}, {from, from + k});
    std::copy(p.d.begin(), p.d.end(), d);
    std::copy(p.up.begin(), p.up.end(), up);
}
API int core_components(int64_t n, int64_t m, const int32_t* a, const int32_t* b, int32_t* label) {
    std::vector<int32_t> l;
    int k = components(Graph(n, {a, a + m}, {b, b + m}), l);
    std::copy(l.begin(), l.end(), label);
    return k;
}
