// 台本どおりの撮影（--scene=ファイル.json）。文に合わせて、時刻、視点、レイヤー、注目する出来事を指定できる
//
// {"shots": [{"a": 始まりの秒, "b": 終わりの秒, "fade": 前の場面から溶け替わる秒数, "ch": "earth",
//             "keys": [{"s": 秒, "t": 百万年（ほかの章は "pos"）, "lon":, "lat":, "dist":, "pitch":, "heading":, "hour":}],
//             "layers": [[秒, 番号], …], "look": {"map":, "star":, "path":, "plateline":, "axis":, "marks":, "grid":, "names":, "drain":, "sea":, "season":, "stars": 星空の明るさ},
//             "date": 年代を出す, "news": 起きたばかりの出来事を出す, "state": 国の番号,
//             "event": [{"kind": "impact", "t": 時刻, "a": 押す秒, "b": 閉じる秒}], "notes": [{"lon":, "lat":, "text":, "a":, "b":}],
//             "graph": {"rows": ["temp", "co2"], "a":, "b":}}]}
// 全体に "text": 1.3 と書くと、地名や札の文字がその倍になる（初めは1）
// 秒は、どれも動画の始まりからの秒数
#include "app.h"
#include <windows.h>
#include <algorithm>
#include <fstream>
#include <iterator>
#include "imgui.h"

static float smooth(float x) { x = clampf(x, 0, 1); return x * x * (3 - 2 * x); }
static float shown(float t, const Json& e, float in = 0.5f, float out = 0.4f) { return smooth((t - e["a"].f()) / in) * (1 - smooth((t - e["b"].f(1e9f) + out) / out)); }

// 点の間をなめらかにつなぐ。行きすぎず、同じ値が続く所では止まる（Fritsch–Carlson）
static float along(const std::vector<Json>& k, const char* name, float t, float def, bool log = false) {
    std::vector<float> x, y;
    for (auto& q : k) if (q[name]) { float v = q[name].f(); x.push_back(q["s"].f()); y.push_back(log ? std::log(v) : v); }
    const int n = (int)x.size();
    if (!n) return def;
    auto out = [&](float v) { return log ? std::exp(v) : v; };
    if (n == 1 || t <= x[0]) return out(y[0]);
    if (t >= x[n - 1]) return out(y[n - 1]);
    int i = 0;
    while (t > x[i + 1]) i++;
    auto slope = [&](int j) { return (y[j + 1] - y[j]) / std::fmax(x[j + 1] - x[j], 1e-4f); };
    auto at = [&](int j) {
        if (j == 0 || j == n - 1) return n == 2 ? slope(0) : 0.0f;
        float a = slope(j - 1), b = slope(j);
        return a * b <= 0 ? 0 : 2 * a * b / (a + b);
    };
    float h = x[i + 1] - x[i], u = (t - x[i]) / h, u2 = u * u, u3 = u2 * u;
    return out((2 * u3 - 3 * u2 + 1) * y[i] + (u3 - 2 * u2 + u) * h * at(i) + (3 * u2 - 2 * u3) * y[i + 1] + (u3 - u2) * h * at(i + 1));
}

bool App::loadScene(const std::wstring& path) {
    std::ifstream f(path, std::ios::binary);
    std::string s((std::istreambuf_iterator<char>(f)), {});
    scene = Json::parse(s.data(), s.size());
    return scene["shots"].size() > 0;
}
float App::sceneEnd() { auto& s = scene["shots"].arr; return s.empty() ? 0 : s.back()["b"].f(); }

// 1つの場面の、ある時刻のようす
static Shot shotAt(App& A, const Shot& base, const Json& q, float t, int layer) {
    static const char* names[CH_COUNT] = {"earth", "ice", "people", "nation", "now", "birth"};
    Shot s = base;
    for (int i = 0; i < CH_COUNT; i++) if (q["ch"].s() == names[i]) s.ch = i;
    auto& k = q["keys"].arr; auto& l = q["look"];
    s.layer = layer; s.time = base.time + t;
    s.pos = s.ch == CH_EARTH ? A.frameAt(along(k, "t", t, 0)) : along(k, "pos", t, 0);
    s.look.map = l["map"].n() > 0;
    s.cam = {along(k, "lon", t, 0), along(k, "lat", t, 0), along(k, "dist", t, s.look.map ? 6 : 2.7f, true), along(k, "pitch", t, 0), along(k, "heading", t, 0)};
    s.look.star = l["star"].n() > 0; s.look.stars = l["stars"].f(1); s.look.hour = along(k, "hour", t, 9); s.look.season = l["season"].f(0);
    s.look.path = l["path"].n() > 0; s.look.plateLine = l["plateline"].n() > 0; s.look.axis = l["axis"].n(1) > 0; s.look.marks = l["marks"].n(1) > 0;
    s.look.grid = l["grid"].n() > 0; s.look.names = l["names"].n(1) > 0; s.look.drain = l["drain"].n() > 0; s.look.sea = along(k, "sea", t, 0);
    return s;
}

// 図の上の位置。裏側なら false
static bool spot(App& A, const Shot& s, const View& v, V3 dir, float w, float h, ImVec2& o) {
    V3 p = dir * (1 + A.ground(dir, s) + 0.003f);
    bool front = v.map || dot(dir, v.eye - p) > 0.02f * length(v.eye - p);
    if (v.map) {
        float lon = std::atan2(dir.y, dir.x);
        while (lon - v.eye.x > PI) lon -= 2 * PI;
        while (lon - v.eye.x < -PI) lon += 2 * PI;
        p = {lon, std::asin(clampf(dir.z, -1, 1)), 0.003f};
    }
    float q[4];
    for (int j = 0; j < 4; j++) q[j] = p.x * v.vp.m[0][j] + p.y * v.vp.m[1][j] + p.z * v.vp.m[2][j] + v.vp.m[3][j];
    if (q[3] <= 1e-6f) return false;
    o = {(q[0] / q[3] * 0.5f + 0.5f) * w, (0.5f - q[1] / q[3] * 0.5f) * h};
    return front;
}
static ImU32 fadeOf(ImU32 c, float a) { return (c & 0xffffff) | (ImU32)((c >> 24) * clampf(a, 0, 1)) << 24; }

// 矢印が印を押し、印が大きくなって、理由の札が開く
static void openEvent(App& A, ImDrawList* d, const Shot& s, const View& v, const Json& e, float t, float w, float h, float k) {
    const Json* x = nullptr; float best = 6;
    for (auto& q : A.P.events.arr) if (float u = std::fabs(q["t"].f() - e["t"].f()); q["kind"].s() == e["kind"].s() && u < best) best = u, x = &q;
    if (!x) return;
    V3 at = fromLonLat((*x)["lon"].f(), (*x)["lat"].f());
    for (auto& m : A.marks(s.pos)) if (m.e == x) at = m.at;
    ImVec2 q;
    if (!spot(A, s, v, at, w, h, q)) return;
    const EventStyle* st = eventStyle((*x)["kind"].s());
    const float push = e["a"].f(), u = shown(t, e, 0.45f), r = mixf(12, 40, u) * k;
    if (u > 0) {
        const float cw = 0.375f * w, cx = w - cw - 40 * k, pad = 24 * k, f1 = 37 * k, f2 = 30 * k, f3 = 27 * k;
        auto lines = [&](const std::string& s2, float size) { return fold(s2, (cw - 2 * pad) * ImGui::GetFontSize() / size); };
        std::string name = lines((*x)["text"].s(), f1), when = agoText(A.total() - (*x)["t"].f()), why = lines(causeText(causeOf(*x)), f2);
        float h1 = A.bold->CalcTextSizeA(f1, FLT_MAX, 0, name.c_str()).y, h2 = why.empty() ? 0 : A.font->CalcTextSizeA(f2, FLT_MAX, 0, why.c_str()).y + 14 * k;
        float ch = 2 * pad + f3 + 8 * k + h1 + h2, cy = clampf(q.y - ch / 2, 0.4f * h, h - ch - 40 * k);
        ImVec2 a{q.x + r, q.y}, b{mixf(a.x, cx, u), mixf(q.y, cy + ch / 2, u)};
        if (cx > a.x) d->AddLine(a, b, fadeOf(st->color, u), 3 * k);
        d->AddRectFilled({cx, cy}, {cx + cw, cy + ch}, fadeOf(IM_COL32(8, 14, 26, 226), u), 10 * k);
        d->AddRect({cx, cy}, {cx + cw, cy + ch}, fadeOf(st->color, u), 10 * k, 0, 2.5f * k);
        d->AddText(A.font, f3, {cx + pad, cy + pad}, fadeOf(IM_COL32(168, 184, 208, 255), u), when.c_str());
        d->AddText(A.bold, f1, {cx + pad, cy + pad + f3 + 8 * k}, fadeOf(IM_COL32(248, 242, 226, 255), u), name.c_str());
        if (!why.empty()) d->AddText(A.font, f2, {cx + pad, cy + pad + f3 + 22 * k + h1}, fadeOf(IM_COL32(206, 217, 234, 255), u), why.c_str());
        d->AddCircleFilled(q, r, fadeOf(IM_COL32(8, 12, 20, 215), u)); d->AddCircle(q, r, fadeOf(st->color, u), 0, 4 * k);
        ImVec2 z = A.font->CalcTextSizeA(r * 1.35f, FLT_MAX, 0, st->icon);
        d->AddText(A.font, r * 1.35f, {q.x - z.x / 2, q.y - z.y / 2}, fadeOf(st->color, u), st->icon);
    }
    if (float g = (t - push) / 0.7f; g > 0 && g < 1) d->AddCircle(q, (12 + 90 * g) * k, fadeOf(IM_COL32(255, 255, 255, 230), 1 - g), 0, 4 * k);
    if (float g = (t - push + 1.3f) / 2.6f; g > 0 && g < 1) {                       // 矢印
        float go = smooth(g / 0.42f), al = std::fmin(smooth(g / 0.15f), 1 - smooth((g - 0.75f) / 0.25f)), z = (g > 0.46f && g < 0.54f ? 1.7f : 2.0f) * k;
        ImVec2 o{mixf(q.x + 330 * k, q.x + 4 * k, go), mixf(q.y + 230 * k, q.y + 4 * k, go)};
        static const ImVec2 P[7] = {{0, 0}, {0, 17}, {4, 13.4f}, {6.8f, 19.4f}, {9.6f, 18.2f}, {6.9f, 12.4f}, {12.2f, 12}};
        ImVec2 p[7];
        for (int i = 0; i < 7; i++) p[i] = {o.x + P[i].x * z, o.y + P[i].y * z};
        d->AddConcavePolyFilled(p, 7, fadeOf(IM_COL32(255, 255, 255, 255), al)); d->AddPolyline(p, 7, fadeOf(IM_COL32(10, 14, 22, 255), al), ImDrawFlags_Closed, 1.8f * k);
    }
}
static void note(App& A, ImDrawList* d, const Shot& s, const View& v, const Json& e, float t, float w, float h, float k) {
    const float u = shown(t, e);
    ImVec2 q;
    if (u <= 0 || !spot(A, s, v, fromLonLat(e["lon"].f(), e["lat"].f()), w, h, q)) return;
    const float fs = 30 * k, dx = e["dx"].f(110) * k, dy = e["dy"].f(-90) * k;
    ImVec2 z = A.bold->CalcTextSizeA(fs, FLT_MAX, 0, e["text"].s().c_str()), p{q.x + dx * u, q.y + dy * u};
    float x = dx < 0 ? p.x - z.x - 28 * k : p.x;
    d->AddLine(q, p, fadeOf(IM_COL32(8, 12, 20, 200), u), 7 * k); d->AddLine(q, p, fadeOf(IM_COL32(255, 226, 150, 255), u), 3 * k);
    d->AddCircleFilled(q, 8 * k, fadeOf(IM_COL32(8, 12, 20, 230), u)); d->AddCircleFilled(q, 5.5f * k, fadeOf(IM_COL32(255, 226, 150, 255), u));
    d->AddRectFilled({x, p.y - z.y / 2 - 9 * k}, {x + z.x + 28 * k, p.y + z.y / 2 + 9 * k}, fadeOf(IM_COL32(8, 14, 26, 222), u), 7 * k);
    d->AddText(A.bold, fs, {x + 14 * k, p.y - z.y / 2}, fadeOf(IM_COL32(255, 240, 205, 255), u), e["text"].s().c_str());
}
static void graph(App& A, ImDrawList* d, const Shot& s, const Json& g, float t, float w, float h, float k) {
    struct Row { const char *key, *name, *f; bool log; float k; };
    static const Row all[] = {{"temp", "気温", "%.1f ℃", false, 1}, {"co2", "二酸化炭素", "%.0f ppm", true, 1}, {"share", "最大の大陸", "%.0f %%", false, 100}, {"life", "海の動物", "%.2f", false, 1}, {"land", "陸地率", "%.0f %%", false, 100}};
    const float u = shown(t, g), rh = 118 * k, gw = 0.40f * w, x0 = w - gw - 40 * k, now = A.timeAt(s.pos);
    if (u <= 0 || A.P.frames.size() < 2) return;
    float y0 = h - 36 * k - rh * g["rows"].size();
    d->AddRectFilled({x0, y0}, {x0 + gw, h - 36 * k}, fadeOf(IM_COL32(8, 14, 26, 222), u), 10 * k);
    for (auto& name : g["rows"].arr) for (auto& r : all) if (name.s() == r.key) {
        auto val = [&](size_t i) { float q = A.P.frames[i].js[r.key].f(); return r.log ? std::log(std::fmax(q, 1e-3f)) : q; };
        float lo = 1e30f, hi = -1e30f, a = x0 + 24 * k, b = x0 + gw - 24 * k, T0 = 0, T1 = A.total();
        for (size_t i = 0; i < A.frameT.size(); i++) if (A.frameT[i] >= T0) lo = std::fmin(lo, val(i)), hi = std::fmax(hi, val(i));
        auto X = [&](float q) { return mixf(a, b, clampf((q - T0) / (T1 - T0), 0, 1)); };
        auto Y = [&](float q) { return mixf(y0 + rh - 12 * k, y0 + 48 * k, (q - lo) / std::fmax(hi - lo, 1e-6f)); };
        std::vector<ImVec2> past, rest;
        for (size_t i = 0; i < A.frameT.size(); i++) if (A.frameT[i] >= T0) { ImVec2 p{X(A.frameT[i]), Y(val(i))}; if (A.frameT[i] <= now) past.push_back(p); rest.push_back(p); }
        d->AddPolyline(rest.data(), (int)rest.size(), fadeOf(IM_COL32(120, 136, 164, 150), u), 0, 2 * k);
        if (past.size() > 1) d->AddPolyline(past.data(), (int)past.size(), fadeOf(IM_COL32(90, 170, 255, 255), u), 0, 3.5f * k);
        size_t i = std::min((size_t)std::fmax(s.pos, 0), A.P.frames.size() - 1);
        d->AddLine({X(now), y0 + 44 * k}, {X(now), y0 + rh - 8 * k}, fadeOf(IM_COL32(255, 255, 255, 130), u), 2 * k);
        d->AddCircleFilled({X(now), Y(val(i))}, 7 * k, fadeOf(IM_COL32(255, 255, 255, 255), u));
        d->AddText(A.font, 26 * k, {a, y0 + 12 * k}, fadeOf(IM_COL32(190, 204, 226, 255), u), r.name);
        std::string n = fmt(r.f, A.P.frames[i].js[r.key].f() * r.k); ImVec2 z = A.bold->CalcTextSizeA(28 * k, FLT_MAX, 0, n.c_str());
        d->AddText(A.bold, 28 * k, {b - z.x, y0 + 11 * k}, fadeOf(IM_COL32(255, 255, 255, 255), u), n.c_str());
        y0 += rh;
    }
}

// t 秒の絵を R.film に描く
void App::drawScene(float t, int w, int h) {
    auto& shots = scene["shots"].arr;
    int i = 0;
    while (i + 1 < (int)shots.size() && t >= shots[i + 1]["a"].f()) i++;
    const float k = h / 1080.0f * scene["text"].f(1);
    auto list = [&](ImDrawList& d) { d._ResetForNewFrame(); d.PushTexture(ImGui::GetIO().Fonts->TexRef); d.PushClipRect({0, 0}, {(float)w, (float)h}); };
    auto over = [&](Canvas& c, float a) {                                            // R.film の上に、薄めて重ねる
        ImDrawList d(ImGui::GetDrawListSharedData()); list(d);
        d.AddImage((ImTextureID)(intptr_t)c.out.srv.Get(), {0, 0}, {(float)w, (float)h}, {0, 0}, {1, 1}, IM_COL32(255, 255, 255, (int)std::lround(255 * a)));
        paint(&d, R.film);
    };
    auto whole = [&](const Json& q, Canvas& to, Canvas* spare) {                      // 1つの場面。レイヤーの変わり目は、spare に描いて重ねる
        int was = 0, now = 0; float at = -1e9f;
        for (auto& l : q["layers"].arr) if (l[0].f() <= t || at < -1e8f) { was = at < -1e8f ? (int)l[1].n() : now; now = (int)l[1].n(); at = l[0].f(); }
        const float mix = smooth((t - at) / 1.0f);
        const bool two = was != now && mix < 1 && spare;
        Shot s = shotAt(*this, base, q, t, two ? was : now); View v;
        sel = (int)q["state"].n(0);
        compose(s, v, w, h, true); R.draw(v, to);
        if (two) { s.layer = now; View v2; compose(s, v2, w, h, true); R.draw(v2, *spare); over(*spare, mix); v = v2; }
        ImDrawList d(ImGui::GetDrawListSharedData()); list(d);
        quiet = q["news"].n(0) <= 0;
        overlay(&d, s, v, w, h, k * 1.35f, true);
        quiet = false;
        for (auto& e : q["notes"].arr) note(*this, &d, s, v, e, t, w, h, k);
        if (q["graph"]) graph(*this, &d, s, q["graph"], t, w, h, k);
        for (auto& e : q["event"].arr) openEvent(*this, &d, s, v, e, t, w, h, k);
        if (q["date"].n(1) > 0 && s.ch != CH_NOW && s.ch != CH_BIRTH) date(&d, s, 48 * k, h - 84 * k, k * 1.3f);
        paint(&d, to);
    };
    const float f = shots[i]["fade"].f(0), a = f > 0 ? smooth((t - shots[i]["a"].f()) / f) : 1;
    if (a < 1 && i > 0) {
        R.prepare(film2, w, h, true);
        whole(shots[i], film2, nullptr);
        whole(shots[i - 1], R.film, nullptr);
        over(film2, a);
    } else {
        R.prepare(film2, w, h, true);
        whole(shots[i], R.film, &film2);
        if (a < 1) { ImDrawList d(ImGui::GetDrawListSharedData()); list(d); d.AddRectFilled({0, 0}, {(float)w, (float)h}, IM_COL32(0, 0, 0, (int)(255 * (1 - a)))); paint(&d, R.film); }
    }
}
