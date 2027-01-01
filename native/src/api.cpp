// core.dll の窓口。Python（planet/native.py）から、部品を1つずつ C++ に差しかえて確かめるために使う
#include <cstring>

#include "graph.h"
#include "state.h"

#define API extern "C" __declspec(dllexport)

struct Core {
    State w;
    std::vector<Field> f;
    std::string names;
    Core(int64_t k, int64_t s, int64_t e, int64_t n) : w(k, s, e, n), f(fields(w)) {
        for (auto& x : f) names += std::string(x.path) + " " + x.type + " " + std::to_string(x.size) + "\n";
    }
};

API Core* core_new(int64_t k, int64_t s, int64_t e, int64_t n) { return new Core(k, s, e, n); }
API void core_free(Core* c) { delete c; }
API const char* core_fields(Core* c) { return c->names.c_str(); }                      // 「名前 型 大きさ」を1行ずつ
API void core_bind(Core* c, int i, void* p) { *c->f[i].slot = p; }
API int core_number(Core* c, const char* name, double v) { return set_number(c->w, name, v); }

// 溜まった記録を読む。戻り値は数の個数。読んだら core_clear で消す
API int64_t core_out(Core* c, const char* name, const void** p) {
    State& w = c->w;
    if (!strcmp(name, "road_log")) return *p = w.road_log.data(), (int64_t)w.road_log.size();
    if (!strcmp(name, "road_stat")) return *p = w.road_stat.data(), (int64_t)w.road_stat.size();
    if (!strcmp(name, "road_open")) return *p = w.road_open.data(), (int64_t)w.road_open.size();
    return -1;
}
API void core_clear(Core* c) { c->w.road_log.clear(), c->w.road_stat.clear(), c->w.road_open.clear(); }

API void core_roads_year(Core* c, bitgen* g, int64_t y) {
    Rng r(g);
    roads_year(c->w, r, y);
}
API void core_sea_links(Core* c) { sea_links(c->w); }
API int core_way(Core* c, const int8_t* side, int mine, int from, int goal, int most, int32_t* out) { return army_way(c->w, side, mine, from, goal, most, out); }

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
