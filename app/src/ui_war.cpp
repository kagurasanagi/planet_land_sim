// 軍と会戦の画面: 地図の上の軍、会戦の布陣と経過、戦争のまとめ
#include "app.h"
#include <algorithm>
#include "imgui.h"

namespace atlas {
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

static ImU32 sideColor(const Story& S, int war, int u) { const int s = S.sideIn(war, u); return s == 1 ? RED : s == 2 ? BLUE : IM_COL32(200, 206, 216, 255); }      // 赤 = 戦争で攻めた側、青 = 守った側

// ---- 地図の上の軍 -------------------------------------------------------------------
void App::drawArmies(ImDrawList* d, const Shot& s, const View& v, int w, int h, float k, const std::function<bool(V3, float, float&, float&)>& project, bool plan) {
    hot.clear();
    if (!S.hosts || !s.look.army) return;
    const float now = (s.pos + 1e-3f) * 12; const int T = month(s);
    const float dist = v.map ? v.eye.z : length(v.eye) - 1;
    auto at = [&](int c) { return c >= 0 && c < (int)S.spot.size(); };
    auto see = [&](V3 p, ImVec2& q) { float x, y; bool ok = project(p, ground(p, s) + 0.002f, x, y); q = {x, y}; return ok && x > -60 && y > -60 && x < w + 60 && y < h + 60; };
    auto room = [&](ImVec2 p, ImVec2 z) { if (plan) return false; Box r{p.x - 3 * k, p.y - 2 * k, p.x + z.x + 3 * k, p.y + z.y + 2 * k}; if (!roomFor(r, true)) return false; taken.push_back(r); return true; };
    // 会戦の印。戦争を選んでいるときは、その戦争の全部、ふだんは直前の1年ぶん
    auto mark = [&](int b) {
        ImVec2 q;
        if (!at(S.bt_cell[b]) || !see(S.spot[S.bt_cell[b]], q)) return;
        const bool on = b == battle; const float old = now - S.bt_t[b], r = (on ? 13 : 10) * k, al = on ? 1 : clampf(1.2f - old / 12, war >= 0 ? 0.45f : 0.3f, 1);
        for (const Piece& m : pieces) { float x, y; if (!project(m.d, m.up, x, y)) continue; const float far_ = (m.r + r) * 0.95f; if (std::hypot(x - q.x, y - q.y) < far_) { q = {x - far_ * 0.8f, y + far_ * 0.6f}; break; } }      // 軍の駒に重なるときは、左下へずらす
        // 勝った国の色で塗り、勝った側（赤 攻めた側、青 守った側）の色で囲む。引き分けは灰色
        const int won = S.bt_win[b] < 0 ? 0 : S.bt_win[b] ? S.bt_b[b] : S.bt_a[b]; const int A = (int)(255 * al);
        const ImU32 c = IM_COL32(255, 255, 255, A), ring = won ? (sideColor(S, S.bt_war[b], won) & 0xffffff) | (ImU32)A << 24 : IM_COL32(190, 196, 206, A);
        d->AddCircleFilled(q, r, won ? solid(tint(won), A) : IM_COL32(86, 92, 102, A)); d->AddCircle(q, r + 1.2f * k, IM_COL32(8, 12, 20, A), 0, 1.2f * k); d->AddCircle(q, r, ring, 0, (on ? 3.0f : 2.2f) * k);
        ImVec2 z = font->CalcTextSizeA(r * 1.35f, FLT_MAX, 0, "⚔");
        text(d, font, r * 1.35f, {q.x - z.x / 2, q.y - z.y / 2}, c, "⚔");
        hot.push_back({q.x, q.y, r + 4 * k, b}); icons.push_back({q.x - r, q.y - r, q.x + r, q.y + r});
        if (on || (old < 6 && (dist < 1.3f || war >= 0))) { std::string t = S.text(S.bt_name[b]); t += won ? "\n" + S.full(won, S.bt_t[b] / 12) + "の" + S.battleGrade(b, S.bt_win[b]) : "\n引き分け"; float fs = 13 * k; const ImVec2 tz = font->CalcTextSizeA(fs, FLT_MAX, 0, t.c_str()); ImVec2 p; bool ok = false;
            for (ImVec2 o : {ImVec2{q.x + r + 4 * k, q.y - tz.y / 2}, {q.x - r - 4 * k - tz.x, q.y - tz.y / 2}, {q.x - tz.x / 2, q.y + r + 3 * k}, {q.x - tz.x / 2, q.y - r - 3 * k - tz.y}, {q.x - tz.x / 2, q.y + r + 28 * k}, {q.x - tz.x / 2, q.y - r - 28 * k - tz.y}, {q.x + r + 30 * k, q.y + 24 * k}, {q.x + r + 30 * k, q.y - 24 * k - tz.y}, {q.x - tz.x / 2, q.y + r + 52 * k}, {q.x - tz.x / 2, q.y - r - 52 * k - tz.y}}) if (!ok && room(o, tz)) { p = o; ok = true; }
            if (ok) text(d, font, fs, p, IM_COL32(255, 232, 170, (int)(255 * al)), t); }
    };
    // 駒は pieces.cpp が置いた。ここでは、地名がよける場所を決めて、名前と人数を重ねる
    struct Tag { const Piece* m; ImVec2 q; };
    std::vector<Tag> tags;
    for (const Piece& m : pieces) {
        float x, y;
        if (!project(m.d, m.up, x, y) || x < -60 || y < -60 || x > w + 60 || y > h + 60) continue;
        icons.push_back({x - m.r, y - m.r, x + m.r, y + m.r}); if (plan) blocks.push_back({x - m.r * 0.9f, y - m.r * 0.9f, x + m.r * 0.9f, y + m.r * 0.9f});
        if (m.own ? dist < 2.5f : dist < 0.8f) tags.push_back({&m, {x, y}});
    }
    if (battle >= 0 && battle < S.battles && S.bt_t[battle] <= T) mark(battle);
    if (war >= 0) { for (int b : S.battlesIn(war)) if (S.bt_t[b] <= T && b != battle) mark(b); }
    else if (dist < 3) for (int b = (int)(std::upper_bound(S.bt_t, S.bt_t + S.battles, T) - S.bt_t) - 1, n = 0; b >= 0 && S.bt_t[b] > T - 12 && n < 60; b--, n++) if (b != battle) mark(b);
    for (const Fate& f : fates) {                                             // 包囲の終わり。3か月のあいだ出す
        float x, y; if (dist > 2.5f || !project(f.d, f.up, x, y)) continue;
        const char* t = f.how == 2 ? "降伏" : f.how ? "落城" : "囲みが解ける"; const float fs = 14 * k; const ImVec2 z = bold->CalcTextSizeA(fs, FLT_MAX, 0, t), at2{x - z.x / 2, 0}; float top = y - 26 * k - z.y / 2;
        for (const Piece& m : pieces) { float px, py; if (project(m.d, m.up, px, py) && std::fabs(px - x) < m.r + z.x / 2 && std::fabs(py - y) < m.r + 24 * k) top = std::fmin(top, py - m.r - 14 * k - z.y); }      // 駒があれば、その上に出す
        const ImVec2 q{at2.x, top}; if (!plan) taken.push_back({q.x - 8 * k, q.y - 4 * k, q.x + z.x + 8 * k, q.y + z.y + 4 * k});
        d->AddRectFilled({q.x - 6 * k, q.y - 2 * k}, {q.x + z.x + 6 * k, q.y + z.y + 2 * k}, f.how ? IM_COL32(176, 48, 36, 235) : IM_COL32(46, 92, 132, 235), 4 * k); d->AddText(bold, fs, q, IM_COL32(255, 246, 232, 255), t);
    }
    for (const Piece& m : pieces) if (const int f = m.shut ? 0 : fought(m, T)) {            // 会戦のあとの3か月は、勝った軍と負けた軍に印を付ける
        float x, y; if ((!m.own && dist > 2.5f) || !project(m.d, m.up, x, y)) continue;
        const int b = std::abs(f) - 1; const float fs = clampf(m.r * 0.6f, 10.5f * k, 15 * k); const char* t = S.battleGrade(b, f > 0 ? S.bt_win[b] : 1 - S.bt_win[b]); const ImVec2 z = bold->CalcTextSizeA(fs, FLT_MAX, 0, t);
        const ImVec2 q{x + m.r * 0.6f + z.x / 2, y - m.r * 0.78f - z.y * 0.3f}, lo{q.x - z.x / 2 - 4 * k, q.y - z.y / 2 - k}, hi{q.x + z.x / 2 + 4 * k, q.y + z.y / 2 + k}; icons.push_back({lo.x, lo.y, hi.x, hi.y}); if (plan) blocks.push_back({lo.x, lo.y, hi.x, hi.y});
        d->AddRectFilled(lo, hi, f > 0 ? IM_COL32(255, 206, 72, 255) : IM_COL32(52, 56, 66, 255), 4 * k); d->AddRect(lo, hi, f > 0 ? IM_COL32(92, 58, 8, 255) : IM_COL32(206, 212, 222, 255), 4 * k, 0, 1.4f * k);
        d->AddText(bold, fs, {q.x - z.x / 2, q.y - z.y / 2}, f > 0 ? IM_COL32(64, 38, 4, 255) : IM_COL32(236, 240, 246, 255), t);
    }
    for (const Tag& g : tags) {                                               // 率いる人と人数。下、上、右、左の順に、空いた所へ
        const int a = g.m->a, al = !g.m->siege && (g.m->mode == 4 || g.m->mode == 5 || g.m->mode == 9) ? 170 : 255;
        std::string t = S.ar_gen[a] >= 0 ? S.general(S.ar_gen[a]) : S.ar_king[a] >= 0 ? S.general(-2 - S.ar_king[a]) : "";
        t += (t.empty() ? "" : " ") + manText(g.m->men) + "人";
        if (g.m->shut) t = fmt("籠城 %dか月目　", g.m->siege) + t; else if (g.m->siege) t = (std::any_of(pieces.begin(), pieces.end(), [&](const Piece& o) { return o.shut && length(o.d - g.m->d) < 1e-6f; }) ? "包囲　" : fmt("包囲 %dか月目　", g.m->siege)) + t;
        else if (g.m->mode == 9) t = "孤立　" + t; else if (g.m->mode == 10) t = "敵中突破　" + t;
        const float fs = 12.5f * k, e = g.m->r + 3 * k; const ImVec2 tz = font->CalcTextSizeA(fs, FLT_MAX, 0, t.c_str()), q = g.q;
        const ImVec2 o[4] = {{q.x - tz.x / 2, q.y + e}, {q.x - tz.x / 2, q.y - e - tz.y}, {q.x + e, q.y - tz.y / 2}, {q.x - e - tz.x, q.y - tz.y / 2}};
        const auto was = tagSide.find(g.m->i); const int first = was == tagSide.end() ? 0 : was->second;      // 前と同じ側が空いていれば、そこに置く。動画で名前が跳び回らないように
        for (int n = -1; n < 4; n++) { const int j = n < 0 ? first : n; if (room(o[j], tz)) { text(d, font, fs, o[j], IM_COL32(244, 246, 250, al), t); tagSide[g.m->i] = j; break; } }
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
    const ImU32 C[2] = {solid(A.tint(S.bt_a[b])), solid(A.tint(S.bt_b[b]))}, EDGE[2] = {sideColor(S, S.bt_war[b], S.bt_a[b]), sideColor(S, S.bt_war[b], S.bt_b[b])};
    auto block = [&](ImVec2 c, float w, float h, float turn, int s, bool horse) {       // 部隊ひとつ
        const float co = std::cos(turn), si = std::sin(turn);
        auto at = [&](float x, float y) { return ImVec2{c.x + x * co - y * si, c.y + x * si + y * co}; };
        ImVec2 q[4] = {at(-w / 2, -h / 2), at(w / 2, -h / 2), at(w / 2, h / 2), at(-w / 2, h / 2)};
        d->AddConvexPolyFilled(q, 4, C[s]); d->AddPolyline(q, 4, EDGE[s], ImDrawFlags_Closed, 1.8f * k);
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
        if (kind == 3 && s == 1) { for (int i = -1; i <= 1; i++) block({cx + i * span * 0.42f, cy - z.y * 0.12f + (i ? z.y * 0.20f : 0)}, span * 0.3f * std::sqrt(left(1)), deep, i * 0.25f, 1, false); d->AddRect({cx - 11 * k, cy - z.y * 0.32f}, {cx + 11 * k, cy - z.y * 0.32f + 16 * k}, EDGE[1], 0, 0, 2 * k); d->AddText(A.font, 11 * k, {cx + 15 * k, cy - z.y * 0.32f}, IM_COL32(235, 240, 250, 255), "本陣"); continue; }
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
    if (win >= 0 && end > 0.7f) for (int s = 0; s < 2; s++) {                  // 終わりに、勝ち負けを重ねる
        const int al = (int)(255 * clampf((end - 0.7f) / 0.2f, 0, 1)); const char* t = S.battleGrade(b, s); const float fs = 22 * k; const ImVec2 q = A.bold->CalcTextSizeA(fs, FLT_MAX, 0, t);
        text(d, A.bold, fs, {p.x + z.x - q.x - 10 * k, s ? p.y + 8 * k : p.y + z.y - q.y - 8 * k}, s == win ? IM_COL32(255, 214, 100, al) : IM_COL32(196, 202, 212, al), t);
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
            PushFont(bold, 16); TextColored(ColorConvertU32ToFloat4(sideColor(S, S.bt_war[b], u)), "%s", s ? "▲" : "▼"); SameLine(0, 5 * K); TextUnformatted(S.full(u, S.bt_t[b] / 12).c_str()); PopFont();
            SameLine(0, 8 * K); TextColored(S.bt_win[b] == s ? ImVec4{1, 0.85f, 0.45f, 1} : SUB, "%s", S.battleGrade(b, s));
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
        for (int s = 0; s < 2; s++) { std::vector<ImVec2> l; for (int i = 0; i < n; i++) l.push_back({mixf(x0, x1, n > 1 ? i / (n - 1.0f) : 0), mixf(q.y + h - 5 * K, q.y + 5 * K, (S.bt_step[2 * i + s][b] - lo) / (100 - lo))}); d->AddPolyline(l.data(), (int)l.size(), sideColor(S, S.bt_war[b], s ? S.bt_b[b] : S.bt_a[b]), 0, 2.2f * K); }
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
        if (!S.hostsIn(w).empty()) { PushStyleColor(ImGuiCol_Text, SUB); TextUnformatted("地図の矢印は軍が進む予定の向き、赤と青の帯は前線"); PopStyleColor(); }
        // 勝ち負け。その月までの会戦の勝ち数と占領した土地、終わっていれば結果
        const int T = S.months ? std::min((int)((pos[CH_NATION] + 1e-3f) * 12), t1) : t1; int won[3] = {}, land[3] = {};
        for (int q : S.battlesIn(w)) if (S.bt_t[q] <= T) won[S.bt_win[q] < 0 ? 0 : S.sideIn(w, S.bt_win[q] ? S.bt_b[q] : S.bt_a[q])]++;
        if (pos[CH_NATION] * 12 <= t1) { const auto &held = R.heldBy(), &own = R.owners(); for (size_t c = 0; c < held.size() && c < own.size(); c++) if (held[c] && own[c]) { const int p = S.sideIn(w, held[c]), q = S.sideIn(w, own[c]); if (p && q && p != q) land[p]++; } }
        Spacing(); Separator();
        if (S.wr_to[w] >= 0 && pos[CH_NATION] * 12 >= t1) {
            const int v = S.wr_score[w], win = v >= 20 ? 1 : v <= -20 ? 2 : 0;
            PushFont(bold, 17); if (win) TextColored({1, 0.85f, 0.45f, 1}, "%s", fold("結果: " + S.full(win == 1 ? a : b, y1) + "（" + (win == 1 ? "攻めた側" : "守った側") + "）の" + S.warGrade(w, win), GetContentRegionAvail().x).c_str()); else TextColored(BRIGHT, "結果: 勝ち負けなし"); PopFont();
        } else {
            const int lead = won[1] * 2 + land[1] - won[2] * 2 - land[2];
            PushFont(bold, 15); TextColored(lead ? ColorConvertU32ToFloat4(lead > 0 ? RED : BLUE) : BRIGHT, "%s", lead > 0 ? "いまは、攻めた側が優勢" : lead < 0 ? "いまは、守った側が優勢" : "いまは、互角"); PopFont();
        }
        TextUnformatted(fmt("会戦の勝ち　攻めた側 %d、守った側 %d%s", won[1], won[2], won[0] ? fmt("、引き分け %d", won[0]).c_str() : "").c_str());
        if (pos[CH_NATION] * 12 <= t1) TextUnformatted(fmt("占領した土地　攻めた側 約%.0f万km²、守った側 約%.0f万km²", land[1] * 1.245, land[2] * 1.245).c_str());
        Separator(); Spacing();
        if (CollapsingHeader("背景", ImGuiTreeNodeFlags_DefaultOpen)) {
            for (auto& t : reasonsOf(w)) { TextUnformatted(fold("・" + t, GetContentRegionAvail().x).c_str()); }
        }
        PopTextWrapPos();
        if (CollapsingHeader("経過", ImGuiTreeNodeFlags_DefaultOpen)) {
            static const char* KIND[] = {"宣戦", "参戦", "会戦", "引き分け", "寝返り", "占領", "降伏", "首都陥落", "講和", "白紙", "併合", "滅ぼす", "独立", "離脱", "属国", "朝貢", "合同", "仲裁", "聖戦の呼びかけ", "連合", "鎮圧", "内乱終結"};
            std::vector<int> ev; auto A = sidesOf(w, 1), B = sidesOf(w, 2); auto in = [](std::vector<int>& v, int u) { return std::find(v.begin(), v.end(), u) != v.end(); };
            for (auto* side : {&A, &B}) for (int u : *side) for (int e : S.eventsOf(u)) {
                const int t = S.ev_y[e] * 12 + (S.months ? S.ev_mon[e] : 0);
                if (t < t0 || t > t1 || !std::any_of(std::begin(KIND), std::end(KIND), [&](const char* k) { return S.kinds[S.ev_kind[e]] == k; })) continue;
                const int p = S.ev_a[e], q = S.ev_b[e];
                if ((in(A, p) && in(B, q)) || (in(B, p) && in(A, q)) || (S.kinds[S.ev_kind[e]] == "参戦" && (q == a || q == b)) || (S.kinds[S.ev_kind[e]] == "降伏" && (in(A, p) || in(B, p)))) ev.push_back(e);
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
}  // namespace atlas
