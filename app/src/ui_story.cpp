// 国家変遷の画面: 国の詳細、年表、世界のようす
#include "app.h"
#include <algorithm>
#include "imgui.h"

namespace atlas {
using namespace ImGui;

static const ImVec4 SUB{0.60f, 0.67f, 0.77f, 1}, BAD{1, 0.55f, 0.45f, 1}, GOOD{0.60f, 0.88f, 0.62f, 1};
static float K = 1;

// 幅に収まるように改行を入れる。行の頭に「、」や小さい字を置かず、できるだけ言葉の切れ目で折る
std::string fold(const std::string& t, float width) {
    static const std::string HEAD = "、。，．・：；！？ー々」』】）〕ァィゥェォッャュョヮヵヶぁぃぅぇぉっゃゅょゎ％%)", TAIL = "「『【（〔(";
    struct C { int at, len, kind; float w; };
    std::vector<C> c;
    for (int i = 0; i < (int)t.size();) {
        unsigned char b = t[i]; int n = b < 0x80 ? 1 : b < 0xe0 ? 2 : b < 0xf0 ? 3 : 4;
        n = std::min(n, (int)t.size() - i);
        unsigned u = n == 3 ? (b & 15) << 12 | (t[i + 1] & 63) << 6 | (t[i + 2] & 63) : b;
        int kind = n == 3 ? (u >= 0x30a0 && u < 0x3100 ? 2 : u >= 0x3040 && u < 0x30a0 ? 1 : u < 0x3040 || u >= 0xff00 ? 4 : 3) : b == ' ' ? 5 : 0;
        c.push_back({i, n, kind, CalcTextSize(t.c_str() + i, t.c_str() + i + n).x}); i += n;
    }
    auto in = [&](const std::string& s, int i) { return s.find(t.substr(c[i].at, c[i].len)) != std::string::npos; };
    auto ok = [&](int i) { return !in(HEAD, i) && !in(TAIL, i - 1) && !(c[i].kind == 0 && c[i - 1].kind == 0); };        // i の前で折れるか
    auto good = [&](int i) { return c[i - 1].kind >= 4 || (c[i - 1].kind == 1 && c[i].kind != 1); };                     // 言葉の切れ目か
    std::string out; float w = 0; int a = 0;
    for (int i = 0; i < (int)c.size(); i++) {
        if (t[c[i].at] == '\n') { out += t.substr(c[a].at, c[i].at + 1 - c[a].at); a = i + 1; w = 0; continue; }
        w += c[i].w;
        if (w <= width || i == a) continue;
        int cut = -1; float x = w;
        for (int j = i; j > a; j--) {
            x -= c[j].w;
            if (x < width * (cut < 0 ? 0.0f : 0.7f)) break;
            if (!ok(j)) continue;
            if (good(j) && x >= width * 0.7f) { cut = j; break; }
            if (cut < 0) cut = j;
        }
        if (cut < 0) cut = i;
        out += t.substr(c[a].at, c[cut].at - c[a].at) + "\n";
        a = cut; w = 0; i = cut - 1;
    }
    return a < (int)c.size() ? out + t.substr(c[a].at) : out;
}
static void tip(const std::string& t) { if (!t.empty() && IsItemHovered(ImGuiHoveredFlags_DelayShort)) { BeginTooltip(); PushTextWrapPos(330 * K); TextUnformatted(t.c_str()); PopTextWrapPos(); EndTooltip(); } }
static void row(const char* a, const std::string& b, ImVec4 c = {0.90f, 0.93f, 0.96f, 1}, float w = 84) {
    TextColored(SUB, "%s", a); SameLine(w * K);
    PushStyleColor(ImGuiCol_Text, c); TextUnformatted(fold(b, GetContentRegionAvail().x).c_str()); PopStyleColor();
}
static std::string people(double thousand) { return thousand < 1 ? "1000人未満" : manText(thousand * 1000) + "人"; }
static std::string koku(double hundred) { return (hundred < 0 ? "−" : "") + manText(std::fabs(hundred) * 100) + "石"; }
static uint32_t opaque(uint32_t c) { return c | 0xff000000; }
static void chip(uint32_t c) {
    ImVec2 p = GetCursorScreenPos(); float s = GetTextLineHeight() * 0.72f, o = (GetTextLineHeight() - s) / 2;
    GetWindowDrawList()->AddRectFilled({p.x, p.y + o}, {p.x + s, p.y + o + s}, opaque(c), 2 * K);
    Dummy({s, s}); SameLine(0, 6 * K);
}
// 横棒。0〜100
static void meter(const char* t, int v, uint32_t c, float w) {
    ImVec2 p = GetCursorScreenPos(); float h = GetTextLineHeight(), a = 40 * K, b = w - 30 * K;
    auto* d = GetWindowDrawList();
    d->AddText(p, ColorConvertFloat4ToU32(SUB), t);
    d->AddRectFilled({p.x + a, p.y + h * 0.32f}, {p.x + b, p.y + h * 0.68f}, IM_COL32(60, 74, 100, 160), 3 * K);
    d->AddRectFilled({p.x + a, p.y + h * 0.32f}, {p.x + a + (b - a) * clampf(v / 100.0f, 0.02f, 1), p.y + h * 0.68f}, c, 3 * K);
    d->AddText({p.x + b + 6 * K, p.y}, IM_COL32(228, 234, 243, 255), fmt("%d", v).c_str());
    Dummy({w, h});
}
// 折れ線。指すと値、押すとその年へ
struct Curve { uint32_t c; std::vector<std::pair<int, float>> v; };
template <class F> static int spark(const char* name, int n, F xy, int y0, int y1, int now, uint32_t c, const std::string& value, const std::vector<Curve>* more = nullptr) {
    ImVec2 p = GetCursorScreenPos(); float w = GetContentRegionAvail().x, h = 46 * K, top = p.y + 18 * K, bot = p.y + h - 3 * K;
    auto* d = GetWindowDrawList();
    d->AddText(p, ColorConvertFloat4ToU32(SUB), name);
    d->AddText({p.x + w - CalcTextSize(value.c_str()).x, p.y}, IM_COL32(228, 234, 243, 255), value.c_str());
    float lo = 0, hi = 1e-6f;
    for (int i = 0; i < n; i++) { float v = xy(i).second; lo = std::fmin(lo, v); hi = std::fmax(hi, v); }
    if (more) for (auto& q : *more) for (auto& v : q.v) { lo = std::fmin(lo, v.second); hi = std::fmax(hi, v.second); }
    auto X = [&](float y) { return p.x + w * clampf((y - y0) / std::fmax((float)(y1 - y0), 1), 0, 1); };
    auto Y = [&](float v) { return bot - (bot - top) * (v - lo) / (hi - lo); };
    d->AddLine({p.x, Y(0)}, {p.x + w, Y(0)}, IM_COL32(90, 108, 140, 90));
    if (more) for (auto& m : *more) { std::vector<ImVec2> q; for (auto& v : m.v) q.push_back({X((float)v.first), Y(v.second)}); if (q.size() > 1) d->AddPolyline(q.data(), (int)q.size(), (m.c & 0xffffff) | 0xc0000000, 0, 1.4f * K); }
    std::vector<ImVec2> q; int step = std::max(n / std::max((int)(w / 2), 1), 1);
    for (int i = 0; i < n; i += step) { auto v = xy(i); q.push_back({X((float)v.first), Y(v.second)}); }
    if (q.size() > 1) d->AddPolyline(q.data(), (int)q.size(), c, 0, 1.8f * K);
    if (now >= y0 && now <= y1) d->AddLine({X((float)now), top - 2 * K}, {X((float)now), bot}, IM_COL32(255, 255, 255, 110));
    PushID(name); InvisibleButton("##s", {w, h}); PopID();
    if (!IsItemHovered()) return -1;
    float x = GetMousePos().x; int at = y0 + (int)((x - p.x) / w * (y1 - y0));
    d->AddLine({x, top - 2 * K}, {x, bot}, IM_COL32(255, 255, 255, 60));
    return at;
}
static void eventLine(App& A, int e, int now, bool fly) {
    Story& S = A.S;
    auto& k = S.kind(e);
    PushID(e);
    ImVec2 p = GetCursorPos(); float x1 = 22 * K, x2 = (S.months ? 128 : 96) * K;
    std::string t = fold(S.say(e), GetContentRegionAvail().x - x2);
    const float h0 = CalcTextSize(t.c_str()).y;
    std::string why = A.reasons && S.ev_why ? causeText({S.text(S.ev_why[e]), S.ev_luck[e], true}) : "";
    if (!why.empty()) why = fold(why, GetContentRegionAvail().x - x1);
    const float h = h0 + (why.empty() ? 0 : CalcTextSize(why.c_str()).y + 2 * K);
    if (Selectable("##e", false, 0, {0, h})) {
        const std::string& kind = S.kinds[S.ev_kind[e]];
        if (S.months) A.seekMonth(S.ev_y[e] * 12 + S.ev_mon[e]); else A.seek(S.ev_y[e]);
        if ((kind == "会戦" || kind == "引き分け") && S.ev_n[e] >= 0 && S.ev_n[e] < S.battles) A.openBattle(S.ev_n[e]);
        if (S.ev_a[e] && fly) A.select(S.ev_a[e], false);
        int c = S.ev_cell[e];
        if (c >= 0 && c < (int)S.spot.size()) { V3 d = S.spot[c]; A.goal.lon = std::atan2(d.y, d.x) * 180 / PI; A.goal.lat = std::asin(clampf(d.z, -1, 1)) * 180 / PI; if (fly) A.goal.dist = std::fmin(A.goal.dist, A.look.map ? 2.5f : 1.4f); A.touched = nowSec(); }
    }
    ImVec2 q = GetCursorPos();
    PushStyleVar(ImGuiStyleVar_Alpha, S.ev_y[e] > now ? 0.45f : now - S.ev_y[e] > 100 ? 0.75f : 1);
    SetCursorPos(p); TextColored(ColorConvertU32ToFloat4(k.color), "%s", k.icon);
    SetCursorPos({p.x + x1, p.y}); TextColored(SUB, "%s", S.dateOf(e).c_str());
    SetCursorPos({p.x + x2, p.y}); TextUnformatted(t.c_str());
    if (!why.empty()) { SetCursorPos({p.x + x1, p.y + h0 + 2 * K}); PushStyleColor(ImGuiCol_Text, SUB); TextUnformatted(why.c_str()); PopStyleColor(); }
    PopStyleVar(); SetCursorPos(q); Dummy({0, 0});
    PopID();
}

// ---- 国家 ---------------------------------------------------------------------------
static void stateList(App& A, int y) {
    Story& S = A.S;
    struct R { int u, n, pop; };
    static std::vector<R> rank; static int of = -1; static const Json* from = nullptr;
    if (of != y || from != &A.P.story->js) {
        of = y; from = &A.P.story->js; rank.clear();
        for (int u = 1; u <= S.count; u++) if (S.alive(u, y)) if (int k = S.seriesAt(u, y); k >= 0 && S.sr_n[k] >= 5) rank.push_back({u, S.sr_n[k], S.sr_pop[k]});
        std::sort(rank.begin(), rank.end(), [](auto& a, auto& b) { return a.pop > b.pop; });
    }
    TextColored(SUB, "%s", fmt("%d か国（人口順）。地図か一覧で選択", (int)rank.size()).c_str());
    BeginChild("ranks");
    float w = GetContentRegionAvail().x;
    for (int i = 0; i < (int)rank.size() && i < 120; i++) {
        auto& r = rank[i];
        PushID(r.u);
        ImVec2 p = GetCursorPos();
        if (Selectable("##r", false)) A.select(r.u, true);
        SetCursorPos(p); chip(A.tint(r.u)); TextUnformatted(S.full(r.u, y).c_str());
        std::string t = manText(r.pop * 1000.0);
        SameLine(w - CalcTextSize(t.c_str()).x); TextColored(SUB, "%s", t.c_str());
        PopID();
    }
    if (rank.empty()) TextColored(SUB, "国家なし");
    EndChild();
}
void App::statePanel() {
    K = scale;
    if (!S.ready) { TextColored(SUB, "データなし"); return; }
    const int now = year(this->now());
    if (!sel) { stateList(*this, now); return; }
    const int u = sel, i = u - 1, born = S.st_born[i], died = S.st_died[i], stop = died < 0 ? S.end : died, y = std::min(std::max(now, born), std::max(stop - (died >= 0), born));
    if (Button("一覧")) { sel = 0; return; }
    SameLine(); if (Button("首都へ")) select(u, true);
    if (ch == CH_NATION) { SameLine(); if (Button("建国へ")) seek(born); }
    SameLine(); if (Button("書き出す")) { auto p = exportState(u); say(p.empty() ? "保存に失敗しました" : "保存: " + narrow(p), 6); } tip("この国の歴史（君主、戦争、領土、財政、人口、年表）を、文書（.md）と表（.csv）にして out フォルダーに保存");
    Spacing();
    BeginChild("state");
    // 見出し
    const int nm = S.nameRow(u, y);
    chip(tint(u));
    PushFont(bold, 21); TextUnformatted(S.full(u, y).c_str()); PopFont();
    if (nm >= 0 && (S.nm_yomi[nm] || S.nm_mean[nm])) {
        std::string t = S.text(S.nm_yomi[nm]);
        if (S.nm_mean[nm]) t += (t.empty() ? "" : "　") + std::string("「") + S.text(S.nm_mean[nm]) + "」の意";
        TextColored(SUB, "%s", fold(t, GetContentRegionAvail().x).c_str());
    }
    if (now < born) TextColored(BAD, "%s", ("建国前（" + S.ago(born) + "に建国）").c_str());
    else if (died >= 0 && now >= died) TextColored(BAD, "%s", (S.ago(died) + "に滅亡").c_str());
    Spacing();
    const int k = S.seriesAt(u, y), g = S.rulerAt(u, y), folk = S.st_folk[i];
    {
        std::string t = S.ago(born);
        if (int p = S.st_parent[i]) t += "、" + S.full(p, born) + (S.st_killer[p - 1] == u && S.st_died[p - 1] == born ? "に取って代わる" : "から分かれる");
        row("建国", t);
        if (died >= 0 && now >= died) if (int q = S.st_killer[i]) row("滅亡", S.ago(died) + "、" + S.full(q, died) + (S.st_parent[q - 1] == u && S.st_born[q - 1] == died ? "に替わる" : "に滅ぼされる"));
    }
    if (int c = S.capitalAt(u, y); c >= 0) {
        int t = S.townRow(c, y);
        row("首都", t < 0 ? "—" : S.seat(u, y) + (S.tw_mean[t] ? "「" + std::string(S.text(S.tw_mean[t])) + "」" : ""));
    }
    const int e = g >= 0 && S.rg_folk[g] >= 0 ? S.rg_folk[g] : folk;
    if (e >= 0 && e < S.folks) {
        auto& t = S.tongue[S.fk_tongue[e]];
        row("支配民族", std::string(S.text(S.fk_name[e])) + S.people + (S.fk_mean[e] ? "「" + std::string(S.text(S.fk_mean[e])) + "」" : ""));
        row("言語", t.name + "（" + S.family[t.family] + "）");
    }
    if (int q = S.faithAt(u, y)) {
        row("国教", S.text(S.ft_name[q]));
        const int up = S.ft_up[q];
        tip(fmt("%sに%sが開く%s\n%s", S.ago(S.ft_y[q]).c_str(), S.text(S.ft_by[q]), up > 0 && up < S.faiths ? fmt("（%sの分派）", S.text(S.ft_name[up])).c_str() : "", S.ft_kind[q] >= 0 && S.ft_kind[q] < (int)S.creeds.size() ? S.creeds[S.ft_kind[q]].c_str() : ""));
    }
    if (k >= 0) {
        row("人口", people(S.sr_pop[k]) + fmt("（異民族 %d%%）", S.sr_foreign[k]));
        row("面積", fmt("%.0f 万km²", S.area(k) / 1e4));
        row("方針", S.sr_stance[k] >= 0 && S.sr_stance[k] < (int)S.stance.size() ? S.stance[S.sr_stance[k]] : "—");
    }
    // 君主
    if (CollapsingHeader("君主", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (g < 0) TextColored(SUB, "空位");
        else {
            PushFont(bold, 17); TextUnformatted((S.title(g, S.formAt(u, y)) + " " + S.text(S.rg_name[g])).c_str()); PopFont();
            std::string t = S.text(S.rg_house[g]);
            t += (t.empty() ? "" : "　") + fmt("%d歳、在位%d年目", S.rg_age[g] + y - S.rg_from[g], y - S.rg_from[g] + 1);
            if (S.rg_how[g] >= 0 && S.rg_how[g] < (int)S.hows.size()) t += "（" + S.hows[S.rg_how[g]] + "）";
            PushTextWrapPos(0); TextColored(SUB, "%s", t.c_str()); PopTextWrapPos();
            TextUnformatted(fold(S.nature(g), GetContentRegionAvail().x).c_str());
            float w = (GetContentRegionAvail().x - 14 * K) / 2;
            struct Q { const char* n; int v; uint32_t c; const char* h; } q[6] = {{"統治", S.rg_adm[g], 0xffd8a050, "税の取り立てと国の安定"}, {"野心", S.rg_amb[g], 0xff5c7ce6, "高いほど戦争を起こしやすい"}, {"軍事", S.rg_mil[g], 0xff5c7ce6, "戦の強さ"},
                {"寛容", S.rg_tol[g], 0xff8cc878, "高いほど異民族の不満が小さい"}, {"外交", S.rg_dip[g], 0xff8cc878, "同盟や臣従のまとめやすさ"}, {"奢侈", S.rg_lux[g], 0xffc88cc8, "高いほど宮廷の出費が多い"}};
            for (int j = 0; j < 6; j++) { if (j % 2) SameLine(0, 14 * K); meter(q[j].n, q[j].v, q[j].c, w); tip(q[j].h); }
        }
    }
    // 家臣
    const int T = month(this->now());
    if (S.men && CollapsingHeader("家臣", ImGuiTreeNodeFlags_DefaultOpen)) {
        int n = 0; Story::Span q = S.courtiers(u); const int at = std::min(std::max(T, born * 12), stop * 12 + 11);
        for (int role = 0; role < 3; role++) for (int i = q.a; i < q.b; i++) if (S.rt_role[i] == role && S.rt_from[i] <= at && (S.rt_to[i] < 0 || at < S.rt_to[i])) {
            n++;
            TextColored(SUB, "%s", role < (int)S.roles.size() ? S.roles[role].c_str() : ""); SameLine(46 * K); TextUnformatted(S.text(S.rt_name[i]));
            const std::string t = fmt("%d歳　忠誠 %d", at / 12 - S.rt_birth[i], S.rt_loy[i]); SameLine(GetContentRegionAvail().x + GetCursorPosX() - CalcTextSize(t.c_str()).x); TextColored(S.rt_loy[i] < 35 ? BAD : SUB, "%s", t.c_str());
            tip(fmt("%s%s\n統率 %d　攻め %d　守り %d　奇襲 %d\n統治 %d　外交 %d　野心 %d\n仕え始め %s\n忠誠は、最後に記録した値", S.rt_gen[i] > 1 ? fmt("代々仕える家の%d代目", S.rt_gen[i]).c_str() : "新しく取り立てられた家", S.rt_folk[i] >= 0 && S.rt_folk[i] < S.folks ? ("、" + std::string(S.text(S.fk_name[S.rt_folk[i]])) + S.people).c_str() : "", S.rt_lead[i], S.rt_att[i], S.rt_def[i], S.rt_cun[i], S.rt_adm[i], S.rt_dip[i], S.rt_amb[i], S.date(S.rt_from[i]).c_str()));
        }
        if (!n) TextColored(SUB, "記録なし（小さな国の家臣は計算しない）");
    }
    // 州
    if (!S.unitsOf(u).empty()) {
        std::vector<int> q; for (int i : S.unitsOf(u)) if (S.un_from[i] <= y && (S.un_to[i] < 0 || y < S.un_to[i])) q.push_back(i);
        if (!q.empty() && CollapsingHeader(fmt("州（%d）###units", (int)q.size()).c_str(), ImGuiTreeNodeFlags_DefaultOpen)) for (int i : q) {
            TextUnformatted(S.text(S.un_name[i]));
            std::string t; for (auto [v, s] : {std::pair{S.un_law[i], "法"}, {S.un_parl[i], "議会"}, {S.un_army[i], "軍"}}) if (v) t += (t.empty() ? "独自の" : "・") + std::string(s);
            SameLine(130 * K); TextColored(SUB, "%s", (t.empty() ? "中央と同じ制度" : t).c_str());
            tip("加わった年: " + S.ago(S.un_from[i]) + (S.un_was[i] ? "\nもとの国: " + S.full(S.un_was[i], S.un_from[i]) : ""));
        }
    }
    // 内政と財政
    if (k >= 0 && CollapsingHeader("財政・内政", ImGuiTreeNodeFlags_DefaultOpen)) {
        float w = GetContentRegionAvail().x;
        meter("正統", S.sr_leg[k], 0xffd8a050, w); tip("君主と王朝の正統性。低いと反乱や簒奪が起きやすい");
        meter("不穏", S.sr_unrest[k], 0xff5c7ce6, w); tip("重税・敗戦・異民族支配・飢饉で上がり、離反や崩壊を招く");
        double rev = S.sr_rev[k], out = S.sr_out[k];
        row("国庫", koku(S.sr_gold[k]) + (rev > 0 ? (std::fabs(S.sr_gold[k]) < rev ? fmt("（歳入の%.0f%%）", S.sr_gold[k] / rev * 100) : fmt("（歳入の%.1f年分）", S.sr_gold[k] / rev)) : ""), S.sr_gold[k] < 0 ? BAD : ImVec4{0.90f, 0.93f, 0.96f, 1});
        row("歳入", koku(rev) + "/年"); tip(fmt("農地 %s\n交易 %s\n鉱山 %s", koku(S.sr_land[k]).c_str(), koku(S.sr_trade[k]).c_str(), koku(S.sr_mine[k]).c_str()));
        {                                                                 // 歳入の内訳
            ImVec2 p = GetCursorScreenPos(); double a[3] = {(double)S.sr_land[k], (double)S.sr_trade[k], (double)S.sr_mine[k]}, all = std::fmax(a[0] + a[1] + a[2], 1); float x = p.x;
            static const uint32_t C[3] = {0xff50a878, 0xffd8a050, 0xff60b8e8}; static const char* N[3] = {"農地", "交易", "鉱山"};
            for (int j = 0; j < 3; j++) { float z = (float)(w * a[j] / all); if (z > 0.5f) GetWindowDrawList()->AddRectFilled({x, p.y}, {x + std::fmax(z - 1 * K, 1.0f), p.y + 7 * K}, C[j]); x += z; }
            Dummy({w, 8 * K});
            for (int j = 0; j < 3; j++) { if (j) SameLine(0, 12 * K); chip(C[j]); TextColored(SUB, "%s", fmt("%s %.0f%%", N[j], a[j] / all * 100).c_str()); }
        }
        row("歳出", koku(out) + "/年" + fmt("（軍費 %.0f%%）", out > 0 ? std::fmin(100.0 * S.sr_army[k] / out, 100) : 0), out > rev * 1.05 ? BAD : ImVec4{0.90f, 0.93f, 0.96f, 1});
        if (S.sr_pay[k]) row("貢納など", (S.sr_pay[k] > 0 ? "+" : "") + koku(S.sr_pay[k]) + "/年", S.sr_pay[k] > 0 ? GOOD : BAD), tip("貢納・賠償・略奪の差し引き");
        row("兵力", manText(S.sr_men[k] * 10.0) + "人");
        if (S.sr_road) { row("街道", fmt("%s km", manText(S.sr_road[k]).c_str())); tip(fmt("国の中の、手入れされた道の長さ。面積1000km²あたり%.1fkm。\n道のある土地では、税が集まりやすく、軍が速く進む", S.sr_road[k] / std::fmax(S.area(k), 1) * 1000)); }
        Story::Span s = S.series(u);
        // 比べる国を重ねる。重ねるときは、左右の幅を全部の国の続いた期間にそろえる
        compare.erase(std::remove_if(compare.begin(), compare.end(), [&](int o) { return o < 1 || o > S.count; }), compare.end());
        const bool in = std::find(compare.begin(), compare.end(), u) != compare.end();
        if (SmallButton(in ? "グラフの比較から外す" : "グラフで比べる国に加える")) { if (in) compare.erase(std::find(compare.begin(), compare.end(), u)); else if (compare.size() < 5) compare.push_back(u); }
        tip("加えた国の線を、ほかの国の画面のグラフにも重ねる（5か国まで）");
        for (int o : compare) if (o != u) { PushID(o); chip(tint(o)); TextUnformatted(S.full(o, std::max(y, (int)S.st_born[o - 1])).c_str()); SameLine(); const bool off = SmallButton("外す"); PopID(); if (off) { compare.erase(std::find(compare.begin(), compare.end(), o)); break; } }
        int g0 = born, g1 = stop;
        for (int o : compare) { g0 = std::min(g0, (int)S.st_born[o - 1]); g1 = std::max(g1, S.st_died[o - 1] < 0 ? S.end : (int)S.st_died[o - 1]); }
        auto graph = [&](const char* name, const int32_t* v, uint32_t c, auto show) {
            std::vector<Curve> more;
            for (int o : compare) if (o != u) { Story::Span z = S.series(o); Curve q{tint(o) | 0xff000000, {}}; for (int j = z.a; j < z.b; j++) q.v.push_back({S.sr_y[j], (float)v[j]}); more.push_back(std::move(q)); }
            int at = spark(name, s.size(), [&](int j) { return std::pair<int, float>(S.sr_y[s.a + j], (float)v[s.a + j]); }, g0, g1, y, c, show(v[k]), &more);
            if (at >= 0) { int q = S.seriesAt(u, at); SetTooltip("%s\n%s", S.ago(at).c_str(), show(v[q]).c_str()); if (IsItemClicked() && ch == CH_NATION) seek(at); }
        };
        static const int32_t* areaOf = nullptr; static std::vector<int32_t> areaAll;              // 面積の列がないファイルでは、マスの数から出す
        if (!S.sr_area && areaOf != S.sr_n) { areaOf = S.sr_n; Story::Span z = S.series(S.count); areaAll.resize(std::max(z.b, 1)); for (int j = 0; j < z.b; j++) areaAll[j] = (int)S.area(j); }
        graph("面積の推移", S.sr_area ? S.sr_area : areaAll.data(), 0xff8cc878, [](int v) { return fmt("%.0f万km²", v / 1e4); });
        graph("兵の推移", S.sr_men, 0xff6c7cf0, [](int v) { return manText(v * 10.0) + "人"; });
        graph("人口の推移", S.sr_pop, 0xffe0a050, [](int v) { return people(v); });
        graph("国庫の推移", S.sr_gold, 0xff60b8e8, [](int v) { return koku(v); });
    }
    // 外交
    if (CollapsingHeader("外交", ImGuiTreeNodeFlags_DefaultOpen)) {
        int n = 0;
        auto line = [&](const char* what, int o, const std::string& more, uint32_t c) {
            PushID(n++);
            ImVec2 p = GetCursorPos();
            if (Selectable("##d", false)) select(o, true);
            SetCursorPos(p); TextColored(ColorConvertU32ToFloat4(c), "%s", what); SetCursorPos({p.x + 76 * K, p.y}); TextUnformatted((S.full(o, y) + more).c_str());
            PopID();
        };
        for (int w : S.warsOf(u)) if (S.wr_from[w] <= y && (S.wr_to[w] < 0 || y < S.wr_to[w])) {
            int o = S.wr_a[w] == u ? S.wr_d[w] : S.wr_a[w];
            PushID(w); if (SmallButton("見る")) openWar(w); tip("背景、参戦した国、会戦、経過をまとめて見る"); PopID(); SameLine(0, 6 * K);
            line(S.wr_a[w] == u ? "攻勢" : "防戦", o, "（" + std::string(S.wr_goal[w] >= 0 && S.wr_goal[w] < (int)S.goals.size() ? S.goals[S.wr_goal[w]] : "") + fmt("、%d年目）", y - S.wr_from[w] + 1), 0xff6c7cf0);
        }
        for (int p : S.pactsOf(u)) if (S.pc_from[p] <= y && (S.pc_to[p] < 0 || y < S.pc_to[p])) {
            int q = S.pc_kind[p], o = S.pc_a[p] == u ? S.pc_b[p] : S.pc_a[p]; bool low = S.pc_a[p] == u;
            if (q == 0) line("同盟", o, "", 0xff9be08c);
            else line(q == 3 ? (low ? "連合の上" : "連合の下") : low ? (q == 4 ? "主君" : "宗主") : q == 1 ? "朝貢国" : q == 2 ? "属国" : "封土", o, "", 0xff6ed8ff);
        }
        if (!n) TextColored(SUB, "同盟・従属・戦争なし");
    }
    // 戦争と会戦の一覧
    if (!S.warsOf(u).empty() && CollapsingHeader(fmt("戦争（%d件）###wars", (int)S.warsOf(u).size()).c_str())) for (int w : S.warsOf(u)) {
        const int o = S.wr_a[w] == u ? S.wr_d[w] : S.wr_a[w], v = S.wr_a[w] == u ? S.wr_score[w] : -S.wr_score[w]; const size_t n = S.battlesIn(w).size();
        PushID(w); ImVec2 p = GetCursorPos();
        if (Selectable("##w", war == w)) openWar(w);
        tip(fmt("%s　%d年間\n%s\n会戦 %d回", S.wr_a[w] == u ? "攻めた戦争" : "守った戦争", (S.wr_to[w] < 0 ? S.end : S.wr_to[w]) - S.wr_from[w], S.wr_goal[w] >= 0 && S.wr_goal[w] < (int)S.goals.size() ? S.goals[S.wr_goal[w]].c_str() : "", (int)n));
        SetCursorPos(p); TextColored(SUB, "%s", S.ago(S.wr_from[w]).c_str()); SetCursorPos({p.x + 76 * K, p.y}); TextUnformatted(S.full(o, S.wr_from[w]).c_str());
        const char* r = S.wr_to[w] < 0 ? "続く" : std::abs(v) >= 20 ? S.warGrade(w, S.wr_a[w] == u ? 1 : 2) : "—"; SetCursorPos({p.x + GetContentRegionAvail().x - CalcTextSize(r).x, p.y}); TextColored(v >= 20 ? GOOD : v <= -20 ? BAD : SUB, "%s", r);
        PopID();
    }
    if (!S.battlesOf(u).empty() && CollapsingHeader(fmt("会戦（%d件）###fights", (int)S.battlesOf(u).size()).c_str())) for (int b : S.battlesOf(u)) {
        const bool a = S.bt_a[b] == u; const int win = S.bt_win[b] < 0 ? 0 : (S.bt_win[b] == 0) == a ? 1 : -1;
        PushID(b); ImVec2 p = GetCursorPos();
        if (Selectable("##b", battle == b)) openBattle(b);
        tip(S.full(S.bt_a[b], S.bt_t[b] / 12) + fmt(" %s人\n", manText(S.bt_na[b]).c_str()) + S.full(S.bt_b[b], S.bt_t[b] / 12) + fmt(" %s人", manText(S.bt_nb[b]).c_str()));
        SetCursorPos(p); TextColored(SUB, "%s", S.ago(S.bt_t[b] / 12).c_str()); SetCursorPos({p.x + 76 * K, p.y}); TextUnformatted(S.text(S.bt_name[b]));
        const char* r = S.battleGrade(b, a ? 0 : 1); SetCursorPos({p.x + GetContentRegionAvail().x - CalcTextSize(r).x, p.y}); TextColored(win > 0 ? GOOD : win < 0 ? BAD : SUB, "%s", r);
        PopID();
    }
    // 同じ名を使った国
    {
        static std::vector<int> twins; static int of = -1; static const int32_t* from = nullptr;
        if (of != u || from != S.st_born) { of = u; from = S.st_born; twins = S.namesakes(u); }
        if (twins.size() > 1 && CollapsingHeader(fmt("同じ名の国（%d）###twins", (int)twins.size()).c_str())) {
            const int me = (int)(std::find(twins.begin(), twins.end(), u) - twins.begin()); auto go = [&](int o) { seek(std::max((int)S.st_born[o - 1], 0)); select(o, true); };
            BeginDisabled(me == 0); if (SmallButton("← 前の国")) go(twins[me - 1]); EndDisabled(); SameLine(); BeginDisabled(me + 1 >= (int)twins.size()); if (SmallButton("次の国 →")) go(twins[std::min(me + 1, (int)twins.size() - 1)]); EndDisabled();
            for (int o : twins) { PushID(o); ImVec2 p = GetCursorPos(); if (Selectable("##t", o == u)) go(o); SetCursorPos(p); TextColored(SUB, "%s", fmt("%d〜%d年前", S.start - S.st_born[o - 1], S.start - (S.st_died[o - 1] < 0 ? S.end : S.st_died[o - 1])).c_str()); SetCursorPos({p.x + 120 * K, p.y}); TextUnformatted(S.full(o, S.st_born[o - 1]).c_str()); PopID(); }
        }
    }
    // 歴代君主
    Story::Span r = S.rulers(u);
    if (tab == 3) SetNextItemOpen(true);
    if (r.size() && CollapsingHeader(fmt("歴代君主（%d人）###kings", r.size()).c_str())) {
        const char* house = nullptr;
        for (int j = r.a; j < r.b; j++) {
            const char* h = S.text(S.rg_house[j]);
            if (*h && (!house || strcmp(house, h))) TextColored(SUB, "%s", h);
            house = h;
            PushID(j);
            ImVec2 p = GetCursorPos(); float w = GetContentRegionAvail().x;
            if (Selectable("##k", j == g) && ch == CH_NATION) seek(S.rg_from[j]);
            tip(fmt("即位: %s（%d歳）\n%s\n統治 %d　軍事 %d　外交 %d\n野心 %d　寛容 %d　奢侈 %d\n%s", S.hows[clampf(S.rg_how[j], 0, S.hows.size() - 1)].c_str(), S.rg_age[j], S.rg_to[j] < 0 ? "在位中" : ("退位: " + S.exits[clampf(S.rg_exit[j], 0, S.exits.size() - 1)]).c_str(),
                    S.rg_adm[j], S.rg_mil[j], S.rg_dip[j], S.rg_amb[j], S.rg_tol[j], S.rg_lux[j], S.nature(j).c_str()));
            std::string t = S.rg_to[j] < 0 ? fmt("%d年前〜", S.start - S.rg_from[j]) : fmt("%d〜%d年前", S.start - S.rg_from[j], S.start - S.rg_to[j]);
            SetCursorPos({p.x + 8 * K, p.y}); TextUnformatted(fmt("%d  %s", j - r.a + 1, S.text(S.rg_name[j])).c_str());
            SameLine(w - CalcTextSize(t.c_str()).x); TextColored(SUB, "%s", t.c_str());
            PopID();
        }
    }
    // この国の年表
    auto& ev = S.eventsOf(u);
    if (int c = S.capitalAt(u, y); c >= 0) {                             // 都の名の移り変わり
        int a = S.townFirst(c), b = S.townFirst(c + 1);
        if (tab == 3) SetNextItemOpen(true);
        if (b - a > 1 && CollapsingHeader("首都の地名の変遷")) for (int j = a; j < b; j++) {
            static const char* HOW[] = {"最初の名", "発音の変化", "意味の翻訳", "新しい命名", "大きな町になって改名"};
            std::string t = S.text(S.tw_text[j]);
            if (S.tw_mean[j]) t += "「" + std::string(S.text(S.tw_mean[j])) + "」";
            TextColored(SUB, "%s", j == a ? "はじめ" : S.ago(S.tw_y[j]).c_str()); SameLine(84 * K); TextUnformatted(t.c_str());
            tip(HOW[std::min(std::max((int)S.tw_how[j], 0), 4)]);
        }
    }
    if (tab == 3) SetNextItemOpen(true);
    if (!ev.empty() && CollapsingHeader(fmt("年表（%d件）###log", (int)ev.size()).c_str())) for (int x : ev) eventLine(*this, x, now, false);
    EndChild();
}

// ---- 年表 ---------------------------------------------------------------------------
void App::chronicle() {
    K = scale;
    if (!S.ready) { TextColored(SUB, "データなし"); return; }
    static bool on[6] = {true, true, true, true, true, true}, big = true;
    static const char* N[6] = {"国家", "君主", "戦争", "民族", "宗教", "社会"};
    static const int G[6] = {0, 1, 2, 3, 5, 4};
    const float gap = 4 * K, wide = (GetContentRegionAvail().x - 5 * gap) / 6;
    PushStyleVar(ImGuiStyleVar_FramePadding, {0, GetStyle().FramePadding.y});
    for (int i = 0; i < 6; i++) {
        if (i) SameLine(0, gap);
        const bool lit = on[G[i]];
        if (lit) PushStyleColor(ImGuiCol_Button, GetStyleColorVec4(ImGuiCol_ButtonActive));
        bool hit = Button(N[i], {wide, 0});
        if (lit) PopStyleColor();
        if (hit) on[G[i]] = !on[G[i]];
    }
    PopStyleVar();
    Checkbox("大きな出来事のみ", &big); SameLine(0, 16 * K);
    if (S.ev_why) { Checkbox("理由", &reasons); tip(LUCK_HELP); }
    else { TextColored(SUB, "理由の記録なし"); tip("理由を記録しない前の版で作成した惑星"); }
    Separator();
    const int now = year(this->now());
    BeginChild("chron");
    int k = (int)(std::upper_bound(S.ev_y, S.ev_y + S.events, now) - S.ev_y), n = 0;
    for (int i = k - 1; i >= 0 && n < 80; i--) if (on[S.kind(i).group] && (!big || S.level[i] > 0)) { eventLine(*this, i, now, true); n++; }
    if (!n) TextColored(SUB, "出来事なし");
    EndChild();
}

// ---- 世界のようす ----------------------------------------------------------------------
void App::worldPanel() {
    K = scale;
    const int now = year(this->now());
    auto& r = R.rl; const int i = std::min((int)pos[CH_NATION], r.steps - 1);
    if (r.steps) { const ImVec4 c{0.90f, 0.93f, 0.96f, 1}; row("国家", fmt("%d", r.states[i]), c, 112); row("都市国家", fmt("%d", r.cities[i]), c, 112); row("最大の国家", fmt("%d 万km²", r.top[i]), c, 112); }
    if (S.ready && S.world.size() > 1) {
        auto& w = S.world; int k = 0;
        while (k + 1 < (int)w.size() && w[k + 1][0] <= now) k++;
        row("国家の人口", fmt("世界の%.0f%%", w[k][5] * 100), {0.90f, 0.93f, 0.96f, 1}, 112);
        Separator();
        auto graph = [&](const char* name, int c, uint32_t col, auto show) {
            int at = spark(name, (int)w.size(), [&](int j) { return std::pair<int, float>((int)w[j][0], w[j][c]); }, 0, S.end, now, col, show(w[k][c]));
            if (at >= 0) { int q = 0; while (q + 1 < (int)w.size() && w[q + 1][0] <= at) q++; SetTooltip("%s\n%s", S.ago(at).c_str(), show(w[q][c]).c_str()); if (IsItemClicked()) seek(at); }
        };
        graph("世界人口", 1, 0xffe0a050, [](float v) { return manText(v) + "人"; });
        graph("最大の都市", 2, 0xff60b8e8, [](float v) { return manText(v) + "人"; });
        graph("進行中の戦争", 4, 0xff6c7cf0, [](float v) { return fmt("%.0f", v); });
    }
    Spacing(); if (Button("名前と読みの一覧を書き出す")) { auto p = exportNames(); say(p.empty() ? "保存に失敗しました" : "保存: " + narrow(p), 6); } tip("国名、地名、人名の読みを、1つの表（.csv）にして out フォルダーに保存");
    Spacing(); if (CollapsingHeader("選んだ地点", ImGuiTreeNodeFlags_DefaultOpen)) spotPanel();
    Spacing(); PushTextWrapPos(0); TextColored(SUB, "都市国家（約6万km²未満）の領土は、最終状態まで非表示"); PopTextWrapPos();
}
}  // namespace atlas
