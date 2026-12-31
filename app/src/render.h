// Direct3D 11 での描画
#pragma once
#include <d3d11_1.h>
#include <wrl/client.h>
#include "planet.h"
#include "story.h"
template <class T> using Com = Microsoft::WRL::ComPtr<T>;

enum Layer { LIVING, RELIEF, PLATE, AGE, CRUST, PROV, MANTLE, BIOME, COUNTRY, LANG, POP, TEMP, RAIN, ARRIVE, FOLK, FORM, CREED, LAYER_COUNT };
enum Chapter { CH_EARTH, CH_ICE, CH_PEOPLE, CH_NATION, CH_NOW, CH_BIRTH, CH_COUNT };
enum Flag { F_BORDER = 1, F_DRAIN = 2, F_GRID = 4, F_SHADOW = 8, F_PLATE_LINE = 16 };

struct FrameCB {                       // common.hlsli の Frame と同じ並び
    M4 vp, ivp;
    float eye[4], sun[4], p0[4], p1[4], p2[4];
    int i0[4];
    float p3[4], p4[4], p5[4], p6[4], p7[4], p8[4], p9[4], p10[4];
    float rock[32][4];
};

struct Hit { V3 dir; float size, age, heat, pad[2]; };      // 落ちた天体の跡（compute.hlsl の Hit）
struct Birth {                         // 誕生の場面（演出）の、ある瞬間のようす
    float t = 0, radius = 1, heat = 0, sea = 0, grow = 0, dust = 0, air = 1, top = 9500;
    float scatter[4] = {0.046f, 0.108f, 0.265f, 0.030f}, glow[3] = {};
    std::vector<Hit> hits;             // 32個まで
    std::vector<float> rocks;          // 位置と半径。32個まで
};

struct View {
    bool map = false;
    V3 eye, right, up, fwd;
    float fov = 0.6f, zn = 0.001f, zf = 20;
    V3 sun{0, 0, 1};
    int layer = LIVING, chapter = CH_NOW, flags = F_SHADOW | F_BORDER;
    float exag = 20, sea = 0, detail = 1, contrast = 1, clear = 0.6f, ago = 0, lights = 1, air = 1, exposure = 1, bloom = 0.08f, stars = 1, bp = 0, dataKm = 30;
    int pick = 0;
    float time = 0;
    bool rivers = true;
    float star[3] = {1, 1, 1}, thick = 1;                                  // 恒星の色、大気の厚さの倍率
    float scatter[4] = {0.046f, 0.108f, 0.265f, 0.030f}, glow[3] = {};     // 空気の散乱（最後はもや）、大気そのものの光
    float starRadius = 0, glare = 0, spin = 0, top = 9500;                 // 恒星の見かけの半径、まぶしさ、星空の回転、標高の上限
    bool bright = true;                                                    // いつも明るく（昼と夜をつけない）
    V3 geoSun{1, 0, 0};                                                    // 惑星から見た恒星の向き
    const Birth* birth = nullptr;
    std::vector<float> scars;                                              // 巨大噴火と衝突の跡。8個ずつ（common.hlsli の Rock）。16個まで
    M4 vp;                             // draw が入れる
};

struct Tex {
    Com<ID3D11Texture2D> t;
    Com<ID3D11ShaderResourceView> srv;
    Com<ID3D11UnorderedAccessView> uav;
    Com<ID3D11RenderTargetView> rtv;
    int n = 0;
};
struct Canvas {                        // 描く先（画面、または動画の1コマ）
    int w = 0, h = 0;
    Tex out, msaa, resolved, hdr, bloomT[7];
    Com<ID3D11Texture2D> depth; Com<ID3D11DepthStencilView> dsv; Com<ID3D11ShaderResourceView> depthS;
};
struct Scene { Tex H, G, M, Q, C, I; int n = 0; };

const float NATION_FADE = 10;            // 国の持ち主が変わるとき、色が移り終わるまでの年数
struct WorldInfo {                     // 画面の表示に使う、世界の値の控え
    int n = 0, nc = 0;
    std::vector<int16_t> z, temp;
    std::vector<uint8_t> arrive, biome, ice, sea, lake, rain;
    std::vector<uint16_t> country, lang;
    std::vector<uint32_t> landCount;   // 標高ごとの面積（海面を動かしたときの陸の割合）
    int at(V3 d, int n) const;
};

class Renderer {
public:
    bool init(HWND h, int w, int hgt, std::string& err);
    void resize(int w, int h);
    void reset();                                            // 別のファイルを開いたとき
    bool setHistory(Planet& p, float index, bool wait);      // 小数の番号で、コマの間も表示する
    bool setIce(Planet& p, int i);
    bool setWorld(Planet& p);
    bool setNation(Planet& p, float pos, int layer, const Story* s);      // layer: COUNTRY、FOLK（民族）、FORM（政体）、CREED（宗教）
    int nationAt(V3 d) const;                                // その場所の領域の番号（1〜。0は海）
    const std::vector<uint16_t>& owners() const { return natOwn; }        // 領域ごとの国（0=なし）
    const std::vector<uint16_t>& folks() const { return folk.now; }       // 領域ごとの民族（番号＋1。0=なし）
    const std::vector<uint16_t>& creeds() const { return creed.now; }     // 領域ごとの宗教（0=土地の信仰）
    struct { std::vector<uint32_t> at, rgb; std::vector<uint16_t> cell, own, states, cities, top, map; int steps = 0, cells = 0, mapN = 0; } rl;      // 国の移り変わり
    void draw(View& v, Canvas& c);                           // この後に、文字や操作の部品を重ねる
    void present(int every);
    bool capture(Canvas& c, const std::wstring& path);       // PNG に書き出す
    void prepare(Canvas& c, int w, int h, bool own);         // own: 自分の絵を持つ（動画用）。画面なら false
    bool pickHistory(V3 d, uint32_t cell[2]) const;          // 大地の歴史の、その場所の値
    ID3D11Device* device() { return dev.Get(); }
    ID3D11DeviceContext* context() { return ctx.Get(); }
    Canvas screen, film;
    WorldInfo world;
    std::vector<uint32_t> palette, rampPx;                   // 番号ごとの色、連続した値の色（512×16）
    int patches = 0, riverCount = 0;
    std::string gpuName;

private:
    Tex cube(int n, DXGI_FORMAT f, bool mips, bool uav, const void* data = nullptr, int pitch = 0, bool array = false);
    Tex target(int w, int h, DXGI_FORMAT f, int samples, bool srv);
    void dispatch(ID3D11ComputeShader* cs, int n, float s, std::initializer_list<std::pair<int, ID3D11ShaderResourceView*>> in, std::initializer_list<std::pair<int, ID3D11UnorderedAccessView*>> out, UINT aux = 0, float pad = 0);
    void makeYoung(const Birth& b, V3 eye);
    void slope(Scene& s);
    bool table(Planet& p, int f, Com<ID3D11ShaderResourceView>& out, int& n);
    void upload(Com<ID3D11Buffer>& b, Com<ID3D11ShaderResourceView>& s, const void* d, UINT stride, UINT count);
    void selectPatches(const View& v, const FrameCB& cb, float maxKm);
    void pass(ID3D11PixelShader* ps, Tex& dst, int w, int h, std::initializer_list<ID3D11ShaderResourceView*> in, bool add = false);
    void ramps();

    Com<ID3D11Device> dev; Com<ID3D11DeviceContext> ctx; Com<IDXGISwapChain> swap;
    Com<ID3D11VertexShader> vsT, vsR, vsF;
    Com<ID3D11PixelShader> psT, psR, psSky, psDown, psUp, psTone;
    Com<ID3D11ComputeShader> csCells, csCoarse, csCompose, csBlend, csSlope, csYoung;
    Com<ID3D11InputLayout> ilT, ilR;
    Com<ID3D11Buffer> cbF, cbJ, gridV, gridI, instV, rivV;
    Com<ID3D11SamplerState> sLin, sClamp;
    Com<ID3D11DepthStencilState> dsOn, dsRead, dsOff;
    Com<ID3D11BlendState> blAlpha, blAdd;
    Com<ID3D11RasterizerState> rs;
    int gridCount = 0;
    std::vector<float> inst;

    Scene now, ice, earth[2], mix, blank, young;
    int slot[2] = {-1, -1}, iceAt = -1;
    float mixAt = -1;
    float youngAt = -1, youngMix = -1; bool youngWorld = false; V3 youngEye{};      // young を作ったときの時刻、もとの大地、視点
    bool hasWorld = false;
    Com<ID3D11Buffer> natB, cellB[2], coarseB[2], rotOldB, rotNewB, matB, palB, hitB;
    Com<ID3D11ShaderResourceView> natS, cellS[2], coarseS[2], rotOldS, rotNewS, matS, palS, tabS, tabCS, hitS;
    std::vector<uint32_t> tabNear;
    int tabN = 0, tabCN = 0;
    std::vector<uint16_t> natOwn, natWas; std::vector<int> natWhen; std::vector<uint32_t> natPx; int natStep = -1, natLayer = -1; float natPos = -1;
    struct Drift {                                                        // 5年ごとの変化の記録から、ある年のようすを作る
        std::vector<uint16_t> now, was; std::vector<int> when; int step = -1;
        void go(int t, int cells, const uint32_t* at, const uint16_t* cell, const uint16_t* val, int most, int add);
    } folk, creed;
    Tex nation, rampT;
    std::shared_ptr<History> hist[2];
    std::vector<float> riverQ;
};
