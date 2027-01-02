// 惑星の地図のアプリ。ウィンドウ、操作、起動のしかた
#include "app.h"
#include "../../native/world/engine.h"
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <imm.h>
#include <algorithm>
#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace atlas {
static App* A;
static bool full = false;
static WINDOWPLACEMENT placed{sizeof placed};

static void fullscreen(HWND h) {
    DWORD st = GetWindowLongW(h, GWL_STYLE);
    full = !full;
    if (full) {
        MONITORINFO m{sizeof m};
        GetWindowPlacement(h, &placed);
        GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &m);
        SetWindowLongW(h, GWL_STYLE, st & ~WS_OVERLAPPEDWINDOW);
        SetWindowPos(h, HWND_TOP, m.rcMonitor.left, m.rcMonitor.top, m.rcMonitor.right - m.rcMonitor.left, m.rcMonitor.bottom - m.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    } else {
        SetWindowLongW(h, GWL_STYLE, st | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(h, &placed);
        SetWindowPos(h, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
}
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (ImGui::GetCurrentContext() && ImGui_ImplWin32_WndProcHandler(h, m, w, l)) return 1;
    switch (m) {
    case WM_SIZE: if (A && A->R.device() && w != SIZE_MINIMIZED) A->R.resize(LOWORD(l), HIWORD(l)); return 0;
    case WM_DPICHANGED: { auto* r = (RECT*)l; SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE); return 0; }
    case WM_GETMINMAXINFO: ((MINMAXINFO*)l)->ptMinTrackSize = {960, 600}; return 0;
    case WM_DROPFILES: { wchar_t p[1024]; if (DragQueryFileW((HDROP)w, 0, p, 1024) && A) A->open(p); DragFinish((HDROP)w); return 0; }
    case WM_CLOSE:
        if (A && A->E.running() && !A->P.done && MessageBoxW(h, L"計算中です。終了すると計算は中止され、再開できません。\n終了しますか？", L"惑星シミュレーター", MB_OKCANCEL | MB_ICONQUESTION) != IDOK) return 0;
        DestroyWindow(h); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

// 文字を入力している間だけ、日本語入力を使えるようにする。オンのままだと、HやMなどのキーが変換に取られて届かない
static void ime(HWND h, bool on) {
    static bool now = true;
    if (on != now) { ImmAssociateContextEx(h, nullptr, on ? IACE_DEFAULT : 0); now = on; }
}

static void style(App& a, float k) {
    ImGui::GetStyle() = ImGuiStyle();
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 8; s.FrameRounding = 5; s.GrabRounding = 5; s.ChildRounding = 5; s.PopupRounding = 6; s.ScrollbarRounding = 6; s.TabRounding = 5;
    s.WindowBorderSize = 0; s.FramePadding = {9, 5}; s.ItemSpacing = {8, 6}; s.WindowPadding = {12, 10}; s.GrabMinSize = 11; s.ScrollbarSize = 11;
    auto c = [&](int i, int r, int g, int b, float al) { s.Colors[i] = {r / 255.0f, g / 255.0f, b / 255.0f, al}; };
    c(ImGuiCol_WindowBg, 10, 14, 23, 0.80f); c(ImGuiCol_ChildBg, 0, 0, 0, 0); c(ImGuiCol_PopupBg, 16, 22, 34, 0.97f); c(ImGuiCol_Text, 228, 234, 243, 1);
    c(ImGuiCol_FrameBg, 40, 51, 74, 0.75f); c(ImGuiCol_FrameBgHovered, 54, 68, 98, 0.9f); c(ImGuiCol_FrameBgActive, 62, 80, 116, 1);
    c(ImGuiCol_Button, 42, 54, 80, 0.85f); c(ImGuiCol_ButtonHovered, 60, 78, 114, 1); c(ImGuiCol_ButtonActive, 52, 104, 182, 1);
    c(ImGuiCol_Header, 48, 84, 140, 0.75f); c(ImGuiCol_HeaderHovered, 60, 78, 114, 0.9f); c(ImGuiCol_HeaderActive, 52, 104, 182, 1);
    c(ImGuiCol_SliderGrab, 72, 122, 200, 1); c(ImGuiCol_SliderGrabActive, 150, 194, 250, 1); c(ImGuiCol_CheckMark, 130, 184, 250, 1); c(ImGuiCol_PlotHistogram, 52, 112, 196, 1);
    c(ImGuiCol_Separator, 80, 98, 130, 0.45f); c(ImGuiCol_Tab, 34, 44, 66, 0.8f); c(ImGuiCol_TabHovered, 60, 78, 114, 1); c(ImGuiCol_TabSelected, 52, 90, 150, 1); c(ImGuiCol_TitleBgActive, 24, 34, 54, 1); c(ImGuiCol_TitleBg, 24, 34, 54, 1);
    s.ScaleAllSizes(k);
    s.FontSizeBase = 16; s.FontScaleDpi = k;
    a.scale = k;
}
static void fonts(App& a, const std::string& font, const std::string& bold) {       // font と bold は、代わりに使う書体のファイル（空なら Windows の書体）
    auto& f = *ImGui::GetIO().Fonts;
    wchar_t w[MAX_PATH]; GetWindowsDirectoryW(w, MAX_PATH);
    std::string dir = narrow(w) + "\\Fonts\\";
    auto exists = [](const std::string& p) { return GetFileAttributesW(wide(p).c_str()) != INVALID_FILE_ATTRIBUTES; };
    auto add = [&](const std::string& own, std::initializer_list<const char*> names) {
        ImFont* r = own.empty() || !exists(own) ? nullptr : f.AddFontFromFileTTF(own.c_str(), 16);
        for (auto n : names) if (!r && exists(dir + n)) r = f.AddFontFromFileTTF((dir + n).c_str(), 16);
        if (!r) r = f.AddFontDefault();
        ImFontConfig c; c.MergeMode = true;
        if (exists(dir + "seguisym.ttf")) f.AddFontFromFileTTF((dir + "seguisym.ttf").c_str(), 16, &c);
        return r;
    };
    a.font = add(font, {"YuGothM.ttc", "meiryo.ttc", "msgothic.ttc"});
    a.bold = add(bold.empty() ? font : bold, {"YuGothB.ttc", "meiryob.ttc", "msgothic.ttc"});
}

// マウスとキーで視点を動かす
static void control(App& a, HWND h, float dt) {
    ImGuiIO& io = ImGui::GetIO();
    Camera& g = a.goal;
    ime(h, io.WantTextInput);
    if (!io.WantTextInput) {
        if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) a.playing = !a.playing;
        if (ImGui::IsKeyPressed(ImGuiKey_H, false)) a.panels = !a.panels;
        if (ImGui::IsKeyPressed(ImGuiKey_F11, false)) fullscreen(h);
        if (ImGui::IsKeyPressed(ImGuiKey_M, false)) { a.look.map = !a.look.map; g.pitch = g.heading = 0; g.dist = a.look.map ? 6 : 2.7f; }
        if (ImGui::IsKeyPressed(ImGuiKey_L, false)) a.look.star = !a.look.star;
        if (ImGui::IsKeyPressed(ImGuiKey_Home, false)) { g.pitch = g.heading = 0; g.dist = a.look.map ? 6 : 2.7f; }
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && full) fullscreen(h);
        float v = std::fmin(g.dist, 2.5f) * 30 * dt;
        if (ImGui::IsKeyDown(ImGuiKey_LeftArrow)) g.lon -= v; if (ImGui::IsKeyDown(ImGuiKey_RightArrow)) g.lon += v;
        if (ImGui::IsKeyDown(ImGuiKey_UpArrow)) g.lat += v; if (ImGui::IsKeyDown(ImGuiKey_DownArrow)) g.lat -= v;
    }
    if (io.WantCaptureMouse) return;
    if (io.MouseWheel || ImGui::IsMouseDown(0) || ImGui::IsMouseDown(1)) a.touched = nowSec();
    float px = 2 * std::tan(0.3f) / io.DisplaySize.y;                          // 1画素の角度
    if (ImGui::IsMouseDragging(0, 1)) {
        float k = std::fmin(g.dist * px, 0.006f) * 180 / PI, c = std::cos(a.cam.heading * PI / 180), s = std::sin(a.cam.heading * PI / 180), y = 1 / std::fmax(std::cos(a.cam.pitch * PI / 180), 0.25f);
        float dx = -io.MouseDelta.x * k, dy = io.MouseDelta.y * k * y;
        float e = dx * c + dy * s, n = dy * c - dx * s;
        g.lon += e / (a.look.map ? 1 : std::fmax(std::cos(g.lat * PI / 180), 0.12f)); g.lat += n;
        a.cam.lon = g.lon; a.cam.lat = clampf(g.lat, -89.5f, 89.5f);
    }
    if (ImGui::IsMouseDragging(1, 1)) { g.pitch -= io.MouseDelta.y * 0.25f; g.heading += io.MouseDelta.x * 0.25f; }
    if (ImGui::IsMouseReleased(0) && io.MouseDragMaxDistanceSqr[0] < 16 && a.S.ready && (a.ch == CH_NATION || (a.ch == CH_NOW && a.layerOf[CH_NOW] == COUNTRY))) {      // 押した場所の国を選ぶ
        V3 d;
        bool hit = false;
        for (auto& q : a.hot) if (std::hypot(q.x - io.MousePos.x, q.y - io.MousePos.y) < q.r) { const auto keep = a.goal; a.openBattle(q.battle); a.goal = keep; hit = true; break; }      // 会戦の印
        if (!hit && a.pick(io.MousePos.x, io.MousePos.y, (int)io.DisplaySize.x, (int)io.DisplaySize.y, a.view, a.now(), d)) { a.spotAt = d; a.hasSpot = true; a.select(a.stateAt(d, a.now()), false); }
    }
    if (io.MouseWheel) g.dist *= std::pow(0.86f, io.MouseWheel);
    if (ImGui::IsMouseDoubleClicked(0)) {
        V3 d;
        if (a.pick(io.MousePos.x, io.MousePos.y, (int)io.DisplaySize.x, (int)io.DisplaySize.y, a.view, a.now(), d)) { g.lon = std::atan2(d.y, d.x) * 180 / PI; g.lat = std::asin(d.z) * 180 / PI; g.dist *= 0.5f; }
    }
}

}  // namespace atlas
using namespace atlas;

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int show) {
    int argc = 0; LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argc > 1 && !wcscmp(argv[1], L"--generate")) return generate(argc - 2, argv + 2);          // 画面を出さず、計算だけをする
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    // 引数。何もなければ、ふつうに起動する。--shot などは試験と自動化のため
    std::map<std::wstring, std::wstring> opt; std::wstring file;
    for (int i = 1; i < argc; i++) {
        std::wstring s = argv[i];
        if (s.rfind(L"--", 0) == 0) { size_t e = s.find(L'='); opt[s.substr(2, e == std::wstring::npos ? e : e - 2)] = e == std::wstring::npos ? L"1" : s.substr(e + 1); }
        else file = s;
    }
    auto num = [&](const wchar_t* k, float d) { auto i = opt.find(k); return i == opt.end() ? d : (float)_wtof(i->second.c_str()); };
    const bool batch = opt.count(L"shot") || opt.count(L"movie") || opt.count(L"bench") || opt.count(L"at") || opt.count(L"sheet");
    int W = 1600, H = 960;
    if (opt.count(L"size")) swscanf_s(opt[L"size"].c_str(), L"%dx%d", &W, &H);
    WNDCLASSEXW wc{sizeof wc, CS_HREDRAW | CS_VREDRAW, proc, 0, 0, inst, LoadIconW(inst, MAKEINTRESOURCEW(1)), LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, L"PlanetAtlas", nullptr};
    RegisterClassExW(&wc);
    HWND h = CreateWindowExW(0, wc.lpszClassName, L"惑星シミュレーター " APP_VERSION, batch ? WS_POPUP : WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, W, H, nullptr, nullptr, inst, nullptr);
    App a;
    std::string err;
    RECT r; GetClientRect(h, &r);
    if (!a.R.init(h, r.right, r.bottom, err)) { MessageBoxW(nullptr, wide(err).c_str(), L"惑星シミュレーター", MB_ICONERROR); return 1; }
    BOOL dark = TRUE; DwmSetWindowAttribute(h, 20, &dark, sizeof dark);
    A = &a;
    a.outDir = Engine::self();                                          // planet.exe と同じフォルダーの out。開発中（app\build の中）は、リポジトリの out
    a.outDir.resize(a.outDir.find_last_of(L'\\'));
    if (GetFileAttributesW((a.outDir + L"\\..\\version.rc.in").c_str()) != INVALID_FILE_ATTRIBUTES) a.outDir += L"\\..\\..";
    a.outDir += L"\\out";
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    fonts(a, narrow(opt[L"font"]), narrow(opt[L"bold"]));
    style(a, batch ? num(L"scale", 1) : GetDpiForWindow(h) / 96.0f);
    ImGui_ImplWin32_Init(h);
    ImGui_ImplDX11_Init(a.R.device(), a.R.context());
    a.paint = [&](ImDrawList* d, Canvas& c) {
        ImDrawData dd;
        dd.Valid = true; dd.DisplaySize = {(float)c.w, (float)c.h}; dd.FramebufferScale = {1, 1}; dd.Textures = &ImGui::GetIO().Fonts->TexList;      // 途中で作り直された文字の絵も、すぐGPUへ送る
        dd.AddDrawList(d);
        a.R.context()->OMSetRenderTargets(1, c.out.rtv.GetAddressOf(), nullptr);
        ImGui_ImplDX11_RenderDrawData(&dd);
    };
    auto frame = [&] { ImGui_ImplDX11_NewFrame(); ImGui_ImplWin32_NewFrame(); if (batch) ImGui::GetIO().DisplaySize = {(float)a.R.screen.w, (float)a.R.screen.h}; ImGui::NewFrame(); };
    auto finish = [&](int every) {                                              // every: 何回目の垂直同期で画面に出すか。0 は待たない
        ImGui::Render();
        a.R.context()->OMSetRenderTargets(1, a.R.screen.out.rtv.GetAddressOf(), nullptr);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        if (!batch) a.R.present(every);
    };
    int code = 0;

    if (batch) {
        AttachConsole(ATTACH_PARENT_PROCESS); FILE* f; freopen_s(&f, "CONOUT$", "w", stdout);
        FILE* log = nullptr;
        if (opt.count(L"log")) _wfopen_s(&log, opt[L"log"].c_str(), L"w");
        auto tell = [&](const std::string& s) { if (log) { fputs((s + "\n").c_str(), log); fflush(log); } };
        if (!file.empty()) {
            a.open(file);
            while (!a.P.settled()) Sleep(5);
            a.update(0); a.update(0);
        }
        a.charts = opt.count(L"charts") > 0;
        static const wchar_t* names[CH_COUNT] = {L"earth", L"ice", L"people", L"nation", L"now", L"birth"};
        auto chapter = [&](const std::wstring& s) { for (int i = 0; i < CH_COUNT; i++) if (s == names[i]) return i; return (int)CH_NOW; };
        a.ch = opt.count(L"ch") ? chapter(opt[L"ch"]) : CH_NOW;
        a.layerOf[a.ch] = (int)num(L"layer", (float)a.layerOf[a.ch]);
        if (a.ch == CH_EARTH && opt.count(L"t")) a.pos[a.ch] = a.frameAt(num(L"t", 0)); else a.pos[a.ch] = num(L"pos", 0);
        Look& l = a.look;
        l.exag = num(L"exag", l.exag); l.exagNation = num(L"exag", l.exagNation); l.detail = num(L"detail", l.detail); l.contrast = num(L"contrast", l.contrast); l.clear = num(L"clear", l.clear); l.sea = num(L"sea", 0);
        l.air = num(L"air", l.air); l.thick = num(L"thick", l.thick); l.hour = num(L"hour", l.hour); l.season = num(L"season", 0); l.kelvin = num(L"kelvin", l.kelvin); l.starSize = num(L"starsize", l.starSize); l.exposure = num(L"exposure", 1);
        l.glare = num(L"glare", l.glare); l.bloom = num(L"bloom", l.bloom);
        l.map = num(L"map", 0) > 0; l.star = num(L"star", 0) > 0; l.grid = num(L"grid", 0) > 0; l.drain = num(L"drain", 0) > 0; l.plateLine = num(L"plateline", 0) > 0; l.path = num(L"path", 0) > 0; l.names = num(L"names", 1) > 0;
        a.cam = {num(L"lon", 0), num(L"lat", 18), num(L"dist", l.map ? 6 : 2.7f), num(L"pitch", 0), num(L"heading", 0)};
        a.goal = a.cam; a.time = num(L"time", 20); a.playing = false;
        a.wantMovie = num(L"moviepanel", 0) > 0;
        if (int u = (int)num(L"state", 0)) a.select(u, num(L"fly", 0) > 0), a.cam = a.goal;
        a.tab = (int)num(L"tab", -1);
        if (opt.count(L"month")) a.pos[a.ch] = num(L"month", 0) / 12;
        if (opt.count(L"battle")) { const auto c = a.cam; a.openBattle((int)num(L"battle", 0)); a.battleAt = num(L"stage", 0); if (opt.count(L"lon")) a.goal = c; a.cam = a.goal; }
        if (opt.count(L"war")) { const auto c = a.cam; a.openWar((int)num(L"war", 0)); if (opt.count(L"pos")) a.pos[CH_NATION] = num(L"pos", 0); if (opt.count(L"lon")) a.goal = c; a.cam = a.goal; }
        l.focus = num(L"focus", 0) > 0; l.held = num(L"held", 1) > 0; l.army = num(L"army", 1) > 0; l.roads = num(L"roads", 1) > 0; a.finding = num(L"find", 0) > 0;
        if (opt.count(L"place")) { a.spotAt = fromLonLat(a.cam.lon, a.cam.lat); a.hasSpot = true; }
        if (opt.count(L"export")) { tell(narrow(a.exportState((int)num(L"export", 1)))); tell(narrow(a.exportNames())); }
        if (opt.count(L"bench")) {
            a.update(0.001f);
            int n = (int)num(L"n", 200); double t0 = 0;
            for (int i = -20; i < n; i++) {
                if (i == 0) t0 = nowSec();
                a.time += 0.0166f; a.cam.lon += 0.2f;
                if (a.ch == CH_EARTH) a.pos[a.ch] += 0.1f;
                if (a.ch == CH_BIRTH) a.pos[a.ch] = std::fmin(a.pos[a.ch] + 0.0003f, 1);
                a.compose(a.now(), a.view, a.R.screen.w, a.R.screen.h, true, a.scale); a.R.draw(a.view, a.R.screen);
                frame(); a.ui(); finish(0); a.R.present(0);
            }
            tell(fmt("%.2f ms/frame, %d patches, %d rivers, %s", (nowSec() - t0) * 1000 / n, a.R.patches, a.R.riverCount, a.R.gpuName.c_str()));
        }
        if (opt.count(L"shot")) {
            const bool ui = num(L"ui", 0) > 0;
            float q[4]; const bool drag = opt.count(L"drag") && swscanf_s(opt[L"drag"].c_str(), L"%f,%f,%f,%f", q, q + 1, q + 2, q + 3) == 4;      // 試験用: 押して、なぞって、離す
            const bool press = num(L"press", 1) > 0; a.panels = num(L"panels", 1) > 0;                    // 試験用: 押さずに動かすだけ、部品を隠して始める
            double t0 = nowSec();
            for (int i = 0; i < (drag ? 9 : ui ? 4 : 1); i++) {
                if (drag) {
                    auto& io = ImGui::GetIO();
                    io.AddMousePosEvent(q[i < 4 ? 0 : 2], q[i < 4 ? 1 : 3]);
                    if (press && i == 3) io.AddMouseButtonEvent(0, true); if (press && i == 6) io.AddMouseButtonEvent(0, false);
                    a.time += num(L"step", 0);
                    tell(fmt("%d: ch %d pos %.3f %s", i, a.ch, a.pos[a.ch], a.playing ? "playing" : "stopped"));
                }
                bool ok = file.empty() || a.compose(a.now(), a.view, a.R.screen.w, a.R.screen.h, true, a.scale);
                if (file.empty()) { Shot s = a.now(); s.ch = CH_BIRTH; s.pos = 0.4f; a.compose(s, a.view, a.R.screen.w, a.R.screen.h, true, a.scale); }
                if (!ok) { tell("no data"); code = 2; }
                a.R.draw(a.view, a.R.screen);
                tell(fmt("draw %.0f ms, %d patches, %d rivers", (nowSec() - t0) * 1000, a.R.patches, a.R.riverCount)); t0 = nowSec();
                frame();
                if (ui) { if (i == 0) a.wantNew = num(L"new", 0) > 0; a.ui(); }
                else {
                    ImDrawList* d = ImGui::GetBackgroundDrawList();
                    a.overlay(d, a.now(), a.view, a.R.screen.w, a.R.screen.h, a.scale, false);
                }
                finish(0);
            }
            if (!a.R.capture(a.R.screen, opt[L"shot"])) code = 3;
        }
        if (opt.count(L"scene") && !a.loadScene(opt[L"scene"])) { tell("台本を読めません"); if (log) fclose(log); return 5; }
        if (a.scene && opt.count(L"sheet")) {                                   // 台本の全部の場面を、小さな絵の一覧にする。--sheet=一覧.png --size=480x270 --cols=5
            a.base = a.now(); a.R.prepare(a.R.film, W, H, true);
            ImGui_ImplDX11_NewFrame(); ImGui_ImplWin32_NewFrame();
            if (!a.sceneSheet(opt[L"sheet"], W, H, std::max((int)num(L"cols", 5), 1))) code = 3;
        }
        if (a.scene && opt.count(L"at")) {                                      // 台本の、書いた秒の絵だけを PNG にする。--at=3,12.5 --shots=フォルダー
            a.base = a.now(); a.R.prepare(a.R.film, W, H, true);
            std::wstring s = opt[L"at"];
            for (size_t i = 0; i < s.size();) {
                size_t e = std::min(s.find(L',', i), s.size()); std::wstring one = s.substr(i, e - i); i = e + 1;
                frame(); a.drawScene((float)_wtof(one.c_str()), W, H); ImGui::EndFrame();
                if (!a.R.capture(a.R.film, opt[L"shots"] + L"\\" + one + L".png")) code = 3;
            }
        }
        if (opt.count(L"movie")) {
            MoviePlan p; p.path = opt[L"movie"]; p.w = W & ~1; p.h = H & ~1; p.fps = (int)num(L"fps", 30); p.quality = (int)num(L"quality", 1); p.turn = num(L"turn", 4); p.text = num(L"text", 0) > 0;
            for (auto& q : p.part) { q.sec = num(names[q.ch], 0); q.on = q.sec > 0; }
            if (a.scene) { a.sceneFrom = num(L"from", 0); p.sceneSec = num(L"to", a.sceneEnd()) - a.sceneFrom; }
            if (!a.startMovie(p, err)) { tell(err); code = 4; }
            while (a.filming) { frame(); a.stepMovie(500); ImGui::EndFrame(); tell(fmt("%d / %d", a.filmAt, a.filmCount)); }
            tell(a.message);
        }
        if (log) fclose(log);
    } else {
        DragAcceptFiles(h, TRUE);
        ShowWindow(h, show == SW_SHOWNORMAL ? SW_SHOWMAXIMIZED : show);
        if (!file.empty()) a.open(file);
        a.cam.dist = 6;
        if (opt.count(L"create")) {                                             // 試験用: 設定画面を通さずに計算を始める
            NewPlanet n;
            snprintf(n.name, sizeof n.name, "%s", narrow(opt[L"create"]).c_str());
            if (opt.count(L"seed")) snprintf(n.seed, sizeof n.seed, "%s", narrow(opt[L"seed"]).c_str());
            n.total = num(L"total", n.total); n.quality = (int)num(L"quality", 1); n.plates = (int)num(L"plates", (float)n.plates); n.tilt = num(L"tilt", n.tilt); n.water = num(L"water", n.water);
            a.create(n);
        }
        double snapAt = nowSec(), snapEvery = num(L"snap", 0); int snaps = 0;    // 試験用: 画面を数秒ごとに out/snap へ残す
        a.speed = num(L"speed", 1);
        double before = nowSec();
        float idle = 0.36f;
        // 描く回数。変わらない画面を描き続けると、GPU がいつも全力になる。操作や動きがあるときだけ速く描く
        double drawn = 0, woke = nowSec(); int version = -1; POINT mouse{}; bool calm = false;
        auto pace = [&](double t) {
            if (a.filming || t - woke < 0.6) return 1 / 75.0;                    // 60Hz のモニターでは、垂直同期がそのまま効く
            if (a.P.path.empty()) return GetForegroundWindow() == h ? 1 / 30.0 : 0.25;
            if (a.gliding() && !a.turning) return a.E.running() || GetForegroundWindow() != h ? 1 / 30.0 : 1 / 75.0;      // 計算中は、GPU を計算に回す
            return a.moving() ? 1 / 30.0 : 0.25;                                 // 再生や自転は、毎秒30回で足りる
        };
        int every = 1; double asked = -9, step = 1 / 30.0;                       // 毎秒30回のときに、何回目の垂直同期で出すか。間隔がそろい、動きがなめらかになる
        auto beat = [&](double t) {
            if (t - asked > 2) {
                asked = t; MONITORINFOEXW mi; mi.cbSize = sizeof mi; DEVMODEW dm{}; dm.dmSize = sizeof dm;
                const bool ok = GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi) && EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm);
                const double hz = ok && dm.dmDisplayFrequency > 1 ? dm.dmDisplayFrequency : 60;
                every = std::min(std::max((int)std::lround(hz / 30), 1), 4); step = (every - 0.5) / hz;
            }
            return step;                                                         // 残りの半回ぶんは、画面に出すときの垂直同期で待つ
        };
        for (bool run = true; run;) {
            MSG m;
            while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&m); DispatchMessageW(&m);
                if (m.message == WM_QUIT) run = false;
                if (m.message != WM_MOUSEMOVE && m.message != WM_NCMOUSEMOVE) { if (m.message != WM_TIMER) woke = nowSec(); }
                else if (m.pt.x != mouse.x || m.pt.y != mouse.y) { mouse = m.pt; woke = nowSec(); }      // 動いていなくても届くことがある
            }
            if (!run) break;
            if (IsIconic(h)) { Sleep(50); a.P.pump(); before = nowSec(); if (!a.filming) continue; }
            RECT size; GetClientRect(h, &size);
            if (size.right != a.R.screen.w || size.bottom != a.R.screen.h) woke = nowSec();
            double gap = pace(nowSec()); const bool slow = gap > 0.03 && gap < 0.04;
            if (slow) gap = beat(nowSec());
            if (const double left = drawn + gap - nowSec(); left > 0.0005) { MsgWaitForMultipleObjectsEx(0, nullptr, (DWORD)std::ceil(left * 1000), QS_ALLINPUT, MWMO_INPUTAVAILABLE); continue; }
            drawn = nowSec();
            float k = GetDpiForWindow(h) / 96.0f;
            if (std::fabs(k - a.scale) > 0.01f) style(a, k);
            double t = nowSec(); const float real = (float)std::fmin(t - before, 0.5), dt = calm ? std::fmin(real, 1 / 60.0f) : std::fmin(real, 0.1f); before = t;      // 止めていたぶんを、一度に動かさない
            a.update(dt);
            if (calm) { a.time += real - dt; a.still += real; }
            if (a.P.version != version) { version = a.P.version; woke = t; }     // 計算や読み込みが進んだ
            Canvas& c = a.R.screen;
            Shot s = a.now();
            if (a.P.path.empty()) { idle += dt * 0.002f; if (idle > 0.56f) idle = 0.36f; s.ch = CH_BIRTH; s.pos = idle; a.goal.lon += dt * 2; }       // はじめの画面のうしろ
            if (!a.filming) { if (!a.compose(s, a.view, c.w, c.h, false, a.scale) && !a.P.path.empty()) woke = t; a.R.draw(a.view, c); }      // 絵の用意が済むまでは待つ
            else { float z[4] = {0.01f, 0.014f, 0.022f, 1}; a.R.context()->ClearRenderTargetView(c.out.rtv.Get(), z); }
            frame();
            if (a.filming) a.stepMovie(60); else control(a, h, dt);
            a.ui();
            if (snapEvery > 0 && t > snapAt + snapEvery) {
                snapAt = t; CreateDirectoryW((a.outDir + L"\\snap").c_str(), nullptr);
                ImGui::Render(); a.R.context()->OMSetRenderTargets(1, c.out.rtv.GetAddressOf(), nullptr); ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
                a.R.capture(c, a.outDir + L"\\snap\\" + std::to_wstring(snaps++) + L".png"); a.R.present(true);
                if (snaps >= num(L"snaps", 1e9f)) break;
                continue;
            }
            finish(slow ? every : 1);
            calm = pace(nowSec()) > 0.2;
        }
    }
    a.closePlanet();
    ImGui_ImplDX11_Shutdown(); ImGui_ImplWin32_Shutdown(); ImGui::DestroyContext();
    A = nullptr;
    return code;
}
