// 画面の部品
#include "app.h"
#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <algorithm>
#include <ctime>
#include "imgui.h"
#include "imgui_internal.h"
using namespace ImGui;

static const ImVec4 SUB{0.60f, 0.67f, 0.77f, 1}, WARN{1, 0.72f, 0.45f, 1};
static float K = 1;                                             // 画面の拡大率

static std::wstring dialog(bool save, const wchar_t* name, const wchar_t* spec, const wchar_t* ext, const std::wstring& dir, const std::wstring& file) {
    Com<IFileDialog> d;
    if (FAILED(CoCreateInstance(save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return L"";
    COMDLG_FILTERSPEC f{name, spec};
    d->SetFileTypes(1, &f); d->SetDefaultExtension(ext); d->SetFileName(file.c_str());
    Com<IShellItem> it;
    if (SUCCEEDED(SHCreateItemFromParsingName(dir.c_str(), nullptr, IID_PPV_ARGS(&it)))) d->SetDefaultFolder(it.Get());
    if (FAILED(d->Show(GetActiveWindow())) || FAILED(d->GetResult(it.ReleaseAndGetAddressOf()))) return L"";
    PWSTR p = nullptr;
    std::wstring r;
    if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p))) { r = p; CoTaskMemFree(p); }
    return r;
}
static std::wstring stamp() {
    wchar_t b[64]; time_t t = std::time(nullptr); tm m; localtime_s(&m, &t);
    wcsftime(b, 64, L"%Y%m%d-%H%M%S", &m);
    return b;
}
static std::wstring safeName(const std::string& s) {
    std::wstring w = wide(s);
    for (wchar_t& c : w) if (c < 32 || wcschr(L"\\/:*?\"<>|.", c)) c = L'_';
    return w;
}
static void reveal(const std::wstring& p) { ShellExecuteW(nullptr, L"open", L"explorer.exe", (L"/select,\"" + p + L"\"").c_str(), nullptr, SW_SHOW); }

static void tip(const char* t) { if (t && *t && IsItemHovered(ImGuiHoveredFlags_DelayNormal)) { BeginTooltip(); PushTextWrapPos(330 * K); TextUnformatted(t); PopTextWrapPos(); EndTooltip(); } }
static void label(const char* t, const char* help, float w) {
    AlignTextToFramePadding(); TextUnformatted(t); tip(help);
    SameLine(w * K); SetNextItemWidth(-FLT_MIN);
}
// ラベルつきのつまみ。右クリックで元の値に戻る
static bool knob(const char* t, float* v, float a, float b, const char* f, float def, const char* help = nullptr, float w = 104, bool log = false) {
    PushID(t); label(t, help, w);
    bool c = SliderFloat("##v", v, a, b, f, log ? ImGuiSliderFlags_Logarithmic : 0);
    if (IsItemClicked(ImGuiMouseButton_Right)) { *v = def; c = true; }
    tip(help); PopID();
    return c;
}
static bool knobInt(const char* t, int* v, int a, int b, const char* f, int def, const char* help = nullptr, float w = 104) {
    PushID(t); label(t, help, w);
    bool c = SliderInt("##v", v, a, b, f);
    if (IsItemClicked(ImGuiMouseButton_Right)) { *v = def; c = true; }
    tip(help); PopID();
    return c;
}
static bool pill(const char* t, bool on, bool enabled = true, ImVec2 size = {0, 0}) {
    BeginDisabled(!enabled);
    if (on) { PushStyleColor(ImGuiCol_Button, GetStyleColorVec4(ImGuiCol_ButtonActive)); PushStyleColor(ImGuiCol_ButtonHovered, GetStyleColorVec4(ImGuiCol_ButtonActive)); }
    bool r = Button(t, size);
    if (on) PopStyleColor(2);
    EndDisabled();
    return r;
}
static bool panel(const char* id, float x, float y, float w, float h, ImGuiWindowFlags extra = 0) {
    SetNextWindowPos({x, y}); SetNextWindowSize({w, h});
    SetNextWindowBgAlpha(0.88f);
    return Begin(id, nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | extra);
}

// ---- 凡例 -----------------------------------------------------------------------
static void chip(ImU32 c, const char* t) {
    ImVec2 p = GetCursorScreenPos(); float s = GetTextLineHeight() * 0.72f, o = (GetTextLineHeight() - s) / 2;
    GetWindowDrawList()->AddRectFilled({p.x, p.y + o}, {p.x + s, p.y + o + s}, c, 2 * K);
    Dummy({s, s}); SameLine(0, 6 * K); TextUnformatted(t);
}
static void bar(App& A, int row, const char* a, const char* b) {
    ImVec2 p = GetCursorScreenPos(); float w = GetContentRegionAvail().x, h = 10 * K;
    for (int i = 0; i < 64; i++) GetWindowDrawList()->AddRectFilledMultiColor({p.x + w * i / 64, p.y}, {p.x + w * (i + 1) / 64, p.y + h}, A.R.rampPx[row * 512 + i * 8], A.R.rampPx[row * 512 + std::min(i * 8 + 8, 511)], A.R.rampPx[row * 512 + std::min(i * 8 + 8, 511)], A.R.rampPx[row * 512 + i * 8]);
    Dummy({w, h + 1 * K});
    TextColored(SUB, "%s", a); SameLine(); SetCursorPosX(GetCursorPosX() + std::fmax(GetContentRegionAvail().x - CalcTextSize(b).x, 0)); TextColored(SUB, "%s", b);
}
static void legend(App& A, int layer) {
    auto C = [](int r, int g, int b) { return IM_COL32(r, g, b, 255); };
    switch (layer) {
    case LIVING: chip(C(34, 92, 44), "植生"); chip(C(214, 178, 124), "乾燥地"); chip(C(112, 98, 88), "岩"); chip(C(244, 248, 252), "雪氷");
        if (A.ch == CH_EARTH) TextColored(SUB, "陸上植物の出現時期（4.7億年前）は地球の値"); break;
    case RELIEF: bar(A, 0, "−9 km", "+9 km"); break;
    case PLATE: TextColored(SUB, "プレートごとに色分け"); if (A.ch == CH_EARTH) { chip(C(255, 70, 50), "収束境界など"); chip(C(250, 235, 215), "その他の境界"); } break;
    case AGE: bar(A, 1, "0年", "1.8億年"); chip(C(140, 140, 136), "陸"); chip(C(96, 98, 102), "大陸棚"); break;
    case CRUST: bar(A, 2, "5 km", "72 km"); break;
    case PROV: TextColored(SUB, "初期大陸の断片ごとに色分け。暗色は海面下"); chip(C(150, 150, 145), "火山活動による新しい地殻"); break;
    case MANTLE: chip(C(60, 200, 210), "沈み込んだプレート（浅部）"); chip(C(24, 84, 205), "沈み込んだプレート（深部）"); chip(C(230, 74, 20), "高温の上昇域"); break;
    case BIOME: for (int i = 1; i < 19; i++) chip(A.R.palette[3840 + i] | 0xff000000, BIOME_NAME[i]); break;
    case COUNTRY: TextColored(SUB, "国家ごとに色分け。灰色は無所属"); break;
    case LANG: TextColored(SUB, "近い色は同じ語族"); break;
    case POP: bar(A, 5, "0", "14人/km²以上"); break;
    case TEMP: bar(A, 3, "-40 ℃", "32 ℃"); break;
    case RAIN: bar(A, 4, "0 mm", "4000 mm/年"); break;
    case FOLK:
        A.regions(A.now());
        TextColored(SUB, "民族ごとに色分け。近い色は同じ語族");
        for (int i = 0; i < (int)A.familyNow.size() && i < 12; i++) { int f = A.familyNow[i].first; if (f < (int)A.S.familyRgb.size()) chip(A.S.familyRgb[f] | 0xff000000, A.S.family[f].c_str()); }
        break;
    case FORM: for (int i = 0; i < (int)A.S.forms.size() && i < 12; i++) chip(formRgb(i) | 0xff000000, A.S.forms[i].c_str()); break;
    case SPHERE: TextColored(SUB, "%s", "従う国（朝貢国、属国、封土、同君連合）を、主君の色を薄くして塗る。だれとも主従でない国は灰色"); break;
    case GARRISON:
        TextColored(SUB, "%s", A.S.guardSteps ? "マスごとの、守備の兵。記録は10年ごと" : "守備の記録がない版のファイル");
        if (A.S.guardSteps) { chip(C(0xf0, 0xdc, 0xa8), "100人"); chip(C(0xf0, 0xb0, 0x4c), "700人"); chip(C(0xd8, 0x58, 0x38), "5000人"); chip(C(0x88, 0x1c, 0x40), "3万人以上"); chip(C(0xc8, 0xcc, 0xc8), "ほとんどいない"); }
        break;
    case CREED:
        A.regions(A.now());
        TextColored(SUB, "宗教ごとに色分け。近い色は同じ教えの分派。着色なしは土地の信仰");
        for (int i = 0; i < (int)A.familyNow.size() && i < 14; i++) { int f = A.familyNow[i].first; if (f < A.S.faiths) chip(A.S.faithRgb[f] | 0xff000000, A.S.text(A.S.ft_name[f])); }
        break;
    case ARRIVE: bar(A, 6, "新しい", "6万年前"); break;
    }
}
static std::vector<int> layersOf(int ch) {
    switch (ch) {
    case CH_EARTH: return {LIVING, RELIEF, PLATE, AGE, CRUST, PROV, MANTLE, TEMP, RAIN};
    case CH_ICE: return {LIVING, RELIEF, TEMP, RAIN};
    case CH_PEOPLE: return {ARRIVE, LIVING, RELIEF, BIOME};
    case CH_NATION: return {COUNTRY, FOLK, CREED, FORM, SPHERE, GARRISON, LIVING, RELIEF};
    case CH_NOW: return {LIVING, RELIEF, BIOME, COUNTRY, LANG, POP, TEMP, RAIN, PLATE};
    default: return {LIVING};
    }
}

// ---- 時間の帯 ---------------------------------------------------------------------
static int chartRows(App& A) { return A.P.frames.back().js["albedo"] ? 7 : 5; }      // 反射率のない版のファイルもある
static float chartsHeight(App& A) { return A.charts && A.ch == CH_EARTH && A.P.frames.size() > 1 ? chartRows(A) * 27 * K + 32 * K : 0; }
static void charts(App& A, float x0, float x1) {
    struct Row { const char *key, *name; bool log, zero; float k; const char *f, *help; };      // zero: 目盛りを0から始める
    static const Row rows[] = {{"temp", "気温", false, false, 1, "%.1f ℃", "全球の年平均。縦の線は、巨大噴火（赤）や衝突（青）による、数年〜数十万年の短い変化"}, {"co2", "CO₂", true, false, 1, "%.0f ppm", "縦の線は、巨大噴火で一時的に増えた分"}, {"land", "陸地率", false, false, 100, "%.0f %%", ""}, {"share", "最大大陸", false, true, 100, "%.0f %%", "全大陸のうち、一番大きいかたまりの割合"},
                               {"life", "海の動物", false, true, 1, "%.2f", "生物多様性。化石に残る海の動物（貝やサンゴなど）の属の数で、浅い海が今の地球なみの広さなら1に近づく。陸の動物、植物、プランクトン、微生物は含まない"},
                               {"albedo", "反射率", false, false, 100, "%.1f %%", "惑星が日光をはね返す割合（アルベド）。高いほど冷える"},
                               {"albedo_bare", "└ 陸と海", false, false, 100, "%.1f %%", "雪と氷を除いた反射率。大陸の位置と広さ、砂漠と植物の広がりで変わる。日ざしの強い低緯度に陸が集まると上がる"}};
    static std::vector<float> v[7], top[2]; static std::wstring of;                    // top: 記録の間にあった、短い変化の頂点（気温、二酸化炭素）
    const int N = chartRows(A);
    if (of != A.P.path || v[0].size() > A.P.frames.size()) { of = A.P.path; for (auto& r : v) r.clear(); for (auto& r : top) r.clear(); }
    while (top[0].size() < A.P.frames.size()) {
        auto& f = A.P.frames[top[0].size()].js;
        top[0].push_back(f["temp"].f() + f["jolt"].f()); top[1].push_back(std::fmax(f["co2"].f(), f["puff"].f()));
    }
    for (int r = 0; r < N; r++) while (v[r].size() < A.P.frames.size()) v[r].push_back(A.P.frames[v[r].size()].js[rows[r].key].f());
    ImDrawList* d = GetWindowDrawList();
    float a = A.frameT.front(), b = std::fmax(A.total(), A.frameT.back()), cur = A.timeAt(A.pos[CH_EARTH]);
    auto X = [&](float t) { return x0 + (x1 - x0) * (t - a) / (b - a); };
    for (int r = 0; r < N; r++) {
        ImVec2 p = GetCursorScreenPos(); float h = 27 * K;
        float lo = 1e30f, hi = -1e30f;
        auto val = [&](size_t i) { return rows[r].log ? std::log(std::fmax(v[r][i], 1e-3f)) : v[r][i]; };
        auto peak = [&](size_t i) { return rows[r].log ? std::log(std::fmax(top[r][i], 1e-3f)) : top[r][i]; };
        for (size_t i = 0; i < v[r].size(); i++) { lo = std::fmin(lo, val(i)); hi = std::fmax(hi, val(i)); if (r < 2) { lo = std::fmin(lo, peak(i)); hi = std::fmax(hi, peak(i)); } }
        if (rows[r].zero) lo = 0;
        if (hi - lo < 1e-6f) hi = lo + 1;
        d->AddText({p.x, p.y + 6 * K}, IM_COL32(150, 168, 195, 255), rows[r].name);
        if (*rows[r].help && IsMouseHoveringRect(p, {x0 - 4 * K, p.y + h})) SetTooltip("%s", fold(rows[r].help, 330 * K).c_str());
        d->AddLine({x0, p.y + h - 3 * K}, {x1, p.y + h - 3 * K}, IM_COL32(90, 108, 140, 90));
        std::vector<ImVec2> q; size_t step = std::max<size_t>(v[r].size() / (size_t)std::fmax((x1 - x0) / 2, 1), 1);
        auto Y = [&](float u) { return p.y + h - 4 * K - (u - lo) / (hi - lo) * (h - 9 * K); };
        for (size_t i = 0; i < v[r].size(); i += step) q.push_back({X(A.frameT[i]), Y(val(i))});
        if (r < 2) for (size_t i = 0; i < v[r].size(); i++) if (std::fabs(peak(i) - val(i)) > (r ? 0.05f : 0.5f))       // 噴火や衝突による短い変化は、縦の線
            d->AddLine({X(A.frameT[i]), Y(val(i))}, {X(A.frameT[i]), Y(peak(i))}, peak(i) > val(i) ? IM_COL32(255, 128, 92, 230) : IM_COL32(150, 214, 255, 230), 1.6f * K);
        if (q.size() > 1) d->AddPolyline(q.data(), (int)q.size(), IM_COL32(74, 150, 240, 255), 0, 1.8f * K);
        size_t at = std::min((size_t)A.pos[CH_EARTH], v[r].size() - 1);
        float cx = X(cur);
        d->AddLine({cx, p.y + 2 * K}, {cx, p.y + h - 3 * K}, IM_COL32(255, 255, 255, 80));
        d->AddCircleFilled({cx, p.y + h - 4 * K - (val(at) - lo) / (hi - lo) * (h - 9 * K)}, 3.2f * K, IM_COL32(255, 255, 255, 255));
        bool none = r == 4 && v[r][at] <= 0;
        std::string t = none ? "—" : r == 1 && v[r][at] >= 10000 ? manText(v[r][at]) + " ppm" : fmt(rows[r].f, v[r][at] * rows[r].k);
        d->AddText({x1 + 12 * K, p.y + 6 * K}, IM_COL32(225, 232, 242, 255), t.c_str());
        Dummy({1, h - GetStyle().ItemSpacing.y});
    }
}
// 惑星形成から生成結果までを1本にまとめた帯。押すかなぞると、その時代へ移る
static void timeline(App& A) {
    static const float SHARE[CH_COUNT] = {0.50f, 0.09f, 0.11f, 0.11f, 0.08f, 0.11f};        // 章ごとの幅（番号の順）
    ImDrawList* d = GetWindowDrawList();
    ImVec2 p = GetCursorScreenPos();
    const float w = GetContentRegionAvail().x, h = 30 * K, gap = 3 * K, fs = 13 * K;
    float x0[CH_COUNT], x1[CH_COUNT], at = p.x;
    for (int c : CHAPTER_ORDER) { x0[c] = at; at += w * SHARE[c]; x1[c] = at - gap; }
    const float a = A.frameT.empty() ? -150 : A.frameT.front(), b = std::fmax(A.total(), A.frameT.empty() ? 0 : A.frameT.back());
    if (float g = chartsHeight(A)) { charts(A, x0[CH_EARTH], x1[CH_EARTH]); p.y += g; }
    auto T = [&](float t) { return mixf(x0[CH_EARTH], x1[CH_EARTH], clampf((t - a) / std::fmax(b - a, 1e-3f), 0, 1)); };
    auto part = [&](int c) { return c == CH_NOW ? 0.5f : c == CH_EARTH ? clampf((A.timeAt(A.pos[c]) - a) / std::fmax(b - a, 1e-3f), 0, 1) : clampf(A.pos[c] / std::fmax((float)A.last(c), 1), 0, 1); };
    auto posAt = [&](int c, float f) { return c == CH_EARTH ? A.frameAt(a + (b - a) * f) : c == CH_ICE ? std::round(f * A.last(c)) : f * A.last(c); };

    bool past = true;
    for (int c : CHAPTER_ORDER) {
        const bool on = c == A.ch, ok = A.have(c);
        ImVec2 q0{x0[c], p.y}, q1{x1[c], p.y + h};
        d->AddRectFilled(q0, q1, ok ? IM_COL32(56, 70, 98, 255) : IM_COL32(30, 38, 54, 255), 4 * K);
        if (c == CH_EARTH && ok && A.frameT.back() < b - 0.01f) d->AddRectFilled({T(A.frameT.back()), p.y}, q1, IM_COL32(30, 38, 54, 255), 4 * K);      // まだ計算していない所
        if (on) past = false;
        if (past && ok) d->AddRectFilled(q0, q1, IM_COL32(38, 74, 128, 255), 4 * K);
        if (on) d->AddRectFilled(q0, {c == CH_NOW ? q1.x : mixf(q0.x, q1.x, part(c)), q1.y}, IM_COL32(52, 116, 208, 255), 4 * K);
        ImVec2 z = CalcTextSize(CHAPTER_NAME[c]);
        d->PushClipRect(q0, q1, true);
        d->AddText({std::fmax((q0.x + q1.x - z.x) / 2, q0.x + 4 * K), p.y + (h - z.y) / 2}, ok ? IM_COL32(240, 244, 250, 255) : IM_COL32(110, 122, 142, 255), CHAPTER_NAME[c]);
        d->PopClipRect();
    }

    // 年代の目盛り
    auto tick = [&](float x, float lo, float hi, const std::string& t, bool left) {
        float tw = A.font->CalcTextSizeA(fs, FLT_MAX, 0, t.c_str()).x, tx = left ? x : x - tw / 2;
        if (t.empty() || tx < lo || tx + tw > hi) return;
        if (!left) d->AddLine({x, p.y + h}, {x, p.y + h + 4 * K}, IM_COL32(150, 168, 195, 200));
        d->AddText(A.font, fs, {tx, p.y + h + 5 * K}, IM_COL32(168, 184, 208, 255), t.c_str());
    };
    float step = 1000;
    for (float q : {10.f, 20.f, 50.f, 100.f, 200.f, 500.f}) if ((T(a + q) - T(a)) > 92 * K) { step = q; break; }
    for (float g = 0; b - g >= a; g += step) tick(T(b - g), x0[CH_EARTH], x1[CH_EARTH], agoText(g), false);
    if (A.have(CH_ICE)) tick(x0[CH_ICE], x0[CH_ICE], x1[CH_ICE], A.iceLabel(0), true);
    tick(x0[CH_PEOPLE], x0[CH_PEOPLE], x1[CH_PEOPLE], manText(PEOPLE_FROM) + "年前", true);
    if (A.have(CH_NATION)) tick(x0[CH_NATION], x0[CH_NATION], x1[CH_NATION], manText(A.nationYear(0)) + "年前", true);
    tick(x0[CH_NOW], x0[CH_NOW], x1[CH_NOW], agoText(0), true);

    // つまみ
    float cx = mixf(x0[A.ch], x1[A.ch], part(A.ch));
    d->AddRectFilled({cx - 2.5f * K, p.y - 5 * K}, {cx + 2.5f * K, p.y + h + 5 * K}, IM_COL32(8, 14, 26, 255), 3 * K);
    d->AddRectFilled({cx - 1.5f * K, p.y - 4 * K}, {cx + 1.5f * K, p.y + h + 4 * K}, IM_COL32(255, 255, 255, 255), 2 * K);
    d->AddCircleFilled({cx, p.y - 4 * K}, 5.5f * K, IM_COL32(255, 255, 255, 255));

    // 操作
    SetCursorScreenPos({p.x, p.y - 8 * K});
    InvisibleButton("bar", {w, h + 14 * K});
    if (IsItemHovered() || IsItemActive()) {
        float m = GetMousePos().x; int c = CH_BIRTH;
        for (int k : CHAPTER_ORDER) if (m >= x0[k] && (!IsItemActive() || A.have(k))) c = k;
        float f = clampf((m - x0[c]) / (x1[c] - x0[c]), 0, 1);
        static bool was;
        if (IsItemActivated()) { was = A.playing; A.follow = false; }
        if (IsItemActive() && A.have(c)) { A.ch = c; A.pos[c] = posAt(c, f); A.playing = false; }
        Shot q = A.now(); q.ch = c; q.pos = A.have(c) ? posAt(c, f) : 0;
        std::string t = !A.have(c) ? "未計算" : c == CH_BIRTH ? "想像図（計算結果ではない）" : A.when(q);
        SetNextWindowPos({clampf(m, 90 * K, GetIO().DisplaySize.x - 90 * K), p.y - 16 * K}, 0, {0.5f, 1});
        SetTooltip("%s%s%s", CHAPTER_NAME[c], t.empty() ? "" : "\n", t.c_str());
        if (IsMouseReleased(0) && was) { A.playing = true; was = false; }
    }
    // グラフを出しているときは、出来事の印も並べる
    if (chartsHeight(A)) {
        std::vector<const Json*> e;
        for (auto& x : A.P.events.arr) if (auto* s = eventStyle(x["kind"].s())) if (s->rank > 0) e.push_back(&x);
        std::stable_sort(e.begin(), e.end(), [](auto* p, auto* q) { return eventStyle((*p)["kind"].s())->rank > eventStyle((*q)["kind"].s())->rank; });
        std::vector<float> used;
        d->AddText({p.x, p.y - 28 * K}, IM_COL32(150, 168, 195, 255), "イベント");
        for (auto* q : e) {
            float x = T((*q)["t"].f()), y = p.y - 26 * K; auto* s = eventStyle((*q)["kind"].s());
            bool full = false;
            for (float u : used) if (std::fabs(u - x) < 15 * K) full = true;
            if (full) continue;
            used.push_back(x);
            float is = 14 * K; ImVec2 z = A.font->CalcTextSizeA(is, FLT_MAX, 0, s->icon);
            d->AddText(A.font, is, {x - z.x / 2, y}, s->color, s->icon);
            if (IsMouseHoveringRect({x - 8 * K, y - 2 * K}, {x + 8 * K, y + 16 * K})) {
                std::string why = causeText(causeOf(*q));
                SetTooltip("%s\n%s%s%s", agoText(A.total() - (*q)["t"].f()).c_str(), (*q)["text"].s().c_str(), why.empty() ? "" : "\n", fold(why, 330 * K).c_str());
                if (IsMouseClicked(0)) {
                    A.pos[CH_EARTH] = A.frameAt((*q)["t"].f()); A.playing = false;
                    if ((*q)["lon"]) { A.goal.lon = (*q)["lon"].f(); A.goal.lat = (*q)["lat"].f(); }
                }
            }
        }
    }
    SetCursorScreenPos({p.x, p.y + h + 6 * K});
    Dummy({1, 1});
}

// ---- 新しい惑星 --------------------------------------------------------------------
static NewPlanet fresh;
static void randomName() {
    static const char* a[] = {"ア", "イ", "エ", "オ", "カ", "キ", "ク", "サ", "シ", "セ", "タ", "テ", "ト", "ナ", "ニ", "ネ", "ノ", "マ", "ミ", "メ", "モ", "ラ", "リ", "ル", "レ", "ロ", "ヴァ", "ガ", "ギ", "ゼ", "ダ", "デ", "バ", "ベ", "フィ", "ユ", "ヨ"};
    static const char* z[] = {"", "", "", "ア", "ス", "ン", "リス", "ル", "ナ", "ウス", "ーン"};
    LARGE_INTEGER t; QueryPerformanceCounter(&t);
    uint64_t r = (uint64_t)t.QuadPart * 6364136223846793005ull + 1442695040888963407ull;
    auto next = [&](size_t n) { r = r * 6364136223846793005ull + 1442695040888963407ull; return (size_t)((r >> 33) % n); };
    std::string s;
    for (size_t i = 0, n = 2 + next(2); i < n; i++) s += a[next(std::size(a))];
    s += z[next(std::size(z))];
    snprintf(fresh.name, sizeof fresh.name, "%s", s.c_str());
}
static void newForm(App& A) {
    NewPlanet& n = fresh; const NewPlanet def;
    const float W = 176;
    label("惑星名", "惑星名とシードから乱数を決定", W);
    SetNextItemWidth(GetContentRegionAvail().x - 96 * K);
    InputTextWithHint("##name", "例: アオバ", n.name, sizeof n.name);
    SameLine(); if (Button("ランダム", {-FLT_MIN, 0})) randomName();
    label("シード（任意）", "惑星名・シード・設定が同じなら同じ結果。シードを変えると別の惑星", W);
    InputTextWithHint("##seed", "文字または数字", n.seed, sizeof n.seed);
    std::string span = agoText(n.total); span.resize(span.size() - strlen("前"));
    knob("シミュレーション期間", &n.total, 50, 3000, span.c_str(), def.total, "プレート運動を計算する期間", W);
    n.total = std::round(n.total / 10) * 10;
    label("解像度", nullptr, W);
    if (RadioButton("標準（30 km → 7.5 km）", n.quality == 1)) n.quality = 1;
    tip("地殻変動 約30 km、生成結果 約7.5 km");
    SetCursorPosX(W * K);
    if (RadioButton("低（60 km → 15 km）", n.quality == 0)) n.quality = 0;
    tip("地殻変動 約60 km、生成結果 約15 km。計算は速いが、標準とは別の結果になる");
    label("名前の付け方", "国・民族・町・地形・君主・宗教の名前", W);
    if (RadioButton("言語から", n.naming == 0)) n.naming = 0;
    tip("その土地の言語の単語を組み合わせる");
    SameLine(0, 18 * K);
    if (RadioButton("一般名詞から", n.naming == 1)) n.naming = 1;
    tip("日本語の一般名詞を使う。1つの語族は日本の地名になる。例: 歯ブラシ帝国でコロッケが即位。歴史の流れは「言語から」と同じ");
    label("人名の付け方", "君主と家臣の名前", W);
    if (RadioButton("国や町と同じ", n.people == 0)) n.people = 0;
    SameLine(0, 18 * K);
    if (RadioButton("戦国武将風", n.people == 1)) n.people = 1;
    tip("名字と諱（いみな）を組み合わせた名。同じ家では1字を受けつぐ。例: 日森常晴、日森常明。歴史の流れは変わらない");
    Spacing();
    if (TreeNodeEx("詳細設定", ImGuiTreeNodeFlags_SpanAvailWidth)) {
        const float V = W;
        TextColored(SUB, "初期値は地球。右クリックで初期値に戻す");
        knob("大陸地殻の割合", &n.continents, 0.10f, 0.70f, "%.2f", def.continents, "地表に占める初期大陸地殻の割合（大陸棚を含む）。地球は約0.40", V);
        knob("海水量", &n.water, 0.2f, 2.0f, "地球 ×%.2f", def.water, "少ないほど陸が広い", V);
        knobInt("プレート数", &n.plates, 5, 30, "%d 枚", def.plates, "初期の枚数。以後もこの枚数の前後で推移", V);
        knobInt("ホットスポット数", &n.hotspots, 4, 80, "%d か所", def.hotspots, "火山列島や巨大噴火の発生源", V);
        knob("侵食の強さ", &n.erosion, 0.1f, 5.0f, "×%.2f", def.erosion, "大きいほど山が低くなる", V, true);
        knob("下部マントル粘性", &n.stiff, 1, 100, "上部 ×%.0f", def.stiff, "小さいほど真の極移動が起きやすい", V, true);
        knob("恒星の明るさ", &n.star, 0.85f, 1.15f, "太陽 ×%.3f", def.star, "最終時点の明るさ。過去は太陽と同じ割合で暗くなる", V);
        knob("地軸の傾き", &n.tilt, 0, 60, "%.1f 度", def.tilt, "大きいほど季節差が大きい", V);
        TextColored(SUB, "地球の値から離れるほど精度は下がる");
        if (Button("地球の値に戻す")) { NewPlanet k; k.quality = n.quality; k.naming = n.naming; k.people = n.people; k.total = n.total; memcpy(k.name, n.name, sizeof k.name); memcpy(k.seed, n.seed, sizeof k.seed); n = k; }
        TreePop();
    }
    Spacing(); Separator(); Spacing();
    PushTextWrapPos(0);
    TextColored(SUB, "推定計算時間 約%.0f分（計算中も閲覧可）", n.minutes());
    PopTextWrapPos();
    if (A.root.empty()) TextColored(WARN, "計算プログラムなし。生成済みの惑星のみ閲覧可");
    if (pill("生成開始", true, !A.root.empty(), {-FLT_MIN, 40 * K})) { A.create(n); A.wantNew = false; }
}
struct Item { std::wstring path; std::string name, sub; uint64_t time; };
static std::vector<Item> items; static double listed = -100;
static void list(App& A) {
    if (nowSec() - listed > 3) {
        listed = nowSec(); items.clear();
        WIN32_FIND_DATAW f; HANDLE h = FindFirstFileW((A.outDir + L"\\*.planet").c_str(), &f);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                Item i; i.path = A.outDir + L"\\" + f.cFileName; i.time = (uint64_t)f.ftLastWriteTime.dwHighDateTime << 32 | f.ftLastWriteTime.dwLowDateTime;
                Json m = Planet::peek(i.path);
                if (!m) continue;
                std::string file = narrow(f.cFileName); file.resize(file.size() - 7);
                i.name = m["name"].s().empty() ? file : m["name"].s();
                std::string seed = m["seed"].type == Json::Num ? fmt("%d", (int)m["seed"].n()) : m["seed"].s();
                i.sub = (seed.empty() ? "" : "シード " + seed + "　") + fmt("%.0f MB", ((uint64_t)f.nFileSizeHigh << 32 | f.nFileSizeLow) / 1048576.0) + (i.name == file ? "" : "　" + file);
                items.push_back(i);
            } while (FindNextFileW(h, &f));
            FindClose(h);
        }
        std::sort(items.begin(), items.end(), [](auto& a, auto& b) { return a.time > b.time; });
    }
    if (items.empty()) TextColored(SUB, "なし");
    for (auto& i : items) {
        PushID(narrow(i.path).c_str());
        ImVec2 p = GetCursorPos();
        if (Selectable("##i", i.path == A.P.path, 0, {0, 42 * K})) { A.open(i.path); A.wantNew = false; }
        ImVec2 e = GetCursorPos();
        SetCursorPos({p.x + 6 * K, p.y + 2 * K}); TextUnformatted(i.name.c_str());
        SetCursorPos({p.x + 6 * K, p.y + 21 * K}); TextColored(SUB, "%s", i.sub.c_str());
        SetCursorPos(e); Dummy({0, 0});
        PopID();
    }
    Spacing();
    if (Button("ファイルを開く…")) { auto p = dialog(false, L"惑星", L"*.planet", L"planet", A.outDir, L""); if (!p.empty() && A.open(p)) A.wantNew = false; }
}

// ---- 動画の設定 --------------------------------------------------------------------
static void movieForm(App& A) {
    static MoviePlan p; static int size = 1; static bool first = true;
    static const int S[4][2] = {{1280, 720}, {1920, 1080}, {2560, 1440}, {3840, 2160}};
    const float W = 122;
    TextUnformatted("収録する章と長さ");
    float sec = 0;
    for (auto& q : p.part) {
        PushID(q.ch);
        bool ok = A.have(q.ch) && (q.ch != CH_EARTH || A.frameT.size() > 1);
        BeginDisabled(!ok);
        bool on = q.on && ok;
        if (Checkbox(CHAPTER_NAME[q.ch], &on)) q.on = on;
        SameLine(W * K + 20 * K); SetNextItemWidth(-FLT_MIN);
        SliderFloat("##s", &q.sec, 3, 300, "%.0f 秒", ImGuiSliderFlags_Logarithmic);
        q.sec = std::round(q.sec);
        EndDisabled(); PopID();
        if (on) sec += q.sec;
    }
    Separator();
    label("解像度", nullptr, W); Combo("##size", &size, "1280×720\0001920×1080\0002560×1440\0003840×2160\0");
    p.w = S[size][0]; p.h = S[size][1];
    label("フレームレート", nullptr, W); int f = p.fps == 60; if (Combo("##fps", &f, "30 fps\00060 fps\0")) p.fps = f ? 60 : 30;
    label("画質", nullptr, W); Combo("##q", &p.quality, "低\0標準\0高\0");
    knob("自転速度", &p.turn, -20, 20, "%.0f 度/秒", 4, nullptr, W);
    Checkbox("年代を表示", &p.text); Checkbox("地名を表示", &p.names);
    PushTextWrapPos(0);
    TextColored(SUB, "現在の視点と表示設定で書き出し。長さ %d分%02d秒", (int)sec / 60, (int)sec % 60);
    PopTextWrapPos();
    if (pill("書き出し…", true, sec > 0, {-FLT_MIN, 38 * K})) {
        std::wstring dir = A.outDir;
        auto path = dialog(true, L"動画", L"*.mp4", L"mp4", dir, safeName(A.title()) + L"-" + stamp() + L".mp4");
        std::string err;
        p.path = path;
        if (!path.empty() && !A.startMovie(p, err)) A.say(err, 8);
        if (!path.empty()) A.wantMovie = false;
    }
    if (Button("キャンセル", {-FLT_MIN, 0})) A.wantMovie = false;
    (void)first;
}

// ---- 右の欄 ------------------------------------------------------------------------
static void lookPanel(App& A) {
    Look& l = A.look; static const Look def;
    const ImGuiTreeNodeFlags open = ImGuiTreeNodeFlags_DefaultOpen;
    if (CollapsingHeader("起伏", open)) {
        knob("標高の強調", &l.tall(A.ch), 1, 80, "×%.0f", def.tall(A.ch), "標高と法線を強調。×1が実際の比率。国家変遷の値は、ほかの章とは別に持つ", 104, true);
        knob("細部の起伏", &l.detail, 0, 2, "%.2f", def.detail, "計算格子より細かい谷と尾根。表示用の装飾で、計算結果ではない");
        knob("陰影", &l.contrast, 0, 1.6f, "%.2f", def.contrast);
        knob("海の透明度", &l.clear, 0, 1, "%.2f", def.clear, "大きいほど海底地形が見える");
        Checkbox("影", &l.shadow); SameLine(150 * K); Checkbox("海水なし", &l.drain);
        if (A.ch == CH_NOW) knob("海面の高さ", &l.sea, -300, 300, "%+.0f m", 0, "海面の上下による陸地の変化");
    }
    if (CollapsingHeader("大気・宇宙", open)) {
        knob("大気の厚さ", &l.thick, 0.3f, 6, "%.1f", def.thick, "誇張表示。実際の地球は約0.15");
        knob("大気の濃さ", &l.air, 0, 4, "%.2f", def.air, "0で大気なし、1で地球相当");
        knob("星", &l.stars, 0, 3, "%.2f", def.stars);
    }
    if (CollapsingHeader("ライティング", open)) {
        float w = (GetContentRegionAvail().x - GetStyle().ItemSpacing.x) / 2;
        if (pill("均一", !l.star, true, {w, 0})) l.star = false;
        tip("どこを見ても一定の方向から照らす");
        SameLine(); if (pill("恒星", l.star, true, {w, 0})) l.star = true;
        tip("恒星の光のみ。昼夜と夜の明かりを表示");
        if (l.star) {
            Checkbox("時刻を固定", &l.lockSun); tip("オフで、自転に合わせて昼夜が移動");
            if (l.lockSun) knob("時刻", &l.hour, 0, 24, "%.1f 時", def.hour);
            else knob("1日の長さ", &l.spinSec, 5, 600, "%.0f 秒", def.spinSec, nullptr, 104, true);
            knob("季節", &l.season, 0, 360, "%.0f 度", 0, "0 春分、90 夏至、180 秋分、270 冬至（北半球）");
            knob("恒星の温度", &l.kelvin, 2500, 12000, "%.0f K", def.kelvin, "光の色のみ。気候計算には影響しない");
            knob("恒星の大きさ", &l.starSize, 1, 30, "太陽 ×%.0f", def.starSize, "見かけの大きさ", 104, true);
            knob("グレア", &l.glare, 0, 3, "%.2f", def.glare);
            knob("夜の明かり", &l.lights, 0, 3, "%.2f", def.lights);
        }
        knob("露出", &l.exposure, 0.3f, 3, "%.2f", def.exposure, nullptr, 104, true);
        knob("ブルーム", &l.bloom, 0, 0.4f, "%.2f", def.bloom);
    }
    if (CollapsingHeader("オーバーレイ", open)) {
        float w = 150 * K;
        Checkbox("地名", &l.names); SameLine(w); Checkbox("都市", &l.cities);
        Checkbox("川", &l.rivers); SameLine(w); Checkbox("国境・言語境界", &l.border);
        if (A.S.roads && (A.ch == CH_NATION || A.ch == CH_NOW)) { Checkbox("街道", &l.roads); tip("国が造った道。太いほど、その道で都とつながる人口が多い（幹線 150万人以上、街道 30万人以上、支道）。薄い線は、手入れをする国がなくなって荒れた道"); }
        Checkbox("自転軸", &l.axis); SameLine(w); Checkbox("経緯線", &l.grid);
        Checkbox("イベント", &l.marks); SameLine(w); Checkbox("プレート境界", &l.plateLine);
        Checkbox("極移動の軌跡", &l.path); tip("真の極移動による北極の軌跡（地殻変動のみ）");
    }
    Spacing();
    if (Button("表示設定をリセット")) { bool m = l.map; l = Look(); l.map = m; }
}
static void factPanel(App& A) {
    if (A.ch == CH_EARTH && !A.P.frames.empty()) {
        auto& f = A.P.frames[std::min((size_t)A.pos[CH_EARTH], A.P.frames.size() - 1)].js;
        std::vector<std::pair<const char*, std::string>> r = {
            {"気候", std::string(f["frozen"] ? "全球凍結" : f["ice"].f() > 0.008f ? "氷河時代" : "温暖期") + fmt("（%.0f ℃）", f["temp"].f())}, {"氷期の海面", fmt("−%.0f m", f["drop"].f())}, {"陸地率", fmt("%.1f %%", f["land"].f() * 100)},
            {"最高峰", fmt("%.0f m", f["zmax"].f())}, {"プレート", fmt("%d 枚、%.1f cm/年", (int)f["plates"].n(), f["vrms"].f() / 10)}, {"極移動", fmt("%.2f 度/百万年", f["tpw"].f())}, {"海底年齢", fmt("平均 %.0f 百万年", f["ocean_age"].f())}};
        if (f["albedo"]) r.insert(r.begin() + 2, {"反射率", fmt("%.1f %%（陸と海 %.1f %%）", f["albedo"].f() * 100, f["albedo_bare"].f() * 100)});
        if (f["drop"].f() <= 5) r.erase(r.begin() + 1);
        for (auto& x : r) { TextColored(SUB, "%s", x.first); SameLine(104 * K); TextUnformatted(x.second.c_str()); }
        Separator();
        TextColored(SUB, "イベント（クリックで移動）");
        SameLine(0, 16 * K); Checkbox("理由", &A.reasons); tip(LUCK_HELP);
        float t = A.timeAt(A.pos[CH_EARTH]);
        BeginChild("ev");
        auto& e = A.P.events.arr;
        if (A.reasons && std::any_of(e.begin(), e.end(), [](const Json& x) { return eventStyle(x["kind"].s()) && !causeOf(x).own; })) { PushTextWrapPos(0); TextColored(SUB, "前の版で作成したため、個別の理由の記録なし。種類ごとの説明を表示"); PopTextWrapPos(); }
        for (size_t i = e.size(); i-- > 0;) {
            auto* s = eventStyle(e[i]["kind"].s());
            float at = e[i]["t"].f();
            if (!s || at > t) continue;
            PushID((int)i);
            ImVec2 p = GetCursorPos();
            std::string text = fold(e[i]["text"].s(), GetContentRegionAvail().x - 132 * K);
            const float h0 = CalcTextSize(text.c_str()).y;
            std::string why = A.reasons ? fold(causeText(causeOf(e[i])), GetContentRegionAvail().x - 24 * K) : "";
            const float h = h0 + (why.empty() ? 0 : CalcTextSize(why.c_str()).y + 2 * K);
            if (Selectable("##e", false, 0, {0, h})) { A.pos[CH_EARTH] = A.frameAt(at); A.playing = false; if (e[i]["lon"]) { A.goal.lon = e[i]["lon"].f(); A.goal.lat = e[i]["lat"].f(); } }
            ImVec2 q = GetCursorPos();
            float dim = t - at > 60 ? 0.6f : 1;
            PushStyleVar(ImGuiStyleVar_Alpha, dim);
            SetCursorPos(p); TextColored(ColorConvertU32ToFloat4(s->color), "%s", s->icon);
            SetCursorPos({p.x + 24 * K, p.y}); TextColored(SUB, "%s", agoText(A.total() - at).c_str());
            SetCursorPos({p.x + 132 * K, p.y}); TextUnformatted(text.c_str());
            if (!why.empty()) { SetCursorPos({p.x + 24 * K, p.y + h0 + 2 * K}); PushStyleColor(ImGuiCol_Text, SUB); TextUnformatted(why.c_str()); PopStyleColor(); }
            PopStyleVar(); SetCursorPos(q); Dummy({0, 0});
            PopID();
        }
        EndChild();
    } else if (A.ch == CH_NATION && A.R.rl.steps) {
        auto& r = A.R.rl; int i = std::min((int)A.pos[A.ch], r.steps - 1);
        auto row = [](const char* a, const std::string& b) { TextColored(SUB, "%s", a); SameLine(104 * K); TextUnformatted(b.c_str()); };
        row("国家", fmt("%d", r.states[i])); row("都市国家", fmt("%d", r.cities[i])); row("最大の国家", fmt("%d 万km²", r.top[i]));
        Spacing(); PushTextWrapPos(0); TextColored(SUB, "%s", "都市国家（約6万km²未満）の領土は、最終状態まで非表示"); PopTextWrapPos();
    } else if (A.P.world && A.ch != CH_BIRTH && A.ch != CH_ICE) {
        auto& w = A.P.world->js;
        size_t n = 0; for (auto& c : w["countries"].arr) n += (bool)c;
        auto row = [](const char* a, const std::string& b) { TextColored(SUB, "%s", a); SameLine(104 * K); TextUnformatted(b.c_str()); };
        row("人口", manText(w["population"].n()) + "人"); row("国家", fmt("%d", (int)n)); row("言語", fmt("%d", (int)w["langs"].size()));
        if (!A.R.world.landCount.empty()) row("陸地率", fmt("%.1f %%", A.R.world.landCount[std::min(std::max(501 + (int)(A.look.sea / 2), 0), 1001)] / 1e4));
        Separator(); TextColored(SUB, "主要国（クリックで移動）");
        BeginChild("co");
        int k = 0;
        for (auto& c : w["countries"].arr) {
            if (!c || k++ > 60) continue;
            PushID(k);
            if (Selectable((c["kana"].s() + c["kind"].s()).c_str())) { A.goal.lon = c["x"].f(); A.goal.lat = c["y"].f(); A.goal.dist = std::fmin(A.goal.dist, 0.9f); }
            tip(fmt("%s\n人口 %s人\n面積 %s km²\n建国 %d年前\n言語 %s", Story::seatName(c["kind"].s(), c["capital"].s()).c_str(), manText(c["pop"].n()).c_str(), manText(c["area"].n()).c_str(), (int)c["founded"].n(), c["langs"].s().c_str()).c_str());
            PopID();
        }
        EndChild();
    } else TextColored(SUB, "データなし");
}

// ---- 全体 ---------------------------------------------------------------------------
void App::ui() {
    K = scale;
    ImVec2 S = GetIO().DisplaySize;
    ImDrawList* bg = GetBackgroundDrawList();
    const bool any = !P.path.empty();
    // 知らせ
    if (time < messageUntil && !message.empty()) {
        ImVec2 z = CalcTextSize(message.c_str(), nullptr, false, S.x * 0.6f);
        ImVec2 p{(S.x - z.x) / 2, 66 * K};
        ImDrawList* d = GetForegroundDrawList();
        d->AddRectFilled({p.x - 16 * K, p.y - 9 * K}, {p.x + z.x + 16 * K, p.y + z.y + 9 * K}, IM_COL32(16, 24, 40, 235), 8 * K);
        d->AddRect({p.x - 16 * K, p.y - 9 * K}, {p.x + z.x + 16 * K, p.y + z.y + 9 * K}, IM_COL32(90, 120, 170, 255), 8 * K);
        d->AddText(font, GetFontSize(), p, IM_COL32(240, 244, 250, 255), message.c_str(), nullptr, S.x * 0.6f);
    }
    if (filming) {
        float w = 560 * K;
        SetNextWindowPos({(S.x - w) / 2, S.y * 0.18f}); SetNextWindowSize({w, 0});
        Begin("動画書き出し中", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove);
        if (R.film.out.srv) Image((ImTextureID)(intptr_t)R.film.out.srv.Get(), {GetContentRegionAvail().x, GetContentRegionAvail().x * plan.h / plan.w});
        float f = filmAt / (float)std::max(filmCount, 1); double e = nowSec() - filmFrom;
        ProgressBar(f, {-FLT_MIN, 0}, fmt("%d / %d フレーム", filmAt, filmCount).c_str());
        if (filmAt > 30) TextColored(SUB, "残り約%.0f秒", e / filmAt * (filmCount - filmAt));
        if (Button("中止")) endMovie(true);
        End();
        return;
    }
    if (any && P.meta) {
        overlay(bg, now(), view, (int)S.x, (int)S.y, K, false);
    }
    if (!any || wantNew) {                                       // はじめの画面
        float w = std::fmin(980 * K, S.x - 40 * K), h = std::fmin(640 * K, S.y - 40 * K);
        SetNextWindowPos({(S.x - w) / 2, (S.y - h) / 2}); SetNextWindowSize({w, h});
        SetNextWindowBgAlpha(0.96f);
        Begin("惑星生成", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
        PushFont(bold, 26); TextUnformatted("惑星生成"); PopFont();
        SameLine(0, 12 * K); { const float y = GetCursorPosY(); SetCursorPosY(y + 9 * K); TextColored(SUB, "バージョン " APP_VERSION); }
        if (any) { SameLine(w - 90 * K); if (Button("閉じる")) wantNew = false; }
        TextColored(SUB, "プレートテクトニクス・侵食・氷期・植生・文明のシミュレーション");
        Spacing();
        float a = w * 0.60f;
        BeginChild("form", {a, 0}); newForm(*this); EndChild();
        SameLine(0, 24 * K);
        BeginChild("list"); TextUnformatted("生成済み"); Separator(); list(*this); EndChild();
        End();
        return;
    }
    if (shown && !panels) { say("Hキーか、マウスを動かすと出る「UI表示」で再表示"); peekUntil = time + 3; }
    shown = panels;
    if (!panels) {                                               // 隠している間は、マウスを動かしたときだけ、元に戻すボタンを出す
        ImVec2 m = GetIO().MouseDelta;
        if ((m.x || m.y) && !IsAnyMouseDown()) peekUntil = time + 3;
        if (time >= peekUntil) return;
        float w = CalcTextSize("UI表示").x + 20 * K;
        SetNextWindowPos({S.x - 10 * K - w, 7 * K}); SetNextWindowBgAlpha(0);
        PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
        Begin("show", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing);
        if (pill("UI表示", false, true, {w, 0})) panels = true;
        if (IsItemHovered()) peekUntil = time + 3;
        tip("Hキー");
        End();
        PopStyleVar();
        return;
    }

    // 上の帯
    const float top = 46 * K, side = 200 * K, right = 312 * K;
    PushStyleVar(ImGuiStyleVar_WindowRounding, 0); PushStyleVar(ImGuiStyleVar_WindowPadding, {10 * K, 7 * K});
    panel("top", 0, 0, S.x, top, ImGuiWindowFlags_NoScrollbar);
    if (Button("新規・開く")) wantNew = true;
    SameLine();
    if (E.running() && !P.done) {
        float t = frameT.empty() ? -150 : frameT.back(), all = total();
        bool land = !P.fine.empty() || t >= all;
        ProgressBar(land ? -1.0f * (float)GetTime() * 0.4f : (t + 150) / (all + 150), {230 * K, 0}, land ? "" : fmt("%.0f %%", (t + 150) / (all + 150) * 100).c_str());
        SameLine();
        if (Button(E.paused ? "再開" : "一時停止")) { E.paused = !E.paused; E.send(E.paused ? "pause" : "resume"); }
        SameLine(); if (Button("中止")) OpenPopup("stop");
        if (BeginPopup("stop")) { TextUnformatted("計算を中止しますか？ 記録は残るが、再開は不可"); if (Button("中止する")) { E.stop(); CloseCurrentPopup(); } SameLine(); if (Button("戻る")) CloseCurrentPopup(); EndPopup(); }
        SameLine(); AlignTextToFramePadding();
        ImVec2 q = GetCursorScreenPos();                          // 右のボタンに重ならない所まで
        PushClipRect(q, {S.x - 420 * K, q.y + 40 * K}, true); TextUnformatted(status().c_str()); PopClipRect();
    } else if (any && !P.done && P.settled() && P.meta) { AlignTextToFramePadding(); TextColored(SUB, "計算未完了の記録"); }
    float x = S.x - 10 * K;
    auto rightButton = [&](const char* t, bool on, const char* help) { float w = CalcTextSize(t).x + 20 * K; x -= w; SameLine(x); bool r = pill(t, on, true, {w, 0}); tip(help); x -= 6 * K; return r; };
    if (rightButton("UI非表示", false, "Hキー")) panels = false;
    if (rightButton("動画", wantMovie, "MP4で書き出し")) wantMovie = !wantMovie;
    if (rightButton("画像", false, "PNGで保存（UIなし）")) {
        auto p = outDir + L"\\" + safeName(title()) + L"-" + stamp() + L".png";
        CreateDirectoryW(outDir.c_str(), nullptr);
        View v; Shot s = now(); int w = (int)S.x * 2, h = (int)S.y * 2;
        while (w > 7680) w /= 2, h /= 2;
        R.prepare(R.film, w, h, true); compose(s, v, w, h, true, K * w / S.x); R.draw(v, R.film);
        bool ok = R.capture(R.film, p); R.film = Canvas();
        say(ok ? "保存: " + narrow(p) : "保存に失敗しました", 6);
        if (ok) reveal(p);
    }
    if (rightButton(look.map ? "地球儀" : "平面図", false, "Mキー")) { look.map = !look.map; goal.pitch = 0; goal.heading = 0; goal.dist = look.map ? 6 : 2.7f; }
    End();
    PopStyleVar(2);

    // 下の帯
    float bh = 110 * K + chartsHeight(*this);
    bottom = bh / K;
    panel("bottom", 0, S.y - bh, S.x, bh, ImGuiWindowFlags_NoScrollbar);
    if (Button(playing ? "⏸" : "▶", {44 * K, 0})) {
        playing = !playing;
        if (playing && pos[ch] >= last(ch) - 0.001f && !(E.running() && !P.done)) pos[ch] = 0;
        if (playing && ch == CH_NOW) { ch = CH_BIRTH; pos[ch] = 0; }
    }
    tip("再生・停止（スペースキー）");
    SameLine(0, 14 * K);
    { ImVec2 q = GetCursorPos(); std::string t = when(now()); PushFont(bold, 20); TextUnformatted(t.empty() ? CHAPTER_NAME[ch] : t.c_str()); PopFont(); SetCursorPos({q.x + 200 * K, q.y}); }
    {
        const float rate = speed * last(CH_NATION) / span(CH_NATION);              // 国の歴史では、1秒に何年進むかで示す
        std::string t = ch != CH_NATION ? "再生速度 ×%.1f" : rate >= 0.95f ? fmt("1秒に%.0f年", rate) : fmt("1秒に%.1fか月", rate * 12);
        SetNextItemWidth(150 * K); SliderFloat("##speed", &speed, ch == CH_NATION ? 0.002f : 0.1f, 8, t.c_str(), ImGuiSliderFlags_Logarithmic);
        if (ch != CH_NATION) speed = std::fmax(speed, 0.1f);
    }
    if (IsItemClicked(ImGuiMouseButton_Right)) speed = 1;
    SameLine(0, 16 * K); Checkbox("連続再生", &chain); tip("章の終わりで止まらず、次の章へ進む");
    SameLine(0, 16 * K); Checkbox("自動回転", &turning);
    if (ch == CH_NATION) {
        PushItemFlag(ImGuiItemFlags_ButtonRepeat, true);
        SameLine(0, 16 * K); if (Button("−10年")) seek((int)pos[ch] - 10);
        SameLine(0, 4 * K); if (Button("−1年")) seek((int)pos[ch] - 1);
        if (this->S.months) { SameLine(0, 4 * K); if (Button("−1月")) seekMonth(month(now()) - 1); SameLine(0, 4 * K); if (Button("+1月")) seekMonth(month(now()) + 1); }
        SameLine(0, 4 * K); if (Button("+1年")) seek((int)pos[ch] + 1);
        SameLine(0, 4 * K); if (Button("+10年")) seek((int)pos[ch] + 10);
        PopItemFlag();
        SameLine(0, 16 * K); Checkbox("イベント", &look.marks);
        if (this->S.hosts) { SameLine(0, 10 * K); Checkbox("軍", &look.army); tip("大きな戦争（両国が約12万km²以上、大きいほうが約37万km²以上）の軍と会戦。進んだ道の赤は攻めた側、青は守った側。駒の先は、進む方向か、近くの敵のほうを向く。大きさは、兵3千、1万、3万、10万人を境に5段階"); }
        if (this->S.heldRows) { SameLine(0, 10 * K); Checkbox("占領", &look.held); tip("戦争の途中で占領されている土地を、占領した国の色に寄せる"); }
        SameLine(0, 10 * K); Checkbox("選択国を強調", &look.focus); tip("選んだ国だけを目立たせ、ほかの国の色を薄くする");
        SameLine(0, 10 * K); if (pill("検索", finding)) finding = !finding;
    }
    if (ch == CH_EARTH) {
        SameLine(0, 16 * K); Checkbox("自動追尾", &tour); tip("再生中、大陸の分裂や衝突の場所へ視点を移動");
        SameLine(0, 16 * K); Checkbox("グラフ・イベント", &this->charts);
        if (E.running() && !P.done) { SameLine(0, 16 * K); if (Button("最新へ")) { pos[ch] = (float)last(ch); playing = true; } }
    }
    Dummy({1, 5 * K});
    timeline(*this);
    End();

    // 左の欄
    if (ch != CH_BIRTH) {
        SetNextWindowSizeConstraints({side, 0}, {side, S.y - top - bh - 20 * K});
        SetNextWindowPos({10 * K, top + 10 * K});
        Begin("layers", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);
        TextColored(SUB, "表示レイヤー");
        for (int l : layersOf(ch)) if (Selectable(LAYER_NAME[l], layerOf[ch] == l)) layerOf[ch] = l;
        Separator();
        PushTextWrapPos(side - 12 * K);
        legend(*this, layerOf[ch]);
        PopTextWrapPos();
        End();
    }
    // 右の欄
    panel("right", S.x - right - 10 * K, top + 10 * K, right, S.y - top - bh - 20 * K);
    if (wantMovie) { PushFont(bold, 18); TextUnformatted("動画書き出し"); PopFont(); Spacing(); movieForm(*this); }
    else if (BeginTabBar("tabs")) {
        const bool past = ch == CH_NATION && this->S.ready;
        if (past || (ch == CH_NOW && this->S.ready)) { if (BeginTabItem("国家", nullptr, showState ? ImGuiTabItemFlags_SetSelected : 0)) { statePanel(); EndTabItem(); } }
        showState = false;
        if (past && BeginTabItem("年表", nullptr, tab == 1 ? ImGuiTabItemFlags_SetSelected : 0)) { chronicle(); EndTabItem(); }
        if (BeginTabItem("データ", nullptr, tab == 2 ? ImGuiTabItemFlags_SetSelected : 0)) { if (past) worldPanel(); else factPanel(*this);  EndTabItem(); }
        if (BeginTabItem("表示設定")) { BeginChild("l"); lookPanel(*this); EndChild(); EndTabItem(); }
        EndTabBar();
    }
    End();
    if (ch == CH_NATION && this->S.ready) { warWindow(); battleWindow(); findWindow(); }
    // カーソルの場所
    if (!GetIO().WantCaptureMouse && ch != CH_BIRTH) {
        V3 d; ImVec2 m = GetIO().MousePos;
        if (pick(m.x, m.y, (int)S.x, (int)S.y, view, now(), d)) {
            auto r = place(d, now());
            float lh = 19 * K, w = 250 * K;
            for (auto& x : r) w = std::fmax(w, font->CalcTextSizeA(14 * K, FLT_MAX, 0, x.second.c_str()).x + 96 * K);
            float h = r.size() * lh + 12 * K, px = S.x - right - 22 * K - w, py = S.y - bh - 12 * K - h;
            bg->AddRectFilled({px, py}, {px + w, py + h}, IM_COL32(8, 12, 20, 175), 6 * K);
            for (size_t i = 0; i < r.size(); i++) {
                bg->AddText(font, 14 * K, {px + 10 * K, py + 6 * K + i * lh}, IM_COL32(150, 168, 195, 255), r[i].first.c_str());
                bg->AddText(font, 14 * K, {px + 84 * K, py + 6 * K + i * lh}, IM_COL32(232, 238, 246, 255), r[i].second.c_str());
            }
        }
    }
}
