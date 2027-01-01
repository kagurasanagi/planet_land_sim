// 軍と会戦の画面: 地図の上の軍、会戦の布陣と経過、戦争のまとめ
#include "app.h"
#include <algorithm>
#include "imgui.h"
using namespace ImGui;

static const ImVec4 SUB{0.60f, 0.67f, 0.77f, 1}, BRIGHT{0.90f, 0.93f, 0.96f, 1};
static const ImU32 RED = IM_COL32(255, 112, 96, 255), BLUE = IM_COL32(110, 176, 255, 255), INK = IM_COL32(8, 12, 20, 230);
static ImU32 solid(uint32_t c, int a = 255) { return (c & 0xffffff) | (ImU32)a << 24; }
static void text(ImDrawList* d, ImFont* f, float size, ImVec2 p, ImU32 c, const std::string& t) {
    float o = std::fmax(size * 0.07f, 1);
    for (int i = 0; i < 8; i++) d->AddText(f, size, {p.x + std::cos(i * PI / 4) * o, p.y + std::sin(i * PI / 4) * o}, IM_COL32(6, 10, 18, 200), t.c_str());
    d->AddText(f, size, p, c, t.c_str());
}
static std::string named(const std::vector<std::string>& v, int i) { return i >= 0 && i < (int)v.size() ? v[i] : ""; }

// ---- 地図の上の軍 -------------------------------------------------------------------
void App::drawArmies(ImDrawList* d, const Shot& s, const View& v, int w, int h, float k, const std::function<bool(V3, float, float&, float&)>& project, bool plan) {
    hot.clear();
    if (!S.hosts || !s.look.army) return;
    const float now = (s.pos + 1e-3f) * 12; const int T = month(s);
    if (T != liveT || liveFrom != S.hs_war) {                                 // この月にいる軍
        liveT = T; liveFrom = S.hs_war; liveHosts.clear();
        for (int i = 0; i < S.hosts; i++) if (S.hs_from[i] <= T && T <= S.hs_to[i]) liveHosts.push_back(i);
    }
    const float dist = v.map ? v.eye.z : length(v.eye) - 1;
    auto at = [&](int c) { return c >= 0 && c < (int)S.spot.size(); };
    auto see = [&](V3 p, ImVec2& q) { float x, y; bool ok = project(p, ground(p, s) + 0.002f, x, y); q = {x, y}; return ok && x > -60 && y > -60 && x < w + 60 && y < h + 60; };
    auto wide = [&](ImVec2 a, ImVec2 b) { return std::fabs(a.x - b.x) > w * 0.5f; };
    auto room = [&](ImVec2 p, ImVec2 z) { if (plan) return false; Box r{p.x - 3 * k, p.y - 2 * k, p.x + z.x + 3 * k, p.y + z.y + 2 * k}; if (!roomFor(r, true)) return false; taken.push_back(r); return true; };
    // 会戦の印。戦争を選んでいるときは、その戦争の全部、ふだんは直前の1年ぶん
    auto mark = [&](int b) {
        ImVec2 q;
        if (!at(S.bt_cell[b]) || !see(S.spot[S.bt_cell[b]], q)) return;
        const bool on = b == battle; const float old = now - S.bt_t[b], r = (on ? 13 : 10) * k, al = war >= 0 || on ? 1 : clampf(1.2f - old / 12, 0.3f, 1);
        const ImU32 c = IM_COL32(255, 216, 110, (int)(255 * al));
        d->AddCircleFilled(q, r, IM_COL32(8, 12, 20, (int)(200 * al))); d->AddCircle(q, r, c, 0, (on ? 2.6f : 1.5f) * k);
        ImVec2 z = font->CalcTextSizeA(r * 1.35f, FLT_MAX, 0, "⚔");
        d->AddText(font, r * 1.35f, {q.x - z.x / 2, q.y - z.y / 2}, c, "⚔");
        hot.push_back({q.x, q.y, r + 4 * k, b}); icons.push_back({q.x - r, q.y - r, q.x + r, q.y + r});
        if (dist < 1.3f || on || war >= 0) { std::string t = S.text(S.bt_name[b]); float fs = 13 * k; const ImVec2 tz = font->CalcTextSizeA(fs, FLT_MAX, 0, t.c_str()); ImVec2 p; bool ok = false;
            for (ImVec2 o : {ImVec2{q.x + r + 4 * k, q.y - tz.y / 2}, {q.x - r - 4 * k - tz.x, q.y - tz.y / 2}, {q.x - tz.x / 2, q.y + r + 3 * k}, {q.x - tz.x / 2, q.y - r - 3 * k - tz.y}, {q.x - tz.x / 2, q.y + r + 28 * k}, {q.x - tz.x / 2, q.y - r - 28 * k - tz.y}, {q.x + r + 30 * k, q.y + 24 * k}, {q.x + r + 30 * k, q.y - 24 * k - tz.y}, {q.x - tz.x / 2, q.y + r + 52 * k}, {q.x - tz.x / 2, q.y - r - 52 * k - tz.y}}) if (!ok && room(o, tz)) { p = o; ok = true; }
            if (ok) text(d, font, fs, p, IM_COL32(255, 232, 170, (int)(255 * al)), t); }
    };
    // この月の軍の居場所と、進む向き。向きは、月の初めに前の月の向きから回す
    struct Unit { int i, a, j, mode, since; Story::Span r; V3 p, leg, was, came; bool own; };
    std::vector<Unit> units;
    auto legAt = [&](Story::Span r, int t) {                                  // t の月に進む区間。止まっていれば、最後に進んだ区間（まだなら、これから進む区間）
        auto cell = [&](int e) { return S.ar_cell[S.trackRow(e)]; };
        auto leg = [&](int e) { return at(cell(e)) && at(cell(e + 1)) ? S.spot[cell(e + 1)] - S.spot[cell(e)] : V3{0, 0, 0}; };
        int j = r.a; while (j + 1 < r.b && S.ar_t[S.trackRow(j + 1)] <= t) j++;
        if (j + 1 < r.b && S.ar_t[S.trackRow(j + 1)] == t + 1 && cell(j + 1) != cell(j)) return leg(j);
        for (int e = j - 1; e >= r.a; e--) if (cell(e) != cell(e + 1)) return leg(e);
        for (int e = j; e + 1 < r.b; e++) if (cell(e) != cell(e + 1)) return leg(e);
        return V3{0, 0, 0};
    };
    for (int i : liveHosts) {
        if (war >= 0 && S.hs_war[i] != war) continue;
        Story::Span r = S.track(i);
        int j = r.a; while (j + 1 < r.b && S.ar_t[S.trackRow(j + 1)] <= T) j++;
        if (j >= r.b || S.ar_t[S.trackRow(j)] > T) continue;
        const int a = S.trackRow(j);
        if (!at(S.ar_cell[a]) || S.ar_mode[a] >= 8) continue;
        V3 p = S.spot[S.ar_cell[a]];
        if (j + 1 < r.b) { const int b = S.trackRow(j + 1); const float x = clampf(now - (S.ar_t[b] - 1), 0, 1); if (at(S.ar_cell[b])) p = normalize(p * (1 - x) + S.spot[S.ar_cell[b]] * x); }
        int since = j; while (since > r.a && S.ar_cell[S.trackRow(since - 1)] == S.ar_cell[a]) since--;
        units.push_back({i, a, j, S.ar_mode[a], S.ar_t[S.trackRow(since)], r, p, legAt(r, T), legAt(r, T - 1), since > r.a && at(S.ar_cell[S.trackRow(since - 1)]) ? S.spot[S.ar_cell[a]] - S.spot[S.ar_cell[S.trackRow(since - 1)]] : legAt(r, T), war >= 0 || (sel && S.hs_state[i] == sel)});
    }
    auto pale = [](uint32_t c) { uint32_t o = 0; for (int n = 0; n < 24; n += 8) { const int v = c >> n & 255; o |= (uint32_t)(v + (255 - v) * 3 / 10) << n; } return o; };      // 国の色の土地に埋もれないように、少し明るくする
    auto ease = [](float x) { x = clampf(x, 0, 1); return x * x * (3 - 2 * x); };
    auto toward = [&](V3 p, V3 dir, float& out) {                             // 地図の上の向き → 画面の角度（0 = 上、時計回り）
        const float n = length(dir); ImVec2 a, b;
        if (n < 1e-6f || !see(p, a) || !see(normalize(p + dir * (0.004f / n)), b) || wide(a, b) || std::hypot(b.x - a.x, b.y - a.y) < 1e-3f) return false;
        out = std::atan2(b.x - a.x, a.y - b.y); return true;
    };
    auto turn = [](float a, float b, float x) { return a + std::remainder(b - a, 2 * PI) * x; };
    for (const Unit& m : units) {
        const V3 p = m.p; const ImU32 side = S.hs_side[m.i] == 1 ? RED : BLUE;
        if (m.own || dist < 1.2f) {                                           // 進んだ道
            ImVec2 o, q; bool on = false;
            for (int e = m.r.a; e <= m.j; e++) { const int b = S.trackRow(e); if ((war < 0 && S.ar_t[b] < T - 24) || !at(S.ar_cell[b])) continue; bool ok = see(S.spot[S.ar_cell[b]], q); if (ok && on && !wide(o, q)) { d->AddLine(o, q, IM_COL32(8, 12, 20, 130), 4.5f * k); d->AddLine(o, q, (side & 0xffffff) | 0xb0000000, 2 * k); } o = q; on = ok; }
            if (on && see(p, q) && !wide(o, q)) { d->AddLine(o, q, IM_COL32(8, 12, 20, 130), 4.5f * k); d->AddLine(o, q, (side & 0xffffff) | 0xb0000000, 2 * k); }
        }
    }
    struct Tag { const Unit* m; ImVec2 q; float R, men; int al; };
    std::vector<Tag> tags;
    for (const Unit& m : units) {
        const int i = m.i, a = m.a, u = S.hs_state[i], mode = m.mode; const V3 p = m.p;
        const ImU32 side = S.hs_side[i] == 1 ? RED : BLUE;
        ImVec2 q;
        if (!see(p, q)) continue;
        const float men = S.ar_men[a] * 10.0f, z = (m.own ? 1.15f : 1) * clampf(0.45f + 0.28f * std::log10(std::fmax(men, 100) / 100), 0.5f, 1.3f) * (dist > 2 ? 0.7f : 1) * k, X = 13 * z, Y = 11 * z;
        // 向き: 進む方へ。約380km以内に敵がいれば、そちらへ。同じマスなら、後から来たほうの道筋で向き合う
        float face = 0, old = 0, close = 0, beside = 0, touch = 0;
        if (toward(p, m.leg, face) && toward(p, m.was, old)) face = turn(old, face, ease((now - T) * 3));
        const Unit* foe = nullptr; float gap = 0.06f;
        for (const Unit& o : units) {
            if (o.i == i || S.hs_war[o.i] != S.hs_war[i]) continue;
            const float away = length(o.p - p);
            if (S.hs_side[o.i] == S.hs_side[i]) beside += (o.i < i ? 0.5f : -0.5f) * ease((0.012f - away) / 0.010f);      // 味方と同じ所にいれば、横に並ぶ
            else if (away < gap) { gap = away; foe = &o; }
        }
        if (foe) {
            const bool mine = m.since > foe->since || (m.since == foe->since && i < foe->i);
            float aim = 0; close = ease((0.06f - gap) / 0.03f); touch = ease((0.020f - gap) / 0.016f);
            if (gap > 0.002f ? toward(p, foe->p - p, aim) : toward(p, mine ? m.came : foe->came * -1, aim)) { if (mode != 6) face = turn(face, aim, close); } else close = touch = 0;
            if (touch > 0) { q.x -= std::sin(aim) * (Y + 11 * k) * touch; q.y += std::cos(aim) * (Y + 11 * k) * touch; }      // 間をあけて向き合う
            if (touch > 0) { const float s1 = std::cos(aim) < 0 ? -1.0f : 1.0f; q.x += s1 * std::cos(aim) * beside * 2.3f * X * touch; q.y += s1 * std::sin(aim) * beside * 2.3f * X * touch; }
        }
        q.x += beside * 2.3f * X * (1 - touch);
        // 凸の印。先の出たほうが前
        const int al = mode == 4 || mode == 5 ? 150 : 255;                                        // 冬営と休養は薄く
        const float co = std::cos(face), si = std::sin(face), R = std::hypot(X, Y);
        auto shape = [&](float e, ImVec2* out) {                                                 // e: 外へ広げる幅
            const float x0 = X + e, x1 = X * 0.42f + e, top = -Y - e, mid = -Y * 0.12f - e, low = Y + e;
            const ImVec2 t[8] = {{-x0, low}, {-x0, mid}, {-x1, mid}, {-x1, top}, {x1, top}, {x1, mid}, {x0, mid}, {x0, low}};
            for (int n = 0; n < 8; n++) out[n] = {q.x + t[n].x * co - t[n].y * si, q.y + t[n].x * si + t[n].y * co};
        };
        ImVec2 body[8], rim[8]; shape(0, body); shape(2.2f * k, rim);
        d->AddConcavePolyFilled(rim, 8, IM_COL32(8, 12, 20, al * 4 / 5));
        d->AddConcavePolyFilled(body, 8, solid(pale(tint(u)), al)); d->AddPolyline(body, 8, (side & 0xffffff) | (ImU32)al << 24, ImDrawFlags_Closed, 1.9f * k);
        if (mode == 3) d->AddCircle(q, R + 4 * k, side, 0, 1.6f * k);                              // 包囲
        if (mode == 6) d->AddLine(body[0], body[6], INK, 1.8f * k);                                // 退却
        icons.push_back({q.x - R, q.y - R, q.x + R, q.y + R});
        if (m.own ? dist < 2.5f : dist < 0.8f) tags.push_back({&m, q, R, men, al});
    }
    if (battle >= 0 && battle < S.battles && S.bt_t[battle] <= T) mark(battle);
    if (war >= 0) { for (int b : S.battlesIn(war)) if (S.bt_t[b] <= T && b != battle) mark(b); }
    else if (dist < 3) for (int b = (int)(std::upper_bound(S.bt_t, S.bt_t + S.battles, T) - S.bt_t) - 1, n = 0; b >= 0 && S.bt_t[b] > T - 12 && n < 60; b--, n++) if (b != battle) mark(b);
    for (const Tag& g : tags) {                                               // 率いる人と人数。下、上、右、左の順に、空いた所へ
        const int a = g.m->a;
        std::string t = S.ar_gen[a] >= 0 ? S.general(S.ar_gen[a]) : S.ar_king[a] >= 0 ? S.general(-2 - S.ar_king[a]) : "";
        t += (t.empty() ? "" : " ") + manText(g.men) + "人";
        const float fs = 12.5f * k, e = g.R + 4 * k; const ImVec2 tz = font->CalcTextSizeA(fs, FLT_MAX, 0, t.c_str()), q = g.q;
        for (ImVec2 o : {ImVec2{q.x - tz.x / 2, q.y + e}, {q.x - tz.x / 2, q.y - e - tz.y}, {q.x + e, q.y - tz.y / 2}, {q.x - e - tz.x, q.y - tz.y / 2}})
            if (room(o, tz)) { text(d, font, fs, o, IM_COL32(244, 246, 250, g.al), t); break; }
    }
}

// ---- 会戦の布陣と経過 ------------------------------------------------------------------
void App::openBattle(int b) {
    if (b < 0 || b >= S.battles) return;
    battle = b; battleAt = 0;
    const int c = S.bt_cell[b];
    seekMonth(S.bt_t[b]);
    if (c >= 0 && c < (int)S.spot.size()) { V3 d = S.spot[c]; goal.lon = std::atan2(d.y, d.x) * 180 / PI; goal.lat = std::asin(clampf(d.z, -1, 1)) * 180 / PI; goal.dist = std::fmin(goal.dist, look.map ? 1.2f : 0.6f); touched = nowSec(); }
}
// 布陣の図。u: 何段階目か（小数）。a は下、b は上に置く
static void field(App& A, ImDrawList* d, ImVec2 p, ImVec2 z, int b, float u, float k) {
    Story& S = A.S;
    const int kind = S.bt_kind[b], land = S.bt_land[b], win = S.bt_win[b];
    int n = 0; while (n < 8 && S.bt_step[2 * n][b] >= 0) n++;
    n = std::max(n, 1); u = clampf(u, 0, n - 1.0f);
    const int i0 = std::min((int)u, n - 1), i1 = std::min(i0 + 1, n - 1); const float f = u - i0, end = n > 1 ? u / (n - 1) : 1;
    auto left = [&](int s) { return mixf(S.bt_step[2 * i0 + s][b], S.bt_step[2 * i1 + s][b], f) / 100; };
    static const ImU32 G[5] = {IM_COL32(96, 118, 72, 255), IM_COL32(112, 110, 74, 255), IM_COL32(112, 102, 88, 255), IM_COL32(70, 98, 84, 255), IM_COL32(92, 118, 78, 255)};
    d->PushClipRect(p, {p.x + z.x, p.y + z.y}, true);
    d->AddRectFilled(p, {p.x + z.x, p.y + z.y}, G[std::min(std::max(land, 0), 4)], 6 * k);
    if (kind == 2 || land == 2 || land == 1) for (int i = 0; i < 40; i++) {       // 森、山、丘
        float x = p.x + z.x * std::fmod(i * 0.6180f + 0.13f, 1.0f), y = p.y + z.y * std::fmod(i * 0.3247f + 0.4f, 1.0f);
        if (kind == 2 && std::fabs(x - p.x - z.x / 2) < 28 * k) continue;
        if (kind == 2) d->AddCircleFilled({x, y}, (4 + i % 3) * k, IM_COL32(44, 78, 48, 200)); else if (i % (land == 2 ? 1 : 2) == 0) d->AddTriangleFilled({x - 9 * k, y + 5 * k}, {x + 9 * k, y + 5 * k}, {x, y - (land == 2 ? 9 : 5) * k}, IM_COL32(60, 56, 46, 70));
    }
    if (land == 4) for (int i = 0; i < 24; i++) { float x0 = p.x + z.x * i / 24, x1 = p.x + z.x * (i + 1) / 24; d->AddLine({x0, p.y + z.y * 0.5f + std::sin(i * 0.7f) * 5 * k}, {x1, p.y + z.y * 0.5f + std::sin((i + 1) * 0.7f) * 5 * k}, IM_COL32(86, 140, 176, 220), 9 * k); }
    if (land == 3) for (int i = 0; i < 26; i++) { float x = p.x + z.x * std::fmod(i * 0.6180f, 1.0f), y = p.y + z.y * std::fmod(i * 0.3819f + 0.2f, 1.0f); d->AddLine({x - 9 * k, y}, {x + 9 * k, y}, IM_COL32(110, 150, 160, 110), 2 * k); }
    const float big = std::fmax(S.bt_na[b], S.bt_nb[b]);
    const ImU32 C[2] = {solid(A.tint(S.bt_a[b])), solid(A.tint(S.bt_b[b]))};
    auto block = [&](ImVec2 c, float w, float h, float turn, int s, bool horse) {       // 部隊ひとつ
        const float co = std::cos(turn), si = std::sin(turn);
        auto at = [&](float x, float y) { return ImVec2{c.x + x * co - y * si, c.y + x * si + y * co}; };
        ImVec2 q[4] = {at(-w / 2, -h / 2), at(w / 2, -h / 2), at(w / 2, h / 2), at(-w / 2, h / 2)};
        d->AddConvexPolyFilled(q, 4, C[s]); d->AddPolyline(q, 4, s ? BLUE : RED, ImDrawFlags_Closed, 1.8f * k);
        if (horse) d->AddLine(at(-w / 2, h / 2), at(w / 2, -h / 2), INK, 1.5f * k);
    };
    const float cx = p.x + z.x / 2, cy = p.y + z.y / 2, span = z.x * 0.56f, gap = mixf(z.y * 0.27f, 15 * k, clampf(end * 3, 0, 1));
    for (int s = 0; s < 2; s++) {
        const float men = (s ? S.bt_nb[b] : S.bt_na[b]) * left(s), cav = (s ? S.bt_cb[b] : S.bt_ca[b]) / 100.0f, ally = clampf((s ? S.bt_ob[b] : S.bt_oa[b]) / 100.0f, 0, 0.6f), dir = s ? -1.0f : 1.0f;
        const bool lost = win >= 0 && win != s; const float flee = lost ? clampf(end * 3 - 2, 0, 1) * z.y * 0.20f : 0;
        const float wide = span * std::sqrt(men / std::fmax(big, 1)), deep = 15 * k;
        const float y = cy + dir * (gap + flee);
        if (kind == 2 && s == 1) { for (int i = 0; i < 7; i++) block({cx + std::sin(i * 1.3f) * 7 * k, p.y + z.y * (0.14f + 0.12f * i)}, 11 * k, std::fmax(z.y * 0.09f * std::sqrt(left(1)), 3 * k), 0, 1, i == 0 && cav > 0.1f); continue; }      // 長く伸びた列
        if (kind == 2) { const float in = mixf(z.x * 0.34f, z.x * 0.05f, clampf(end * 2.5f, 0, 1)) + 12 * k; for (int i = 0; i < 6; i++) block({cx + (i % 2 ? in : -in), p.y + z.y * (0.2f + 0.3f * (i / 2))}, 13 * k, z.y * 0.2f * std::sqrt(left(0)), 0, 0, cav > 0.1f && i < 2); continue; }
        if (kind == 3 && s == 1) { for (int i = -1; i <= 1; i++) block({cx + i * span * 0.42f, cy - z.y * 0.12f + (i ? z.y * 0.20f : 0)}, span * 0.3f * std::sqrt(left(1)), deep, i * 0.25f, 1, false); d->AddRect({cx - 11 * k, cy - z.y * 0.32f}, {cx + 11 * k, cy - z.y * 0.32f + 16 * k}, BLUE, 0, 0, 2 * k); d->AddText(A.font, 11 * k, {cx + 15 * k, cy - z.y * 0.32f}, IM_COL32(235, 240, 250, 255), "本陣"); continue; }
        if (kind == 3) { const float go = clampf(end * 2.5f, 0, 1); block({mixf(cx + span * 0.75f, cx + 26 * k, go), mixf(cy - z.y * 0.02f, cy - z.y * 0.26f, go)}, 15 * k, std::fmax(wide * 0.5f, 14 * k), 1.2f, 0, cav > 0.1f); continue; }
        if (kind == 4 && s == 1 && !(S.bt_nb[b] > S.bt_na[b])) { const float r = 24 * k; d->AddRectFilled({cx - r, cy - z.y * 0.26f - r}, {cx + r, cy - z.y * 0.26f + r}, IM_COL32(150, 138, 118, 255), 3 * k); d->AddRect({cx - r, cy - z.y * 0.26f - r}, {cx + r, cy - z.y * 0.26f + r}, IM_COL32(60, 52, 44, 255), 3 * k, 0, 3 * k); }
        const int wrap = kind == 1 && win == s;                                 // 包囲した側の両翼が、回りこむ
        const float foot = wide * (1 - cav), wing = std::fmax(wide * cav / 2, 0.0f), go = clampf(end * 2.2f - 0.6f, 0, 1);
        block({cx + foot * ally / 2, y}, foot * (1 - ally), deep, 0, s, false);
        if (ally > 0.02f) { block({cx - foot * (1 - ally) / 2, y}, foot * ally, deep * 0.8f, 0, s, false); d->AddText(A.font, 10 * k, {cx - foot * (1 - ally) / 2 - 10 * k, y + (s ? -deep - 8 * k : deep * 0.7f)}, IM_COL32(235, 240, 250, 220), "同盟"); }
        if (wing > 3 * k) for (int e = -1; e <= 1; e += 2) {
            const float x = cx + e * (foot / 2 + wing / 2 + 5 * k);
            if (wrap) block({mixf(x, cx + e * foot * 0.38f, go), mixf(y, cy - dir * (gap + 20 * k), go)}, wing, deep, mixf(0, e * dir * -0.9f, go), s, true); else block({x, y}, wing, deep, 0, s, true);
        }
    }
    d->PopClipRect();
}
void App::battleWindow() {
    if (battle < 0 || battle >= S.battles || !S.ready) return;
    const int b = battle; const float K = scale;
    SetNextWindowPos({GetIO().DisplaySize.x * 0.5f, GetIO().DisplaySize.y - bottom * K - 14 * K}, ImGuiCond_Appearing, {0.5f, 1}); SetNextWindowSize({620 * K, 0}); SetNextWindowBgAlpha(0.95f);
    bool open = true;
    if (Begin((std::string(S.text(S.bt_name[b])) + "###battle").c_str(), &open, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
        TextColored(SUB, "%s", (S.date(S.bt_t[b]) + "　" + named(S.lands, S.bt_land[b]) + "、" + named(S.skies, S.bt_sky[b]) + "　" + named(S.battleKinds, S.bt_kind[b])).c_str());
        if (S.bt_war[b] >= 0) { SameLine(GetWindowWidth() - CalcTextSize("この戦争を見る").x - 22 * K); if (SmallButton("この戦争を見る")) openWar(S.bt_war[b]); }
        int n = 0; while (n < 8 && S.bt_step[2 * n][b] >= 0) n++;
        if (!IsMouseDown(0)) battleAt += GetIO().DeltaTime * 0.9f;
        if (battleAt > n + 2) battleAt = 0;
        const float w = GetContentRegionAvail().x; ImVec2 p = GetCursorScreenPos(), z{w * 0.52f, 210 * K};
        field(*this, GetWindowDrawList(), p, z, b, battleAt, K);
        Dummy(z); SameLine(0, 14 * K);
        BeginGroup();
        for (int s = 0; s < 2; s++) {
            const int u = s ? S.bt_b[b] : S.bt_a[b], men = s ? S.bt_nb[b] : S.bt_na[b], lost = s ? S.bt_lb[b] : S.bt_la[b], g = s ? S.bt_gb[b] : S.bt_ga[b], kg = s ? S.bt_kb[b] : S.bt_ka[b], fate = s ? S.bt_db[b] : S.bt_da[b];
            PushFont(bold, 16); TextColored(ColorConvertU32ToFloat4(s ? BLUE : RED), "%s", s ? "▲" : "▼"); SameLine(0, 5 * K); TextUnformatted(S.full(u, S.bt_t[b] / 12).c_str()); PopFont();
            SameLine(0, 8 * K); TextColored(S.bt_win[b] == s ? ImVec4{1, 0.85f, 0.45f, 1} : SUB, "%s", S.bt_win[b] < 0 ? "引き分け" : S.bt_win[b] == s ? "勝ち" : "負け");
            if (std::string t = S.general(g); !t.empty()) TextColored(BRIGHT, "率いた人 %s", t.c_str());
            if (kg >= 0 && g != -2 - kg) TextColored(BRIGHT, "同行 %s", S.general(-2 - kg).c_str());
            TextColored(SUB, "%s", fmt("%s人（騎兵 %d%%、同盟軍 %d%%）", manText(men).c_str(), s ? S.bt_cb[b] : S.bt_ca[b], s ? S.bt_ob[b] : S.bt_oa[b]).c_str());
            TextColored(SUB, "%s", fmt("失った兵 %s人（%.0f%%）", manText(lost).c_str(), 100.0 * lost / std::max(men, 1)).c_str());
            if (fate) TextColored({1, 0.55f, 0.45f, 1}, "%s", (std::string(fate & 4 ? "君主が戦死" : "") + (fate & 4 && fate & 3 ? "、" : "") + (fate & 1 ? "将軍が戦死" : fate & 2 ? "将軍が捕らえられる" : "")).c_str());
            Spacing();
        }
        if (S.bt_turn[b]) TextColored({1, 0.72f, 0.45f, 1}, "%sが寝返る", S.full(S.bt_turn[b], S.bt_t[b] / 12).c_str());
        EndGroup();
        // 残りの兵の移り変わり
        ImVec2 q = GetCursorScreenPos(); const float h = 46 * K, x0 = q.x + 74 * K, x1 = q.x + w - 8 * K; auto* d = GetWindowDrawList();
        d->AddText({q.x, q.y + h / 2 - 8 * K}, ColorConvertFloat4ToU32(SUB), "残りの兵");
        float lo = 100; for (int i = 0; i < n; i++) lo = std::fmin(lo, std::fmin(S.bt_step[2 * i][b], S.bt_step[2 * i + 1][b]));
        lo = std::fmin(lo, 90);
        for (int s = 0; s < 2; s++) { std::vector<ImVec2> l; for (int i = 0; i < n; i++) l.push_back({mixf(x0, x1, n > 1 ? i / (n - 1.0f) : 0), mixf(q.y + h - 5 * K, q.y + 5 * K, (S.bt_step[2 * i + s][b] - lo) / (100 - lo))}); d->AddPolyline(l.data(), (int)l.size(), s ? BLUE : RED, 0, 2.2f * K); }
        const float at = clampf(battleAt, 0, n - 1.0f); d->AddLine({mixf(x0, x1, n > 1 ? at / (n - 1) : 0), q.y}, {mixf(x0, x1, n > 1 ? at / (n - 1) : 0), q.y + h}, IM_COL32(255, 255, 255, 120));
        InvisibleButton("##steps", {w, h});
        if (IsItemActive()) battleAt = clampf((GetMousePos().x - x0) / (x1 - x0), 0, 1) * (n - 1);
    }
    End();
    if (!open) battle = -1;
}

// ---- 戦争のまとめ --------------------------------------------------------------------
void App::openWar(int w) {
    if (w < 0 || w >= S.wars) return;
    war = w; battle = -1; playing = false; warStop = -1;
    seekMonth(S.wr_from[w] * 12 + (S.months ? S.wr_fm[w] : 0));
    const int c = S.capitalAt(S.wr_d[w], S.wr_from[w]), e = S.capitalAt(S.wr_a[w], S.wr_from[w]);
    if (c >= 0 && e >= 0 && c < (int)S.spot.size() && e < (int)S.spot.size()) {
        V3 d = normalize(S.spot[c] + S.spot[e]); const float gap = std::acos(clampf(dot(S.spot[c], S.spot[e]), -1, 1));
        goal.lon = std::atan2(d.y, d.x) * 180 / PI; goal.lat = std::asin(clampf(d.z, -1, 1)) * 180 / PI; goal.dist = clampf(gap * 2.4f, 0.35f, look.map ? 3 : 1.6f); touched = nowSec();
    }
}
// 参戦した国
std::vector<int> App::sidesOf(int w, int side) const {
    std::vector<int> o{side == 1 ? S.wr_a[w] : S.wr_d[w]};
    for (int i : S.hostsIn(w)) if (S.hs_side[i] == side && std::find(o.begin(), o.end(), S.hs_state[i]) == o.end()) o.push_back(S.hs_state[i]);
    const int y0 = S.wr_from[w], y1 = S.wr_to[w] < 0 ? S.end : S.wr_to[w], lead = o[0];
    for (int e : S.eventsOf(lead)) if (S.ev_y[e] >= y0 && S.ev_y[e] <= y1 && S.ev_b[e] == lead && S.kinds[S.ev_kind[e]] == "参戦" && std::find(o.begin(), o.end(), S.ev_a[e]) == o.end()) o.push_back(S.ev_a[e]);
    return o;
}
void App::warWindow() {
    if (war < 0 || war >= S.wars || !S.ready) return;
    const int w = war, a = S.wr_a[w], b = S.wr_d[w], y0 = S.wr_from[w], y1 = S.wr_to[w] < 0 ? S.end : S.wr_to[w]; const float K = scale;
    SetNextWindowPos({270 * K, 64 * K}, ImGuiCond_Appearing); SetNextWindowSize({430 * K, 430 * K}, ImGuiCond_Appearing); SetNextWindowBgAlpha(0.94f);
    bool open = true;
    if (Begin((S.full(a, y0) + "と" + S.full(b, y0) + "の戦争###war").c_str(), &open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
        const int t0 = y0 * 12 + (S.months ? S.wr_fm[w] : 0), t1 = S.wr_to[w] < 0 ? S.end * 12 : y1 * 12 + (S.months ? S.wr_tm[w] : 11);
        TextColored(SUB, "%s", (S.date(t0) + "〜" + S.date(t1) + "　目的: " + named(S.goals, S.wr_goal[w])).c_str());
        if (Button(playing && warStop >= 0 ? "⏸ 止める" : "▶ 初めから順に見る")) {
            if (playing && warStop >= 0) { playing = false; warStop = -1; }
            else { seekMonth(t0 - 2); warStop = t1 + 6; speed = clampf((t1 - t0 + 8) / 12.0f / 25 / 20, 0.003f, 0.1f); playing = true; }      // 20秒ほどで終わる速さ
        }
        if (IsItemHovered(ImGuiHoveredFlags_DelayShort)) SetTooltip("軍の動き、占領した土地、会戦、講和で動いた国境を、月の順に再生する");
        PushTextWrapPos(0);
        for (int s = 1; s <= 2; s++) {
            std::string t; for (int u : sidesOf(w, s)) t += (t.empty() ? "" : "、") + S.full(u, y0);
            TextColored(ColorConvertU32ToFloat4(s == 1 ? RED : BLUE), "%s", s == 1 ? "攻めた側" : "守った側"); SameLine(84 * K); TextUnformatted(fold(t, GetContentRegionAvail().x).c_str());
        }
        if (CollapsingHeader("背景", ImGuiTreeNodeFlags_DefaultOpen)) {
            for (auto& t : reasonsOf(w)) { TextUnformatted(fold("・" + t, GetContentRegionAvail().x).c_str()); }
        }
        PopTextWrapPos();
        if (CollapsingHeader("経過", ImGuiTreeNodeFlags_DefaultOpen)) {
            static const char* KIND[] = {"宣戦", "参戦", "会戦", "引き分け", "寝返り", "占領", "首都陥落", "講和", "白紙", "併合", "滅ぼす", "独立", "離脱", "属国", "朝貢", "合同", "仲裁", "聖戦の呼びかけ", "連合", "鎮圧", "内乱終結"};
            std::vector<int> ev; auto A = sidesOf(w, 1), B = sidesOf(w, 2); auto in = [](std::vector<int>& v, int u) { return std::find(v.begin(), v.end(), u) != v.end(); };
            for (int u : A) for (int e : S.eventsOf(u)) {
                const int t = S.ev_y[e] * 12 + (S.months ? S.ev_mon[e] : 0);
                if (t < t0 || t > t1 || !std::any_of(std::begin(KIND), std::end(KIND), [&](const char* k) { return S.kinds[S.ev_kind[e]] == k; })) continue;
                const int p = S.ev_a[e], q = S.ev_b[e];
                if ((in(A, p) && in(B, q)) || (in(B, p) && in(A, q)) || (S.kinds[S.ev_kind[e]] == "参戦" && (q == a || q == b))) ev.push_back(e);
            }
            std::sort(ev.begin(), ev.end()); ev.erase(std::unique(ev.begin(), ev.end()), ev.end());
            for (int e : ev) {
                PushID(e);
                const bool fight = (S.kinds[S.ev_kind[e]] == "会戦" || S.kinds[S.ev_kind[e]] == "引き分け") && S.ev_n[e] >= 0 && S.ev_n[e] < S.battles;
                std::string t = S.say(e); const int T = S.ev_y[e] * 12 + (S.months ? S.ev_mon[e] : 0);
                t = fold(t, GetContentRegionAvail().x - 122 * K);
                ImVec2 p = GetCursorPos();
                if (Selectable("##w", fight && battle == S.ev_n[e], 0, {0, CalcTextSize(t.c_str()).y})) { playing = false; if (fight) openBattle(S.ev_n[e]); else seekMonth(T); }
                SetCursorPos(p); TextColored(ColorConvertU32ToFloat4(S.kind(e).color), "%s", S.kind(e).icon);
                SetCursorPos({p.x + 20 * K, p.y}); TextColored(SUB, "%s", S.date(T).c_str()); SetCursorPos({p.x + 122 * K, p.y}); TextUnformatted(t.c_str());
                PopID();
            }
            if (ev.empty()) TextColored(SUB, "記録なし");
        }
    }
    End();
    if (!open) { war = -1; if (warStop >= 0) playing = false; warStop = -1; }
}
// 戦争の背景。宣戦のときに記録した理由と、ほかの記録から分かること
std::vector<std::string> App::reasonsOf(int w) const {
    std::vector<std::string> o;
    const int a = S.wr_a[w], b = S.wr_d[w], y = S.wr_from[w];
    if (int e = S.warEvent(w); e >= 0 && S.ev_why && *S.text(S.ev_why[e])) o.push_back(S.text(S.ev_why[e]));
    int n = 0, last = -1;
    for (int q : S.warsOf(a)) if (q != w && S.wr_from[q] < y && ((S.wr_a[q] == b) || (S.wr_d[q] == b))) { n++; if (last < 0 || S.wr_from[q] > S.wr_from[last]) last = q; }
    if (n) {
        const bool same = S.wr_a[last] == a; const int v = S.wr_score[last];
        o.push_back(fmt("両国の戦争は、これより前に%d回。前回は%sに%sが攻め、%s", n, S.ago(S.wr_from[last]).c_str(), S.full(S.wr_a[last], S.wr_from[last]).c_str(), v >= 20 ? "攻めた側が勝った" : v <= -20 ? "守った側が勝った" : "どちらも大きくは勝てなかった") + (v >= 20 && !same ? "（土地を失った恨みが残る）" : ""));
    }
    if (S.faiths) if (int p = S.faithAt(a, y), q = S.faithAt(b, y); p && q && p != q) o.push_back(fmt("国教が違う（%sと%s）", S.text(S.ft_name[p]), S.text(S.ft_name[q])));
    const int p = S.st_folk[a - 1], q = S.st_folk[b - 1];
    if (p >= 0 && q >= 0 && p < S.folks && q < S.folks) o.push_back(p == q ? "国を建てた民族が同じ（" + std::string(S.text(S.fk_name[p])) + S.people + "）" : "国を建てた民族が違う（" + std::string(S.text(S.fk_name[p])) + S.people + "と" + S.text(S.fk_name[q]) + S.people + "）");
    for (int e : S.eventsOf(b)) if (S.ev_a[e] == b && S.ev_y[e] > y - 6 && S.ev_y[e] <= y) for (const char* k : {"継承戦争", "崩壊", "幼君", "王朝交代", "破綻", "飢饉"}) if (S.kinds[S.ev_kind[e]] == k) o.push_back("直前の" + S.dateOf(e) + "に、" + S.say(e));
    if (const int i = S.seriesAt(a, y), j = S.seriesAt(b, y); i >= 0 && j >= 0) o.push_back(fmt("兵は%s人と%s人、面積は%.0f万km²と%.0f万km²", manText(S.sr_men[i] * 10.0).c_str(), manText(S.sr_men[j] * 10.0).c_str(), S.area(i) / 1e4, S.area(j) / 1e4));
    return o;
}
