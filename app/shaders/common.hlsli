// 共通の定数と関数
static const float PI = 3.14159265;
static const float TAU = 6.2831853;
static const float RM = 6.371e6;            // 惑星の半径 m

cbuffer Frame : register(b0) {
    row_major float4x4 VP;
    row_major float4x4 IVP;
    float4 Eye;                             // xyz: カメラ、w: 時刻（秒）
    float4 Sun;                             // xyz: 太陽の向き、w: 標高1mが半径の何倍に見えるか
    float4 P0;                              // 起伏の強調、海面のずれ m、細かい起伏の強さ、明暗の強さ
    float4 P1;                              // 海の透け具合、（空き）、目的の時代の何百万年前か、夜の明かり
    float4 P2;                              // 画面の幅、高さ、標高の図の1面の画素数、1画素の角度
    int4 I0;                                // 図の種類、0:地球儀 1:平面、章、旗
    float4 P3;                              // 選んだ国、何年前か（人の広がり）、大気の濃さ、データの細かさ km
    float4 P4;                              // 露出、にじみ、星、星空の回転（自転）
    float4 P5;                              // 恒星の色、w: 大気の厚さの倍率
    float4 P6;                              // 真上を通るときの、空気による散乱の量、w: もやの量
    float4 P7;                              // 大気そのものの光、w: 誕生: 地表の熱さ（0〜1）
    float4 P8;                              // 恒星の見かけの半径、光の輪、いつも明るく（1）、地表に残る跡の数
    float4 P9;                              // 誕生: 進み具合、はじめの大地へ近づく割合、まわりのちり、飛んでくる天体の数
    float4 P10;                             // 恒星の向き（惑星の座標）、w: 起伏の高さの上限 m
    float4 Rock[32];                        // 誕生: 飛んでくる天体の位置と半径 / 大地の歴史: 跡ごとに2つずつ。向きと半径（ラジアン）、起きてからの百万年・種類（0: 溶岩、1: 衝突）・模様の種
};
#define LAYER I0.x
#define FLATMAP (I0.y == 1)
#define CHAPTER I0.z                        // 0: 大地の歴史、1: 氷期、2: 人の広がり、3: 国の歴史、4: できあがった世界、5: 誕生
#define FLAG(b) ((I0.w & (b)) != 0)
#define F_BORDER 1
#define F_DRAIN 2
#define F_GRID 4
#define F_SHADOW 8
#define F_PLATE_LINE 16

#define L_LIVING 0
#define L_RELIEF 1
#define L_PLATE 2
#define L_AGE 3
#define L_CRUST 4
#define L_PROV 5
#define L_MANTLE 6
#define L_BIOME 7
#define L_COUNTRY 8
#define L_LANG 9
#define L_POP 10
#define L_TEMP 11
#define L_RAIN 12
#define L_ARRIVE 13

SamplerState Lin : register(s0);            // 3方向の線形補間＋異方性
SamplerState Clamp : register(s1);

// ---- 立方体の面と画素 ----
float3 cubeDir(uint face, float2 uv) {      // uv: 0〜1
    float2 q = uv * 2 - 1;
    float u = q.x, v = q.y;
    float3 d = face == 0 ? float3(1, -v, -u) : face == 1 ? float3(-1, -v, u) : face == 2 ? float3(u, 1, v)
             : face == 3 ? float3(u, -1, -v) : face == 4 ? float3(u, -v, 1) : float3(-u, -v, -1);
    return normalize(d);
}
float3 cubeUV(float3 d) {                   // xy: 0〜1、z: 面
    float3 a = abs(d);
    float2 q; float f;
    if (a.x >= a.y && a.x >= a.z) { f = d.x > 0 ? 0 : 1; q = float2(d.x > 0 ? -d.z : d.z, -d.y) / a.x; }
    else if (a.y >= a.z) { f = d.y > 0 ? 2 : 3; q = float2(d.x, d.y > 0 ? d.z : -d.z) / a.y; }
    else { f = d.z > 0 ? 4 : 5; q = float2(d.z > 0 ? d.x : -d.x, -d.y) / a.z; }
    return float3(q * 0.5 + 0.5, f);
}
int4 cubeTexel(float3 d, float n) {
    float3 c = cubeUV(d);
    return int4(min((int2)(c.xy * n), (int)n - 1), (int)c.z, 0);
}
void tangents(float3 d, out float3 e, out float3 n) {        // 東と北
    e = abs(d.z) < 0.99999 ? normalize(float3(-d.y, d.x, 0)) : float3(1, 0, 0);
    n = cross(d, e);
}
float3 qrot(float4 q, float3 v) { return v + 2 * cross(q.xyz, cross(q.xyz, v) + v * q.w); }
float4 qconj(float4 q) { return float4(-q.xyz, q.w); }
float4 qpart(float4 q, float s) {
    if (q.w < 0) q = -q;
    float l = length(q.xyz);
    if (l < 1e-7) return float4(0, 0, 0, 1);
    float a = atan2(l, q.w) * s;
    return float4(q.xyz / l * sin(a), cos(a));
}
float3 lin(float r, float g, float b) { return pow(float3(r, g, b) / 255.0, 2.2); }
float3 dirOfLonLat(float2 ll) { float2 s, c; sincos(ll, s, c); return float3(c.y * c.x, c.y * s.x, s.y); }

// ---- 乱数と模様 ----
uint3 pcg3(uint3 v) {
    v = v * 1664525u + 1013904223u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    return v;
}
float3 hash3(int3 p) { return (float3)(pcg3(asuint(p)) >> 8) / 16777216.0; }
// 勾配ノイズ。x: 値（およそ -1〜1）、yzw: 微分
float4 gnoise(float3 x) {
    float3 i = floor(x), w = x - i;
    float3 u = w * w * w * (w * (w * 6 - 15) + 10), du = 30 * w * w * (w * (w - 2) + 1);
    float3 g[8]; float v[8];
    [unroll] for (int k = 0; k < 8; k++) {
        int3 c = int3(k & 1, k >> 1 & 1, k >> 2);
        g[k] = hash3((int3)i + c) * 2 - 1;
        v[k] = dot(g[k], w - c);
    }
    float3 a = float3(v[1] - v[0], v[2] - v[0], v[4] - v[0]);
    float k4 = v[0] - v[1] - v[2] + v[3], k5 = v[0] - v[2] - v[4] + v[6], k6 = v[0] - v[1] - v[4] + v[5];
    float k7 = -v[0] + v[1] + v[2] - v[3] + v[4] - v[5] - v[6] + v[7];
    float val = v[0] + dot(u, a) + u.x * u.y * k4 + u.y * u.z * k5 + u.z * u.x * k6 + u.x * u.y * u.z * k7;
    float3 dg = lerp(lerp(lerp(g[0], g[1], u.x), lerp(g[2], g[3], u.x), u.y), lerp(lerp(g[4], g[5], u.x), lerp(g[6], g[7], u.x), u.y), u.z);
    float3 d = dg + du * (a + u.yzx * float3(k4, k5, k6) + u.zxy * float3(k6, k4, k5) + u.yzx * u.zxy * k7);
    return float4(val, d) * 1.2;
}
// 丸いかたまりの集まり。x: 一番近い中心まで、y: 2番目まで
float2 cellular(float3 p) {
    float3 i = floor(p), f = p - i;
    float2 r = 9;
    for (int k = 0; k < 27; k++) {
        float3 o = float3(k % 3, k / 3 % 3, k / 9) - 1, v = o + hash3((int3)(i + o)) - f;
        float d = dot(v, v);
        r = d < r.x ? float2(d, r.x) : float2(r.x, min(r.y, d));
    }
    return sqrt(r);
}
float3 glowing(float t) {                   // 溶けた岩の光の色。t: 0（暗い赤）〜1（黄白色）
    t = saturate(t);
    return float3(1, 0.035 + 0.36 * t, 0.006 + 0.13 * t * t) * (0.15 + 5.5 * t * t);
}
float fbm(float3 p, int n) {
    float s = 0, a = 0.5;
    for (int i = 0; i < n; i++) { s += a * gnoise(p).x; p = p.yzx * 2.03 + 17.1; a *= 0.5; }
    return s;
}
