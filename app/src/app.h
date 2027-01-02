// アプリの状態と動き。画面の部品は ui.cpp、起動とウィンドウは main.cpp
#pragma once
#include <functional>
#include "engine.h"
#include "movie.h"
#include "render.h"
struct ImDrawList;
struct ImFont;

namespace atlas {

Birth birthAt(float t);                                      // 誕生の場面の、進み具合 t（0〜1）のようす
const char* birthText(float t);

struct Camera { float lon = 0, lat = 18, dist = 2.7f, pitch = 0, heading = 0; };      // 度。dist は惑星の半径を1とする
struct Look {                                                // 見え方
    bool map = false, star = false, lockSun = true;          // 平面図、恒星の光で照らす、恒星を画面に対して止める
    bool border = true, rivers = true, roads = true, grid = false, shadow = true, plateLine = false, drain = false, names = true, cities = true, axis = true, marks = true, path = false;
    float exag = 32, exagNation = 8;                         // 標高の強調。国家変遷では、軍や国境が見やすいように低くする
    float& tall(int ch) { return ch == CH_NATION ? exagNation : exag; }
    float tall(int ch) const { return ch == CH_NATION ? exagNation : exag; }
    float detail = 1, contrast = 1, clear = 0.7f, sea = 0;
    float air = 0.7f, thick = 2.2f;
    float exposure = 1, bloom = 0.08f, stars = 1, lights = 1;
    bool army = true, held = true, month = true, focus = false; float fade = 10;      // 国の歴史: 軍、占領した土地、年代に月を付ける、選んだ国だけを目立たせる、色が移り終わるまでの年数
    float hour = 9, sunLon = 0, season = 0, spinSec = 60, kelvin = 5800, starSize = 4, glare = 1;
};
struct Shot { int ch = CH_NOW; float pos = 0; int layer = LIVING; Camera cam; Look look; float time = 0; };

struct Label { V3 d; std::string text; int kind; float size, pri; float bp = 0; std::vector<std::pair<float, std::string>> was; int cell = -1; };     // kind 0: 地形、1: 水、2: 国、3: 都、4: 民族。size: 広がり（ラジアン）。was: 名前の移り変わり（年前、名前）
struct EventStyle { const char* icon; uint32_t color; int rank; };
const EventStyle* eventStyle(const std::string& kind);
struct Cause { std::string text; int luck = -1; bool own = false; std::string then; };     // 出来事の理由。luck: 0 条件がそろえば必ず、1 条件と乱数、2 乱数、own: ファイルの記録か（違えば、種類ごとの一般的な説明）、then: その後の影響
Cause causeOf(const Json& event);
std::string causeText(const Cause& c);                       // 〔条件＋乱数〕理由（改行）影響: …
struct Mark { const Json* e; const EventStyle* st; V3 at; float old; };      // 地図の上の、最近の出来事。old: 何百万年前か
extern const char* LUCK_HELP;

struct NewPlanet {
    char name[64] = "", seed[64] = "";
    float total = 1000, continents = 0.40f, water = 1, erosion = 1, stiff = 30, star = 1, tilt = 23.44f;
    int plates = 14, hotspots = 36, quality = 1, naming = 0, people = 0;   // naming: 0 = 言語の単語から、1 = 日本語の一般名詞から。people: 人名の付け方。0 = 同じ、1 = 戦国武将風
    std::string json() const;
    float minutes() const;                                   // 所要時間の目安
};
struct MoviePart { int ch; bool on; float sec; };
struct MoviePlan {
    MoviePart part[6] = {{CH_BIRTH, true, 40}, {CH_EARTH, true, 90}, {CH_ICE, true, 12}, {CH_PEOPLE, true, 15}, {CH_NATION, true, 40}, {CH_NOW, true, 15}};
    int w = 1920, h = 1080, fps = 30, quality = 1;
    float turn = 4;                                          // 1秒に回す角度
    bool text = false, names = true;
    float sceneSec = 0;                                      // 台本どおりに撮るときの秒数
    std::wstring path;
};

extern const char *CHAPTER_NAME[CH_COUNT], *LAYER_NAME[LAYER_COUNT], *BIOME_NAME[19];
extern const int CHAPTER_ORDER[CH_COUNT];

class App {
public:
    Renderer R; Planet P; Engine E; Movie M;
    std::wstring outDir;
    Story S;
    int sel = 0; bool showState = false;                     // 選んだ国、その詳細を開く合図
    int tab = -1;                                            // 試験用: 開く欄
    bool reasons = true, charts = false;                     // 出来事の理由と、グラフを表示する
    float bottom = 110;                                      // 下の帯の高さ（倍率を掛ける前）
    Look look;
    Camera cam, goal;
    int ch = CH_BIRTH, layerOf[CH_COUNT] = {LIVING, LIVING, ARRIVE, COUNTRY, LIVING, LIVING};
    float pos[CH_COUNT] = {}, speed = 1, time = 0;
    bool playing = false, follow = false, chain = true;      // follow: 計算の最後を追いかける、chain: 章の終わりで次の章へ進む
    bool turning = false, tour = true;                       // tour: 再生中、大きな出来事の場所へ視点を動かす
    double touched = -100, toured = -100;                    // 最後に人が視点を動かした時刻、見どころへ動かした時刻
    std::string message; float messageUntil = 0;
    std::vector<Label> labels;
    std::vector<float> frameT;                               // 大地の歴史の各コマの時刻
    ImFont *font = nullptr, *bold = nullptr;
    float scale = 1;

    bool open(const std::wstring& path);
    void closePlanet();
    bool create(const NewPlanet& n);
    void update(float dt);                                   // 読み取り、再生、カメラ
    bool have(int chapter);
    int last(int chapter);                                   // その章の最後の位置
    float span(int chapter);                                 // ふつうの速さで通して見たときの秒数
    struct Wander { float rate = 0, deg = 0, my = 0; int from = 0; };        // 速い極移動: 度/百万年、始まりからの角度と年数（百万年）、軌跡の何番目の点から
    std::vector<Mark> marks(float pos);                      // 地殻変動の章の、最近6000万年の出来事の場所。プレートと一緒に動く
    Wander wander(float pos);                                // その時刻に続いている速い極移動（なければ rate = 0）
    float frameAt(float t);                                  // 時刻 → コマの番号（小数）
    float timeAt(float index);
    float total() { return P.meta["total"].f(1000); }
    std::string title();
    Shot now();
    void regions(const Shot& s);
    bool compose(const Shot& s, View& v, int w, int h, bool wait, float k);           // 図の用意をして、描き方を決める
    void overlay(ImDrawList* d, const Shot& s, const View& v, int w, int h, float k, bool movie);     // 地名や文字
    void date(ImDrawList* d, const Shot& s, float x, float y, float k);                              // 動画に入れる年代
    float nationYear(float pos);                             // 国家変遷の年代（年前）
    std::string iceLabel(int i);
    std::string when(const Shot& s);                         // 年代
    std::string status();                                    // いま計算しているもの（計算していないときは空）
    float ground(V3 d, const Shot& s);                       // その場所の高さ（強調ずみ、惑星の半径を1とする）
    float level(V3 d, const Shot& s, float dist);            // まわりをならした高さ。視点の基準
    float crest(V3 d, const Shot& s);                        // 視点が山に入らない高さ
    bool pick(float x, float y, int w, int h, const View& v, const Shot& s, V3& d);
    std::vector<std::pair<std::string, std::string>> place(V3 d, const Shot& s);     // その場所の説明
    void say(const std::string& t, float sec = 4) { message = t; messageUntil = time + sec; }

    bool startMovie(const MoviePlan& p, std::string& err);
    void stepMovie(float ms);                                // 与えた時間ぶん、動画のコマを描く
    void endMovie(bool cancel);
    bool moving();                                           // 操作しなくても画面が変わり続けるか（main.cpp が描く回数を決める）
    bool gliding();                                          // 視点が、向かう先へ動いている途中か
    float still = 0;                                         // 画面を止めていた時間。海のさざ波を、その間は進めない
    bool filming = false; int filmAt = 0, filmCount = 0; double filmFrom = 0;
    MoviePlan plan; Shot base;
    bool loadScene(const std::wstring& path);                // 台本どおりの撮影（scene.cpp）
    float sceneEnd();
    void drawScene(float t, int w, int h);
    std::map<const void*, std::pair<float, float>> noteAt;      // 自動で決めた札の位置（台本の札ごと。1080の高さでの画素）
    float nameInk = 1;                                       // 地名の濃さ。場面の溶け替わりで、二重に見えないようにする
    void placeNotes(const Json& shot, int w, int h, float k); bool loadWords(const Json& w);
    bool sceneSheet(const std::wstring& path, int w, int h, int cols);
    Json scene; float sceneFrom = 0;                         // 台本、書き出しを始める秒

    int year(const Shot& s) { return s.ch == CH_NATION ? std::min((int)s.pos, S.end) : S.end; }      // 国の歴史の年（始まりからの年数）
    int stateAt(V3 d, const Shot& s);                        // その場所の国の番号（0=なし）
    void select(int u, bool fly);                            // 国を選ぶ
    uint32_t tint(int u) const { return u < (int)R.rl.rgb.size() ? R.rl.rgb[u] : u < 1000 && 512 + u < (int)R.palette.size() ? R.palette[512 + u] : 0x888888; }      // 国の色
    void seek(int y);                                        // 国家変遷の、その年へ移る
    int month(const Shot& s) { return s.ch == CH_NATION ? std::min((int)((s.pos + 1e-3f) * 12), S.end * 12 + 11) : S.end * 12; }      // 始まりからの月数
    void seekMonth(int t) { ch = CH_NATION; pos[ch] = clampf(t / 12.0f, 0, (float)S.end); playing = false; }
    // 軍、会戦、戦争（ui_war.cpp）
    struct Box { float a, b, c, e; }; std::vector<Box> taken, icons;      // 画面の上で、もう文字のある所と、印のある所
    bool roomFor(const Box& r, bool softly) const { for (auto& o : taken) if (r.a < o.c && o.a < r.c && r.b < o.e && o.b < r.e) return false; if (softly) for (auto& o : icons) if (r.a < o.c && o.a < r.c && r.b < o.e && o.b < r.e) return false; return true; }
    struct Hot { float x, y, r; int battle; };               // 地図の上で押せる印
    std::vector<Hot> hot; int battle = -1, war = -1, warStop = -1; float battleAt = 0;      // 開いている会戦と戦争、再生を止める月、布陣の図の段階
    void drawArmies(ImDrawList* d, const Shot& s, const View& v, int w, int h, float k, const std::function<bool(V3, float, float&, float&)>& project, bool plan = false);      // plan: 印の場所だけを icons に入れる
    void openBattle(int b); void openWar(int w); void battleWindow(); void warWindow();
    std::vector<int> sidesOf(int war, int side) const; std::vector<std::string> reasonsOf(int war) const;
    // 検索、地点、書き出し（ui_find.cpp）
    bool finding = false, hasSpot = false; V3 spotAt{1, 0, 0}; std::vector<int> compare;      // compare: グラフに重ねる国
    void findWindow(); void spotPanel(); std::wstring exportState(int u), exportNames();
    std::vector<int> focusNow(const Shot& s) const;          // 目立たせる国
    std::vector<int> cast;                                   // 台本で目立たせる国
    void statePanel(); void chronicle(); void worldPanel();  // 国の詳細、年表、世界のようす（ui_story.cpp）
    std::vector<std::pair<int, int>> familyNow;              // その年に広がっている語族か宗教（番号、マスの数）

    void ui();                                               // 画面の部品（ui.cpp）
    std::function<void(ImDrawList*, Canvas&)> paint;         // 文字を描き先へ重ねる（main.cpp が入れる）
    bool panels = true, wantNew = false, wantMovie = false, quit = false;
    bool shown = true; double peekUntil = 0;                 // 前のコマで部品が出ていたか。隠した画面に「UI表示」のボタンを出しておく時刻
    View view;                                               // いま画面に出ているもの
    std::string lastError;

private:
    void buildLabels(); void dateLabels();
    struct Piece { int i, a, mode; bool own; V3 d; float up, r, men; int siege = 0; bool shut = false; };      // siege: 包囲の何か月目か（0 = 包囲でない）。shut: 城にこもっている軍
    struct Fate { V3 d; float up; int how; }; std::vector<Fate> fates;                                            // 終わったばかりの包囲と降伏。how: 0 囲みが解けた、1 落ちた、2 軍が降伏した
                    // 軍の駒: 軍の番号、記録の行、場所、高さ、画面での半径
    std::vector<Piece> pieces; std::vector<Box> blocks; std::map<int, int> tagSide;                                 // blocks: 画面で駒のある所
    void gather(const Shot& s);                                                         // この月にいる軍を liveHosts に集める
    void tread(const Shot& s);                                                          // 軍がいる所と、通ったばかりの所を、地図に塗るために渡す
    int fought(const Piece& m, int T) const;                                            // 直前の3か月の会戦。その軍が勝ったら 会戦の番号＋1、負けたら負の数、なければ 0
    void muster(const Shot& s, View& v, int h, float k);                                // 駒を並べて、形を作る（pieces.cpp）
    std::vector<int> liveHosts; int liveT = -1; const int32_t* liveFrom = nullptr;      // この月にいる軍
    std::vector<Label> live; int liveYear = -1, liveLayer = -1; std::map<int, V3> livePos;      // 年ごとに変わる札（国、民族、都）
    void grab(bool flush);
    bool labelsReady = false, dated = false;
    bool quiet = false;                                      // 起きたばかりの出来事を画面に出さない
    Canvas film2;                                            // 溶け替わりの、もう一方の絵
    Birth birth;
    Com<ID3D11Texture2D> ring[3]; int ringAt = 0, ringOut = 0;
};
std::string fmt(const char* f, ...);
const int PEOPLE_FROM = 62000;                               // 人類拡散の章の始まり（年前）
std::string agoText(float my);                               // 百万年 → 「3億4200万年前」
std::string manText(double v);                               // 大きな数 → 「4億7062万」
double nowSec();
}  // namespace atlas
