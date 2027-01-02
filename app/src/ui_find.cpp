// 調べるための画面: 条件つきの検索、地点のくわしい情報、国の歴史と読みの一覧の書き出し
#include "app.h"
#include <windows.h>
#include <algorithm>
#include <ctime>
#include <fstream>
#include "imgui.h"

namespace atlas {
using namespace ImGui;

static const ImVec4 SUB{0.60f, 0.67f, 0.77f, 1};
static std::string kmText(double km2) { return fmt("%.0f万km²", km2 / 1e4); }

// ---- 検索 -------------------------------------------------------------------------
void App::findWindow() {
    if (!finding) return;
    const float K = scale;
    struct R { int u, y, battle, war; double v; std::string name, value; };
    static int what = 0, form = -1; static char word[48] = ""; static int from = 5000, to = 0; static std::vector<R> out; static const int32_t* of = nullptr; static bool dirty = true;
    static const char* WHAT[] = {"国: 広い順", "国: 長く続いた順", "国: 人口の多い順", "国: 兵の多い順", "君主: 在位の長い順", "君主: 戦いに強い順", "戦争: 長い順", "会戦: 人数の多い順", "会戦: 少ない側が勝ったもの（差の大きい順）"};
    SetNextWindowPos({270 * K, 64 * K}, ImGuiCond_Appearing); SetNextWindowSize({460 * K, 520 * K}, ImGuiCond_Appearing); SetNextWindowBgAlpha(0.95f);
    if (of != S.st_born) { of = S.st_born; dirty = true; from = S.start; to = 0; form = -1; }
    if (Begin("歴史の検索", &finding, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
        SetNextItemWidth(-FLT_MIN); dirty |= Combo("##what", &what, WHAT, S.battles ? 9 : 7);
        SetNextItemWidth(150 * K); dirty |= InputTextWithHint("##word", "名前にふくむ字", word, sizeof word);
        SameLine(); SetNextItemWidth(130 * K);
        if (BeginCombo("##form", form < 0 ? "政体: すべて" : S.forms[form].c_str())) { if (Selectable("すべて", form < 0)) form = -1, dirty = true; for (int i = 0; i < (int)S.forms.size(); i++) if (Selectable(S.forms[i].c_str(), form == i)) form = i, dirty = true; EndCombo(); }
        SetNextItemWidth(130 * K); dirty |= DragInt("##from", &from, 10, 0, S.start, "%d年前から"); SameLine(); SetNextItemWidth(130 * K); dirty |= DragInt("##to", &to, 10, 0, S.start, "%d年前まで");
        if (dirty) {
            dirty = false; out.clear();
            const int y0 = S.start - std::max(from, to), y1 = S.start - std::min(from, to); const std::string w = word;
            auto ok = [&](const std::string& n) { return w.empty() || n.find(w) != std::string::npos; };
            if (what < 4) for (int u = 1; u <= S.count; u++) {
                Story::Span s = S.series(u); double best = -1; int at = -1;
                for (int k = s.a; k < s.b; k++) { const int y = S.sr_y[k]; if (y < y0 || y > y1 || (form >= 0 && S.formAt(u, y) != form)) continue; const double v = what == 0 ? S.area(k) : what == 1 ? 1 : what == 2 ? S.sr_pop[k] * 1000.0 : S.sr_men[k] * 10.0; if (v > best) best = v, at = y; }
                if (at < 0) continue;
                if (what == 1) { const int a = S.st_born[u - 1], b = S.st_died[u - 1] < 0 ? S.end : S.st_died[u - 1]; best = b - a; at = a; }
                std::string n = S.full(u, at);
                if (ok(n)) out.push_back({u, at, -1, -1, best, n, what == 0 ? kmText(best) : what == 1 ? fmt("%.0f年", best) : manText(best) + "人"});
            } else if (what < 6) for (int u = 1; u <= S.count; u++) { Story::Span s = S.rulers(u); for (int r = s.a; r < s.b; r++) {
                const int a = S.rg_from[r], b = S.rg_to[r] < 0 ? S.end : S.rg_to[r];
                if (b < y0 || a > y1 || (form >= 0 && S.rg_form[r] != form)) continue;
                std::string n = S.full(u, a) + "　" + S.title(r) + " " + S.text(S.rg_name[r]);
                const double v = what == 4 ? b - a : S.rg_mil[r] + (b - a) * 0.01;
                if (v >= (what == 4 ? 15 : 80) && ok(n)) out.push_back({u, a, -1, -1, v, n, what == 4 ? fmt("%d年", b - a) : fmt("軍事 %d", S.rg_mil[r])});
            } } else if (what == 6) for (int i = 0; i < S.wars; i++) {
                const int a = S.wr_from[i], b = S.wr_to[i] < 0 ? S.end : S.wr_to[i];
                if (a < y0 || a > y1 || b - a < 4 || (form >= 0 && S.formAt(S.wr_a[i], a) != form && S.formAt(S.wr_d[i], a) != form)) continue;
                std::string n = S.full(S.wr_a[i], a) + " 対 " + S.full(S.wr_d[i], a);
                if (ok(n)) out.push_back({S.wr_a[i], a, -1, i, (double)(b - a), n, fmt("%d年", b - a)});
            } else for (int b = 0; b < S.battles; b++) {
                const int y = S.bt_t[b] / 12, win = S.bt_win[b]; if (y < y0 || y > y1) continue;
                const double na = S.bt_na[b], nb = S.bt_nb[b]; double v = na + nb;
                if (what == 8) { if (win < 0) continue; v = win ? na / std::fmax(nb, 1) : nb / std::fmax(na, 1); if (v < 1.5 || na + nb < 6000) continue; }
                else if (v < 20000) continue;
                if (form >= 0 && S.formAt(S.bt_a[b], y) != form && S.formAt(S.bt_b[b], y) != form) continue;
                std::string n = std::string(S.text(S.bt_name[b])) + "（" + S.full(S.bt_a[b], y) + "と" + S.full(S.bt_b[b], y) + "）";
                if (ok(n)) out.push_back({S.bt_a[b], y, b, -1, v, n, what == 8 ? fmt("%.1f倍の敵に勝つ", v) : manText(v) + "人"});
            }
            std::stable_sort(out.begin(), out.end(), [](const R& a, const R& b) { return a.v > b.v; });
            if (out.size() > 200) out.resize(200);
        }
        Separator();
        BeginChild("found");
        for (int i = 0; i < (int)out.size(); i++) {
            auto& r = out[i]; PushID(i);
            ImVec2 p = GetCursorPos(); const float w = GetContentRegionAvail().x; const std::string t = fold(fmt("%d  ", i + 1) + r.name, w - 200 * K);
            if (Selectable("##r", sel == r.u && r.battle < 0 && r.war < 0, 0, {0, CalcTextSize(t.c_str()).y})) { if (r.battle >= 0) openBattle(r.battle); else if (r.war >= 0) openWar(r.war); else { seek(r.y); select(r.u, true); } }
            SetCursorPos(p); TextUnformatted(t.c_str());
            const std::string q = S.ago(r.y); SetCursorPos({p.x + w - 190 * K, p.y}); TextColored(SUB, "%s", q.c_str());
            SetCursorPos({p.x + w - CalcTextSize(r.value.c_str()).x, p.y}); TextUnformatted(r.value.c_str());
            SetCursorPos({p.x, p.y + CalcTextSize(t.c_str()).y + GetStyle().ItemSpacing.y}); Dummy({0, 0});
            PopID();
        }
        if (out.empty()) TextColored(SUB, "見つかりません");
        EndChild();
    }
    End();
}

// ---- 地点 -------------------------------------------------------------------------
// 気候の区分ごとの、代表的な木や草と、作物（地球の例。計算の結果ではない）
static const char* PLANTS[19][2] = {{"", ""}, {"フタバガキ、マホガニー、ゴムノキ", "キャッサバ、ヤムイモ、バナナ、カカオ"}, {"チーク、サラノキ、竹", "稲、サトウキビ、タロイモ"}, {"バオバブ、アカシア", "モロコシ、シコクビエ、ササゲ"}, {"シイ、カシ、クスノキ、ツバキ", "稲、茶、ミカン、大豆"}, {"ナラ、ブナ、カエデ、クリ", "小麦、大麦、リンゴ、ブドウ"},
    {"ミズナラ、カエデ、モミ", "ライ麦、そば、ジャガイモ"}, {"トウヒ、ツガ、ベイマツ", "えん麦、カブ、ベリー類"}, {"トウヒ、カラマツ、シラカバ", "大麦（南の端だけ）、ベリー類"}, {"カラマツ、ヨーロッパアカマツ", "ライ麦、えん麦"}, {"シラカバ、カラマツ", "ほとんど育たない"}, {"オリーブ、コルクガシ、セージ", "小麦、オリーブ、ブドウ、ナツメヤシ"},
    {"イネ科の高い草、アカシア", "モロコシ、トウモロコシ、ワタ"}, {"ハネガヤ、ヨモギ", "小麦、キビ。牧畜に向く"}, {"コケ、ヒメカンバ、ヤナギ", "育たない。トナカイの放牧"}, {"サボテン類、ナツメヤシ（水辺）", "水辺でナツメヤシ、大麦"}, {"ギョリュウ、ヤマヨモギ", "かんがいで小麦、綿花"}, {"地衣類、コケ", "育たない"}, {"", ""}};
void App::spotPanel() {
    const float K = scale;
    if (!hasSpot || !R.world.n) { TextColored(SUB, "%s", "地図を押すと、その場所の気候と歴史を表示"); return; }
    const int c = R.nationAt(spotAt) - 1, y = year(now());
    auto row = [&](const char* a, const std::string& b) { TextColored(SUB, "%s", a); SameLine(94 * K); TextUnformatted(fold(b, GetContentRegionAvail().x).c_str()); };
    if (c < 0 || c >= (int)S.spot.size()) { TextColored(SUB, "%s", "選んだ場所は、海か、人の住まない土地"); return; }
    if (const char* t = S.town(c, y); *t) { PushFont(bold, 17); TextUnformatted((std::string(t) + "のあたり").c_str()); PopFont(); }
    const int bio = std::min((int)R.world.biome[R.world.at(spotAt, R.world.n)], 18);
    row("植生", BIOME_NAME[bio]);
    if (*PLANTS[bio][0]) { row("草木の例", PLANTS[bio][0]); row("作物の例", PLANTS[bio][1]); if (IsItemHovered()) SetTooltip("地球の同じ気候での例。この惑星で計算したものではない"); }
    if (S.pl_temp) {
        std::string g; for (int i = 0; i < (int)S.goods.size() && i < 8; i++) if (S.pl_res[c] >> i & 1) g += (g.empty() ? "" : "、") + S.goods[i];
        row("海まで", S.pl_sea[c] < 60 ? "海に面している" : fmt("約%d km", (S.pl_sea[c] + 5) / 10 * 10));
        row("とれるもの", g.empty() ? "目立ったものはない" : g);
        if (S.pl_reap[c]) row("収穫", fmt("おもに%d月", S.pl_reap[c]));
        // 月ごとの気温（線）と雨（棒）
        ImVec2 p = GetCursorScreenPos(); const float w = GetContentRegionAvail().x, h = 104 * K, top = p.y + 20 * K, bot = p.y + h - 16 * K; auto* d = GetWindowDrawList();
        const int16_t* t = S.pl_temp + c * 12; const uint16_t* r = S.pl_rain + c * 12;
        float lo = 0, hi = 30, wet = 200; for (int m = 0; m < 12; m++) { lo = std::fmin(lo, t[m] / 10.0f); hi = std::fmax(hi, t[m] / 10.0f); wet = std::fmax(wet, r[m]); }
        d->AddText(p, ColorConvertFloat4ToU32(SUB), "月ごとの気温（線）と雨（棒）");
        auto X = [&](float m) { return p.x + w * (m + 0.5f) / 12; }; auto Y = [&](float v) { return bot - (bot - top) * (v - lo) / (hi - lo); };
        d->AddLine({p.x, Y(0)}, {p.x + w, Y(0)}, IM_COL32(120, 140, 170, 90));
        std::vector<ImVec2> q;
        for (int m = 0; m < 12; m++) {
            d->AddRectFilled({X(m) - w * 0.030f, bot - (bot - top) * r[m] / wet}, {X(m) + w * 0.030f, bot}, IM_COL32(80, 150, 220, 170), 2 * K);
            q.push_back({X(m), Y(t[m] / 10.0f)}); const std::string n = std::to_string(m + 1); d->AddText({X(m) - CalcTextSize(n.c_str()).x / 2, bot + 1 * K}, ColorConvertFloat4ToU32(SUB), n.c_str());
        }
        d->AddPolyline(q.data(), 12, IM_COL32(255, 150, 90, 255), 0, 2 * K);
        InvisibleButton("##clim", {w, h});
        if (IsItemHovered()) { const int m = std::min(std::max((int)((GetMousePos().x - p.x) / w * 12), 0), 11); SetTooltip("%d月\n%.1f ℃\n%d mm", m + 1, t[m] / 10.0f, r[m]); }
    }
    // ここを治めた国
    static std::vector<std::pair<int, int>> own; static int of = -1; static const void* from = nullptr;       // (年, 国)
    if (of != c || from != (const void*)R.rl.at.data()) {
        of = c; from = R.rl.at.data(); own.clear();
        for (int t = 0; t < R.rl.steps; t++) for (uint32_t k = R.rl.at[t]; k < R.rl.at[t + 1]; k++) if (R.rl.cell[k] == c && (own.empty() ? R.rl.own[k] > 0 : own.back().second != R.rl.own[k])) own.push_back({t, R.rl.own[k]});
    }
    if (CollapsingHeader(fmt("治めた国（%d）###own", (int)std::count_if(own.begin(), own.end(), [](auto& o) { return o.second > 0; })).c_str(), ImGuiTreeNodeFlags_DefaultOpen)) for (size_t i = 0; i < own.size(); i++) {
        const int a = own[i].first, b = i + 1 < own.size() ? own[i + 1].first : S.end, u = own[i].second;
        PushID((int)i); ImVec2 p = GetCursorPos();
        if (Selectable("##o", u && a <= y && y < b) && u) { seek(a); select(u, false); }
        SetCursorPos(p); TextColored(SUB, "%s", fmt("%d〜%d年前", S.start - a, std::max(S.start - b, 0)).c_str()); SameLine(128 * K); TextUnformatted(u ? S.full(u, a).c_str() : "国なし");
        PopID();
    }
}

// ---- 書き出し ----------------------------------------------------------------------
static std::wstring fileName(const std::string& s) { std::wstring w = wide(s); for (wchar_t& c : w) if (c < 32 || wcschr(L"\\/:*?\"<>|.", c)) c = L'_'; return w; }
static std::string cell(std::string s) { for (size_t i = 0; (i = s.find('"', i)) != std::string::npos; i += 2) s.insert(i, "\""); return "\"" + s + "\""; }
static bool save(const std::wstring& p, const std::string& s) { std::ofstream f(p, std::ios::binary); f << "\xef\xbb\xbf" << s; return (bool)f; }

// 1つの国の歴史を、文書（.md）と、10年ごとの値の表（.csv）にする
std::wstring App::exportState(int u) {
    if (u < 1 || u > S.count) return L"";
    const int born = S.st_born[u - 1], died = S.st_died[u - 1], stop = died < 0 ? S.end : died; Story::Span s = S.series(u), r = S.rulers(u);
    int top = s.a; for (int k = s.a; k < s.b; k++) if (S.area(k) > S.area(top)) top = k;
    const int peak = s.size() ? S.sr_y[top] : born;
    std::string o = "# " + S.full(u, peak) + "の歴史\n\n惑星「" + title() + "」の計算の記録から書き出したものです。年は「何年前」で示します。\n\n## あらまし\n\n";
    o += "- 建国: " + S.ago(born) + (S.st_parent[u - 1] ? "（もとの国: " + S.full(S.st_parent[u - 1], born) + "）" : "") + "\n- 滅亡: " + (died < 0 ? "最後まで続いた" : S.ago(died) + (S.st_killer[u - 1] ? "（" + S.full(S.st_killer[u - 1], died) + "に替わる）" : "")) + fmt("\n- 続いた年数: %d年\n", stop - born);
    if (s.size()) o += "- 最も広かったとき: " + S.ago(peak) + "、" + kmText(S.area(top)) + "、人口" + manText(S.sr_pop[top] * 1000.0) + "人\n";
    Story::Span n = S.names(u), f = S.formsOf(u), cp = S.capitals(u);
    o += "- 名前: "; for (int i = n.a; i < n.b; i++) o += std::string(i > n.a ? " → " : "") + S.text(S.nm_text[i]) + (S.nm_yomi[i] ? "（" + std::string(S.text(S.nm_yomi[i])) + "）" : "") + (S.nm_mean[i] ? "「" + std::string(S.text(S.nm_mean[i])) + "」" : "");
    o += "\n- 政体: "; for (int i = f.a; i < f.b; i++) o += std::string(i > f.a ? " → " : "") + (S.fm_form[i] < (int)S.forms.size() ? S.forms[S.fm_form[i]] : "") + (i > f.a ? "（" + S.ago(S.fm_y[i]) + "）" : "");
    o += "\n- 都: "; for (int i = cp.a; i < cp.b; i++) o += std::string(i > cp.a ? " → " : "") + S.town(S.cp_cell[i], S.cp_y[i]) + (i > cp.a ? "（" + S.ago(S.cp_y[i]) + "）" : "");
    o += "\n\n## 君主\n\n| 代 | 名 | 家 | 在位 | 即位の年齢 | 即位のしかた | 終わり | 人柄 |\n|---|---|---|---|---|---|---|---|\n";
    for (int i = r.a; i < r.b; i++) o += fmt("| %d | ", i - r.a + 1) + S.title(i) + " " + S.text(S.rg_name[i]) + " | " + S.text(S.rg_house[i]) + " | " + (S.rg_to[i] < 0 ? fmt("%d年前〜", S.start - S.rg_from[i]) : fmt("%d〜%d年前", S.start - S.rg_from[i], S.start - S.rg_to[i])) + fmt(" | %d歳 | ", S.rg_age[i]) + (S.rg_how[i] >= 0 && S.rg_how[i] < (int)S.hows.size() ? S.hows[S.rg_how[i]] : "") + " | " + (S.rg_to[i] < 0 ? "在位中" : S.rg_exit[i] >= 0 && S.rg_exit[i] < (int)S.exits.size() ? S.exits[S.rg_exit[i]] : "") + " | " + S.nature(i) + " |\n";
    o += "\n## 戦争\n\n| 始まり | 終わり | 相手 | 攻守 | 目的 | 結果 | 会戦 |\n|---|---|---|---|---|---|---|\n";
    std::vector<int> wars = S.warsOf(u); std::sort(wars.begin(), wars.end(), [&](int a, int b) { return S.wr_from[a] < S.wr_from[b]; });
    for (int w : wars) {
        const bool a = S.wr_a[w] == u; const int v = a ? S.wr_score[w] : -S.wr_score[w]; std::string b;
        for (int q : S.battlesIn(w)) b += (b.empty() ? "" : "、") + std::string(S.text(S.bt_name[q])) + ("（" + std::string(S.battleGrade(q, S.sideIn(w, S.bt_a[q]) == S.sideIn(w, u) ? 0 : 1)) + "）");
        o += "| " + S.ago(S.wr_from[w]) + " | " + (S.wr_to[w] < 0 ? "続いている" : S.ago(S.wr_to[w])) + " | " + S.full(a ? S.wr_d[w] : S.wr_a[w], S.wr_from[w]) + " | " + (a ? "攻" : "守") + " | " + (S.wr_goal[w] >= 0 && S.wr_goal[w] < (int)S.goals.size() ? S.goals[S.wr_goal[w]] : "") + " | " + (S.wr_to[w] < 0 ? "—" : std::abs(v) < 20 ? "引き分けに近い" : S.warGrade(w, a ? 1 : 2)) + " | " + b + " |\n";
    }
    o += "\n## 領土、人口、財政（50年ごと）\n\n| 年 | 面積 | 人口 | 兵 | 歳入（石/年） | 国庫（石） | 街道 |\n|---|---|---|---|---|---|---|\n";
    std::string c = "年前,始まりからの年数,面積km2,人口,兵,歳入,歳出,国庫,正統性,不穏,異民族の割合%,街道km\n";
    for (int k = s.a; k < s.b; k++) {
        if ((S.sr_y[k] - S.sr_y[s.a]) % 50 == 0 || k == s.b - 1) o += "| " + S.ago(S.sr_y[k]) + " | " + kmText(S.area(k)) + " | " + manText(S.sr_pop[k] * 1000.0) + "人 | " + manText(S.sr_men[k] * 10.0) + "人 | " + manText(S.sr_rev[k] * 100.0) + " | " + (S.sr_gold[k] < 0 ? "−" : "") + manText(std::fabs(S.sr_gold[k] * 100.0)) + " | " + (S.sr_road ? manText(S.sr_road[k]) + "km" : "") + " |\n";
        c += fmt("%d,%d,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%d,%d,%d,%d\n", S.start - S.sr_y[k], S.sr_y[k], S.area(k), S.sr_pop[k] * 1000.0, S.sr_men[k] * 10.0, S.sr_rev[k] * 100.0, S.sr_out[k] * 100.0, S.sr_gold[k] * 100.0, S.sr_leg[k], S.sr_unrest[k], S.sr_foreign[k], S.sr_road ? S.sr_road[k] : 0);
    }
    o += "\n## 年表\n\n";
    std::vector<int> ev = S.eventsOf(u); std::sort(ev.begin(), ev.end());
    for (int e : ev) o += "- " + S.dateOf(e) + "　" + S.say(e) + (S.ev_why && *S.text(S.ev_why[e]) ? "（" + std::string(S.text(S.ev_why[e])) + "）" : "") + "\n";
    CreateDirectoryW(outDir.c_str(), nullptr);
    const std::wstring base = outDir + L"\\" + fileName(title() + "-" + S.full(u, peak) + "-" + std::to_string(S.start - born) + "年前");
    return save(base + L".md", o) && save(base + L".csv", c) ? base + L".md" : L"";
}
// 地名、国名、人名の読みを、1つの表（.csv）にする
std::wstring App::exportNames() {
    std::string o = "種類,名,読み,意味,いつから（年前）,場所や国\n";
    auto place = [&](int c) { if (c < 0 || c >= (int)S.spot.size()) return std::string(); V3 d = S.spot[c]; return fmt("経度%.1f 緯度%.1f", std::atan2(d.y, d.x) * 180 / PI, std::asin(clampf(d.z, -1, 1)) * 180 / PI); };
    auto add = [&](const char* kind, const char* name, const char* yomi, const char* mean, int y, const std::string& at) { if (*name) o += std::string(kind) + "," + cell(name) + "," + cell(*yomi ? yomi : name) + "," + cell(mean) + fmt(",%d,", S.start - y) + cell(at) + "\n"; };
    for (int u = 1; u <= S.count; u++) { Story::Span n = S.names(u); for (int i = n.a; i < n.b; i++) add("国名", S.text(S.nm_text[i]), S.text(S.nm_yomi[i]), S.text(S.nm_mean[i]), i == n.a ? S.st_born[u - 1] : S.nm_y[i], S.full(u, S.nm_y[i])); }
    for (int c = 0; c < (int)S.spot.size(); c++) for (int i = S.townFirst(c), b = S.townFirst(c + 1); i < b; i++) add("地名", S.text(S.tw_text[i]), S.text(S.tw_yomi[i]), S.text(S.tw_mean[i]), S.tw_y[i], place(c));
    for (int u = 1; u <= S.count; u++) { Story::Span r = S.rulers(u); for (int i = r.a; i < r.b; i++) add("君主", S.text(S.rg_name[i]), S.rg_yomi ? S.text(S.rg_yomi[i]) : "", "", S.rg_from[i], S.full(u, S.rg_from[i])); }
    for (int i = 0; i < S.men; i++) if (S.rt_prev[i] < 0) add("家臣", S.text(S.rt_name[i]), S.rt_yomi ? S.text(S.rt_yomi[i]) : "", "", S.rt_from[i] / 12, S.full(S.rt_state[i], S.rt_from[i] / 12));
    CreateDirectoryW(outDir.c_str(), nullptr);
    const std::wstring p = outDir + L"\\" + fileName(title() + "-名前と読み") + L".csv";
    return save(p, o) ? p : L"";
}
}  // namespace atlas
