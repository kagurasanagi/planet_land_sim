#include "app.h"
#include <windows.h>
#include <algorithm>
#include <cstdarg>
#include "imgui.h"

const char* CHAPTER_NAME[CH_COUNT] = {"地殻変動", "氷期", "人類拡散", "国家変遷", "生成結果", "惑星形成"};
const int CHAPTER_ORDER[CH_COUNT] = {CH_BIRTH, CH_EARTH, CH_ICE, CH_PEOPLE, CH_NATION, CH_NOW};
const char* LAYER_NAME[LAYER_COUNT] = {"地表", "標高", "プレート", "海底年齢", "地殻厚", "大陸の起源", "マントル", "植生", "国家", "言語", "人口密度", "気温", "降水量", "到達時期", "民族・言語", "政体", "宗教", "主従と連合", "守備の兵"};
const char* BIOME_NAME[19] = {"海", "熱帯雨林", "熱帯季節林", "サバンナ・熱帯乾燥林", "照葉樹林・暖温帯林", "温帯落葉樹林", "冷温帯混交林", "冷温帯針葉樹林", "タイガ", "寒冷混交林", "寒冷落葉樹林", "乾燥低木林", "暖かい草原", "冷涼な草原（ステップ）", "ツンドラ", "高温砂漠", "半砂漠", "極地砂漠", "氷床"};

std::string fmt(const char* f, ...) {
    char b[1024];
    va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a);
    return b;
}
double nowSec() {
    static LARGE_INTEGER f{}; LARGE_INTEGER t;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart / f.QuadPart;
}
std::string agoText(float my) {
    int man = (int)std::lround(my * 100);
    if (man <= 0) return "現在";
    int oku = man / 10000; man %= 10000;
    return (oku ? fmt("%d億", oku) : "") + (man ? fmt("%d万", man) : "") + "年前";
}
std::string manText(double v) {
    long long n = std::llround(v);
    if (n < 10000) return fmt("%lld", n);
    long long oku = n / 100000000, man = n % 100000000 / 10000;
    return (oku ? fmt("%lld億", oku) : "") + (man ? fmt("%lld万", man) : "");
}
const EventStyle* eventStyle(const std::string& k) {
    static const std::map<std::string, EventStyle> m = {
        {"super", {"●", 0xff3cb1e5, 9}}, {"life", {"✿", 0xff9be08c, 8}}, {"snow", {"❄", 0xffffc18f, 8}}, {"death", {"✕", 0xff5e7ff0, 7}}, {"tpw", {"↻", 0xfff5a8b3, 6}}, {"ice", {"❄", 0xffffc18f, 4}},
        {"impact", {"☄", 0xff7ad0ff, 4}}, {"nova", {"✸", 0xffffd9b0, 4}}, {"burst", {"✦", 0xffffa8d8, 4}}, {"star", {"★", 0xffb8d8ff, 1}},
        {"lip", {"✹", 0xff5e7ff0, 3}}, {"rift", {"↔", 0xff3cb1e5, 2}}, {"merge", {"▲", 0xff3cb1e5, 1}}, {"trench", {"▼", 0xff3cb1e5, 0}}};
    auto i = m.find(k);
    return i == m.end() ? nullptr : &i->second;
}

const char* LUCK_HELP = "条件で決定: 条件がそろうと必ず起きる（乱数を使わない）\n条件＋乱数: 条件で起きやすさが変わり、時期や場所は乱数\n乱数: ほぼ乱数だけで決まる\n地球の年代: 時期を計算せず、地球の化石の年代を借りている";
Cause causeOf(const Json& e) {
    if (!e["why"].s().empty()) return {e["why"].s(), (int)e["luck"].n(-1), true, e["then"].s()};
    static const std::map<std::string, Cause> m = {
        {"rift", {"大陸の下のマントルに熱がたまるほど、起きやすい。時期と割れ目の位置は乱数", 1}}, {"merge", {"大陸どうしが長く押し合い、近づく動きがほぼ止まると、縫い合わさる", 0}},
        {"trench", {"古く冷えて重くなった海底が多いほど、起きやすい。時期と場所は乱数", 1}}, {"super", {"大陸の衝突が重なると形成され、分裂が重なると終わる", 0}},
        {"lip", {"マントルの底から新しい熱い柱が上がってきたときの噴火。時期・場所・大きさは乱数", 2}}, {"tpw", {"沈んだ板とマントルの底の熱い塊の重さの釣り合いが変わり、自転の安定な軸が動く", 0}},
        {"ice", {"二酸化炭素の量、高緯度の陸の広さと高さ、太陽の明るさで決まる", 0}}, {"snow", {"氷が広がり、日光をはね返してさらに冷える悪循環で始まる。火山の二酸化炭素がたまると終わる", 0}},
        {"death", {"大陸での巨大噴火が原因。消える割合は、噴火の規模から求める", 0}}};
    auto i = m.find(e["kind"].s());
    return i == m.end() ? Cause() : i->second;
}
std::string causeText(const Cause& c) {
    static const char* N[] = {"条件で決定", "条件＋乱数", "乱数", "地球の年代"};
    return c.text.empty() ? "" : (c.luck >= 0 && c.luck < 4 ? "〔" + std::string(N[c.luck]) + "〕" : "") + c.text + (c.then.empty() ? "" : "\n影響: " + c.then);
}

// ---- 惑星を開く・作る --------------------------------------------------------
void App::closePlanet() {
    if (filming) endMovie(true);
    E.stop();
    P.close(); R.reset();
    labels.clear(); frameT.clear(); labelsReady = false; S.clear(); sel = 0; live.clear(); livePos.clear(); liveYear = -1; familyNow.clear(); lastError.clear();
    for (float& p : pos) p = 0;
    playing = follow = false;
    look.sea = 0;
    hot.clear(); battle = war = warStop = -1; battleAt = 0; hasSpot = false; compare.clear(); cast.clear(); liveHosts.clear(); tagSide.clear(); pieces.clear(); fates.clear(); liveT = -1; liveFrom = nullptr;
}
bool App::open(const std::wstring& path) {
    closePlanet();
    if (!P.open(path)) { say("読み込みに失敗しました: " + narrow(path)); return false; }
    ch = CH_BIRTH;
    playing = true;
    return true;
}
static std::string quote(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) { if (c == '"' || c == '\\') o += '\\', o += (char)c; else if (c < 32) o += ' '; else o += (char)c; }
    return o + "\"";
}
std::string NewPlanet::json() const {
    return "{\"name\":" + quote(name) + ",\"seed\":" + quote(seed) +
           fmt(",\"total\":%g,\"plates\":%d,\"continents\":%g,\"water\":%g,\"hotspots\":%d,\"erosion\":%g,\"stiff\":%g,\"star\":%g,\"tilt\":%g,\"naming\":%d,\"people\":%d,\"f\":%d,\"fine\":%d,\"every\":%d}", total, plates, continents, water, hotspots, erosion,
               stiff, star, tilt, naming, people, quality ? 256 : 128, quality ? 1024 : 512, quality ? 4 : 2);
}
// 国の歴史と名前に約4分、氷期と細かい地形などに残りがかかる。国のマスは画質によらず同じなので、どちらにも同じだけ入る
float NewPlanet::minutes() const { return quality ? 7 + (total + 150) * 0.85f / 60 : 5 + (total + 150) * 0.55f / 60; }
bool App::create(const NewPlanet& n) {
    if (root.empty()) { say("計算プログラムが見つかりません（planet フォルダーが必要）", 8); return false; }
    std::string base = n.name[0] ? n.name : "惑星";
    if (n.seed[0]) base += std::string("-") + n.seed;
    std::wstring w = wide(base), p;
    for (wchar_t& c : w) if (c < 32 || wcschr(L"\\/:*?\"<>|.", c)) c = L'_';
    CreateDirectoryW(outDir.c_str(), nullptr);
    for (int i = 1; i < 1000; i++) {
        p = outDir + L"\\" + w + (i > 1 ? L"-" + std::to_wstring(i) : L"") + L".planet";
        if (GetFileAttributesW(p.c_str()) == INVALID_FILE_ATTRIBUTES) break;
    }
    closePlanet();
    HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, CREATE_NEW, 0, nullptr);      // 計算役が書き始める前から、読む側を用意しておく
    if (h == INVALID_HANDLE_VALUE) { say("ファイルを作成できません: " + narrow(p), 8); return false; }
    CloseHandle(h);
    std::string err;
    if (!E.start(root, p, n.json(), err)) { say(err, 8); return false; }
    P.open(p);
    ch = CH_BIRTH; playing = chain = true; follow = true;
    return true;
}

// ---- 章と時間 ----------------------------------------------------------------
bool App::have(int c) {
    switch (c) {
    case CH_BIRTH: return P.meta.type != Json::Null || E.running();
    case CH_EARTH: return !P.frames.empty();
    case CH_ICE: return !P.fine.empty();
    case CH_NATION: return P.world && P.realm;
    default: return P.world != nullptr;
    }
}
int App::last(int c) { return c == CH_EARTH ? std::max((int)P.frames.size() - 1, 0) : c == CH_ICE ? std::max((int)P.fine.size() - 1, 0) : c == CH_NATION ? (P.realm ? (int)P.realm->js["steps"].n() - 1 + (int)NATION_FADE : 0) : c == CH_NOW ? 0 : 1; }
float App::span(int c) { return c == CH_BIRTH ? 60 : c == CH_EARTH ? std::fmax((total() + 150) / 12, 10) : c == CH_ICE ? std::fmax(P.fine.size() * 2.5f, 1) : c == CH_PEOPLE ? 25 : c == CH_NATION ? 200 : 20; }
float App::frameAt(float t) {
    if (frameT.size() < 2) return 0;
    size_t i = std::upper_bound(frameT.begin(), frameT.end(), t) - frameT.begin();
    if (i == 0) return 0;
    if (i >= frameT.size()) return (float)frameT.size() - 1;
    return i - 1 + (t - frameT[i - 1]) / std::fmax(frameT[i] - frameT[i - 1], 1e-3f);
}
App::Wander App::wander(float pos) {
    Wander w;
    if (P.frames.empty()) return w;
    int i = (int)std::min((size_t)std::fmax(pos, 0), P.frames.size() - 1), j = i;
    auto rate = [&](int k) { return P.frames[k].js["tpw"].f(); };
    if (rate(i) <= 1) return w;
    while (j > 0 && rate(j - 1) > 1) j--;
    auto& p = P.frames[i].js["path"].arr;                                // 今の座標で見た、過去6000万年の北極の位置（300万年おき）
    int n = (int)p.size() / 2;
    w.rate = rate(i);
    w.my = frameT[i] - frameT[j] + 5;                                    // 速さは直前の500万年の平均なので、その分さかのぼる
    w.from = std::max(n - 1 - (int)std::lround(w.my / 3), 0);
    w.my = std::fmin(w.my, 60);
    if (n) w.deg = 90 - p[w.from * 2 + 1].f();
    return w;
}
float App::timeAt(float x) {
    if (frameT.empty()) return 0;
    int i = std::min(std::max((int)x, 0), (int)frameT.size() - 1), j = std::min(i + 1, (int)frameT.size() - 1);
    return mixf(frameT[i], frameT[j], clampf(x - i, 0, 1));
}
std::string App::title() { auto& n = P.meta["name"].s(); return n.empty() ? "無名の惑星" : n; }

float App::nationYear(float pos) { return P.realm ? std::fmax(P.realm->js["start"].f() - P.realm->js["dt"].f() * pos, 0) : 0; }
std::string App::iceLabel(int i) {
    std::string t = P.fine[std::min((size_t)i, P.fine.size() - 1)].js["label"].s();
    return t.rfind("いま", 0) == 0 ? "現在" + t.substr(strlen("いま")) : t;
}
std::string App::when(const Shot& s) {
    if (s.ch == CH_EARTH && !frameT.empty()) return agoText(total() - timeAt(s.pos));
    if (s.ch == CH_ICE && !P.fine.empty()) return iceLabel((int)std::lround(s.pos));
    if (s.ch == CH_NATION && S.ready && S.months && s.look.month) return S.date(month(s));
    int y = s.ch == CH_PEOPLE ? (int)(PEOPLE_FROM * (1 - s.pos) / 100) * 100 : s.ch == CH_NATION ? (int)nationYear(s.pos) : -1;
    return y > 0 ? manText(y) + "年前" : y == 0 ? "現在" : "";
}
std::string App::status() {
    if (!E.running() || P.done) return "";
    if (E.paused) return "一時停止中";
    if (ch == CH_BIRTH && P.fine.empty()) return birthText(pos[ch]);
    if (!frameT.empty() && frameT.back() < total() - 0.01f) {                      // どれも、1ステップごとに実際に計算しているもの
        static const char *a[] = {"プレートの沈み込みを計算中…", "マントルの流れを計算中…"},
                          *b[] = {"大陸の移動を計算中…", "プレートの沈み込みを計算中…", "山脈の隆起を計算中…", "川の侵食を計算中…", "海底の拡大を計算中…", "気候変動を計算中…"};
        int i = (int)(time / 5);
        return frameT.back() < 0 ? a[i % 2] : b[i % 6];
    }
    return P.note;
}

Shot App::now() {
    Shot s;
    s.ch = ch; s.pos = pos[ch]; s.layer = layerOf[ch]; s.cam = cam; s.look = look; s.time = time - still;
    s.look.fade = clampf(0.3f * NATION_FADE * speed, 0.04f, NATION_FADE);       // 再生中はおよそ0.1秒、ゆっくり送るときも半月で替わる
    return s;
}

bool App::moving() { return filming || turning || (playing && have(ch)) || (look.star && !look.lockSun) || ch == CH_BIRTH; }
bool App::gliding() {
    auto turn = [](float a) { return std::fabs(a - 360 * std::floor((a + 180) / 360)); };
    const float e = std::fmin(cam.dist, 1) * 0.002f;                        // 画素より小さい動きは、止まったとみなす
    return turn(goal.lon - cam.lon) > e || std::fabs(goal.lat - cam.lat) > e || std::fabs(goal.dist / cam.dist - 1) > 1e-4f || std::fabs(goal.pitch - cam.pitch) > 0.01f || turn(goal.heading - cam.heading) > 0.01f;
}
void App::update(float dt) {
    time += dt;
    P.pump();
    while (frameT.size() < P.frames.size()) frameT.push_back(P.frames[frameT.size()].js["t"].f());
    if (!P.error.empty() && lastError != P.error) { lastError = P.error; say(P.error, 12); }
    if (P.story && !S.ready) S.load(P);
    if (P.world && !labelsReady) buildLabels();
    if (look.star && !look.lockSun) look.sunLon = std::fmod(look.sunLon - 360 * dt / std::fmax(look.spinSec, 1), 360.0f);
    if (turning) goal.lon += 4 * dt;
    if (playing && have(ch)) {
        float& p = pos[ch];
        float end = (float)last(ch), step = dt * speed / span(ch);
        bool open = E.running() && !P.done;                                 // まだ計算の途中
        if (ch == CH_BIRTH) {
            p += step;
            if (open && P.frames.empty() && p > 0.60f) p = 0.60f;           // 大地の計算が始まるのを、冷えた地殻のところで待つ
        } else if (ch == CH_EARTH) {
            float t = timeAt(p) + step * (total() + 150);
            float q = frameAt(t);
            if (open && P.fine.empty()) q = std::fmin(q, p + std::fmax(end - p, 0) * std::fmin(dt * 0.8f, 1));   // 計算に追いついたら、なめらかに待つ
            if (tour && nowSec() - touched > 6 && nowSec() - toured > 3.5 / std::fmax(speed, 0.5f)) {
                float t0 = timeAt(p), t1 = timeAt(q); int best = 1; const Json* e = nullptr;
                for (auto& x : P.events.arr) {
                    auto* s = eventStyle(x["kind"].s()); float at = x["t"].f();
                    if (s && x["lon"] && s->rank > best && s->rank != 6 && at > t0 - 1.5f && at <= t1) { best = s->rank; e = &x; }
                }
                if (e) { goal.lon = (*e)["lon"].f(); goal.lat = clampf((*e)["lat"].f(), -55, 55); toured = nowSec(); }
            }
            p = std::fmax(q, p);
        } else p += step * std::fmax(end, 1);
        if (ch == CH_NATION && warStop >= 0 && p * 12 >= warStop) { p = warStop / 12.0f; playing = false; warStop = -1; }
        bool wait = open && ch == CH_EARTH && P.fine.empty();
        if (p >= end - (ch == CH_EARTH ? 0.001f : 0) && !wait && ch != CH_NOW) {
            p = end;
            int i = 0;
            while (CHAPTER_ORDER[i] != ch) i++;
            int next = i + 1;
            while (next < CH_COUNT && !have(CHAPTER_ORDER[next])) next++;
            if (chain && next < CH_COUNT) { ch = CHAPTER_ORDER[next]; pos[ch] = 0; }
            else if (!open) playing = false;
        }
        if (ch == CH_NOW) playing = false;
    }
    auto wrap = [](float a) { return a - 360 * std::floor((a + 180) / 360); };
    float k = 1 - std::exp(-dt * (nowSec() - toured < 3 && toured > touched ? 2.2f : 9));
    goal.lat = clampf(goal.lat, -89.5f, 89.5f);
    goal.dist = clampf(goal.dist, 0.012f, look.map ? 6.5f : 14.0f);
    goal.pitch = clampf(goal.pitch, 0, 84);
    cam.lon += wrap(goal.lon - cam.lon) * k; cam.lat += (goal.lat - cam.lat) * k;
    cam.dist *= std::pow(goal.dist / cam.dist, k); cam.pitch += (goal.pitch - cam.pitch) * k; cam.heading += wrap(goal.heading - cam.heading) * k;
    cam.lon = wrap(cam.lon); goal.lon = wrap(goal.lon);
}

// ---- 描き方を決める ------------------------------------------------------------
static void kelvinColor(float k, float* c) {
    float t = clampf(k, 1500, 20000) / 100;
    c[0] = t <= 66 ? 1 : clampf(1.292936f * std::pow(t - 60, -0.1332047f), 0, 1);
    c[1] = t <= 66 ? clampf(0.3900816f * std::log(t) - 0.6318414f, 0, 1) : clampf(1.1298909f * std::pow(t - 60, -0.0755148f), 0, 1);
    c[2] = t >= 66 ? 1 : t <= 19 ? 0 : clampf(0.5432068f * std::log(t - 10) - 1.1962541f, 0, 1);
    for (int i = 0; i < 3; i++) c[i] = std::pow(c[i], 2.2f);
    float y = 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2];
    for (int i = 0; i < 3; i++) c[i] /= std::fmax(y, 0.05f);                // 明るさはそろえ、色だけを変える
}
std::vector<Mark> App::marks(float pos) {
    std::vector<Mark> out;
    if (P.frames.empty()) return out;
    const size_t a = std::min((size_t)std::fmax(pos, 0), P.frames.size() - 1), b = std::min(a + 1, P.frames.size() - 1);
    const float s = clampf(pos - a, 0, 1), t = timeAt(pos);
    auto& m = P.frames[a].js["marks"].arr; auto& n = P.frames[b].js["marks"].arr;
    auto add = [&](int id, V3 at) {
        const Json* e = nullptr;
        if (id < (int)P.events.size() && (int)P.events[id]["id"].n(-1) == id) e = &P.events[id];
        else for (auto& x : P.events.arr) if ((int)x["id"].n(-1) == id) e = &x;
        const EventStyle* st = e ? eventStyle((*e)["kind"].s()) : nullptr;
        if (st && t >= (*e)["t"].f()) out.push_back({e, st, at, t - (*e)["t"].f()});
    };
    for (size_t i = 0; i + 2 < m.size(); i += 3) {                                      // コマの間は、2つの場所の間を進める
        V3 at = fromLonLat(m[i + 1].f(), m[i + 2].f());
        for (size_t j = 0; j + 2 < n.size(); j += 3) if (n[j].n() == m[i].n()) at = normalize(at * (1 - s) + fromLonLat(n[j + 1].f(), n[j + 2].f()) * s);
        add((int)m[i].n(), at);
    }
    for (size_t j = 0; j + 2 < n.size(); j += 3) {                                       // 次のコマまでの間に起きるもの
        bool old = false;
        for (size_t i = 0; i + 2 < m.size(); i += 3) if (n[j].n() == m[i].n()) old = true;
        if (!old) add((int)n[j].n(), fromLonLat(n[j + 1].f(), n[j + 2].f()));
    }
    return out;
}
float App::ground(V3 d, const Shot& s) {
    float h = 0;
    uint32_t c[2];
    if (s.ch == CH_EARTH) { if (R.pickHistory(d, c)) h = (int16_t)(c[0] & 0xffff) * 2.0f; }
    else if (s.ch >= CH_PEOPLE && s.ch <= CH_NOW && R.world.n) h = R.world.z[R.world.at(d, R.world.n)] * 2.0f;
    return std::fmax(h, s.look.drain ? -9000 : s.ch == CH_NOW ? s.look.sea : 0.0f) * s.look.tall(s.ch) / 6.371e6f;
}
// d のまわり reach（ラジアン）の点を、地面に固定した約10kmおきの格子で順に渡す。視点が動いても、点の場所は変わらない
template <class F> static void around(V3 d, float reach, F f) {
    const float step = 2.0f / 1024, x = std::fabs(d.x), y = std::fabs(d.y), z = std::fabs(d.z);
    const int k = x >= y && x >= z ? 0 : y >= z ? 1 : 2;
    const float c[3] = {d.x, d.y, d.z}, m = c[k] > 0 ? 1.0f : -1.0f, u = c[(k + 1) % 3] / std::fabs(c[k]), v = c[(k + 2) % 3] / std::fabs(c[k]), r = reach * 3.1f;      // 面の隅では、格子が最大3倍に延びる
    for (int j = (int)std::ceil((v - r) / step); j <= (v + r) / step; j++) for (int i = (int)std::ceil((u - r) / step); i <= (u + r) / step; i++) {
        float p[3]; p[k] = m; p[(k + 1) % 3] = i * step; p[(k + 2) % 3] = j * step;
        V3 q = normalize(V3{p[0], p[1], p[2]});
        float a = length(q - d);
        if (a < reach) f(q, a);
    }
}
// 視点の高さの基準。1地点の高さを使うと、尾根と谷を通るたびに画面が跳ねるので、見えている範囲に応じてならす
float App::level(V3 d, const Shot& s, float dist) {
    const float reach = clampf(dist * 0.45f, 0.006f, 0.05f);
    float sum = 0, w = 0;
    around(d, reach, [&](V3 q, float a) { float k = 1 - a * a / (reach * reach); k *= k; sum += k * ground(q, s); w += k; });
    return w > 0 ? sum / w : ground(d, s);
}
// 視点がこれより下がると、近くの山に入る高さ。離れた山ほど低く見積もるので、動いても跳ばない
float App::crest(V3 d, const Shot& s) {
    float h = 0;
    around(d, 0.03f, [&](V3 q, float a) { h = std::fmax(h, ground(q, s) - 1.5f * std::fmax(a - 0.002f, 0)); });
    return h;
}
bool App::compose(const Shot& s, View& v, int w, int h, bool wait, float k) {
    const Look& l = s.look;
    v = View();
    v.chapter = s.ch; v.layer = s.layer; v.time = s.time;
    bool ok = true;
    float dist = s.cam.dist;
    if (s.ch == CH_BIRTH) {
        if (s.pos > 0.4f) { if (!P.frames.empty()) R.setHistory(P, 0, wait); else if (P.world) R.setWorld(P); }
        birth = birthAt(s.pos);
        v.birth = &birth; v.layer = LIVING; v.sea = birth.sea; v.top = birth.top;
        memcpy(v.scatter, birth.scatter, sizeof v.scatter); memcpy(v.glow, birth.glow, sizeof v.glow);
        dist = (1 + dist) / birth.radius - 1;
        v.ago = 4000;
    } else if (s.ch == CH_EARTH) { ok = R.setHistory(P, s.pos, wait); v.ago = total() - timeAt(s.pos); v.dataKm = 7000 / P.meta["f"].f(256);
        for (auto& x : marks(s.pos)) {                                                  // 巨大噴火の溶岩と、衝突のクレーター
            const std::string k = (*x.e)["kind"].s(), t = (*x.e)["text"].s();
            float r = 0;
            if (k == "lip" && t.compare(0, strlen("海底"), "海底")) {                  // 広さは溶岩の量に比例させる。デカン級で半径450km
                float rate = (*x.e)["rate"].f();
                size_t at = t.find("溶岩 約");
                if (rate <= 0 && at != std::string::npos) rate = (float)atof(t.c_str() + at + strlen("溶岩 約"));      // 量の記録がない版のファイル
                r = 450 * std::sqrt(rate / 1.7f);
            } else if (k == "impact") r = (*x.e)["size"].f() / 2;
            if (r > 0 && v.scars.size() < 16 * 8) for (float q : {x.at.x, x.at.y, x.at.z, r / 6371, x.old, k == "lip" ? 0.0f : 1.0f, std::fmod((*x.e)["id"].f() * 7.31f, 50.0f), 0.0f}) v.scars.push_back(q);
        }
    }
    else if (s.ch == CH_ICE) { ok = R.setIce(P, (int)std::lround(s.pos)); v.dataKm = 9; }
    else {
        ok = R.setWorld(P);
        v.dataKm = 7.5f;
        if (s.ch == CH_NATION) {
            R.natFocus = focusNow(s); R.natHeld = l.held; R.natFade = l.fade; tread(s);
            R.setNation(P, s.pos, s.layer, &S);
            R.setPast(&S, s.pos);
            if (l.roads) R.setRoads(&S, year(s));
            if (s.layer == FOLK || s.layer == FORM || s.layer == CREED || s.layer == SPHERE || s.layer == GARRISON) v.layer = COUNTRY;               // 塗る色だけが違う
        }
        if (s.ch == CH_NATION || (s.ch == CH_NOW && s.layer == COUNTRY)) v.pick = sel;
        if (s.ch == CH_PEOPLE) v.bp = 62000 * (1 - s.pos);
        if (s.ch == CH_NOW) { v.sea = l.sea; if (S.ready && !R.rl.steps) R.setNation(P, (float)S.end, COUNTRY, &S); if (S.ready && l.roads) R.setRoads(&S, S.end); }
    }
    v.map = l.map && s.ch != CH_BIRTH;
    v.exag = v.birth ? l.exag * mixf(0.5f, 1, clampf((s.pos - 0.8f) / 0.18f, 0, 1)) : l.tall(s.ch); v.detail = l.detail; v.contrast = l.contrast; v.clear = l.clear; v.exposure = l.exposure; v.bloom = l.bloom; v.stars = l.stars; v.lights = l.lights; v.rivers = l.rivers; v.roads = l.roads;
    v.air = l.air * (v.birth ? birth.air : 1); v.thick = l.thick;
    v.flags = (l.border ? F_BORDER : 0) | (l.drain ? F_DRAIN : 0) | (l.grid ? F_GRID : 0) | (l.shadow ? F_SHADOW : 0) | (l.plateLine ? F_PLATE_LINE : 0);
    if (v.birth) v.flags = F_SHADOW;

    // カメラ
    V3 e{1, 0, 0}, n{0, 1, 0}, u{0, 0, 1}, at;
    float p = s.cam.pitch * PI / 180, a = s.cam.heading * PI / 180;
    V3 d = fromLonLat(s.cam.lon, s.cam.lat);
    float g = v.birth || dist >= 1.5f ? 0 : level(d, s, dist) * clampf(1.5f - dist, 0, 1);
    if (v.map) {
        float half = std::tan(v.fov / 2), fit = PI / 2 / half;                       // 上下の端で止める
        dist = std::fmin(dist, fit * 1.04f);
        float lim = std::fmax(PI / 2 - dist * half * 0.96f, 0);
        at = {s.cam.lon * PI / 180, clampf(s.cam.lat * PI / 180, -lim, lim), g};
    } else {
        u = d; e = normalize(V3{-d.y, d.x, 0}); n = cross(d, e);
        at = d * (1 + g);
    }
    V3 hd = n * std::cos(a) + e * std::sin(a);
    v.right = e * std::cos(a) - n * std::sin(a);
    v.fwd = hd * std::sin(p) - u * std::cos(p);
    v.up = hd * std::cos(p) + u * std::sin(p);
    v.eye = at - v.fwd * dist;
    if (!v.map && !v.birth && dist < 0.8f) {                                         // 山の中へ入らないように
        V3 q = normalize(v.eye);
        float low = 1 + crest(q, s) + 0.0015f, len = length(v.eye), soft = 0.15f * dist, gap = soft - std::fabs(len - low);
        v.eye = q * (std::fmax(len, low) + (gap > 0 ? gap * gap / (4 * soft) : 0));      // 境目でも、なめらかに持ち上げる
    }
    v.zn = std::fmax(dist * 0.03f, 0.0004f); v.zf = 60;

    // 光
    bool star = l.star || v.birth;
    float tilt = P.meta["tilt"].f(23.44f) * PI / 180, sunLat = std::asin(std::sin(tilt) * std::sin(l.season * PI / 180)) * 180 / PI, lon;
    if (l.star) lon = l.lockSun ? s.cam.lon + (12 - l.hour) * 15 : l.sunLon;
    else { float k = v.birth ? clampf((s.pos - 0.84f) / 0.16f, 0, 1) : 0; lon = s.cam.lon + mixf(62, 12, k * k * (3 - 2 * k)); sunLat = mixf(14, s.cam.lat, k); }    // 誕生の終わりは、次の章の明るさへつなぐ
    v.geoSun = fromLonLat(lon, sunLat);
    v.spin = -lon * PI / 180;
    v.bright = !star;
    kelvinColor(l.star ? l.kelvin : 5800, v.star);
    if (star) { v.starRadius = 0.00465f * l.starSize; v.glare = l.glare; }
    v.sun = v.map ? normalize({-1, 1, 1.0f}) : star ? v.geoSun : normalize(v.up * 0.30f - v.right * 0.35f - v.fwd);
    if (!star && !v.map) v.geoSun = normalize(v.up - v.right);                       // 起伏に当てる光の向き（terrain.hlsl）
    muster(s, v, h, k);
    return ok;
}

bool App::pick(float x, float y, int w, int h, const View& v, const Shot& s, V3& out) {
    float t = std::tan(v.fov / 2), px = (x / w * 2 - 1) * t * w / h, py = (1 - y / h * 2) * t;
    V3 d = normalize(v.fwd + v.right * px + v.up * py);
    if (v.map) {
        if (d.z >= -1e-4f) return false;
        V3 p = v.eye + d * (-v.eye.z / d.z);
        if (std::fabs(p.y) > PI / 2) return false;
        out = fromLonLat(p.x * 180 / PI, p.y * 180 / PI);
        return true;
    }
    float r = 1;
    for (int i = 0; i < 4; i++) {
        float b = dot(v.eye, d), c = dot(v.eye, v.eye) - r * r, q = b * b - c;
        if (q < 0) return i > 0;
        out = normalize(v.eye + d * (-b - std::sqrt(q)));
        r = 1 + ground(out, s);
        if (r >= length(v.eye)) break;
    }
    return true;
}

std::vector<std::pair<std::string, std::string>> App::place(V3 d, const Shot& s) {
    std::vector<std::pair<std::string, std::string>> r;
    float lon = std::atan2(d.y, d.x) * 180 / PI, lat = std::asin(clampf(d.z, -1, 1)) * 180 / PI;
    r.push_back({"場所", fmt("%s %.1f度、%s %.1f度", lat >= 0 ? "北緯" : "南緯", std::fabs(lat), lon >= 0 ? "東経" : "西経", std::fabs(lon))});
    uint32_t c[2];
    auto high = [&](float h) { r.push_back({h >= 0 ? "標高" : "水深", fmt("%.0f m", std::fabs(h))}); };
    if (s.ch == CH_EARTH && R.pickHistory(d, c)) {
        float h = (int16_t)(c[0] & 0xffff) * 2.0f;
        high(h);
        r.push_back({"プレート", fmt("%d番", (c[0] >> 16 & 255) + 1)});
        r.push_back({"地殻厚", fmt("%.0f km", (c[1] >> 8 & 255) / 3.0f)});
        if (!(c[0] >> 24 & 1)) r.push_back({"海底年齢", fmt("%d 百万年", c[1] & 255)});
    } else if (s.ch >= CH_PEOPLE && s.ch <= CH_NOW && R.world.n && P.world) {
        auto& w = R.world;
        int i = w.at(d, w.n), k = w.at(d, w.nc);
        float h = w.z[i] * 2.0f - (s.ch == CH_NOW ? s.look.sea : 0);
        bool sea = s.look.sea != 0 && s.ch == CH_NOW ? h < 0 : w.sea[i] > 127;
        high(sea ? std::fmin(h, -1.0f) : std::fmax(h, 0.0f));
        float t = w.temp[k] / 100.0f - 6 * std::fmax(h, 0) / 1000, p = w.rain[k] / 100.0f;
        r.push_back({"気温", fmt("%.0f ℃", t)});
        r.push_back({"降水量", fmt("%.0f mm/年", p * p * 1000)});
        if (!sea) {
            r.push_back({"植生", w.ice[i] > 127 ? "氷床" : w.lake[i] > 127 ? "湖" : BIOME_NAME[std::min((int)w.biome[i], 18)]});
            const Json &cs = P.world->js["countries"], &ls = P.world->js["langs"];
            if (S.ready && s.ch != CH_PEOPLE) {
                int y = year(s), u = stateAt(d, s), c = R.nationAt(d) - 1;
                if (u) {
                    r.push_back({"国家", S.full(u, y)});
                    if (int g = S.rulerAt(u, y); g >= 0) r.push_back({"君主", S.title(g, S.formAt(u, y)) + " " + S.text(S.rg_name[g])});
                }
                if (c >= 0) {
                    if (*S.town(c, y)) { int t = S.townRow(c, y); r.push_back({"地名", std::string(S.text(S.tw_text[t])) + (S.tw_mean[t] ? "「" + std::string(S.text(S.tw_mean[t])) + "」" : "")}); if (int q = S.townFirst(c); t > q) r.push_back({"旧名", fmt("%s（%d年前まで）", S.text(S.tw_text[t - 1]), S.start - S.tw_y[t])}); }
                    int f = c < (int)R.folks().size() ? R.folks()[c] - 1 : -1;
                    if (f >= 0 && s.ch == CH_NATION) {
                        auto& t = S.tongue[S.fk_tongue[f]];
                        r.push_back({"民族", std::string(S.text(S.fk_name[f])) + S.people});
                        r.push_back({"言語", t.name + "（" + S.family[t.family] + "）"});
                        if (int q = c < (int)R.creeds().size() ? R.creeds()[c] : 0; S.faiths) r.push_back({"宗教", S.text(S.ft_name[q])});
                    }
                }
            } else if (int q = w.country[i]) if (cs[q - 1]) r.push_back({"国家", cs[q - 1]["kana"].s() + cs[q - 1]["kind"].s()});
            if (int q = w.lang[i]; q && s.ch == CH_NOW) if (ls[q - 1]) r.push_back({"言語", ls[q - 1]["kana"].s() + "（" + ls[q - 1]["family"].s() + "）"});
        }
    }
    return r;
}

// ---- 地名と文字 ----------------------------------------------------------------
void App::buildLabels() {
    labelsReady = true;
    labels.clear();
    const Json& w = P.world->js;
    for (auto& f : w["features"].arr) {
        auto& k = f["kind"].s();
        float size = std::fmax(f["length"].f(), std::sqrt(f["area"].f())) / 6371;
        bool water = k == "海" || k == "洋" || k == "湖" || k == "川";
        labels.push_back({fromLonLat(f["lon"].f(), f["lat"].f()), f["kana"].s(), water ? 1 : 0, k == "川" ? size * 0.35f : size, size + (k == "洋" || k == "大陸" ? 10.0f : 0)});
        for (auto& h : f["hist"].arr) labels.back().was.push_back({h[0].f(), h[1].s()});
    }
    for (auto& c : w["countries"].arr) if (c) labels.push_back({fromLonLat(c["x"].f(), c["y"].f()), c["kana"].s() + c["kind"].s(), 2, std::sqrt(c["area"].f()) / 6371, 20 + c["area"].f() / 1e6f});
    for (auto& c : w["cities"].arr) labels.push_back({fromLonLat(c["lon"].f(), c["lat"].f()), c["capital"] && c["country"].n(-1) >= 0 && c["country"].n() < w["countries"].arr.size() ? Story::seatName(w["countries"].arr[(size_t)c["country"].n()]["kind"].s(), c["kana"].s()) : c["kana"].s(), 3, 0, (c["capital"] ? 4.0f : 0.0f) + c["pop"].f() / 1e5f, 0, {}, c["at"] ? (int)c["at"].n() : -1});
    std::stable_sort(labels.begin(), labels.end(), [](auto& a, auto& b) { return a.pri > b.pri; });
    dated = false;
}
// 名前は、人がその土地に届いてから付く。海などは、いちばん近い岸に届いた時とする
void App::dateLabels() {
    auto& R0 = R.world;
    if (dated || R0.arrive.empty()) return;
    dated = true;
    for (auto& l : labels) {
        auto year = [&](V3 d) { float v = R0.arrive[R0.at(d, R0.nc)]; return v * v; };
        l.bp = year(l.d);
        V3 e = normalize(cross(std::fabs(l.d.z) > 0.9f ? V3{1, 0, 0} : V3{0, 0, 1}, l.d)), n = cross(l.d, e);
        for (float r = 100; l.bp <= 0 && r < 4000; r *= 1.5f) for (int i = 0; i < 24; i++) l.bp = std::fmax(l.bp, year(normalize(l.d + (e * std::cos(i * PI / 12) + n * std::sin(i * PI / 12)) * std::tan(r / 6371))));
    }
}
// ---- 国の歴史 ------------------------------------------------------------------
int App::stateAt(V3 d, const Shot& s) {
    if (s.ch == CH_NATION) { int c = R.nationAt(d) - 1; return c >= 0 && c < (int)R.owners().size() ? R.owners()[c] : 0; }
    return R.world.n && !R.world.country.empty() && s.ch == CH_NOW ? R.world.country[R.world.at(d, R.world.n)] : 0;
}
void App::select(int u, bool fly) {
    sel = u > 0 && u <= S.count ? u : 0;
    if (!sel) return;
    showState = true;
    int c = S.capitalAt(sel, year(now()));
    if (fly && c >= 0 && c < (int)S.spot.size()) { V3 d = S.spot[c]; goal.lon = std::atan2(d.y, d.x) * 180 / PI; goal.lat = std::asin(clampf(d.z, -1, 1)) * 180 / PI; goal.dist = std::fmin(goal.dist, look.map ? 2.0f : 1.1f); touched = nowSec(); }
}
std::vector<int> App::focusNow(const Shot& s) const {
    if (!cast.empty()) return cast;
    if (war >= 0 && war < S.wars && !filming) { auto a = sidesOf(war, 1), b = sidesOf(war, 2); a.insert(a.end(), b.begin(), b.end()); return a; }
    return s.look.focus && sel ? std::vector<int>{sel} : std::vector<int>();
}
void App::seek(int y) { ch = CH_NATION; pos[ch] = (float)std::min(std::max(y, 0), S.end); playing = false; }
// 国や民族の名前を置く場所。広がりの重心に一番近い、その国のマスに置き、年が進むときは滑らかに動かす
void App::regions(const Shot& s) {
    const int y = year(s), layer = s.layer == FOLK ? FOLK : s.layer == CREED && S.faiths ? CREED : COUNTRY;
    if (y == liveYear && layer == liveLayer) return;
    if (layer != liveLayer || y < liveYear || y > liveYear + 40) livePos.clear();
    const float k = livePos.empty() ? 1 : 1 - std::pow(0.93f, (float)(y - liveYear));
    liveYear = y; liveLayer = layer; live.clear();
    auto& id = layer == FOLK ? R.folks() : layer == CREED ? R.creeds() : R.owners();
    const int n = (int)std::min(id.size(), S.spot.size()), m = layer == FOLK ? S.folks : layer == CREED ? S.faiths - 1 : S.count;
    struct Sum { V3 c; int n = 0; float best = -2; V3 at; };
    std::vector<Sum> q(m + 1);
    for (int i = 0; i < n; i++) if (int u = id[i]; u && u <= m) { q[u].c = q[u].c + S.spot[i]; q[u].n++; }
    for (auto& x : q) if (x.n) x.c = normalize(x.c);
    for (int i = 0; i < n; i++) if (int u = id[i]; u && u <= m) { float v = dot(S.spot[i], q[u].c); if (v > q[u].best) { q[u].best = v; q[u].at = S.spot[i]; } }
    std::map<int, int> fam;
    for (int u = 1; u <= m; u++) {
        auto& x = q[u];
        if (layer == CREED && x.n) fam[u] = x.n;
        if (layer == FOLK && x.n) fam[S.tongue[S.fk_tongue[u - 1]].family] += x.n;
        if (x.n < 3) { livePos.erase(u); continue; }
        auto i = livePos.find(u);
        V3 at = i == livePos.end() ? x.at : normalize(i->second * (1 - k) + x.at * k);
        livePos[u] = at;
        float size = std::sqrt(x.n * 12450.0f) / 6371;
        std::string t = layer == FOLK ? S.tongue[S.fk_tongue[u - 1]].name : layer == CREED ? std::string(S.text(S.ft_name[u])) : S.full(u, y);
        live.push_back({at, t, layer != COUNTRY ? 4 : 2, size, 20 + x.n * 0.01245f, 1e9f});
        if (layer == COUNTRY && x.n >= 5) {
            int c = S.capitalAt(u, y);
            if (c >= 0 && c < (int)S.spot.size()) live.push_back({S.spot[c], S.seat(u, y), 3, 0, 4 + std::fmin(x.n / 40.0f, 6.0f), 1e9f});
        }
    }
    if (layer != COUNTRY) { familyNow.assign(fam.begin(), fam.end()); std::sort(familyNow.begin(), familyNow.end(), [](auto& a, auto& b) { return a.second > b.second; }); }
    std::stable_sort(live.begin(), live.end(), [](auto& a, auto& b) { return a.pri > b.pri; });
}
static void outlined(ImDrawList* d, ImFont* f, float size, ImVec2 p, ImU32 col, const char* t, ImU32 edge = IM_COL32(6, 10, 18, 190)) {
    float o = std::fmax(size * 0.06f, 1);
    edge = (edge & 0xffffff) | (ImU32)((edge >> 24) * (col >> 24) / 255) << 24;
    for (int i = 0; i < 8; i++) d->AddText(f, size, {p.x + std::cos(i * PI / 4) * o, p.y + std::sin(i * PI / 4) * o}, edge, t);
    d->AddText(f, size, p, col, t);
}
void App::overlay(ImDrawList* d, const Shot& s, const View& v, int w, int h, float k, bool movie) {
    const Look& l = s.look;
    auto project = [&](V3 dir, float up, ImVec2& o) {
        V3 p = dir * (1 + up);
        bool front = v.map || dot(dir, v.eye - p) > 0.02f * length(v.eye - p);
        if (v.map) {
            float lon = std::atan2(dir.y, dir.x), c = v.eye.x;
            while (lon - c > PI) lon -= 2 * PI;
            while (lon - c < -PI) lon += 2 * PI;
            p = {lon, std::asin(clampf(dir.z, -1, 1)), up};
        }
        float q[4];
        for (int j = 0; j < 4; j++) q[j] = p.x * v.vp.m[0][j] + p.y * v.vp.m[1][j] + p.z * v.vp.m[2][j] + v.vp.m[3][j];
        if (q[3] <= 1e-6f) return false;
        o = {(q[0] / q[3] * 0.5f + 0.5f) * w, (0.5f - q[1] / q[3] * 0.5f) * h};
        return front;
    };
    float rad = h / (2 * std::tan(v.fov / 2));                                         // 1ラジアンの画素数（距離1のとき）
    // 自転軸
    if (l.axis && !v.map && s.ch != CH_BIRTH) {
        for (int e = -1; e <= 1; e += 2) {
            ImVec2 a, b;
            V3 pole{0, 0, (float)e};
            float len = 0.16f, prev = 0; bool on = false;
            for (int i = 0; i <= 24; i++) {                                            // 惑星に隠れる所は描かない
                float z = 1 + len * i / 24;
                V3 p = pole * z, r = p - v.eye;
                float t = -dot(v.eye, r) / dot(r, r);
                bool seen = t >= 1 || t <= 0 || length(v.eye + r * t) > 1.0f;
                ImVec2 q; project(pole, z - 1, q);
                if (seen && on) d->AddLine(a, q, IM_COL32(255, 214, 130, 220), 2 * k);
                a = q; on = seen; prev = z;
                if (i == 24 && seen) outlined(d, bold, 15 * k, {q.x + 6 * k, q.y - 9 * k}, IM_COL32(255, 222, 150, 255), e > 0 ? "北極" : "南極");
            }
        }
    }
    // 出来事の印と、極の通り道
    if (s.ch == CH_EARTH && !P.frames.empty()) {
        auto& f = P.frames[std::min((size_t)s.pos, P.frames.size() - 1)].js;
        float t = timeAt(s.pos);
        Wander go = wander(s.pos);
        const bool fast = go.rate > 0 && l.marks;                                      // 速い極移動の間は、軌跡と印を自動で出す
        if (l.path || fast) for (int e : {1, -1}) {                                   // 北極と南極
            auto& p = f["path"].arr;
            const ImU32 c = IM_COL32(200, 180, 255, 240);
            ImVec2 a, b, back; bool on = false, named = false; int n = 0;
            for (size_t i = l.path ? 0 : go.from * 2; i + 1 < p.size(); i += 2) {
                V3 q = fromLonLat(p[i].f(), p[i + 1].f()) * (float)e;
                bool see = project(q, ground(q, s) + 0.004f, b);
                if (see && on && std::fabs(a.x - b.x) < w * 0.5f) {
                    d->AddLine(a, b, IM_COL32(8, 12, 20, 150), 5.5f * k); d->AddLine(a, b, c, 3 * k);
                    if (std::hypot(b.x - a.x, b.y - a.y) > 2 * k) { back = a; n++; }
                }
                if (see && !named) {
                    d->AddCircleFilled(b, 4 * k, c); named = true;
                    if (go.deg > 8 || l.path) outlined(d, font, 13 * k, {b.x + 8 * k, b.y - 7 * k}, IM_COL32(222, 210, 255, 255), e > 0 ? "北極の軌跡" : "南極の軌跡");
                }
                a = b; on = see;
            }
            if (on && fast) {                                                          // 極の印
                float r = 12 * k; auto* st = eventStyle("tpw");
                d->AddCircleFilled(a, r, IM_COL32(8, 12, 20, 170)); d->AddCircle(a, r, st->color, 0, 2.2f * k);
                ImVec2 z = font->CalcTextSizeA(r * 1.35f, FLT_MAX, 0, st->icon);
                d->AddText(font, r * 1.35f, {a.x - z.x / 2, a.y - z.y / 2}, st->color, st->icon);
            }
        }
        if (l.marks) {
            for (auto& x : marks(s.pos)) {
                const EventStyle* st = x.st;
                if (st->rank == 6) continue;
                ImVec2 q; V3 at = x.at;
                if (!project(at, ground(at, s) + 0.003f, q)) continue;
                float old = x.old, al = clampf(1 - old / 60, 0.25f, 1), r = (old < 8 ? 12 : 9) * k;
                ImU32 c = (st->color & 0xffffff) | (ImU32)(al * 255) << 24;
                if (float km = (*x.e)["kind"].s() == "impact" ? (*x.e)["size"].f() / 2 : 0; km > 0) {      // クレーターを隠さないよう、印を上へずらして線でつなぐ
                    V3 side = normalize(cross(at, std::fabs(at.z) < 0.9f ? V3{0, 0, 1} : V3{1, 0, 0})), rimAt = normalize(at + side * (km / 6371)); ImVec2 e;
                    float rim = project(rimAt, ground(rimAt, s) + 0.003f, e) ? std::hypot(e.x - q.x, e.y - q.y) : 0;
                    ImVec2 up{q.x, q.y - rim - 14 * k - r};
                    d->AddLine({q.x, q.y - rim}, {up.x, up.y + r}, c, 1.6f * k);
                    q = up;
                }
                d->AddCircleFilled(q, r, IM_COL32(8, 12, 20, (int)(170 * al)));
                d->AddCircle(q, r, c, 0, (old < 8 ? 2.2f : 1.2f) * k);
                ImVec2 z = font->CalcTextSizeA(r * 1.35f, FLT_MAX, 0, st->icon);
                d->AddText(font, r * 1.35f, {q.x - z.x / 2, q.y - z.y / 2}, c, st->icon);
            }
        }
    }
    // 国家変遷の、起きたばかりの出来事の印。地名がよけられるように、場所を先に決める
    taken.clear(); icons.clear(); blocks.clear();
    std::vector<std::pair<ImVec2, int>> news;
    if (s.ch == CH_NATION && S.ready && l.marks && war < 0) {
        const int y = year(s), stop = (int)(std::upper_bound(S.ev_y, S.ev_y + S.events, y) - S.ev_y);
        for (int lv = 2; lv > 0; lv--) for (int i = stop - 1; i >= 0 && y - S.ev_y[i] < 14 && news.size() < 24; i--) {
            int c = S.ev_cell[i];
            if (S.level[i] != lv || c < 0 || c >= (int)S.spot.size()) continue;
            ImVec2 q;
            if (!project(S.spot[c], ground(S.spot[c], s) + 0.003f, q)) continue;
            bool hit = false;
            for (auto& o : news) if (std::fabs(o.first.x - q.x) < 22 * k && std::fabs(o.first.y - q.y) < 22 * k) hit = true;
            if (hit) continue;
            news.push_back({q, i}); const float r = (lv == 2 ? 13 : 10) * k; icons.push_back({q.x - r, q.y - r, q.x + r, q.y + r});
        }
    }
    auto place = [&](V3 dir, float up, float& x, float& y) { ImVec2 o{}; bool ok = project(dir, up, o); x = o.x; y = o.y; return ok; };
    if (s.ch == CH_NATION && S.ready && S.hosts && l.army && l.names) {             // 軍と会戦の印も、先に場所だけ決める
        ImDrawList none(ImGui::GetDrawListSharedData()); none._ResetForNewFrame(); none.PushTexture(ImGui::GetIO().Fonts->TexRef); none.PushClipRectFullScreen();
        drawArmies(&none, s, v, w, h, k, place, true);
    }
    // 地名
    if (l.names && nameInk > 0.004f && s.ch >= CH_PEOPLE && s.ch <= CH_NOW && s.look.sea == 0) {
        dateLabels();
        float dist = v.map ? v.eye.z : length(v.eye) - 1;
        const bool era = s.ch == CH_NATION && S.ready;                                  // 国や民族の札を、年ごとに作る
        bool nat = s.layer == COUNTRY || s.layer == FOLK || s.layer == FORM || s.layer == CREED || s.layer == SPHERE || s.layer == GARRISON || era;
        if (era) regions(s);
        std::vector<const Label*> all;
        if (era) for (auto& b : live) all.push_back(&b);
        for (auto& b : labels) if (!era || b.kind != 2) all.push_back(&b);
        if (era) std::stable_sort(all.begin(), all.end(), [](auto* a, auto* b) { return a->pri > b->pri; });
        int count = 0;
        const float year = s.ch == CH_PEOPLE ? PEOPLE_FROM * (1 - s.pos) : s.ch == CH_NATION ? nationYear(s.pos) : -1;
        for (auto* bp : all) {
            auto& b = *bp;
            if (count > 90) break;
            if (b.bp < year) continue;                                 // まだ人が届いていない所には、名前がない
            if (b.kind == 2 ? !nat : b.kind == 3 ? !l.cities || (s.ch != CH_NOW && !era) : false) continue;
            if (nat && b.kind == 0 && b.pri < 10 && dist > (era ? 0.45f : 0.0f)) continue;
            const char* text = b.text.c_str();                                 // その年の名前
            if (year >= 0) for (auto& w : b.was) if (w.first >= year) text = w.second.c_str();
            if (era && b.cell >= 0) { if (dist > 0.3f) continue; text = S.town(b.cell, liveYear); if (!*text) continue;
                if (b.cell < (int)S.spot.size() && std::any_of(live.begin(), live.end(), [&](const Label& o) { return o.kind == 3 && dot(o.d, S.spot[b.cell]) > 0.9999999f; })) continue; }      // その年の都は、王都などの名で別に出している
            if (b.kind == 3 && b.pri < 4.2f && dist > 0.5f) continue;
            if (b.kind == 3 && dist > (b.pri >= 4 ? 0.75f + (b.pri - 4) * 0.25f : 0.05f + b.pri * 0.25f)) continue;
            ImVec2 q;
            float up = ground(b.d, s);
            if (!project(b.d, up, q) || q.x < -50 || q.y < -20 || q.x > w + 50 || q.y > h + 20) continue;
            float away = v.map ? dist : length(v.eye - b.d);
            float px = b.size * rad / away, fs = (b.kind == 2 ? 17 : b.kind == 3 ? 13.5f : b.kind == 4 ? 15 : b.pri >= 10 ? 21 : 15) * k;
            if (b.kind == 4) fs = clampf(px * 0.13f, 13 * k, 26 * k);
            if (b.kind == 2) fs = clampf(px * 0.13f, 13 * k, 30 * k);
            ImFont* f = b.kind == 2 || (b.pri >= 10 && b.kind != 4) ? bold : font;
            ImVec2 z = f->CalcTextSizeA(fs, FLT_MAX, 0, text);
            if (b.kind == 3 && std::any_of(blocks.begin(), blocks.end(), [&](const Box& o) { return q.x > o.a && q.x < o.c && q.y > o.b && q.y < o.e; })) continue;      // 軍の駒の下の町
            if (b.kind != 3 && px < z.x * (b.kind == 2 ? 0.75f : b.kind == 4 ? 0.7f : 1.0f)) continue;
            ImVec2 p{q.x - z.x / 2, q.y - z.y / 2};
            if (b.kind != 2 && b.kind != 3 && std::any_of(blocks.begin(), blocks.end(), [&](const Box& o) { return p.x < o.c && p.x + z.x > o.a && p.y < o.e && p.y + z.y > o.b; })) continue;      // 駒に重なる川や湿原の名
            // ほかの札と重ならない所を、もとの場所に近い順に探す。印も、よけられるならよける
            const ImVec2 mid = p, near_[4] = {b.kind == 3 ? ImVec2{q.x + 6 * k, mid.y} : mid, b.kind == 3 ? ImVec2{q.x - 6 * k - z.x, mid.y} : ImVec2{mid.x, mid.y - z.y}, b.kind == 3 ? ImVec2{mid.x, q.y - 6 * k - z.y} : ImVec2{mid.x, mid.y + z.y}, b.kind == 3 ? ImVec2{mid.x, q.y + 6 * k} : ImVec2{mid.x, mid.y - z.y * 2.4f}};
            const float gx = (b.kind == 2 ? 7 : 4) * k, gy = (b.kind == 2 ? 4 : 2) * k; const int most = b.kind == 2 || b.kind == 3 ? 4 : 1;
            auto box = [&](ImVec2 o) { return Box{o.x - gx, o.y - gy, o.x + z.x + gx, o.y + z.y + gy}; };
            int at = -1; bool over = false;
            for (int soft = 1; soft >= 0 && at < 0; soft--) for (int j = 0; j < most && at < 0; j++) if (roomFor(box(near_[j]), soft > 0)) at = j, over = !soft;
            if (at < 0) continue;
            p = near_[at]; taken.push_back(box(p)); count++;
            if (b.kind == 3) {
                bool cap = b.pri >= 4;
                const int al = (int)(255 * nameInk);
                d->AddCircleFilled(q, (cap ? 4.2f : 3) * k, IM_COL32(10, 14, 22, al * 220 / 255)); d->AddCircleFilled(q, (cap ? 3 : 2) * k, cap ? IM_COL32(255, 214, 110, al) : IM_COL32(255, 255, 255, al));
            }
            ImU32 c = b.kind == 1 ? IM_COL32(176, 220, 255, 255) : b.kind == 0 ? IM_COL32(250, 244, 226, 255) : IM_COL32(255, 255, 255, 255);
            outlined(d, f, fs, p, (c & 0xffffff) | (ImU32)(255 * nameInk * (over && b.kind == 2 && war >= 0 ? 0.35f : 1)) << 24, text);      // 戦争を見ているあいだ、軍の駒に重なる国名は薄くする
        }
    }
    // 国家変遷: 選んだ国の関係、起きたばかりの出来事
    if (s.ch == CH_NATION && S.ready) {
        const int y = year(s);
        auto cap = [&](int u) { int c = S.capitalAt(u, y); return c >= 0 && c < (int)S.spot.size() ? c : -1; };
        if (int c = sel && S.alive(sel, y) && !movie ? cap(sel) : -1; c >= 0) {
            auto arc = [&](int o, ImU32 col, float thick) {
                int e = cap(o);
                if (e < 0) return;
                V3 a = S.spot[c], b = S.spot[e]; ImVec2 p, q; bool on = false;
                float ang = std::acos(clampf(dot(a, b), -1, 1));
                for (int i = 0; i <= 32; i++) {
                    float t = i / 32.0f; V3 d3 = normalize(a * (1 - t) + b * t);
                    bool see = project(d3, ground(d3, s) + 0.10f * ang * 4 * t * (1 - t) + 0.002f, q);
                    if (see && on && std::fabs(p.x - q.x) < w * 0.5f) d->AddLine(p, q, col, thick * k);
                    p = q; on = see;
                }
            };
            for (int p : S.pactsOf(sel)) if (S.pc_from[p] <= y && (S.pc_to[p] < 0 || y < S.pc_to[p])) arc(S.pc_a[p] == sel ? S.pc_b[p] : S.pc_a[p], S.pc_kind[p] ? IM_COL32(255, 216, 110, 200) : IM_COL32(140, 224, 155, 200), 1.6f);
            for (int p : S.warsOf(sel)) if (S.wr_from[p] <= y && (S.wr_to[p] < 0 || y < S.wr_to[p])) arc(S.wr_a[p] == sel ? S.wr_d[p] : S.wr_a[p], IM_COL32(255, 90, 80, 235), 2.6f);
        }
        icons.clear(); for (auto& o : news) { const float r = 12 * k; icons.push_back({o.first.x - r, o.first.y - r, o.first.x + r, o.first.y + r}); }
        drawArmies(d, s, v, w, h, k, place);
        if (l.marks && war < 0) {
            const int stop = (int)(std::upper_bound(S.ev_y, S.ev_y + S.events, y) - S.ev_y);
            for (auto& [q, i] : news) {
                auto& st = S.kind(i); const int lv = S.level[i];
                float al = clampf(1.15f - (s.pos - S.ev_y[i]) / 14, 0.15f, 1), r = (lv == 2 ? 12 : 9) * k;
                ImU32 col = (st.color & 0xffffff) | (ImU32)(al * 255) << 24;
                d->AddCircleFilled(q, r, IM_COL32(8, 12, 20, (int)(185 * al))); d->AddCircle(q, r, col, 0, 1.6f * k);
                ImVec2 z = font->CalcTextSizeA(r * 1.35f, FLT_MAX, 0, st.icon);
                d->AddText(font, r * 1.35f, {q.x - z.x / 2, q.y - z.y / 2}, col, st.icon);
            }
            // とくに大きな出来事を、左下に新しい順に並べる
            std::vector<int> feed;
            for (int i = stop - 1; i >= 0 && feed.size() < 5 && y - S.ev_y[i] < 200; i--) if (S.level[i] == 2) feed.push_back(i);
            if (!feed.empty()) {
                float fs = 14 * k, fx = (movie ? 48 : 12) * k, fy = h - (movie ? 150 : 124) * k, fw = 0;
                std::vector<std::string> t;
                for (int i : feed) { t.push_back(S.say(i)); fw = std::fmax(fw, font->CalcTextSizeA(fs, FLT_MAX, 0, t.back().c_str()).x); }
                d->AddRectFilled({fx - 2 * k, fy - 21 * k * t.size() - 6 * k}, {fx + fw + 112 * k, fy + 2 * k}, IM_COL32(8, 12, 20, 165), 6 * k);
                for (size_t n = 0; n < t.size(); n++) {
                    auto& st = S.kind(feed[n]);
                    float yy = fy - 21 * k * (n + 1), al = clampf(1.05f - n * 0.13f, 0, 1);
                    ImU32 a = (ImU32)(al * 255) << 24;
                    d->AddText(font, fs, {fx + 8 * k, yy}, (st.color & 0xffffff) | a, st.icon);
                    d->AddText(font, fs, {fx + 28 * k, yy}, IM_COL32(150, 168, 195, 0) | a, S.ago(S.ev_y[feed[n]]).c_str());
                    d->AddText(font, fs, {fx + 100 * k, yy}, IM_COL32(236, 238, 240, 0) | a, t[n].c_str());
                }
            }
        }
    }
    // 起きたばかりの出来事
    if (s.ch == CH_EARTH && (l.marks || movie) && !quiet) {
        float t = timeAt(s.pos), best = -1; const Json* e = nullptr;
        const Wander go = wander(s.pos);
        float foot = h - (movie ? 60 : bottom + 65) * k;                               // 下から順に積む
        auto say = [&](const std::string& t2, const Cause& c) {
            const float fs = 20 * k, f2 = 14 * k;
            ImVec2 z = bold->CalcTextSizeA(fs, FLT_MAX, 0, t2.c_str()), z2;
            std::string more = movie || !reasons ? "" : causeText(c);
            if (!more.empty()) { more = fold(more, 560 * k * ImGui::GetFontSize() / f2); z2 = font->CalcTextSizeA(f2, FLT_MAX, 0, more.c_str()); }
            const float wide = std::fmax(z.x, z2.x), high = z.y + (more.empty() ? 0 : z2.y + 5 * k), x = (w - wide) / 2, y = foot - 8 * k - high;
            d->AddRectFilled({x - 16 * k, y - 8 * k}, {x + wide + 16 * k, foot}, IM_COL32(8, 12, 20, more.empty() ? 170 : 200), 8 * k);
            d->AddText(bold, fs, {(w - z.x) / 2, y}, IM_COL32(245, 238, 220, 255), t2.c_str());
            if (!more.empty()) d->AddText(font, f2, {x, y + z.y + 5 * k}, IM_COL32(186, 200, 222, 255), more.c_str());
            foot = y - 14 * k;
        };
        for (auto& x : P.events.arr) {
            const EventStyle* st = eventStyle(x["kind"].s());
            float old = t - x["t"].f();
            if (!st || st->rank < 1 || (st->rank == 6 && go.rate > 0) || old < 0 || old > (st->rank > 5 ? 26 : 14)) continue;
            float r = st->rank * 3 - old;
            if (r > best) { best = r; e = &x; }
        }
        if (e) say(std::string(eventStyle((*e)["kind"].s())->icon) + "  " + (*e)["text"].s(), causeOf(*e));
        if (go.rate > 0) {
            const Json* q = nullptr;                                                  // この極移動の記録
            for (auto& x : P.events.arr) if (x["kind"].s() == "tpw" && x["t"].f() <= t + 1 && x["t"].f() > t - go.my - 12) q = &x;
            say(fmt("%s  真の極移動　%.1f度/百万年（%.0f万年で%.0f度）", eventStyle("tpw")->icon, go.rate, go.my * 100, go.deg), q ? causeOf(*q) : Cause());
        }
    }
}
void App::date(ImDrawList* d, const Shot& s, float x, float y, float k) { outlined(d, bold, 30 * k, {x, y}, IM_COL32(255, 255, 255, 255), when(s).c_str()); }

// ---- 動画 -----------------------------------------------------------------------
bool App::startMovie(const MoviePlan& p, std::string& err) {
    plan = p;
    float sec = 0;
    for (auto& q : plan.part) { q.on = q.on && have(q.ch) && q.sec > 0; if (q.on) sec += q.sec; }
    if (scene) sec = p.sceneSec;
    filmCount = (int)std::lround(sec * p.fps);
    if (filmCount < 1) { err = "収録する章がありません"; return false; }
    static const float bits[3] = {0.07f, 0.14f, 0.28f};
    if (!M.open(p.path, p.w, p.h, p.fps, (int)std::fmin(bits[p.quality] * p.w * p.h * p.fps, 2.0e8f), err)) return false;
    R.prepare(R.film, p.w, p.h, true);
    D3D11_TEXTURE2D_DESC d;
    R.film.out.t->GetDesc(&d);
    d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ; d.MiscFlags = 0;
    for (auto& r : ring) { r.Reset(); if (FAILED(R.device()->CreateTexture2D(&d, nullptr, &r))) { M.close(); err = "GPUメモリー不足"; return false; } }
    ringAt = ringOut = 0;
    base = now();
    filmAt = 0; filming = true; playing = false; filmFrom = nowSec();
    return true;
}
void App::grab(bool flush) {
    // 描いた絵は2コマおくれで受け取る。GPUを待たせないため
    while (ringOut < ringAt && (flush || ringAt - ringOut >= 3)) {
        auto* t = ring[ringOut % 3].Get();
        D3D11_MAPPED_SUBRESOURCE m;
        if (FAILED(R.context()->Map(t, 0, D3D11_MAP_READ, 0, &m))) { ringOut++; continue; }
        std::vector<uint8_t> px((size_t)plan.w * plan.h * 4);
        for (int y = 0; y < plan.h; y++) memcpy(&px[(size_t)y * plan.w * 4], (uint8_t*)m.pData + (size_t)y * m.RowPitch, (size_t)plan.w * 4);
        R.context()->Unmap(t, 0);
        ringOut++;
        if (!M.add(std::move(px))) { std::string e = M.error; endMovie(true); say("動画の書き出しに失敗しました: " + e, 10); return; }
    }
}
void App::stepMovie(float ms) {
    double until = nowSec() + ms / 1000;
    while (filming && filmAt < filmCount && nowSec() < until) {
        float t = filmAt / (float)plan.fps, q = t;
        auto send = [&] {
            R.context()->CopyResource(ring[ringAt % 3].Get(), R.film.out.t.Get());
            ringAt++; filmAt++;
            grab(false);
        };
        if (scene) { drawScene(sceneFrom + t, plan.w, plan.h); send(); continue; }
        const MoviePart* p = nullptr;
        for (auto& x : plan.part) if (x.on) { p = &x; if (q < x.sec) break; q -= x.sec; }
        float u = clampf(q / p->sec, 0, 1);
        Shot s = base;
        s.ch = p->ch; s.layer = layerOf[p->ch]; s.time = base.time + t;
        s.pos = p->ch == CH_BIRTH || p->ch == CH_PEOPLE ? u : p->ch == CH_NOW ? 0 : u * last(p->ch);
        if (p->ch == CH_EARTH) s.pos = frameAt(mixf(frameT.front(), frameT.back(), u));
        s.cam.lon += plan.turn * t;
        s.look.names = s.look.names && plan.names; s.look.marks = s.look.marks && plan.text;
        if (s.look.star && !s.look.lockSun) s.look.sunLon -= 360 * t / std::fmax(s.look.spinSec, 1);
        View v;
        compose(s, v, plan.w, plan.h, true, plan.h / 1080.0f * 1.35f);
        R.draw(v, R.film);
        ImDrawList d(ImGui::GetDrawListSharedData());
        d._ResetForNewFrame();
        d.PushTexture(ImGui::GetIO().Fonts->TexRef);
        d.PushClipRect({0, 0}, {(float)plan.w, (float)plan.h});
        float k = plan.h / 1080.0f, edge = std::fmin(q, p->sec - q);
        overlay(&d, s, v, plan.w, plan.h, k * 1.35f, true);
        if (plan.text) date(&d, s, 48 * k, plan.h - 84 * k, k * 1.3f);
        if (edge < 0.45f) d.AddRectFilled({0, 0}, {(float)plan.w, (float)plan.h}, IM_COL32(0, 0, 0, (int)(255 * (1 - clampf(edge / 0.45f, 0, 1)))));
        paint(&d, R.film);
        send();
    }
    if (filming && filmAt >= filmCount) endMovie(false);
}
void App::endMovie(bool cancel) {
    if (!filming) return;
    if (!cancel) grab(true);
    if (!filming) return;
    filming = false;
    bool ok = M.close();
    for (auto& r : ring) r.Reset();
    R.film = film2 = Canvas();
    if (cancel) { DeleteFileW(plan.path.c_str()); say("動画の書き出しを中止しました"); }
    else say(ok ? fmt("動画を保存（%d秒、処理時間 %.0f秒）: ", (int)std::lround((float)filmCount / plan.fps), nowSec() - filmFrom) + narrow(plan.path) : "動画の書き出しに失敗しました: " + M.error, 12);
}
