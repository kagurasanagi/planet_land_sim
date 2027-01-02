#include "render.h"
#include <algorithm>
#include <thread>
#include <wincodec.h>
#include "sh_terrain_vs.h"
#include "sh_terrain_ps.h"
#include "sh_terrain_rvs.h"
#include "sh_terrain_rps.h"
#include "sh_piece_pvs.h"
#include "sh_piece_pps.h"
#include "sh_sky_sky.h"
#include "sh_post_full.h"
#include "sh_post_down.h"
#include "sh_post_up.h"
#include "sh_post_tone.h"
#include "sh_compute_cells.h"
#include "sh_compute_coarse.h"
#include "sh_compute_compose.h"
#include "sh_compute_blend.h"
#include "sh_compute_slope.h"
#include "sh_compute_young.h"

namespace atlas {

static const int GRID = 64, SAMPLES = 4;
struct JobCB { UINT n, aux; float s, pad; };

static V3 cubeDir(int face, float U, float V) {
    float u = U * 2 - 1, v = V * 2 - 1;
    V3 d = face == 0 ? V3{1, -v, -u} : face == 1 ? V3{-1, -v, u} : face == 2 ? V3{u, 1, v} : face == 3 ? V3{u, -1, -v} : face == 4 ? V3{u, -v, 1} : V3{-u, -v, -1};
    return normalize(d);
}
int WorldInfo::at(V3 d, int m) const {
    float x = std::fabs(d.x), y = std::fabs(d.y), z = std::fabs(d.z), u, v;
    int f;
    if (x >= y && x >= z) { f = d.x > 0 ? 0 : 1; u = (d.x > 0 ? -d.z : d.z) / x; v = -d.y / x; }
    else if (y >= z) { f = d.y > 0 ? 2 : 3; u = d.x / y; v = (d.y > 0 ? d.z : -d.z) / y; }
    else { f = d.z > 0 ? 4 : 5; u = (d.z > 0 ? d.x : -d.x) / z; v = -d.y / z; }
    int i = std::min((int)((u * 0.5f + 0.5f) * m), m - 1), j = std::min((int)((v * 0.5f + 0.5f) * m), m - 1);
    return (f * m + j) * m + i;
}

bool Renderer::init(HWND hwnd, int w, int h, std::string& err) {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2; sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd; sd.SampleDesc.Count = 1; sd.Windowed = TRUE; sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    sd.BufferDesc.Width = w; sd.BufferDesc.Height = h;
    D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0, got;
    UINT flags = 0;
#ifdef _DEBUG
    flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif
    if (FAILED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, &fl, 1, D3D11_SDK_VERSION, &sd, &swap, &dev, &got, &ctx))) {
        err = "Direct3D 11 を使用できません（グラフィックスドライバーを確認）";
        return false;
    }
    { Com<IDXGIDevice> d; Com<IDXGIAdapter> a; DXGI_ADAPTER_DESC ad; if (SUCCEEDED(dev.As(&d)) && SUCCEEDED(d->GetAdapter(&a)) && SUCCEEDED(a->GetDesc(&ad))) gpuName = narrow(ad.Description); }
#define VS(v, b) dev->CreateVertexShader(b, sizeof b, nullptr, &v)
#define PS(v, b) dev->CreatePixelShader(b, sizeof b, nullptr, &v)
#define CS(v, b) dev->CreateComputeShader(b, sizeof b, nullptr, &v)
    VS(vsT, sh_terrain_vs); VS(vsR, sh_terrain_rvs); VS(vsP, sh_piece_pvs); VS(vsF, sh_post_full);
    PS(psT, sh_terrain_ps); PS(psR, sh_terrain_rps); PS(psP, sh_piece_pps); PS(psSky, sh_sky_sky); PS(psDown, sh_post_down); PS(psUp, sh_post_up); PS(psTone, sh_post_tone);
    CS(csCells, sh_compute_cells); CS(csCoarse, sh_compute_coarse); CS(csCompose, sh_compute_compose); CS(csBlend, sh_compute_blend); CS(csSlope, sh_compute_slope); CS(csYoung, sh_compute_young);
    D3D11_INPUT_ELEMENT_DESC a[] = {{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                    {"PATCH", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
                                    {"PATCHB", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1}};
    dev->CreateInputLayout(a, 3, sh_terrain_vs, sizeof sh_terrain_vs, &ilT);
    D3D11_INPUT_ELEMENT_DESC r[] = {{"A", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
                                    {"B", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
                                    {"TA", 0, DXGI_FORMAT_R8G8B8A8_SNORM, 0, 28, D3D11_INPUT_PER_INSTANCE_DATA, 1},
                                    {"TB", 0, DXGI_FORMAT_R8G8B8A8_SNORM, 0, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1},
                                    {"CC", 0, DXGI_FORMAT_R32G32_FLOAT, 1, 0, D3D11_INPUT_PER_INSTANCE_DATA, 0x7fffffff}};
    dev->CreateInputLayout(r, 5, sh_terrain_rvs, sizeof sh_terrain_rvs, &ilR);

    D3D11_INPUT_ELEMENT_DESC s3[] = {{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                     {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                     {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0}};
    dev->CreateInputLayout(s3, 3, sh_piece_pvs, sizeof sh_piece_pvs, &ilP);

    D3D11_BUFFER_DESC bd{};
    bd.Usage = D3D11_USAGE_DYNAMIC; bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bd.ByteWidth = sizeof(FrameCB); dev->CreateBuffer(&bd, nullptr, &cbF);
    bd.ByteWidth = sizeof(JobCB); dev->CreateBuffer(&bd, nullptr, &cbJ);
    // 地面の1区画（64×64マスと、すき間を隠すすそ）
    std::vector<V3> v;
    std::vector<uint16_t> ix;
    for (int j = 0; j <= GRID; j++) for (int i = 0; i <= GRID; i++) v.push_back({i / (float)GRID, j / (float)GRID, 0});
    auto quad = [&](int p, int q, int s, int t) { for (int k : {p, q, s, s, q, t}) ix.push_back((uint16_t)k); };
    for (int j = 0; j < GRID; j++) for (int i = 0; i < GRID; i++) { int k = j * (GRID + 1) + i; quad(k, k + 1, k + GRID + 1, k + GRID + 2); }
    for (int s = 0; s < 4; s++) {
        int b = (int)v.size();
        for (int i = 0; i <= GRID; i++) {
            float t = i / (float)GRID;
            v.push_back(s == 0 ? V3{t, 0, 1} : s == 1 ? V3{t, 1, 1} : s == 2 ? V3{0, t, 1} : V3{1, t, 1});
        }
        for (int i = 0; i < GRID; i++) {
            auto top = [&](int k) { return s == 0 ? k : s == 1 ? GRID * (GRID + 1) + k : s == 2 ? k * (GRID + 1) : k * (GRID + 1) + GRID; };
            quad(top(i), top(i + 1), b + i, b + i + 1);
        }
    }
    gridCount = (int)ix.size();
    D3D11_BUFFER_DESC vd{(UINT)(v.size() * sizeof(V3)), D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER};
    D3D11_SUBRESOURCE_DATA vs{v.data()};
    dev->CreateBuffer(&vd, &vs, &gridV);
    D3D11_BUFFER_DESC id{(UINT)(ix.size() * 2), D3D11_USAGE_IMMUTABLE, D3D11_BIND_INDEX_BUFFER};
    D3D11_SUBRESOURCE_DATA is{ix.data()};
    dev->CreateBuffer(&id, &is, &gridI);
    bd.ByteWidth = 4096 * 32; bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    dev->CreateBuffer(&bd, nullptr, &instV);

    D3D11_SAMPLER_DESC s{};
    s.Filter = D3D11_FILTER_ANISOTROPIC; s.MaxAnisotropy = 8; s.MaxLOD = 99;
    s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    dev->CreateSamplerState(&s, &sLin);
    s.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    dev->CreateSamplerState(&s, &sClamp);
    D3D11_DEPTH_STENCIL_DESC d{};
    d.DepthEnable = TRUE; d.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL; d.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;
    dev->CreateDepthStencilState(&d, &dsOn);
    d.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    dev->CreateDepthStencilState(&d, &dsRead);
    d.DepthEnable = FALSE;
    dev->CreateDepthStencilState(&d, &dsOff);
    D3D11_BLEND_DESC b{};
    auto& t = b.RenderTarget[0];
    t.BlendEnable = TRUE; t.SrcBlend = D3D11_BLEND_SRC_ALPHA; t.DestBlend = D3D11_BLEND_INV_SRC_ALPHA; t.BlendOp = t.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    t.SrcBlendAlpha = D3D11_BLEND_ZERO; t.DestBlendAlpha = D3D11_BLEND_ONE; t.RenderTargetWriteMask = 15;
    dev->CreateBlendState(&b, &blAlpha);
    t.SrcBlend = D3D11_BLEND_BLEND_FACTOR; t.DestBlend = D3D11_BLEND_INV_BLEND_FACTOR;
    dev->CreateBlendState(&b, &blAdd);
    D3D11_RASTERIZER_DESC rd{D3D11_FILL_SOLID, D3D11_CULL_NONE};
    rd.DepthClipEnable = TRUE; rd.MultisampleEnable = TRUE;
    dev->CreateRasterizerState(&rd, &rs);

    ramps();
    uint32_t zero[6] = {};
    float zf[6 * 4] = {};
    blank.H = cube(1, DXGI_FORMAT_R32_FLOAT, false, false, zf, 4);
    blank.G = blank.M = blank.Q = blank.C = cube(1, DXGI_FORMAT_R32G32B32A32_FLOAT, false, false, zf, 16);
    blank.I = cube(1, DXGI_FORMAT_R8G8B8A8_UINT, false, false, zero, 4, true);
    nation = cube(1, DXGI_FORMAT_R16_UINT, false, false, zero, 2, true);
    std::vector<float> q(256, 0);
    for (int i = 0; i < 64; i++) q[i * 4 + 3] = 1;
    upload(matB, matS, q.data(), 16, 64); upload(rotOldB, rotOldS, q.data(), 16, 64); upload(rotNewB, rotNewS, q.data(), 16, 64);
    resize(w, h);
    return true;
}

// ---- 資源を作る ------------------------------------------------------------
Tex Renderer::cube(int n, DXGI_FORMAT f, bool mips, bool uav, const void* data, int pitch, bool array) {
    Tex r; r.n = n;
    int m = 1;
    if (mips) while ((n >> m) > 0) m++;
    D3D11_TEXTURE2D_DESC d{(UINT)n, (UINT)n, (UINT)m, 6, f, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, array ? 0u : D3D11_RESOURCE_MISC_TEXTURECUBE};
    if (uav) d.BindFlags |= D3D11_BIND_UNORDERED_ACCESS;
    if (mips) { d.BindFlags |= D3D11_BIND_RENDER_TARGET; d.MiscFlags |= D3D11_RESOURCE_MISC_GENERATE_MIPS; }
    if (FAILED(dev->CreateTexture2D(&d, nullptr, &r.t))) return r;
    D3D11_SHADER_RESOURCE_VIEW_DESC s{};
    s.Format = f;
    if (array) { s.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY; s.Texture2DArray = {0, (UINT)m, 0, 6}; }
    else { s.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBE; s.TextureCube = {0, (UINT)m}; }
    dev->CreateShaderResourceView(r.t.Get(), &s, &r.srv);
    if (uav) {
        D3D11_UNORDERED_ACCESS_VIEW_DESC u{};
        u.Format = f; u.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2DARRAY; u.Texture2DArray = {0, 0, 6};
        dev->CreateUnorderedAccessView(r.t.Get(), &u, &r.uav);
    }
    if (data) {
        for (int k = 0; k < 6; k++) ctx->UpdateSubresource(r.t.Get(), D3D11CalcSubresource(0, k, m), nullptr, (const uint8_t*)data + (size_t)k * n * n * pitch, n * pitch, 0);
        if (mips) ctx->GenerateMips(r.srv.Get());
    }
    return r;
}
Tex Renderer::target(int w, int h, DXGI_FORMAT f, int samples, bool srv) {
    Tex r; r.n = w;
    D3D11_TEXTURE2D_DESC d{(UINT)w, (UINT)h, 1, 1, f, {(UINT)samples, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET};
    if (srv) d.BindFlags |= D3D11_BIND_SHADER_RESOURCE;
    dev->CreateTexture2D(&d, nullptr, &r.t);
    if (r.t) { dev->CreateRenderTargetView(r.t.Get(), nullptr, &r.rtv); if (srv) dev->CreateShaderResourceView(r.t.Get(), nullptr, &r.srv); }
    return r;
}
void Renderer::upload(Com<ID3D11Buffer>& b, Com<ID3D11ShaderResourceView>& s, const void* data, UINT stride, UINT count) {
    D3D11_BUFFER_DESC d{};
    if (b) b->GetDesc(&d);
    if (!b || d.ByteWidth != stride * count) {
        d = {stride * count, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, stride};
        b.Reset(); s.Reset();
        dev->CreateBuffer(&d, nullptr, &b);
        dev->CreateShaderResourceView(b.Get(), nullptr, &s);
    }
    ctx->UpdateSubresource(b.Get(), 0, nullptr, data, 0, 0);
}
void Renderer::resize(int w, int h) {
    if (w <= 0 || h <= 0) return;
    if (screen.w) { screen = Canvas(); ctx->ClearState(); ctx->Flush(); swap->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0); }
    prepare(screen, w, h, false);
}
void Renderer::prepare(Canvas& c, int w, int h, bool own) {
    if (c.w == w && c.h == h) return;
    c = Canvas();
    c.w = w; c.h = h;
    if (own) c.out = target(w, h, DXGI_FORMAT_R8G8B8A8_UNORM, 1, true);
    else { swap->GetBuffer(0, IID_PPV_ARGS(&c.out.t)); dev->CreateRenderTargetView(c.out.t.Get(), nullptr, &c.out.rtv); }
    const auto F = DXGI_FORMAT_R16G16B16A16_FLOAT;
    c.msaa = target(w, h, F, SAMPLES, false);
    c.resolved = target(w, h, F, 1, true);
    c.hdr = target(w, h, F, 1, true);
    for (int i = 0; i < 7; i++) c.bloomT[i] = target(std::max(w >> (i + 1), 1), std::max(h >> (i + 1), 1), DXGI_FORMAT_R11G11B10_FLOAT, 1, true);
    D3D11_TEXTURE2D_DESC d{(UINT)w, (UINT)h, 1, 1, DXGI_FORMAT_R32_TYPELESS, {SAMPLES, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE};
    dev->CreateTexture2D(&d, nullptr, &c.depth);
    D3D11_DEPTH_STENCIL_VIEW_DESC v{DXGI_FORMAT_D32_FLOAT, D3D11_DSV_DIMENSION_TEXTURE2DMS};
    dev->CreateDepthStencilView(c.depth.Get(), &v, &c.dsv);
    D3D11_SHADER_RESOURCE_VIEW_DESC s{DXGI_FORMAT_R32_FLOAT, D3D11_SRV_DIMENSION_TEXTURE2DMS};
    dev->CreateShaderResourceView(c.depth.Get(), &s, &c.depthS);
}
void Renderer::reset() {
    now = ice = mix = earth[0] = earth[1] = Scene();
    slot[0] = slot[1] = iceAt = -1; mixAt = youngAt = -1; hasWorld = false;
    hist[0].reset(); hist[1].reset();
    tabS.Reset(); tabCS.Reset(); tabNear.clear(); rl = {}; natPos = -1; world = WorldInfo(); rivV.Reset(); riverQ.clear(); riverCount = 0; roadV.Reset(); roadOf = nullptr; roadAt = -1; roadCount = 0;
}

// ---- 色の表 ----------------------------------------------------------------
void Renderer::ramps() {
    struct S { float v; int r, g, b; };
    std::vector<std::vector<S>> R(16);
    R[0] = {{-9000, 14, 30, 74}, {-6000, 28, 62, 118}, {-4000, 50, 96, 154}, {-2500, 78, 130, 182}, {-200, 138, 184, 214}, {-60, 168, 206, 226}, {-1, 188, 220, 234},
            {0, 98, 150, 96}, {150, 138, 178, 112}, {400, 190, 202, 134}, {900, 222, 200, 134}, {1600, 202, 160, 100}, {2800, 166, 116, 80}, {4200, 140, 104, 92}, {6000, 240, 238, 236}, {9000, 255, 255, 255}};
    R[1] = {{0, 255, 214, 120}, {20, 240, 140, 70}, {60, 196, 70, 90}, {110, 110, 50, 120}, {180, 40, 36, 90}};
    R[2] = {{5, 24, 44, 84}, {12, 44, 90, 130}, {25, 120, 170, 160}, {36, 214, 210, 160}, {46, 222, 150, 80}, {58, 170, 60, 50}, {72, 90, 20, 50}};
    R[3] = {{-40, 110, 80, 160}, {-20, 80, 110, 200}, {-8, 120, 180, 230}, {0, 220, 240, 245}, {8, 190, 220, 150}, {16, 250, 225, 120}, {24, 240, 150, 70}, {32, 180, 40, 40}};
    R[4] = {{0, 240, 220, 170}, {200, 225, 215, 150}, {500, 170, 205, 130}, {1000, 90, 175, 130}, {2000, 40, 125, 160}, {4000, 40, 60, 140}};
    R[5] = {{0, 238, 234, 222}, {0.3f, 232, 218, 176}, {1.5f, 226, 178, 110}, {4, 206, 116, 74}, {8, 150, 52, 58}, {14, 84, 22, 50}};
    R[6] = {{0, 232, 230, 222}, {300, 70, 40, 90}, {5000, 60, 90, 150}, {15000, 70, 160, 150}, {30000, 190, 205, 110}, {45000, 236, 170, 80}, {60000, 200, 60, 50}};
    auto& px = rampPx;
    px.assign(512 * 16, 0xff808080);
    for (int j = 0; j < 16; j++) {
        auto& s = R[j];
        if (s.empty()) continue;
        for (int i = 0; i < 512; i++) {
            float v = mixf(s.front().v, s.back().v, i / 511.0f);
            size_t k = 1;
            while (k + 1 < s.size() && s[k].v < v) k++;
            float t = clampf((v - s[k - 1].v) / (s[k].v - s[k - 1].v), 0, 1);
            auto c = [&](int a, int b) { return (uint32_t)(mixf((float)a, (float)b, t) + 0.5f); };
            px[j * 512 + i] = c(s[k - 1].r, s[k].r) | c(s[k - 1].g, s[k].g) << 8 | c(s[k - 1].b, s[k].b) << 16 | 0xff000000;
        }
    }
    D3D11_TEXTURE2D_DESC d{512, 16, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE};
    D3D11_SUBRESOURCE_DATA s{px.data(), 512 * 4};
    dev->CreateTexture2D(&d, &s, &rampT.t);
    dev->CreateShaderResourceView(rampT.t.Get(), nullptr, &rampT.srv);

    auto rgb = [](int r, int g, int b) { return (uint32_t)(r | g << 8 | b << 16); };
    palette.assign(4096, rgb(200, 200, 200));
    auto hue = [&](float h, float s, float v) {
        auto f = [&](float n) { float k = std::fmod(n + h * 6, 6.0f); return (int)(255 * v * (1 - s * clampf(std::fmin(k, 4 - k), 0, 1))); };
        return rgb(f(5), f(3), f(1));
    };
    for (int i = 0; i < 256; i++) palette[i] = hue(std::fmod(i * 0.61803f, 1.0f), 0.35f + 0.12f * (i % 3), 0.92f - 0.08f * (i % 2));
    static const int P[16][3] = {{20, 34, 60}, {57, 135, 229}, {0, 131, 0}, {213, 81, 129}, {201, 133, 0}, {25, 158, 112}, {217, 89, 38}, {144, 133, 233}, {230, 103, 103}, {150, 196, 240}, {120, 170, 70}, {240, 170, 190}, {250, 200, 90}, {110, 210, 180}, {130, 80, 40}, {90, 80, 160}};
    for (int i = 1; i < 255; i++) { auto& c = P[(i - 1) % 15 + 1]; palette[256 + i] = rgb(c[0], c[1], c[2]); }
    palette[256 + 255] = rgb(150, 150, 145);
    static const int B[19][3] = {{40, 78, 130}, {16, 84, 40}, {46, 122, 52}, {152, 166, 64}, {60, 142, 86}, {104, 164, 84}, {84, 146, 110}, {52, 116, 100}, {40, 92, 86}, {92, 132, 118}, {124, 150, 130}, {172, 158, 92}, {214, 196, 104}, {190, 198, 124}, {164, 176, 164}, {236, 212, 156}, {208, 190, 158}, {214, 220, 222}, {246, 250, 252}};
    for (int i = 0; i < 19; i++) palette[3840 + i] = rgb(B[i][0], B[i][1], B[i][2]);
    palette[3840] = rgb(170, 170, 130);
    upload(palB, palS, palette.data(), 4, 4096);
}

// ---- 前もって行う計算 --------------------------------------------------------
void Renderer::dispatch(ID3D11ComputeShader* cs, int n, float s, std::initializer_list<std::pair<int, ID3D11ShaderResourceView*>> in, std::initializer_list<std::pair<int, ID3D11UnorderedAccessView*>> out, UINT aux, float pad) {
    D3D11_MAPPED_SUBRESOURCE m;
    ctx->Map(cbJ.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m);
    *(JobCB*)m.pData = {(UINT)n, aux, s, pad};
    ctx->Unmap(cbJ.Get(), 0);
    ctx->CSSetShader(cs, nullptr, 0);
    ctx->CSSetConstantBuffers(1, 1, cbJ.GetAddressOf());
    ID3D11SamplerState* sm[] = {sLin.Get(), sClamp.Get()};
    ctx->CSSetSamplers(0, 2, sm);
    for (auto& i : in) ctx->CSSetShaderResources(i.first, 1, &i.second);
    for (auto& o : out) ctx->CSSetUnorderedAccessViews(o.first, 1, &o.second, nullptr);
    ctx->Dispatch((n + 7) / 8, (n + 7) / 8, 6);
    ID3D11UnorderedAccessView* nu[4] = {};
    ID3D11ShaderResourceView* ns[12] = {};
    ctx->CSSetUnorderedAccessViews(0, 4, nu, nullptr);
    ctx->CSSetShaderResources(0, 12, ns);
}
void Renderer::slope(Scene& s) {
    ctx->GenerateMips(s.H.srv.Get());
    dispatch(csSlope.Get(), s.n, 0, {{2, s.H.srv.Get()}}, {{1, s.G.uav.Get()}});
    ctx->GenerateMips(s.G.srv.Get());
}
bool Renderer::table(Planet& p, int f, Com<ID3D11ShaderResourceView>& out, int& n) {
    const Chunk* g = nullptr;
    for (auto& i : p.grids) if ((int)i.second.js["f"].n() == f) g = &i.second;
    if (!g) return false;
    Arrays a = p.load(*g);
    n = (int)g->js["cube"].n();
    size_t k = (size_t)n * n * 6;
    for (auto c : {"a", "b", "c", "wa", "wb"}) if (a[c].n != k) return false;
    std::vector<uint32_t> t(k * 4);
    auto A = a["a"].as<uint32_t>(), B = a["b"].as<uint32_t>(), C = a["c"].as<uint32_t>(); auto X = a["wa"].as<uint16_t>(), Y = a["wb"].as<uint16_t>();
    for (size_t i = 0; i < k; i++) { t[4 * i] = A[i]; t[4 * i + 1] = B[i]; t[4 * i + 2] = C[i]; t[4 * i + 3] = X[i] | (uint32_t)Y[i] << 16; }
    tabNear.assign(A, A + k);                                  // 細かい格子のほうを後で読むので、そちらが残る
    Com<ID3D11Buffer> b;
    out.Reset();
    upload(b, out, t.data(), 16, (UINT)k);
    return out != nullptr;
}

bool Renderer::setHistory(Planet& p, float index, bool wait) {
    if (p.frames.empty()) return false;
    const auto F = DXGI_FORMAT_R16G16B16A16_FLOAT;
    if (!tabS) {
        int f = (int)p.meta["f"].n();
        if (!table(p, 64, tabCS, tabCN) || !table(p, f, tabS, tabN)) { tabS.Reset(); return false; }
        for (Scene* s : {&earth[0], &earth[1], &mix}) {
            s->n = tabN;
            s->H = cube(tabN, DXGI_FORMAT_R32_FLOAT, s == &mix, true);
            if (s == &mix) s->G = cube(tabN, F, true, true);
            s->M = cube(tabN, DXGI_FORMAT_R8G8B8A8_UNORM, false, true);
            s->I = cube(tabN, DXGI_FORMAT_R8G8B8A8_UINT, false, true, nullptr, 0, true);
            s->C = cube(tabCN, F, false, true);
            s->Q = cube(tabCN, F, false, true);
        }
    }
    int last = (int)p.frames.size() - 1, a = std::min(std::max((int)std::floor(index), 0), last), b = std::min(a + 1, last);
    float s = clampf(index - a, 0, 1);
    if (a == b) s = 0;
    int want[2] = {a, b};
    std::shared_ptr<History> h[2] = {p.history(a, wait), p.history(b, wait)};
    for (int k = 2; k <= 6; k++) p.prefetch(a + k);
    if (!h[0] || !h[1]) return mixAt >= 0;                     // まだ読めていない。前の絵のまま
    if (slot[0] != a && slot[1] == a) { std::swap(earth[0], earth[1]); std::swap(slot[0], slot[1]); }
    bool fresh = false;
    hist[0] = h[0]; hist[1] = h[1];
    for (int k = 0; k < 2; k++) {
        if (slot[k] == want[k]) continue;
        if (h[k]->cells.size() != (size_t)(10 * p.meta["f"].n() * p.meta["f"].n() + 2) * 2) return false;
        upload(cellB[k], cellS[k], h[k]->cells.data(), 8, (UINT)h[k]->cells.size() / 2);
        upload(coarseB[k], coarseS[k], h[k]->coarse.data(), 8, (UINT)h[k]->coarse.size() / 2);
        auto& e = earth[k];
        dispatch(csCells.Get(), tabN, 0, {{0, tabS.Get()}, {1, cellS[k].Get()}}, {{0, e.H.uav.Get()}, {1, e.M.uav.Get()}, {2, e.I.uav.Get()}});
        dispatch(csCoarse.Get(), tabCN, 0, {{0, tabCS.Get()}, {1, coarseS[k].Get()}}, {{1, e.C.uav.Get()}, {3, e.Q.uav.Get()}});
        slot[k] = want[k];
        fresh = true;
    }
    if (!fresh && mixAt == a + s) return true;
    if (a != b) { upload(rotOldB, rotOldS, h[1]->rotOld, 16, 64); upload(rotNewB, rotNewS, h[1]->rotNew, 16, 64); }
    Quat m[64];
    for (int i = 0; i < 64; i++) m[i] = mul(conj(h[0]->sum[i]), a != b ? conj(part(h[1]->rotOld[i], s)) : Quat());
    upload(matB, matS, m, 16, 64);
    auto &A = earth[0], &B = earth[1];
    dispatch(csCompose.Get(), tabN, s, {{2, A.H.srv.Get()}, {3, B.H.srv.Get()}, {4, A.M.srv.Get()}, {5, B.M.srv.Get()}, {6, A.I.srv.Get()}, {7, B.I.srv.Get()}, {8, rotOldS.Get()}, {9, rotNewS.Get()}},
             {{0, mix.H.uav.Get()}, {1, mix.M.uav.Get()}, {2, mix.I.uav.Get()}});
    dispatch(csBlend.Get(), tabCN, s, {{4, A.C.srv.Get()}, {5, B.C.srv.Get()}}, {{1, mix.C.uav.Get()}});
    dispatch(csBlend.Get(), tabCN, s, {{4, A.Q.srv.Get()}, {5, B.Q.srv.Get()}}, {{1, mix.Q.uav.Get()}});
    slope(mix);
    mixAt = a + s;
    return true;
}

static std::vector<float> heights(const Array& z) {
    std::vector<float> h(z.n);
    auto p = z.as<int16_t>();
    for (size_t i = 0; i < z.n; i++) h[i] = p[i] * 2.0f;
    return h;
}
static std::vector<float> climate(const Array& t, const Array& r) {
    std::vector<float> c(t.n * 2);
    auto a = t.as<int16_t>(); auto b = r.as<uint8_t>();
    for (size_t i = 0; i < t.n; i++) { c[2 * i] = a[i] / 100.0f; float v = b[i] / 100.0f; c[2 * i + 1] = v * v; }
    return c;
}

bool Renderer::setIce(Planet& p, int i) {
    if (i < 0 || i >= (int)p.fine.size()) return false;
    if (iceAt == i) return true;
    Arrays a = p.load(p.fine[i]);
    int n = (int)p.fine[i].js["cube"].n(), c = (int)p.fine[i].js["cubec"].n();
    if (a["z"].n != (size_t)n * n * 6 || a["temp"].n != (size_t)c * c * 6 || a["rain"].n != a["temp"].n) return false;
    ice = blank;
    ice.n = n;
    ice.H = cube(n, DXGI_FORMAT_R32_FLOAT, true, false, heights(a["z"]).data(), 4);
    ice.G = cube(n, DXGI_FORMAT_R16G16B16A16_FLOAT, true, true);
    ice.C = cube(c, DXGI_FORMAT_R32G32_FLOAT, false, false, climate(a["temp"], a["rain"]).data(), 8);
    slope(ice);
    iceAt = i;
    return true;
}

bool Renderer::setWorld(Planet& p) {
    if (hasWorld) return true;
    if (!p.world) return false;
    const Json& js = p.world->js;
    Arrays a = p.load(*p.world);
    int n = (int)js["cube"].n(), c = (int)js["cubec"].n();
    size_t k = (size_t)n * n * 6, kc = (size_t)c * c * 6;
    for (auto f : {"z", "sea", "ice", "lake", "salt", "wet", "biome", "country", "lang", "plate", "dens"}) if (a[f].n != k) return false;
    for (auto f : {"temp", "rain", "arrive"}) if (a[f].n != kc) return false;
    now = Scene();
    now.n = n;
    now.H = cube(n, DXGI_FORMAT_R32_FLOAT, true, false, heights(a["z"]).data(), 4);
    now.G = cube(n, DXGI_FORMAT_R16G16B16A16_FLOAT, true, true);
    now.C = cube(c, DXGI_FORMAT_R32G32_FLOAT, false, false, climate(a["temp"], a["rain"]).data(), 8);
    {
        std::vector<uint32_t> m(k);
        auto s = a["sea"].as<uint8_t>(), i = a["ice"].as<uint8_t>(), l = a["lake"].as<uint8_t>(), w = a["wet"].as<uint8_t>();
        for (size_t j = 0; j < k; j++) m[j] = s[j] | i[j] << 8 | l[j] << 16 | (uint32_t)w[j] << 24;
        now.M = cube(n, DXGI_FORMAT_R8G8B8A8_UNORM, true, false, m.data(), 4);
    }
    {
        std::vector<uint16_t> m(k * 4);
        auto b = a["biome"].as<uint8_t>(), s = a["salt"].as<uint8_t>(); auto u = a["country"].as<uint16_t>(), l = a["lang"].as<uint16_t>(), q = a["plate"].as<uint16_t>();
        for (size_t j = 0; j < k; j++) { m[4 * j] = (uint16_t)(b[j] | (s[j] > 127) << 8); m[4 * j + 1] = u[j]; m[4 * j + 2] = l[j]; m[4 * j + 3] = q[j]; }
        now.I = cube(n, DXGI_FORMAT_R16G16B16A16_UINT, false, false, m.data(), 8, true);
    }
    {
        std::vector<uint8_t> m(k * 2);
        auto d = a["dens"].as<uint8_t>(), r = a["arrive"].as<uint8_t>(); world.arrive.assign(r, r + kc);
        for (int f = 0; f < 6; f++) for (int j = 0; j < n; j++) {
            float y = clampf((j + 0.5f) / n * c - 0.5f, 0, c - 1.001f); int y0 = (int)y; float fy = y - y0;
            for (int i = 0; i < n; i++) {
                float x = clampf((i + 0.5f) / n * c - 0.5f, 0, c - 1.001f); int x0 = (int)x; float fx = x - x0;
                const uint8_t* q = r + ((size_t)f * c + y0) * c + x0;
                size_t o = ((size_t)f * n + j) * n + i;
                m[2 * o] = d[o];
                m[2 * o + 1] = (uint8_t)(mixf(mixf(q[0], q[1], fx), mixf(q[c], q[c + 1], fx), fy) + 0.5f);
            }
        }
        now.Q = cube(n, DXGI_FORMAT_R8G8_UNORM, true, false, m.data(), 2);
    }
    slope(now);
    // 国・語族・プレートの色
    auto put = [&](int at, const char* f, int lim) { auto s = a[f].as<uint8_t>(); int q = std::min((int)a[f].n / 3, lim); for (int i = 0; i < q; i++) palette[at + 1 + i] = s[3 * i] | s[3 * i + 1] << 8 | s[3 * i + 2] << 16; };
    put(512, "ccol", 1000); put(3584, "pcol", 250);
    {
        auto f = a["fam"].as<uint16_t>(); int q = std::min((int)a["fam"].n, 2040);
        std::map<int, float> size; std::map<int, int> rank;
        for (int i = 0; i < q; i++) size[f[i]] += js["langs"][i]["speakers"].f();
        std::vector<std::pair<float, int>> o;
        for (auto& s : size) o.push_back({-s.second, s.first});
        std::sort(o.begin(), o.end());
        for (int i = 0; i < (int)o.size(); i++) rank[o[i].second] = i;
        for (int i = 0; i < q; i++) {
            int r = rank[f[i]];
            float h = std::fmod(r * 0.61803f + ((i * 7919) % 100 - 50) * 0.0004f + 1, 1.0f), s = r < 24 ? 0.42f : 0.16f, v = 0.72f + 0.22f * ((i * 104729) % 100) / 100.0f;
            auto g = [&](float x) { float t = std::fmod(x + h * 6, 6.0f); return (uint32_t)(255 * v * (1 - s * clampf(std::fmin(t, 4 - t), 0, 1))); };
            palette[1536 + 1 + i] = g(5) | g(3) << 8 | g(1) << 16;
        }
    }
    upload(palB, palS, palette.data(), 4, 4096);
    // 川
    const size_t rn = a["rivers"].n / 10;
    auto rv = a["rivers"].as<float>();
    const std::vector<float> seg = riverLines(rv, rn);
    riverQ.resize(rn); for (size_t i = 0; i < rn; i++) riverQ[i] = rv[i * 10 + 9];
    if (!seg.empty()) {
        D3D11_BUFFER_DESC d{(UINT)(seg.size() * 4), D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER};
        D3D11_SUBRESOURCE_DATA s{seg.data()};
        dev->CreateBuffer(&d, &s, &rivV);
    }
    world.n = n; world.nc = c;
    auto copy = [&](auto& v, const char* f) { using T = std::remove_reference_t<decltype(v[0])>; v.assign(a[f].as<T>(), a[f].as<T>() + a[f].n); };
    copy(world.z, "z"); copy(world.temp, "temp"); copy(world.biome, "biome"); copy(world.ice, "ice"); copy(world.sea, "sea"); copy(world.lake, "lake"); copy(world.rain, "rain"); copy(world.country, "country"); copy(world.lang, "lang");
    { const int m = n / 4; auto d = a["dens"].as<uint8_t>(); world.dens.resize((size_t)m * m * 6); for (int f = 0; f < 6; f++) for (int y = 0; y < m; y++) for (int x = 0; x < m; x++) world.dens[((size_t)f * m + y) * m + x] = d[((size_t)f * n + y * 4 + 2) * n + x * 4 + 2]; }
    world.landCount.assign(1002, 0);                         // -1000m〜1000m を2m刻みで。立方体の画素は面の端ほど小さいので、面積で重みをつける
    {
        std::vector<double> cnt(1002, 0); double total = 0;
        for (int f = 0; f < 6; f++) for (int j = 0; j < n; j += 2) for (int i = 0; i < n; i += 2) {
            float u = (i + 0.5f) / n * 2 - 1, v = (j + 0.5f) / n * 2 - 1, r = 1 + u * u + v * v; double w = 1 / (r * std::sqrt(r));
            size_t o = ((size_t)f * n + j) * n + i;
            int h = std::min(std::max((int)world.z[o] + 500, 0), 1001);
            if (world.sea[o] > 127 && h > 500) h = 500;
            if (world.sea[o] <= 127 && h <= 500) h = 501;
            cnt[h] += w; total += w;
        }
        for (int i = 1000; i >= 0; i--) cnt[i] += cnt[i + 1];
        for (int i = 0; i < 1002; i++) world.landCount[i] = (uint32_t)(cnt[i] / total * 1e6);
    }
    hasWorld = true;
    return true;
}

// 国の移り変わり。pos歩目の持ち主を、はじめからの変化をたどって求める
int Renderer::nationAt(V3 d) const { return rl.map.empty() ? 0 : rl.map[world.at(d, rl.mapN)]; }
void Renderer::Drift::go(int t, int cells, const uint32_t* at, const uint16_t* cell, const uint16_t* val, int most, int add) {
    if (step < 0 || t < step) { now.assign(cells, 0); was = now; when.assign(cells, -1000); step = -1; }
    int s = std::max(step, 0);                                              // その変化が起きた時期。飛ばして進んだときも、古い変化を今のことにしない
    for (uint32_t k = step < 0 ? 0 : at[step + 1]; k < at[t + 1]; k++) {
        while (k >= at[s + 1]) s++;
        int c = cell[k], f = val[k];
        if (c >= cells || f >= most) continue;
        bool first = add && !now[c];
        was[c] = now[c]; now[c] = (uint16_t)(f + add);
        when[c] = first ? -1000 : s * 5;
    }
    step = t;
}
bool Renderer::setNation(Planet& p, float pos, int layer, const Story* st) {
    if (!p.realm) return false;
    if (!rl.steps) {
        Arrays a = p.load(*p.realm);
        int n = (int)p.realm->js["cube"].n(), cells = (int)p.realm->js["cells"].n(), steps = (int)p.realm->js["steps"].n();
        if (a["map"].n != (size_t)n * n * 6 || a["at"].n != (size_t)steps + 1 || a["cell"].n != a["own"].n || a["at"].as<uint32_t>()[steps] != a["cell"].n) return false;
        nation = cube(n, DXGI_FORMAT_R16_UINT, false, false, a["map"].bytes.data(), 2, true);
        rl.mapN = n / 4; rl.map.resize((size_t)rl.mapN * rl.mapN * 6);           // 押した場所の国を調べるための、粗い控え
        { auto m = a["map"].as<uint16_t>(); for (int f = 0; f < 6; f++) for (int y = 0; y < rl.mapN; y++) for (int x = 0; x < rl.mapN; x++) rl.map[((size_t)f * rl.mapN + y) * rl.mapN + x] = m[((size_t)f * n + y * 4 + 2) * n + x * 4 + 2]; }
        rl.at.assign(a["at"].as<uint32_t>(), a["at"].as<uint32_t>() + steps + 1);
        rl.cell.assign(a["cell"].as<uint16_t>(), a["cell"].as<uint16_t>() + a["cell"].n);
        rl.own.assign(a["own"].as<uint16_t>(), a["own"].as<uint16_t>() + a["own"].n);
        auto c = a["rgb"].as<uint8_t>();
        rl.rgb.resize(a["rgb"].n / 3);
        for (size_t i = 0; i < rl.rgb.size(); i++) rl.rgb[i] = c[3 * i] | c[3 * i + 1] << 8 | c[3 * i + 2] << 16;
        for (auto& v : rl.own) if (v >= rl.rgb.size()) v = 0;
        for (auto [v, f] : {std::pair{&rl.states, "states"}, {&rl.cities, "cities"}, {&rl.top, "top"}}) { v->assign(a[f].as<uint16_t>(), a[f].as<uint16_t>() + a[f].n); v->resize(steps); }
        if (a.count("mon") && a["mon"].n == a["cell"].n && a["mon"].bytes.size() >= a["mon"].n) { auto m = a["mon"].as<uint8_t>(); rl.mon.assign(m, m + a["mon"].n); } else rl.mon.clear();
        pastAt = -1; pastMap.clear();
        rl.steps = steps; rl.cells = cells; natStep = folk.step = creed.step = unit.step = guardStep = -1; natPos = -1; held.clear(); heldRow = 0;
        natNb.assign(cells, {});                                                 // となり合う領域。粗い控えの画素どうしを比べる
        auto join = [&](int p, int q) { if (!p || !q || p == q || p > cells || q > cells) return; for (auto [x, y] : {std::pair{p, q}, {q, p}}) { auto& v = natNb[x - 1]; if (std::find(v.begin(), v.end(), (uint16_t)(y - 1)) == v.end()) v.push_back((uint16_t)(y - 1)); } };
        const int N = rl.mapN;
        for (int f = 0; f < 6; f++) for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
            const int p = rl.map[((size_t)f * N + y) * N + x]; if (!p) continue;
            for (auto [i, j] : {std::pair{1, 0}, {0, 1}}) join(p, x + i < N && y + j < N ? rl.map[((size_t)f * N + y + j) * N + x + i] : rl.map[world.at(cubeDir(f, (x + i + 0.5f) / N, (y + j + 0.5f) / N), N)]);
        }
    }
    if (pos == natPos && layer == natLayer && natMarch.empty() && natFront.empty() && !natMarched && natFocus == natSeen && natFade == natFadeSeen && natHeld == natHeldSeen) return true;
    natMarched = !natMarch.empty() || !natFront.empty();
    natSeen = natFocus; natFadeSeen = natFade; natHeldSeen = natHeld;
    int to = std::min(std::max((int)pos, 0), rl.steps - 1);
    if (natStep < 0 || to < natStep) { natOwn.assign(rl.cells, 0); natWas = natOwn; natWhen.assign(rl.cells, -1000); natStep = -1; }
    for (int s = natStep + 1; s <= to; s++) for (uint32_t k = rl.at[s]; k < rl.at[s + 1]; k++) {
        int c = rl.cell[k];
        if (c >= rl.cells) continue;
        natWas[c] = natOwn[c]; natOwn[c] = rl.own[k]; natWhen[c] = s ? s + (rl.mon.empty() ? 0 : std::min((int)rl.mon[k], 11) / 12.0f) : -1000;
    }
    natStep = to; natPos = pos; natLayer = layer;
    if (st && st->ready && st->folkSteps > 0) {                                  // 民族は5年ごと
        folk.go(std::min(to / 5, st->folkSteps - 1), rl.cells, st->fc_at, st->fc_cell, st->fc_folk, st->folks, 1);
        if (st->faithSteps > 0) creed.go(std::min(to / 5, st->faithSteps - 1), rl.cells, st->fh_at, st->fh_cell, st->fh_faith, st->faiths, 0);
        else if (layer == CREED) layer = COUNTRY;
    } else layer = COUNTRY;
    natNow = natOwn;
    for (int c = 0; c < rl.cells; c++) if (natWhen[c] > pos + 1e-3f) natNow[c] = natWas[c];                  // この年の、あとの月に変わる土地
    held.resize(rl.cells, 0);
    if (st && st->heldRows > 0) {                                                // 占領
        const int T = (int)((pos + 1e-4f) * 12), yr = std::min(to, st->end);
        int k = (int)st->oc_at[std::max(yr, 0)];
        while (k < st->heldRows && st->oc_t[k] <= T) k++;
        if (k < heldRow) { std::fill(held.begin(), held.end(), (uint16_t)0); heldRow = 0; }
        for (; heldRow < k; heldRow++) if (st->oc_cell[heldRow] < rl.cells) held[st->oc_cell[heldRow]] = st->oc_state[heldRow];
    }
    if (st && st->unitSteps > 0) unit.go(std::min(to / 10, st->unitSteps - 1), rl.cells, st->ul_at, st->ul_cell, st->ul_unit, st->units + 1, 0);
    else unit.now.assign(rl.cells, 0);
    if (layer == GARRISON && (!st || st->guardSteps <= 0)) layer = COUNTRY;
    if (layer == GARRISON) if (int g = std::min(to / 10, st->guardSteps - 1); g != guardStep) {
        guardStep = g; guard.assign(rl.cells, 0);
        for (uint32_t k = st->gd_at[g]; k < st->gd_at[g + 1]; k++) if (st->gd_cell[k] < rl.cells) guard[st->gd_cell[k]] = st->gd_men[k];
    }
    auto blend = [](uint32_t a, uint32_t b, float t) { uint32_t o = 0; for (int i = 0; i < 24; i += 8) o |= (uint32_t)std::lround((a >> i & 255) * (1 - t) + (b >> i & 255) * t) << i; return o; };
    auto pale = [&](uint32_t a, float t) { uint32_t g = (uint32_t)((a & 255) * 0.1f + (a >> 8 & 255) * 0.6f + (a >> 16 & 255) * 0.3f); g = (g + 150) / 2; return blend(a, g | g << 8 | g << 16, t); };
    natPx.assign((size_t)(rl.cells + 1) * 4, 0);
    const int year = to;
    std::vector<uint32_t> look;
    if (layer == FORM) { look.assign(rl.rgb.size(), 0); for (int c = 0; c < rl.cells; c++) if (int u = natOwn[c]) if (!look[u]) look[u] = formRgb(st->formAt(u, year)); }
    if (layer == SPHERE) {                                                       // 従う国は、主君の色を薄くして塗る。だれとも主従でない国は、灰色に寄せる
        look = rl.rgb;
        auto& lord = st->lords(year); std::vector<char> has(rl.rgb.size(), 0);
        for (size_t u = 1; u < lord.size() && u < look.size(); u++) if (lord[u] > 0 && lord[u] < (int)has.size()) has[lord[u]] = 1;
        for (size_t u = 1; u < look.size(); u++) { const int l = u < lord.size() ? lord[u] : 0; look[u] = l > 0 && l < (int)look.size() ? blend(rl.rgb[l], 0xffffff, 0.38f) : has[u] ? rl.rgb[u] : pale(rl.rgb[u], 0.8f); }
    }
    std::vector<std::pair<uint16_t, float>> trod;                                // 軍の通った敵の土地。(軍の国, 濃さ)
    if (natHeld && layer == COUNTRY && !natMarch.empty()) {
        trod.assign(rl.cells, {0, 0.0f});
        for (auto& m : natMarch) {
            if (m.cell < 0 || m.cell >= rl.cells || m.state <= 0 || m.state >= (int)rl.rgb.size() || m.k <= trod[m.cell].second) continue;
            const int lord = held[m.cell] ? held[m.cell] : natNow[m.cell];
            if (std::find(m.foes.begin(), m.foes.end(), lord) != m.foes.end()) trod[m.cell] = {(uint16_t)m.state, m.k};
        }
    }
    // ---- 前線 ---- 戦う両側の土地が接する所。値は、強さ（2ビット。2 = 軍の近く）、側（1ビット）、戦争の番号（5ビット）
    std::vector<uint8_t> front;
    if (natHeld && layer == COUNTRY && !natFront.empty()) {
        front.assign(rl.cells, 0);
        std::vector<uint8_t> side(rl.rgb.size()); std::vector<char> in(rl.cells);
        for (size_t w = 0; w < natFront.size() && w < 31; w++) {
            std::fill(side.begin(), side.end(), (uint8_t)0);
            for (int i : {0, 1}) for (int u : natFront[w].side[i]) if (u > 0 && u < (int)side.size()) side[u] = (uint8_t)(i + 1);
            for (int c = 0; c < rl.cells; c++) { const int u = !trod.empty() && trod[c].first && trod[c].second > 0.5f ? trod[c].first : held[c] ? held[c] : natNow[c]; in[c] = u < (int)side.size() ? side[u] : 0; }
            for (int c = 0; c < rl.cells; c++) if (in[c]) {
                bool met = false; for (int q : natNb[c]) met |= in[q] && in[q] != in[c];
                if (!met) continue;
                bool hot = false; if (st && c < (int)st->spot.size()) for (const V3& p : natFront[w].hot) hot |= length(p - st->spot[c]) < 0.05f;      // 約320km
                if (hot || !front[c]) front[c] = (uint8_t)((hot ? 2 : 1) << 6 | (in[c] - 1) << 5 | w);
            }
        }
    }
    std::vector<char> lit;
    if (!natFocus.empty()) { lit.assign(rl.rgb.size(), 0); for (int u : natFocus) if (u > 0 && u < (int)lit.size()) lit[u] = 1; }
    for (int c = 0; c < rl.cells; c++) {
        uint32_t* q = &natPx[(size_t)(c + 1) * 4];
        if (layer == FOLK || layer == CREED) {
            const bool f = layer == FOLK; const Drift& r = f ? folk : creed;
            auto tint = [&](int i) { return !i ? 0u : f ? st->folkRgb[i - 1] : st->faithRgb[i]; };
            int a = r.now[c], w = r.was[c];
            float b = clampf((pos - r.when[c]) / (NATION_FADE * 2), 0, 1);
            q[0] = a | (uint32_t)w << 16; q[1] = tint(a) | (uint32_t)(b * 255) << 24; q[2] = tint(w);
        } else {
            const bool painted = layer == FORM || layer == SPHERE;
            float b = clampf((pos - natWhen[c]) / natFade, 0, 1);
            uint32_t now = painted ? look[natOwn[c]] : rl.rgb[natOwn[c]], was = painted ? now : rl.rgb[natWas[c]];
            uint32_t a = natOwn[c], w = natWas[c];
            if (natHeld && held[c] && held[c] < rl.rgb.size() && natNow[c] && layer == COUNTRY) now = was = blend(blend(now, was, 1 - b), rl.rgb[held[c]], 0.8f);      // 占領された土地は、占領した国の色に寄せる
            if (!trod.empty() && trod[c].first) { now = blend(blend(was, now, b), rl.rgb[trod[c].first], 0.8f * trod[c].second); was = now; }
            if (!lit.empty()) { if (!lit[a] && !(trod.size() && trod[c].first && lit[trod[c].first]) && !(held[c] && lit[std::min((size_t)held[c], lit.size() - 1)])) now = pale(now, 0.88f); if (w && !lit[w]) was = pale(was, 0.88f); }
            if (layer == GARRISON) {
                const float x = clampf((std::log10(std::fmax(guard[c] * 10.0f, 1)) - 2) / 2.5f, 0, 1);      // 100人〜約3万人
                static const uint32_t G[4] = {0xa8dcf0, 0x4cb0f0, 0x3858d8, 0x401c88};
                a = w = natNow[c] ? 1 : 0; now = was = !guard[c] ? 0xc8ccc8 : blend(G[std::min((int)(x * 3), 2)], G[std::min((int)(x * 3), 2) + 1], x * 3 - std::min((int)(x * 3), 2)); b = 1;
            }
            q[0] = a | w << 16; q[1] = now | (uint32_t)(b * 255) << 24; q[2] = was;
        }
        if (!front.empty()) q[2] = (q[2] & 0xffffff) | (uint32_t)front[c] << 24;
        const int un = unit.now[c];
        q[3] = natNow[c] | (un && st && un <= st->units && st->un_state[un - 1] == natNow[c] ? (uint32_t)un << 16 : 0);      // 州の境も引く
    }
    upload(natB, natS, natPx.data(), 16, rl.cells + 1);
    return true;
}

// その年の人口。50年ごとの記録を、5年刻みでなめらかにつなぐ
// 街道。線分の形は川と同じ。流量の代わりに、太さの段階を負の数で入れる
void Renderer::setRoads(const Story* st, int year) {
    if (!st->roads || !rl.steps) { roadV.Reset(); roadCount = 0; return; }
    year = std::min(std::max(year, 0), std::min(st->roadYears, rl.steps) - 1);
    if (roadOf == st->rd_at && roadAt == year) return;
    if (roadOf != st->rd_at) {
        roadOf = st->rd_at; roadAt = -1;
        net.build(*st);
        roadEnd.assign(rl.cells, 0);                                             // 領域ごとの、最後の年の人口
        if (world.dens.size() == rl.map.size()) for (size_t f = 0, i = 0; f < 6; f++) for (int y = 0; y < rl.mapN; y++) for (int x = 0; x < rl.mapN; x++, i++) if (const int c = rl.map[i]; c && c <= rl.cells) {
            const float u = (x + 0.5f) / rl.mapN * 2 - 1, v = (y + 0.5f) / rl.mapN * 2 - 1, q = world.dens[i] / 50.0f;
            roadEnd[c - 1] += q * q * 4 * 6371 * 6371 / (rl.mapN * (float)rl.mapN * std::pow(1 + u * u + v * v, 1.5f));
        }
    }
    bool moved = roadAt < 0;
    if (roadAt < 0 || year < roadAt) { roadNow.assign(st->roads, 0); roadOwn.assign(rl.cells, 0); roadAt = -1; moved = true; }
    for (uint32_t i = st->rd_at[roadAt + 1]; i < st->rd_at[year + 1]; i++) if (st->rd_edge[i] < roadNow.size()) { roadNow[st->rd_edge[i]] = st->rd_level[i]; moved = true; }
    for (uint32_t i = rl.at[roadAt + 1]; i < rl.at[year + 1]; i++) if (rl.cell[i] < rl.cells) { roadOwn[rl.cell[i]] = rl.own[i]; moved = true; }
    roadAt = year;
    if (!moved && year / 5 == roadDone) return;
    roadDone = year / 5;
    std::vector<float> mass = roadEnd;
    if (st->pastSteps > 0) { const uint8_t* r = st->pn_rate + (size_t)std::min((year + 25) / 50, st->pastSteps - 1) * st->pastCells; for (int i = 0; i < st->pastCells; i++) if (st->pn_cell[i] < rl.cells) mass[st->pn_cell[i]] *= r[i] ? std::exp2((r[i] - 128) / 16.0f) : 0; }
    std::vector<int> seat(st->count + 1, -1); for (int u = 1; u <= st->count; u++) if (st->alive(u, year)) seat[u] = st->capitalAt(u, year);
    const auto was = net.rank;
    net.rate(roadNow, roadOwn, mass, seat);
    if (net.rank == was && roadV) return;
    std::vector<float>& v = roadPts; v.clear();
    for (int k = RUIN; k <= TRUNK; k++) for (size_t e = 0; e < net.rank.size(); e++) if (net.rank[e] == k) { const size_t o = v.size(); v.insert(v.end(), net.line[e].begin(), net.line[e].end()); for (size_t i = o + 3; i < v.size(); i += LINE) v[i] = (float)-k; }      // 太い道を上に重ねる
    roadV.Reset(); roadCount = (int)(v.size() / LINE);
    if (v.empty()) return;
    D3D11_BUFFER_DESC d{(UINT)(v.size() * 4), D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER};
    D3D11_SUBRESOURCE_DATA s{v.data()};
    dev->CreateBuffer(&d, &s, &roadV);
}

void Renderer::setPast(const Story* st, float pos) {
    const bool on = st && st->pastSteps > 0 && !rl.map.empty();
    const float at = on ? std::floor(pos / 5) * 5 : -2;
    if (at == pastAt && past.n) return;
    pastAt = at;
    if (pastPx.empty()) pastPx.assign((size_t)PAST * PAST * 6, 128);
    if (!on) std::fill(pastPx.begin(), pastPx.end(), (uint8_t)128);
    else {
        if (pastMap.empty()) {                                                   // 画素 → 表の列
            std::vector<uint16_t> col(rl.cells + 1, 0xffff); pastMap.assign(pastPx.size(), 0xffff);
            for (int i = 0; i < st->pastCells; i++) if (st->pn_cell[i] < rl.cells) col[st->pn_cell[i] + 1] = (uint16_t)i;
            for (int f = 0; f < 6; f++) for (int y = 0; y < PAST; y++) for (int x = 0; x < PAST; x++) { const int c = rl.map[world.at(cubeDir(f, (x + 0.5f) / PAST, (y + 0.5f) / PAST), rl.mapN)]; if (c <= rl.cells) pastMap[((size_t)f * PAST + y) * PAST + x] = col[c]; }
        }
        const float s = clampf(at / 50, 0, (float)st->pastSteps - 1); const int a = (int)s, b = std::min(a + 1, st->pastSteps - 1);
        const uint8_t *p = st->pn_rate + (size_t)a * st->pastCells, *q = st->pn_rate + (size_t)b * st->pastCells;
        for (size_t i = 0; i < pastPx.size(); i++) pastPx[i] = pastMap[i] == 0xffff ? 0 : (uint8_t)std::lround(mixf(p[pastMap[i]], q[pastMap[i]], s - a));
        for (int k = 0; k < 2; k++) {                                            // 海ぞいで暗くならないよう、値のない画素を、となりの値で埋める
            auto old = pastPx;
            for (int f = 0; f < 6; f++) for (int y = 0; y < PAST; y++) for (int x = 0; x < PAST; x++) {
                const size_t o = ((size_t)f * PAST + y) * PAST + x;
                if (pastMap[o] != 0xffff || old[o]) continue;
                int sum = 0, n = 0;
                for (auto [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) { const int X = x + dx, Y = y + dy; if (X >= 0 && Y >= 0 && X < PAST && Y < PAST) if (int v = old[((size_t)f * PAST + Y) * PAST + X]) sum += v, n++; }
                if (n) pastPx[o] = (uint8_t)(sum / n);
            }
        }
    }
    if (!past.n) past = cube(PAST, DXGI_FORMAT_R8_UNORM, false, false, pastPx.data(), 1);
    else for (int k = 0; k < 6; k++) ctx->UpdateSubresource(past.t.Get(), k, nullptr, pastPx.data() + (size_t)k * PAST * PAST, PAST, 0);
}

// ---- 描く区画を選ぶ ----------------------------------------------------------
void Renderer::selectPatches(const View& v, const FrameCB& cb, float N) {
    inst.clear();
    float pl[4][4];                                            // 視野の4つの面
    for (int k = 0; k < 4; k++) {
        float s = k & 1 ? -1.0f : 1.0f; int c = k / 2;
        for (int i = 0; i < 4; i++) pl[k][i] = cb.vp.m[i][3] + s * cb.vp.m[i][c];
        float l = std::sqrt(pl[k][0] * pl[k][0] + pl[k][1] * pl[k][1] + pl[k][2] * pl[k][2]);
        for (int i = 0; i < 4; i++) pl[k][i] /= l;
    }
    auto seen = [&](V3 c, float r) { for (auto& q : pl) if (q[0] * c.x + q[1] * c.y + q[2] * c.z + q[3] < -r) return false; return true; };
    float px = cb.p2[3], top = v.top * cb.sun[3], eyeR = length(v.eye);
    int deepest = std::max((int)std::ceil(std::log2(N / GRID)), 1) + (v.map ? 2 : 1);
    struct P { float x, y, s, f, off; int d; };
    std::vector<P> st;
    if (v.map) { for (int o = -1; o <= 1; o++) for (int i = 0; i < 4; i++) st.push_back({(i & 1) * 0.5f, (i >> 1) * 0.5f, 0.5f, 6, o * 2 * PI, 1}); }
    else for (int f = 0; f < 6; f++) st.push_back({0, 0, 1, (float)f, 0, 0});
    float horizon = v.map ? 0 : std::acos(clampf(1 / std::fmax(eyeR, 1.0001f), 0, 1)) + std::acos(1 / (1 + top));
    V3 en = normalize(v.eye);
    while (!st.empty() && inst.size() < 4000 * 8) {
        P p = st.back(); st.pop_back();
        V3 c; float arc, r;
        if (v.map) {
            c = {((p.x + p.s / 2) * 2 - 1) * PI + p.off, (p.y + p.s / 2 - 0.5f) * PI, top * 0.3f};
            arc = p.s * 2 * PI; r = arc * 0.56f + top;
        } else {
            V3 d = cubeDir((int)p.f, p.x + p.s / 2, p.y + p.s / 2);
            float ang = 0;
            for (int k = 0; k < 4; k++) ang = std::fmax(ang, std::acos(clampf(dot(d, cubeDir((int)p.f, p.x + p.s * (k & 1), p.y + p.s * (k >> 1))), -1, 1)));
            if (std::acos(clampf(dot(d, en), -1, 1)) > horizon + ang) continue;
            c = d * (1 + top * 0.3f); arc = ang * 1.45f; r = 2 * std::sin(std::fmin(ang, 1.5f) / 2) + top;
        }
        if (!seen(c, r)) continue;
        float dist = std::fmax(length(v.eye - c) - r * 0.8f, 0.0005f);
        if (p.d < deepest && arc / GRID > dist * px * 5) {
            for (int k = 0; k < 4; k++) st.push_back({p.x + (k & 1) * p.s / 2, p.y + (k >> 1) * p.s / 2, p.s / 2, p.f, p.off, p.d + 1});
            continue;
        }
        float mip = std::fmax(std::log2(arc / GRID / (PI / 2 / N)), 0.0f);
        for (float x : {p.x, p.y, p.s, p.f, mip, p.off, 0.0f, 0.0f}) inst.push_back(x);
    }
    patches = (int)inst.size() / 8;
}

void Renderer::pass(ID3D11PixelShader* ps, Tex& dst, int w, int h, std::initializer_list<ID3D11ShaderResourceView*> in, bool add) {
    D3D11_VIEWPORT vp{0, 0, (float)w, (float)h, 0, 1};
    ctx->RSSetViewports(1, &vp);
    ID3D11ShaderResourceView* no[2] = {};
    ctx->PSSetShaderResources(0, 2, no);
    ctx->OMSetRenderTargets(1, dst.rtv.GetAddressOf(), nullptr);
    float f[4] = {0.55f, 0.55f, 0.55f, 1};
    ctx->OMSetBlendState(add ? blAdd.Get() : nullptr, f, ~0u);
    std::vector<ID3D11ShaderResourceView*> s(in);
    ctx->PSSetShaderResources(0, (UINT)s.size(), s.data());
    ctx->PSSetShader(ps, nullptr, 0);
    ctx->Draw(3, 0);
}

void Renderer::makeYoung(const Birth& b, V3 eye) {
    const auto F = DXGI_FORMAT_R16G16B16A16_FLOAT;
    if (!young.n) {
        young = blank; young.n = 512;
        young.H = cube(512, DXGI_FORMAT_R32_FLOAT, true, true);
        young.G = cube(512, F, true, true); young.Q = cube(512, F, false, true); young.C = cube(512, F, false, true);
    }
    // 作り直すのは、場面が進んだときと、計算していない裏側が見えそうなほど視点が回ったときだけ。はじめの画面はごくゆっくり進むので、間をあける
    const bool same = youngAt >= 0 && youngMix == mixAt && youngWorld == hasWorld && std::fabs(b.t - youngAt) <= (mixAt < 0 && !hasWorld ? 0.0004f : 0);
    if (same && dot(normalize(eye), normalize(youngEye)) > 0.998f && std::fabs(length(eye) / length(youngEye) - 1) < 0.02f) return;
    youngAt = b.t; youngMix = mixAt; youngWorld = hasWorld; youngEye = eye;
    Hit h[32] = {};
    int n = std::min((int)b.hits.size(), 32);
    std::copy(b.hits.begin(), b.hits.begin() + n, h);
    upload(hitB, hitS, h, sizeof(Hit), 32);
    Scene& f = mixAt >= 0 ? mix : hasWorld ? now : blank;
    dispatch(csYoung.Get(), 512, b.t, {{0, hitS.Get()}, {2, f.H.srv.Get()}, {4, f.C.srv.Get()}}, {{0, young.H.uav.Get()}, {1, young.C.uav.Get()}, {3, young.Q.uav.Get()}}, (UINT)n);
    slope(young);
}

void Renderer::draw(View& v, Canvas& c) {
    const int width = c.w, height = c.h;
    Tex &back = c.out, &msaa = c.msaa, &resolved = c.resolved, &hdr = c.hdr, *bloomT = c.bloomT;
    if (v.birth && !young.n) { makeYoung(*v.birth, v.eye); youngAt = -1; }      // ここでは入れ物を作るだけ。中身は、下で定数を送ってから作る
    Scene& S = v.birth ? young : v.chapter == CH_EARTH ? (mixAt >= 0 ? mix : blank) : v.chapter == CH_ICE ? (iceAt >= 0 ? ice : blank) : (hasWorld ? now : blank);
    FrameCB cb{};
    aim(v, width, height);
    cb.vp = v.vp; cb.ivp = inverse(v.vp);
    int N = std::max(S.n, 1);
    auto set = [](float* p, float a, float b, float c, float d) { p[0] = a; p[1] = b; p[2] = c; p[3] = d; };
    set(cb.eye, v.eye.x, v.eye.y, v.eye.z, v.time);
    set(cb.sun, v.sun.x, v.sun.y, v.sun.z, v.exag / 6.371e6f);
    set(cb.p0, v.exag, v.sea, v.detail, v.contrast);
    set(cb.p1, v.clear, 0, v.ago, v.lights);
    set(cb.p2, (float)width, (float)height, (float)N, 2 * std::tan(v.fov / 2) / height);
    cb.i0[0] = v.layer; cb.i0[1] = v.map; cb.i0[2] = v.chapter; cb.i0[3] = v.flags;
    set(cb.p3, (float)v.pick, v.bp, v.air, v.dataKm);
    set(cb.p4, v.exposure, v.bloom, v.stars, v.spin);
    set(cb.p5, v.star[0], v.star[1], v.star[2], v.thick);
    set(cb.p6, v.scatter[0], v.scatter[1], v.scatter[2], v.scatter[3]);
    set(cb.p7, v.glow[0], v.glow[1], v.glow[2], v.birth ? v.birth->heat : 0);
    const int scars = v.birth ? 0 : std::min((int)v.scars.size() / 8, 16);
    set(cb.p8, v.starRadius, v.glare, v.bright ? 1.0f : 0.0f, (float)scars);
    if (scars) memcpy(cb.rock, v.scars.data(), (size_t)scars * 32);
    set(cb.p10, v.geoSun.x, v.geoSun.y, v.geoSun.z, v.top);
    if (v.birth) {
        int k = std::min((int)v.birth->rocks.size() / 4, 32);
        set(cb.p9, v.birth->t, v.birth->grow, v.birth->dust, (float)k);
        memcpy(cb.rock, v.birth->rocks.data(), (size_t)k * 16);
    }
    D3D11_MAPPED_SUBRESOURCE m;
    ctx->Map(cbF.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m);
    memcpy(m.pData, &cb, sizeof cb);
    ctx->Unmap(cbF.Get(), 0);
    ctx->CSSetConstantBuffers(0, 1, cbF.GetAddressOf());

    if (v.birth) makeYoung(*v.birth, v.eye);
    selectPatches(v, cb, (float)N);
    if (patches) {
        ctx->Map(instV.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m);
        memcpy(m.pData, inst.data(), inst.size() * 4);
        ctx->Unmap(instV.Get(), 0);
    }
    float black[4] = {0, 0, 0, 1};
    ctx->ClearRenderTargetView(msaa.rtv.Get(), black);
    ctx->ClearDepthStencilView(c.dsv.Get(), D3D11_CLEAR_DEPTH, 0, 0);
    D3D11_VIEWPORT vp{0, 0, (float)width, (float)height, 0, 1};
    ctx->RSSetViewports(1, &vp);
    ctx->RSSetState(rs.Get());
    ctx->OMSetRenderTargets(1, msaa.rtv.GetAddressOf(), c.dsv.Get());
    ctx->OMSetDepthStencilState(dsOn.Get(), 0);
    ctx->OMSetBlendState(nullptr, nullptr, ~0u);
    ID3D11ShaderResourceView* t[12] = {S.H.srv.Get(), S.G.srv.Get(), S.C.srv.Get(), S.M.srv.Get(), S.I.srv.Get(), S.Q.srv.Get(), nation.srv.Get(), natS.Get(), palS.Get(), rampT.srv.Get(), matS.Get(), past.srv.Get()};
    ID3D11SamplerState* sm[] = {sLin.Get(), sClamp.Get()};
    ctx->VSSetConstantBuffers(0, 1, cbF.GetAddressOf()); ctx->PSSetConstantBuffers(0, 1, cbF.GetAddressOf());
    ctx->VSSetShaderResources(0, 12, t); ctx->PSSetShaderResources(0, 12, t);
    ctx->VSSetSamplers(0, 2, sm); ctx->PSSetSamplers(0, 2, sm);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    if (S.n && patches) {
        ID3D11Buffer* vb[] = {gridV.Get(), instV.Get()};
        UINT st[] = {12, 32}, of[] = {0, 0};
        ctx->IASetVertexBuffers(0, 2, vb, st, of);
        ctx->IASetIndexBuffer(gridI.Get(), DXGI_FORMAT_R16_UINT, 0);
        ctx->IASetInputLayout(ilT.Get());
        ctx->VSSetShader(vsT.Get(), nullptr, 0); ctx->PSSetShader(psT.Get(), nullptr, 0);
        ctx->DrawIndexedInstanced(gridCount, patches, 0, 0, 0);
    }
    riverCount = 0;
    bool mapLayer = v.layer == LIVING || v.layer == RELIEF || v.layer == BIOME || v.layer == COUNTRY || v.layer == LANG || v.layer == POP || v.layer == ARRIVE;
    auto strokes = [&](ID3D11Buffer* from, UINT count) {                     // 川と街道の線
        ctx->OMSetDepthStencilState(dsRead.Get(), 0);
        ctx->OMSetBlendState(blAlpha.Get(), nullptr, ~0u);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        ctx->IASetInputLayout(ilR.Get());
        ctx->VSSetShader(vsR.Get(), nullptr, 0); ctx->PSSetShader(psR.Get(), nullptr, 0);
        for (int o = v.map ? -1 : 0; o <= (v.map ? 1 : 0); o++) {
            float off[2] = {o * 2 * PI, 0};
            Com<ID3D11Buffer> ob;
            D3D11_BUFFER_DESC d{8, D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER};
            D3D11_SUBRESOURCE_DATA sd{off};
            dev->CreateBuffer(&d, &sd, &ob);
            ID3D11Buffer* vb[] = {from, ob.Get()};
            UINT st[] = {36, 8}, of[] = {0, 0};
            ctx->IASetVertexBuffers(0, 2, vb, st, of);
            ctx->DrawInstanced(4, count, 0, 0);
        }
    };
    if (rivV && v.rivers && v.chapter >= CH_PEOPLE && v.chapter <= CH_NOW && mapLayer && !(v.flags & F_DRAIN)) {
        float dist = v.map ? std::fmax(v.eye.z, 0.02f) : std::fmax(length(v.eye) - 1, 0.02f);
        float qmin = 9000 * std::pow(dist, 1.35f);             // 引くほど、大きな川だけにする
        size_t k = std::lower_bound(riverQ.begin(), riverQ.end(), qmin, std::greater<float>()) - riverQ.begin();
        riverCount = (int)k;
        strokes(rivV.Get(), (UINT)k * BEND);
    }
    if (roadV && roadCount && v.roads && (v.chapter == CH_NATION || (v.chapter == CH_NOW && v.sea == 0)) && mapLayer && !(v.flags & F_DRAIN)) strokes(roadV.Get(), (UINT)roadCount);
    for (int lay = 0; lay < 2; lay++) {                                      // 軍の影と道、そのあとに駒
        auto& from = lay ? v.solid : v.veil;
        if (from.empty()) continue;
        Com<ID3D11Buffer> b;
        D3D11_BUFFER_DESC d{(UINT)(from.size() * sizeof(Solid)), D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER};
        D3D11_SUBRESOURCE_DATA sd{from.data()};
        if (FAILED(dev->CreateBuffer(&d, &sd, &b))) continue;
        UINT st = sizeof(Solid), of = 0;
        ctx->OMSetDepthStencilState(lay ? dsOn.Get() : dsRead.Get(), 0);
        ctx->OMSetBlendState(lay ? nullptr : blAlpha.Get(), nullptr, ~0u);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->IASetInputLayout(ilP.Get());
        ctx->IASetVertexBuffers(0, 1, b.GetAddressOf(), &st, &of);
        ctx->VSSetShader(vsP.Get(), nullptr, 0); ctx->PSSetShader(psP.Get(), nullptr, 0);
        ctx->Draw((UINT)from.size(), 0);
    }
    // 仕上げ
    ctx->OMSetRenderTargets(0, nullptr, nullptr);
    ctx->ResolveSubresource(resolved.t.Get(), 0, msaa.t.Get(), 0, DXGI_FORMAT_R16G16B16A16_FLOAT);
    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->OMSetDepthStencilState(dsOff.Get(), 0);
    ctx->VSSetShader(vsF.Get(), nullptr, 0);
    pass(psSky.Get(), hdr, width, height, {resolved.srv.Get(), c.depthS.Get()});
    auto dim = [&](int i) { return std::pair<int, int>{std::max(width >> (i + 1), 1), std::max(height >> (i + 1), 1)}; };
    for (int i = 0; i < 7; i++) { auto d = dim(i); pass(psDown.Get(), bloomT[i], d.first, d.second, {i ? bloomT[i - 1].srv.Get() : hdr.srv.Get()}); }
    for (int i = 5; i >= 0; i--) { auto d = dim(i); pass(psUp.Get(), bloomT[i], d.first, d.second, {bloomT[i + 1].srv.Get()}, true); }
    pass(psTone.Get(), back, width, height, {hdr.srv.Get(), bloomT[0].srv.Get()});
    ID3D11ShaderResourceView* no[12] = {};
    ctx->PSSetShaderResources(0, 12, no); ctx->VSSetShaderResources(0, 12, no);
    ctx->OMSetBlendState(nullptr, nullptr, ~0u);
    ctx->OMSetRenderTargets(1, back.rtv.GetAddressOf(), nullptr);
}
void Renderer::present(int every) { swap->Present(every, 0); }

bool Renderer::pickHistory(V3 d, uint32_t cell[2]) const {
    auto& h = hist[mixAt - std::floor(mixAt) < 0.5f ? 0 : 1];
    if (!h || tabNear.empty()) return false;
    size_t i = tabNear[world.at(d, tabN)];
    if (2 * i + 1 >= h->cells.size()) return false;
    cell[0] = h->cells[2 * i]; cell[1] = h->cells[2 * i + 1];
    return true;
}

void Renderer::aim(View& v, int w, int h) { v.vp = viewMatrix(v.eye, v.right, v.up, v.fwd) * projMatrix(v.fov, w / (float)h, v.zn, v.zf); }
bool Renderer::pixels(Canvas& c, std::vector<uint8_t>& px, int& w, int& h) {
    D3D11_TEXTURE2D_DESC d;
    c.out.t->GetDesc(&d);
    d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ; d.MiscFlags = 0;
    Com<ID3D11Texture2D> s;
    if (FAILED(dev->CreateTexture2D(&d, nullptr, &s))) return false;
    ctx->CopyResource(s.Get(), c.out.t.Get());
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(ctx->Map(s.Get(), 0, D3D11_MAP_READ, 0, &m))) return false;
    w = (int)d.Width; h = (int)d.Height; px.resize((size_t)w * h * 3);
    for (UINT y = 0; y < d.Height; y++) for (UINT x = 0; x < d.Width; x++) { auto q = (uint8_t*)m.pData + y * m.RowPitch + x * 4; auto o = &px[((size_t)y * d.Width + x) * 3]; o[0] = q[2]; o[1] = q[1]; o[2] = q[0]; }
    ctx->Unmap(s.Get(), 0);
    return true;
}
bool Renderer::savePng(const std::wstring& path, std::vector<uint8_t>& px, int w, int h) {
    Com<IWICImagingFactory> f; Com<IWICStream> st; Com<IWICBitmapEncoder> en; Com<IWICBitmapFrameEncode> fr;
    GUID g = GUID_WICPixelFormat24bppBGR;
    return SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) && SUCCEEDED(f->CreateStream(&st)) && SUCCEEDED(st->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
           SUCCEEDED(f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &en)) && SUCCEEDED(en->Initialize(st.Get(), WICBitmapEncoderNoCache)) && SUCCEEDED(en->CreateNewFrame(&fr, nullptr)) && SUCCEEDED(fr->Initialize(nullptr)) &&
           SUCCEEDED(fr->SetSize(w, h)) && SUCCEEDED(fr->SetPixelFormat(&g)) && SUCCEEDED(fr->WritePixels(h, w * 3, (UINT)px.size(), px.data())) && SUCCEEDED(fr->Commit()) && SUCCEEDED(en->Commit());
}
bool Renderer::capture(Canvas& c, const std::wstring& path) {
    std::vector<uint8_t> px; int w = 0, h = 0;
    return pixels(c, px, w, h) && savePng(path, px, w, h);
}
}  // namespace atlas
