// 地形: 標高ぶん持ち上げた面と、その質感
#include "common.hlsli"

TextureCube<float> H : register(t0);        // 標高 m（海面からの高さ）
TextureCube<float4> G : register(t1);       // 傾き（惑星の座標）、w: くぼみ
TextureCube<float4> C : register(t2);       // 海面での気温 ℃、年降水量 m
TextureCube<float4> M : register(t3);       // 大地の歴史: 海底の年齢、地殻の厚さ、大陸か / 世界: 海、氷床、湖、湿地
Texture2DArray<uint4> Ids : register(t4);   // 大地の歴史: プレート、陸海と境界、出身 / 世界: 植生と塩湖、国、言語、プレート
TextureCube<float4> Q : register(t5);       // 大地の歴史: 浅い板、深い板、熱い塊 / 世界: 人口、人の届いた時期
Texture2DArray<uint> Nation : register(t6); // 国の移り変わり: どの領域か
StructuredBuffer<uint4> Own : register(t7);     // 国の移り変わり: 領域ごとの、いまの国と前の国、その色、移り変わりの進み
StructuredBuffer<uint> Pal : register(t8);
Texture2D<float4> Ramp : register(t9);
TextureCube<float> Past : register(t11);    // その年の人口の、目的の時代との比（0.5が同じ、16/255で2倍、0は人がいない）
StructuredBuffer<float4> Mat : register(t10);   // プレートごとに、模様を固定するための回転

#define PAL_PLATE 0
#define PAL_PROV 256
#define PAL_COUNTRY 512
#define PAL_LANG 1536
#define PAL_WPLATE 3584
#define PAL_BIOME 3840
float3 pal(uint i) { uint c = Pal[i]; return pow(float3(c & 255, c >> 8 & 255, c >> 16 & 255) / 255.0, 2.2); }
float3 ramp(uint row, float v) { return pow(Ramp.SampleLevel(Clamp, float2(saturate(v) * (511.0 / 512) + 0.5 / 512, (row + 0.5) / 16), 0).rgb, 2.2); }

struct VI { float3 grid : POSITION; float4 patch : PATCH; float4 patch2 : PATCHB; };      // grid: 0〜1、z: すその印 / patch: 始点、大きさ、面 / patch2: 粗さの段、ずらす経度
struct VO { float4 pos : SV_Position; float3 dir : DIR; float3 wp : WPOS; };

float lift(float3 d, float mip) {
    float h = H.SampleLevel(Lin, d, mip);
    return (FLAG(F_DRAIN) ? h : max(h, P0.y)) * Sun.w;
}
VO vs(VI i) {
    VO o;
    float2 uv = i.patch.xy + i.grid.xy * i.patch.z;
    float3 p;
    if (FLATMAP) {
        float2 ll = float2((uv.x * 2 - 1) * PI, (uv.y - 0.5) * PI);
        o.dir = dirOfLonLat(ll);
        p = float3(ll.x + i.patch2.y, ll.y, lift(o.dir, i.patch2.x));
        p.z -= i.grid.z * i.patch.z * 0.1;
    } else {
        o.dir = cubeDir((uint)i.patch.w, uv);
        p = o.dir * (1 + lift(o.dir, i.patch2.x) - i.grid.z * i.patch.z * 0.05);
    }
    o.wp = p;
    o.pos = mul(float4(p, 1), VP);
    return o;
}

// ---- 細かい起伏 ----
// 斜面にそって流れ落ちる谷と尾根。格子の角ごとに向きのそろった波を置いて混ぜ、段ごとに傾きを足していく
float3 gullies(float3 p, float3 up, float3 g, float F, float foot, float amount, out float hollow) {
    hollow = 0;
    float3 slope = g;
    float k = 1;
    [loop] for (int o = 0; o < 6; o++) {
        float lam = 1 / F, fade = saturate(lam / max(foot, 1e-7) * 0.28 - 0.55);
        if (fade <= 0) break;
        float gl = length(slope);
        float3 dir = slope / (gl + 1e-5), across = cross(up, dir);
        float3 q = p * F, i = floor(q), f = q - i, u = f * f * f * (f * (f * 6 - 15) + 10);
        float2 cs = 0;
        [unroll] for (int c = 0; c < 8; c++) {
            int3 n = int3(c & 1, c >> 1 & 1, c >> 2);
            float3 r = hash3((int3)i + n), dv = f - n - (r - 0.5) * 0.8;
            float2 w3 = lerp(1 - u.xy, u.xy, n.xy);
            float w = w3.x * w3.y * lerp(1 - u.z, u.z, n.z), ph = dot(dv, across) * TAU * 0.95 + r.x * 1.5;
            float sn, cn; sincos(ph, sn, cn);
            cs += w * float2(cn, sn);
        }
        cs /= max(length(cs), 0.35);
        float a = min(gl, 0.35) * amount * k * fade;                 // 傾きに比例した深さ
        slope += -cs.y * a * across;
        hollow -= cs.x * a;
        F *= 2.03; k *= 0.80;
    }
    return slope - g;
}
float3 rough(float3 p, float3 up, float F, float foot, int oct, out float v) {
    float3 s = 0; v = 0;
    float a = 1;
    [loop] for (int o = 0; o < oct; o++) {
        float fade = saturate(1 / F / max(foot, 1e-7) * 0.28 - 0.55);
        if (fade <= 0) break;
        float4 n = gnoise(p * F + o * 7.7);
        s += n.yzw * a * fade; v += n.x * a * fade;
        F *= 2.03; a *= 0.72;
    }
    return s - up * dot(s, up);
}

float shade(float3 p, float F, float foot) {
    float v = 0, a = 0.6;
    [loop] for (int o = 0; o < 4; o++) {
        float fade = saturate(1 / F / max(foot, 1e-7) * 0.28 - 0.55);
        if (fade <= 0) break;
        v += gnoise(p * F + o * 7.7).x * a * fade;
        F *= 3.1; a *= 0.62;
    }
    return v;
}

// ---- 光 ----
float ggx(float3 N, float3 V, float3 L, float r) {
    float3 h = normalize(V + L);
    float a = r * r, nh = saturate(dot(N, h)), d = nh * nh * (a * a - 1) + 1;
    float nv = saturate(dot(N, V)) + 1e-3, nl = saturate(dot(N, L)), k = (r + 1) * (r + 1) / 8;
    return a * a / (PI * d * d) / (4 * (nv * (1 - k) + k) * (nl * (1 - k) + k)) * nl;
}
float heightAt(float3 p, float mip, out float r) {
    if (FLATMAP) { r = p.z; return lift(dirOfLonLat(p.xy), mip); }
    r = length(p); float3 d = p / r; r -= 1;
    return lift(d, mip);
}
float shadow(float3 wp, float3 n, float3 L, float noise) {
    float nl = dot(n, L);
    float top = P10.w * Sun.w, t = P2.w * 2, s = 1, step = 0;
    float base = 0.6 * TAU / 4 / P2.z;
    float3 o = wp + n * base * 0.4;
    [loop] for (int i = 0; i < 22; i++) {
        t += base * (0.7 + i * 0.42) * (i == 0 ? noise + 0.3 : 1);
        float3 p = o + L * t;
        float r, h = heightAt(p, min(i * 0.12, 3), r);
        if (r > top) break;
        s = min(s, 0.5 + (r - h) / (t * 0.07 + base * 0.3));
        if (s <= 0) return 0;
    }
    return smoothstep(0, 1, saturate(s));
}

// ---- 水の底 ----
// 水面で折れた視線が、海底に当たる所を探す。返す値は当たった所の向き、pathは水の中を通った長さ（m）
float bedAt(float3 p, float mip, out float3 d) {
    if (FLATMAP) { d = dirOfLonLat(p.xy); return p.z - H.SampleLevel(Lin, d, mip) * Sun.w; }
    float r = length(p); d = p / r;
    return r - 1 - H.SampleLevel(Lin, d, mip) * Sun.w;
}
float3 seaBed(float3 wp, float3 flatN, float3 V, float3 d0, float depth, float mip, out float path) {
    float3 r = refract(-V, flatN, 1 / 1.33), d = d0, dd;
    float down = max(-dot(r, flatN), 0.6);
    if (FLATMAP) r.x /= max(cos(wp.y), 0.05);
    float a = 0, fa = depth * Sun.w, step = max(depth, 700) * Sun.w / down / 5, b = 0, fb = fa;      // その場の深さの、およそ5分の1ずつ進む
    [loop] for (int i = 0; i < 18; i++) {
        b = a + step; fb = bedAt(wp + r * b, mip, dd);
        if (fb <= 0) break;
        a = b; fa = fb; step *= 1.12;
    }
    if (fb <= 0) [unroll] for (int k = 0; k < 4; k++) {
        float c = lerp(a, b, clamp(fa / (fa - fb), 0.1, 0.9)), fc = bedAt(wp + r * c, mip, dd);
        if (fc > 0) { a = c; fa = fc; } else { b = c; fb = fc; }
    }
    float t = fb <= 0 ? lerp(a, b, fa / max(fa - fb, 1e-9)) : b;
    bedAt(wp + r * t, mip, d);
    path = t / Sun.w;
    return d;
}

// ---- 生きた地表の色 ----
// 雨の足り方。ケッペンの気候区分の乾燥限界 20(T+7) mm/年 を1とする。0.5より下は砂漠、1までは草原と低木、上は森（planet/life.py の wetness と同じ式）
float wetness(float T, float P) { return P / (0.02 * max(T + 7, 3)); }
// 植物が地面をおおう割合。低く湿った土地から、乾いた土地と高い土地へ少しずつ広がる（planet/life.py の green と同じ式）
float greenOf(float T, float P, float z, float ago) {
    static const float WHEN[5] = {470, 430, 385, 365, 300};
    static const float3 HOW[5] = {{0, 1.2, 150}, {0.25, 0.8, 400}, {0.60, 0.45, 1000}, {0.80, 0.25, 1700}, {1, -0.5, 4500}};   // おおう割合の上限、雨の下限、高さの目安
    float3 k = HOW[0];
    [unroll] for (int i = 0; i < 4; i++) k = lerp(k, HOW[i + 1], saturate((WHEN[i] - ago) / (WHEN[i] - WHEN[i + 1])));
    return k.x * saturate((wetness(T, P) - 0.15) / 0.75) * saturate((T + 17) / 7) * saturate((P - k.y) / 0.5) * saturate(1.5 - z / k.z);
}
float3 living(float h, float T, float P, float steep, float n1, float n2, float ago, out float snow) {
    P *= 1 + 0.28 * n1; T += 1.2 * n2;
    float W = wetness(T, P), dry = 1 - smoothstep(0.3, 1.1, W);
    float3 sand = lerp(lin(214, 178, 124), lin(196, 128, 82), saturate(0.45 + n1 * 0.7 + n2 * 0.4));               // 砂と、鉄をふくむ赤い土
    float3 c = lerp(lin(104, 88, 76), sand, dry);
    c = lerp(c, lin(128, 112, 102), saturate((h - 1800) / 2500) * 0.8);
    float g = greenOf(T, P, h, ago);
    float3 leaf = lerp(lin(150, 146, 82), lerp(lin(70, 102, 46), lin(18, 58, 26), saturate((W - 1.5) / 1.8)), saturate((W - 0.45) / 1.3));     // 枯れ草の色から、森の濃い緑へ
    leaf = lerp(leaf, lin(44, 70, 48), saturate((8 - T) / 8) * 0.8);                                   // 針葉樹の暗い緑
    leaf = lerp(leaf, lin(112, 110, 74), saturate((-3 - T) / 6));                                       // ツンドラの、こけと草
    c = lerp(c, leaf, saturate(g * 1.2 * (1 + 0.35 * n1)));
    c = lerp(c, lerp(lin(112, 98, 88), lin(150, 122, 98), dry), saturate((steep - 0.10) * 6) * (1 - 0.75 * g));  // 急な斜面は岩
    snow = saturate((lerp(-9, -3.5, saturate((h - 1000) / 2500)) - T) / 3.5 - max(steep - 0.16, 0) * 3.5);
    return lerp(c, float3(0.86, 0.90, 0.95), snow);                                                    // 低い土地は夏に雪がとけるので、高山より寒くないと白くしない
}

// 人の住む土地は、森や草原の一部が畑と町になる（表示用。広さは人口の密度から決める）
float3 farmed(float3 c, float3 p, float den, float T, float steep, float cold, float n1, float n2, float foot) {
    float f = saturate(pow(den / 60, 0.7)) * (1 - smoothstep(0.05, 0.16, steep)) * smoothstep(-1, 5, T) * (1 - cold);
    if (f < 0.01) return c;
    float part = smoothstep(1 - f - 0.45, 1 - f + 0.45, saturate(0.5 + 0.7 * n2 + 0.3 * n1));      // 住みやすい所から畑になる
    float3 crop = lerp(lin(132, 130, 76), lin(88, 112, 54), saturate(0.5 + n1));
    float near_ = saturate(1 - foot * 9000);
    [branch] if (near_ > 0) {                                                                      // 近くでは、区画が見える
        float3 q = p * 2600; float3 k = floor(q + 0.6 * float3(gnoise(q * 0.3).x, gnoise(q * 0.3 + 7).x, gnoise(q * 0.3 + 13).x));
        crop = lerp(crop, lerp(lin(168, 152, 88), lin(82, 112, 48), frac(sin(dot(k, float3(12.9, 78.2, 37.7))) * 43758.5)), near_ * 0.8);
    }
    c = lerp(c, crop, part * 0.55);
    return lerp(c, lin(150, 142, 134), smoothstep(250, 900, den) * 0.6);
}

// ---- 国 ----
float3 unpack(uint c) { return pow(float3(c & 255, c >> 8 & 255, c >> 16 & 255) / 255.0, 2.2); }
uint stateAt(float3 d) { return CHAPTER == 3 ? Own[Nation.Load(cubeTexel(d, P2.z))].w & 0xffff : Ids.Load(cubeTexel(d, P2.z)).y; }      // 国（塗り分けが民族などのときも）
uint unitAt(float3 d) { return Own[Nation.Load(cubeTexel(d, P2.z))].w; }      // 国と、その中の州
uint nationAt(float3 d) { return CHAPTER == 3 ? Own[Nation.Load(cubeTexel(d, P2.z))].x & 0xffff : Ids.Load(cubeTexel(d, P2.z)).y; }
float4 nationTint(float3 d) {
    if (CHAPTER != 3) { uint c = Ids.Load(cubeTexel(d, P2.z)).y; return c ? float4(pal(PAL_COUNTRY + c), 1) : 0; }
    uint4 o = Own[Nation.Load(cubeTexel(d, P2.z))];
    return lerp(o.x >> 16 ? float4(unpack(o.z), 1) : 0, o.x & 0xffff ? float4(unpack(o.y), 1) : 0, (o.y >> 24) / 255.0);
}
// 前線: 強さ、側、戦争の番号（render.cpp の front）
uint frontAt(float3 d) { return Own[Nation.Load(cubeTexel(d, P2.z))].z >> 24; }
bool against(uint a, uint b) { return b && ((a ^ b) & 63) == 32; }      // 同じ戦争の、敵の側
// 実際の地表に重ねる色。境に近いほど濃くする
float3 nationColor(float3 ground, float3 d, float3 e, float3 n, float foot, uint me) {
    float4 t = nationTint(d);
    float r = max(foot * 0.7, 0.55 * PI / 2 / P2.z), edge = 0;
    [unroll] for (int i = 0; i < 8; i++) {
        float2 o; sincos(i * TAU / 8 + 0.3, o.x, o.y);
        t += nationTint(normalize(d + (e * o.x + n * o.y) * r));
        float3 a = normalize(d + (e * o.x + n * o.y) * (i & 1 ? 24.0 : 48.0) / 6371);
        edge += nationAt(a) != me && H.SampleLevel(Lin, a, 0) > P0.y;
    }
    float a = t.a / 9;
    return a > 0 ? lerp(ground, t.rgb / t.a, a * (0.50 + 0.38 * smoothstep(0, 5, edge))) : ground;
}

float differs(float3 d, float3 e, float3 n, float r, uint ch, uint me, bool nation) {
    float s = 0;
    [unroll] for (int i = 0; i < 8; i++) {
        float2 o; sincos(i * TAU / 8 + 0.3, o.x, o.y);
        float3 x = normalize(d + (e * o.x + n * o.y) * r);
        uint v = nation ? stateAt(x) : Ids.Load(cubeTexel(x, P2.z))[ch];
        s += v != me && (v != 0 || ch == 0 || ch == 3);
    }
    return s / 8;
}

// 大地の歴史の、巨大噴火の溶岩と、衝突のクレーター。col と emit に重ね、起伏の傾きを返す
float3 scars(float3 d, float foot, float dry, inout float3 col, inout float3 emit, inout float snow) {
    float3 tilt = 0;
    [loop] for (int k = 0; k < (int)P8.w; k++) {
        float4 a = Rock[2 * k], b = Rock[2 * k + 1];
        float c = dot(d, a.xyz);
        if (c < cos(min(a.w * 4, 1.5))) continue;
        float r = acos(min(c, 1)) / a.w, old = b.x;
        float3 at = d - a.xyz, q = at * 9 + b.z;                        // 模様は、跡と一緒に動かす
        if (b.y < 0.5) {                                                // 溶岩の台地。はじめは割れ目が光り、冷えて黒くなり、しだいに土と緑におおわれる
            float edge = r + 0.42 * fbm(q * 1.4, 4) + 0.12 * fbm(q * 9, 3), on = smoothstep(1.02, 0.90, edge) * dry;
            if (on <= 0) continue;
            float3 bend = 0.5 * float3(fbm(q * 7, 3), fbm(q * 7 + 5, 3), fbm(q * 7 + 9, 3));
            float2 e = cellular(at * 80 + b.z + bend), e2 = cellular(at * 230 + b.z + bend * 2);
            float hot = exp(-old / 1.6) * saturate(1.25 - r), line_ = max(smoothstep(0.14, 0.0, e.y - e.x), 0.6 * smoothstep(0.16, 0.0, e2.y - e2.x) * saturate(1 / (foot * 700)) * saturate(0.9 - r));
            col = lerp(col, lerp(lin(38, 34, 36), lin(74, 60, 54), saturate(0.5 + fbm(q * 5, 3))), on * 0.92 * exp(-old / 22));
            snow *= 1 - on * exp(-old / 3);
            emit += glowing(0.25 + 0.55 * line_) * hot * on * (0.10 + 1.1 * line_);
        } else {                                                        // クレーター。ふちが高く、まわりに吹き飛んだ岩が積もる
            float3 u = at / a.w + b.z, out_ = normalize(d * c - a.xyz + 1e-5);      // u: 半径を1とした位置
            float w = r * (1 + 0.16 * fbm(u * 1.3, 3)) + 0.07 * fbm(u * 4, 3), age = exp(-old / 16);
            float rim = exp(-pow((w - 1) / 0.13, 2)), step_ = exp(-pow((w - 0.80) / 0.07, 2)), ring = exp(-pow((w - 0.44) / 0.10, 2)) * saturate(0.6 + 1.2 * fbm(u * 3, 3));      // ふち、段、中央の環状の山
            float bowl = smoothstep(1.0, 0.75, w), ray = saturate(0.35 + 1.5 * fbm(out_ * 7 + b.z, 3)), blanket = smoothstep(1.4 + 2.6 * ray, 0.95, w) * saturate(0.6 + 0.9 * fbm(u * 2.5, 4));
            tilt += out_ * ((w < 1 ? 1 : -1) * rim * 0.055 + (w < 0.8 ? 1 : -1) * step_ * 0.025 + (w < 0.44 ? 1 : -1) * ring * 0.035) * age * dry;
            col = lerp(col, lin(134, 119, 104), blanket * 0.7 * age * dry);
            col = lerp(col, lerp(lin(72, 62, 58), lin(150, 134, 117), saturate(rim + 0.7 * ring + 0.4 * step_ + 0.35 * fbm(u * 5, 4))), saturate(bowl + rim) * 0.88 * age * dry);
            float2 e = cellular(u * 3.2 + 0.4 * fbm(u * 5, 3));
            emit += (glowing(0.35 + 0.5 * smoothstep(0.20, 0.0, e.y - e.x)) * bowl * (0.25 + 1.2 * smoothstep(0.22, 0.0, e.y - e.x)) + glowing(0.55) * blanket * (1 - bowl) * 0.22) * exp(-old / 0.9);
        }
    }
    return tilt;
}

// 湖の水面。mz: 湖の印（画素の大きさに合わせて読んだ値）。川の線も、これで湖の上を消す
float lakeAt(float3 d, float3 E, float3 N, float foot, float mz) {
    float lake = smoothstep(0.4, 0.6, mz), cell = PI / 2 / P2.z;
    [branch] if (foot < cell * 0.7 && (mz > 0.01 || M.SampleLevel(Lin, d, 2).z > 0.01)) {      // 近くでは、格子の角をならし、岸に細かい出入りを付ける
        float3 w = d + E * (fbm(d * (0.45 / cell), 3) * cell * 0.9) + N * (fbm(d * (0.45 / cell) + 5, 3) * cell * 0.9);
        float s = 0;
        [unroll] for (int k = 0; k < 8; k++) { float2 o; sincos(k * TAU / 8 + 0.2, o.x, o.y); s += M.SampleLevel(Lin, normalize(w + (E * o.x + N * o.y) * cell * 0.6), 0).z; }
        s = (s + 2 * M.SampleLevel(Lin, normalize(w), 0).z) / 10;
        float e = max(foot / cell * 0.5, 0.015);
        lake = lerp(smoothstep(0.43 - e, 0.43 + e, s), lake, smoothstep(0.4, 0.7, foot / cell));
    }
    return lake;
}

float4 ps(VO i, bool front : SV_IsFrontFace) : SV_Target {
    float3 d = normalize(i.dir), E, N;
    tangents(d, E, N);
    float foot = max(length(ddx(d)), length(ddy(d))) * 0.75;
    float3 V = normalize(Eye.xyz - i.wp), L = Sun.xyz;
    if (P8.z > 0.5 && !FLATMAP) {                                       // いつも明るく: どの場所でも、画面の左上のななめから光を当てる（地図の陰影と同じ）
        float3 t = P10.xyz - d * dot(P10.xyz, d);
        L = normalize(d * 0.62 + t / max(length(t), 0.25) * 0.78);
    }
    bool world = CHAPTER >= 2 && CHAPTER != 5;
    uint4 id = Ids.Load(cubeTexel(d, P2.z));
    float h0 = H.Sample(Lin, d);
    float h = h0 - P0.y, aa = max(fwidth(h), 1.0);
    float4 g4 = G.Sample(Lin, d);
    float4 m = M.Sample(Lin, d), q5 = Q.Sample(Lin, d);
    float sea = smoothstep(0.5 * aa, -0.5 * aa, h), mw = max(fwidth(m.x) * 0.5, 0.02);
    if (world && abs(P0.y) < 0.5) sea = smoothstep(0.5 - mw, 0.5 + mw, m.x);
    if (FLAG(F_DRAIN) || CHAPTER == 5 && P9.x < 0.62) sea = 0;
    int layer = LAYER;
    bool deepMap = CHAPTER != 5 && (layer == L_PLATE || layer == L_AGE || layer == L_CRUST || layer == L_PROV || layer == L_MANTLE || layer == L_TEMP || layer == L_RAIN);
    // 海の上では、ここから先の地形は、水ごしに見えている海底のもの
    float path = max(-h, 0), lodH = H.CalculateLevelOfDetail(Lin, d), lodG = G.CalculateLevelOfDetail(Lin, d);
    if (CHAPTER == 0) { lodH = max(lodH, 1.2); lodG = max(lodG, 1.9); }         // 大地の歴史の海底は格子が粗いので、段差をならす
    float3 fd = d;
    [branch] if (sea > 0.01 && h < -5 && !deepMap) {
        fd = seaBed(i.wp, FLATMAP ? float3(0, 0, 1) : d, V, d, -h, lodH, path);
        h0 = H.SampleLevel(Lin, fd, lodH); h = min(h0 - P0.y, 0);
        g4 = G.SampleLevel(Lin, fd, lodG);
    }
    float3 g = g4.xyz;
    float2 cl = C.SampleLevel(Lin, d, 0).xy;
    float blurH = H.SampleLevel(Lin, fd, max(log2(P2.z) - 5.5, 1)), midH = H.SampleLevel(Lin, fd, max(log2(P2.z) - 7.5, 1));

    // 細かい起伏。大地の歴史では、模様をプレートに固定して一緒に動かす
    float4 rot = CHAPTER == 0 ? Mat[id.x & 63] : float4(0, 0, 0, 1);
    float3 p = qrot(rot, fd), up = p, gp = qrot(rot, g);
    float F = 6371.0 / (P3.w * 1.7), v1, v2, hollow = 0;
    float landK = smoothstep(-60, 120, h);
    float3 add = 0;
    if (P0.z > 0) {
        add = gullies(p, up, gp, F, foot, 0.85 * P0.z * lerp(0.35, 1, landK), hollow);
        add += rough(p, up, F * 1.3, foot, 5, v1) * P0.z * lerp(0.0016, 0.0011 + 0.05 * min(length(g), 0.1), landK);
    }
    v1 = shade(p, 9, foot); v2 = shade(p + 3.3, 31, foot);               // 色のむら。大きなむらから細かいむらまで
    g += qrot(qconj(rot), add);
    float steep = length(g);

    // 海・湖・氷
    float ice = 0, lake = 0, wet = 0;
    if (world) {
        ice = smoothstep(0.35, 0.65, m.y); lake = lakeAt(d, E, N, foot, m.z) * (1 - sea); wet = m.w;
    }
    if (FLAG(F_DRAIN) || CHAPTER == 5 && P9.x < 0.62) lake = 0;
    float T = cl.x - 6.0 * max(h, 0) / 1000, P = cl.y;
    if (CHAPTER <= 1) ice = smoothstep(-10.5, -13.5, T + v2 * 1.5) * (1 - sea);
    float frozen = saturate((-5.0 - cl.x + v1 * 1.6 + v2 * 1.6) / 3.5) * sea;                     // 海の氷
    float lit = P0.w;
    float3 emit = 0;

    // 人口の密度（人/km²）と、畑の広さ。過去の年は、その年の人口に合わせる
    float people = 0;
    if (CHAPTER == 3 || CHAPTER == 4) {
        people = pow(q5.x * 255 / 50, 2);
        if (CHAPTER == 3) { float r = Past.SampleLevel(Lin, d, 0) * 255; people *= min(exp2((r - 128) / 16), 6) * smoothstep(0, 30, r); }
    }

    // ---- 図の種類ごとの色 ----
    float3 col; float snow = 0, rgh = 0.92, natural = 0;
    float3 base = 0;
    float under = max(-h, 0);
    if (CHAPTER == 5) {                                                // 誕生（演出）
        float heat = saturate(P7.w * (1 + 0.25 * v1) + q5.x), t = P9.x;
        float flow = Eye.w * 0.012 * smoothstep(0.4, 0.9, P7.w);
        float3 w = float3(fbm(p * 2.2 + flow, 3), fbm(p * 2.2 + 7 - flow, 3), fbm(p * 2.2 + 15 + flow, 3)), q = p * 7 + w * 2.6;
        float2 c1 = cellular(q), c2 = cellular(q * 3.1 + 5);
        float fine = saturate(1 / (foot * 80)), e1 = c1.y - c1.x, e2 = c2.y - c2.x;
        float open = lerp(0.015, 0.42, smoothstep(0.15, 1.0, heat));                      // ひび割れの広さ。熱いほど、かたまりの間が開く
        float crack = max(smoothstep(open, open * 0.15, e1), 0.75 * smoothstep(open * 0.9, 0, e2) * fine);
        float melt = smoothstep(0.55, 1.05, heat + 0.22 * v1 + 0.12 * v2);               // うすい皮の下まで溶けている
        float hot = saturate(max(crack * smoothstep(0.02, 0.32, heat), melt * (0.62 + 0.5 * v2 + 0.3 * v1)));
        col = lerp(lin(52, 46, 44), lin(112, 96, 84), saturate(0.45 + 0.8 * v2 + 0.5 * v1));
        col = lerp(col, lin(24, 20, 20), smoothstep(0.1, 0.6, heat));
        col = lerp(col, lin(98, 74, 62), smoothstep(0.55, 0.75, t) * 0.6 * saturate(0.5 + v1));
        col = lerp(col, living(max(h, 0), T, P, steep, v1, v2, 4000, snow), smoothstep(0.2, 1, q5.y));
        emit = glowing(hot * (0.30 + 0.36 * heat)) * hot * (1 - sea) * (0.35 + 0.65 * smoothstep(0, 0.5, heat));
        emit += glowing(0.5 + 0.35 * q5.x) * pow(saturate(q5.x * 0.8 - 0.35), 2) * 1.6;      // 落ちたばかりの所は、白く光る
        natural = 1;
    } else if (layer == L_LIVING) {
        col = living(max(h, 0), T, P, steep, v1, v2, P1.z, snow);
        if (world) col = lerp(col, lin(46, 84, 66), wet * 0.45);
        col = farmed(col, p, people, T, steep, max(ice, snow), v1, v2, foot);
        col = lerp(col, float3(0.88, 0.92, 0.97), ice);
        if (CHAPTER == 0 && P8.w > 0) g += scars(d, foot, 1 - sea, col, emit, snow);
        rgh = lerp(rgh, 0.55, max(ice, snow));
        natural = 1;
    } else if (layer == L_RELIEF) {
        col = ramp(0, h * (0.5 / 9000) + 0.5);
        col = lerp(col, lin(238, 244, 250), ice * 0.92);
    } else if (layer == L_PLATE) col = lerp(world ? pal(PAL_WPLATE + id.w) : pal(PAL_PLATE + id.x), 0.35, 0.12) * (h > 0 ? 1.0 : 0.55);
    else if (layer == L_AGE) col = h > 0 ? lin(140, 140, 136) : (id.y & 1) ? lin(96, 98, 102) : ramp(1, m.x * 255 / 180);
    else if (layer == L_CRUST) col = ramp(2, (m.y * 85 - 5) / 67);
    else if (layer == L_PROV) col = id.z == 0 ? lin(20, 34, 60) : pal(PAL_PROV + id.z) * (h > 0 ? 1.0 : 0.35);
    else if (layer == L_MANTLE) {
        col = lin(24, 24, 32) + q5.z * lin(230, 74, 20) * 1.3 + q5.y * lin(24, 84, 205) + q5.x * lin(60, 200, 210);
        col = h > 0 ? lerp(col, 0.10, 0.25) : col * 0.8;
    } else if (layer == L_BIOME) col = lerp(pal(PAL_BIOME + (id.x & 31)), lin(50, 120, 140), wet * 0.4);
    else if (layer == L_COUNTRY) {
        uint c = nationAt(d);
        col = living(max(h, 0), T, P, steep, v1, v2, P1.z, snow);
        col = lerp(lerp(col, lin(46, 84, 66), wet * 0.45), float3(0.88, 0.92, 0.97), ice);
        col = nationColor(lerp(col, dot(col, float3(0.3, 0.6, 0.1)), 0.35), d, E, N, foot, c);
        if (P3.x > 0 && stateAt(d) == (uint)P3.x) col = lerp(col, 1, 0.16);                    // 選んだ国
        natural = 1;
    } else if (layer == L_LANG) col = id.z ? pal(PAL_LANG + id.z) : lin(206, 203, 192);
    else if (layer == L_POP) col = ramp(5, pow(q5.x * 255 / 50, 2) / 14);
    else if (layer == L_TEMP) col = ramp(3, (T + 40) / 72);
    else if (layer == L_RAIN) col = ramp(4, P / 4);
    else {                                                             // 人の広がり
        float bp = q5.y * 255; bp *= bp;
        float here = smoothstep(P3.y - 400, P3.y + 400, bp) * step(1, bp);
        col = lerp(lin(206, 203, 192), ramp(6, (bp - P3.y) / 60000), here);
        col += here * lin(255, 170, 60) * 1.4 * exp(-pow((bp - P3.y) / 1500, 2));      // 広がる先頭を光らせる
        col = lerp(col, float3(0.88, 0.92, 0.97), ice);
    }

    // ---- 海の色。半透明の水ごしに、海底の地形を見せる ----
    float ex = P0.x;
    float3 n = FLATMAP ? normalize(float3(-ex * dot(g, E), -ex * dot(g, N), 1)) : normalize(d - ex * g);
    float3 flatN = FLATMAP ? float3(0, 0, 1) : d;
    float3 gw = 0; float w1;
    float seaK = max(sea, lake);
    if (seaK > 0.01 && !deepMap) {
        // 波。遠くでは平均して、きらめきの広がりに置きかえる
        float wf = max(foot, 1e-6);
        float3 wv = rough(d + Eye.w * 2e-6, d, 0.06 / wf, wf * 0.2, 3, w1) * 0.018;
        gw = FLATMAP ? float3(dot(wv, E), dot(wv, N), 0) : wv;
        float relief = clamp(dot(n, L) / max(dot(flatN, L), 0.15), 0.06, 2.8); relief = lerp(relief, relief * relief, 0.35);                  // 海底の起伏による明暗
        float3 bed = lerp(lin(204, 192, 154), lin(164, 152, 134), smoothstep(0, 1500, under));       // 浅い所は砂、深い所は泥
        bed = lerp(bed, lin(104, 100, 104), saturate(saturate((steep - 0.03) * 9) + 0.25 * v2) * smoothstep(100, 1200, under));      // 急な斜面は黒っぽい岩
        bed *= relief * (1 - 0.6 * saturate((midH - h0) / 1500)) * (1 - 0.4 * saturate(g4.w * ex * 0.6)) * (1 + 0.8 * saturate((h0 - midH) / 1300));
        // 水は赤い光から先に吸う。本物の海は200mも行けば真っ暗なので、吸い方をずっと弱くしてある
        float thick = lerp(5.0, 0.35, sqrt(saturate(P1.x))) * (pow(path / 1000, 0.62) + 0.42 * smoothstep(0, 25, path));
        float3 through = exp(-thick * float3(1.15, 0.50, 0.30));
        float3 water = bed * through + lerp(lin(44, 150, 160), lin(10, 52, 104), smoothstep(0, 700, path)) * (1 - exp(-thick * float3(0.9, 0.8, 0.9)));
        if (layer == L_RELIEF) water = lerp(water, ramp(0, h * (0.5 / 9000) + 0.5) * clamp(relief, 0.4, 1.7), 0.75);
        if (layer == L_BIOME || layer == L_LANG || layer == L_POP || layer == L_ARRIVE) water = lerp(water, lin(38, 74, 118) * clamp(relief, 0.5, 1.5), 0.45);
        if (world && lake > sea) water = lerp(lin(34, 92, 122), lin(150, 186, 184), id.x >> 8 & 1);
        water = lerp(water, float3(0.80, 0.87, 0.93), frozen);
        col = lerp(col, water, seaK);
        n = normalize(lerp(n, normalize(flatN - gw), seaK));
        rgh = lerp(rgh, lerp(0.24, 0.6, frozen), seaK);
    }

    // ---- 境界線 ----
    float px = P2.w * length(Eye.xyz - i.wp);
    if (FLAG(F_BORDER) && (layer == L_COUNTRY || layer == L_LANG || layer == L_BIOME && false || CHAPTER == 3)) {
        bool nat = CHAPTER == 3;
        uint ch = layer == L_LANG ? 2 : 1, me = nat ? stateAt(d) : id[ch];
        if (me) {
            float b = differs(d, E, N, max(px * 1.1, 0.35 * PI / 2 / P2.z), ch, me, nat);
            bool pick = layer != L_LANG && P3.x > 0 && me == (uint)P3.x;
            if (nat && b < 0.01) {                                      // 国の中の、州の境。細い点線
                uint u0 = unitAt(d); float s = 0;
                if (u0 >> 16) {
                    [unroll] for (int i = 0; i < 8; i++) {
                        float2 o; sincos(i * TAU / 8 + 0.3, o.x, o.y);
                        uint v = unitAt(normalize(d + (E * o.x + N * o.y) * max(px * 0.8, 0.25 * PI / 2 / P2.z)));
                        s += v != u0 && (v & 0xffff) == me;
                    }
                    col = lerp(col, lin(60, 36, 44), saturate(s / 8 * 2) * 0.55 * (1 - seaK));
                }
            }
            col = lerp(col, pick ? lin(255, 246, 214) : layer == L_LANG ? col * 0.45 : lin(46, 26, 34), saturate(b * (pick ? 3.2 : 2.2)) * (1 - seaK) * (layer == L_LANG ? 0.7 : pick ? 0.95 : 0.85));
        }
    }
    // 前線。攻めた側の土地には赤、守った側の土地には青の帯を、境にそって引く。軍の近くでは太い
    uint fr = CHAPTER == 3 ? frontAt(d) : 0;
    [branch] if (fr) {
        bool hot = fr >> 6 > 1;
        float w = clamp(px * (hot ? 7.5 : 3.5), 0.5 * PI / 2 / P2.z, hot ? 0.011 : 0.006), s0 = 0, s1 = 0;
        [unroll] for (int i = 0; i < 12; i++) {
            float2 o; sincos(i * TAU / 12 + 0.13, o.x, o.y); float3 v = E * o.x + N * o.y;
            s0 += against(fr, frontAt(normalize(d + v * w * 0.35))); s1 += against(fr, frontAt(normalize(d + v * w)));
        }
        float3 c = fr & 32 ? lin(48, 132, 255) : lin(255, 62, 44);
        col = lerp(col, c, smoothstep(0, 0.22, s1 / 12) * (1 - seaK) * (hot ? 0.96 : 0.75));
        col = lerp(col, lin(20, 12, 16), smoothstep(0.12, 0.42, s0 / 12) * (1 - seaK) * 0.9);
    }
    if (FLAG(F_PLATE_LINE) || layer == L_PLATE) {
        uint ch = world ? 3 : 0, me = id[ch];
        float b = differs(d, E, N, max(px * 1.4, 0.3 * PI / 2 / P2.z), ch, me, false);
        uint bt = world ? 1 : id.y >> 1 & 7;
        float3 lc = bt == 1 ? lin(255, 70, 50) : bt == 4 ? lin(255, 190, 70) : lin(250, 235, 215);
        col = lerp(col, lc, saturate(b * 2) * 0.85);
    }

    // ---- 照明 ----
    float ao = saturate(1 - 0.55 * lit * saturate((midH - h0) / 1400) - 0.5 * lit * saturate(g4.w * ex * 0.6));
    ao *= 1 - saturate(hollow * ex * 0.35) * 0.45 * (1 - seaK);
    float sh = 1, NL = dot(n, L), sunUp = dot(flatN, L);
    if (FLAG(F_SHADOW) && sunUp > -0.05 && NL > 0) sh = shadow(i.wp, flatN, L, hash3(int3(i.pos.xy, 3)).x);
    sh = lerp(1, sh, saturate(lit) * (1 - seaK * 0.6));
    float geoUp = dot(d, P10.xyz), day = P8.z > 0.5 ? 1 : FLATMAP ? lerp(0.10, 1, smoothstep(-0.10, 0.14, geoUp)) : smoothstep(-0.12, 0.16, sunUp);
    float3 sunCol = P5.rgb * (FLATMAP ? 3.0 * day : 3.3 * exp(-P6.rgb * P3.z * 1.2 / max(sunUp + 0.12, 0.05) * 0.8) * day);
    float direct = saturate(NL) * sh;
    float airy = saturate(P3.z * 2);                                     // 空気がないと、日かげは真っ暗
    float3 sky = float3(0.27, 0.34, 0.47) * P5.rgb * (FLATMAP ? 1.5 * day : lerp(0.02, 0.10, airy) + lerp(0.12, 1.0, airy) * smoothstep(-0.2, 0.5, sunUp) + 0.35 * P8.z);
    float wrap = 0.45 + 0.55 * dot(n, flatN);
    float3 o = col * (sunCol * direct / PI * 1.9 + sky * ao * wrap);
    if (!natural) o = lerp(o, col * (FLATMAP ? 1.0 : 0.25 + 0.95 * day) * (0.35 + 0.75 * saturate(NL) * sh + 0.25 * ao), 0.55);     // 色分けの図は、色を読みやすく
    // 水面と氷の照り返し
    if (natural || seaK > 0.5 && !deepMap) {
        float fr = 0.02 + 0.98 * pow(1 - saturate(dot(n, V)), 5);
        float spec = ggx(n, V, L, max(rgh, 0.2)) * sh * lerp(1, 0.2, P8.z);
        o += sunCol * spec * (seaK > 0.3 ? (0.10 + fr) * 0.9 : 0.03 + 0.05 * max(ice, snow));
        o += sky * fr * seaK * (1 - frozen) * 0.6;
    }
    // 夜の明かり
    o += emit;
    if ((CHAPTER == 4 || CHAPTER == 3) && P1.w > 0 && P8.z < 0.5) {
        float den = people;
        float f1 = exp2(floor(log2(min(0.20 / foot, 700)))), f2 = exp2(floor(log2(min(0.36 / foot, 4000))));                  // 画素より細かくならないように
        float big = pow(saturate(gnoise(d * f1).x * 0.9 + 0.30), 3) * 2.2, small = pow(saturate(gnoise(d * f2 + 9).x + 0.12), 2) * 4.0;
        float spark = big * (0.15 + small) + 0.02;
        o += lin(255, 190, 112) * pow(saturate(den / 10), 1.6) * 4 * spark * (1 - smoothstep(-0.12, 0.16, geoUp)) * (1 - seaK) * P1.w * 1.2;
    }
    // 経緯線
    if (FLAG(F_GRID)) {
        float lat = asin(clamp(d.z, -1, 1)) * 180 / PI, lon = atan2(d.y, d.x) * 180 / PI;
        float2 f2 = float2(foot * 57.3 * 1.2, foot * 57.3 * 1.2 / max(cos(lat * PI / 180), 0.02));
        float a = abs(frac(lat / 30 + 0.5) - 0.5) * 30, b = abs(frac(lon / 30 + 0.5) - 0.5) * 30;
        float ln = max(smoothstep(f2.x * 1.5, f2.x * 0.5, a), smoothstep(f2.y * 1.5, f2.y * 0.5, b) * step(abs(lat), 88));
        o = lerp(o, abs(lat) < 5 ? float3(1.0, 0.75, 0.3) : 0.9, ln * (abs(lat) < 5 ? 0.6 : 0.22));
    }
    return float4(o, 1);
}

// ---- 川 ----
struct RI { float4 a : A; float3 b : B; float4 ta : TA, tb : TB; float2 c : CC; uint v : SV_VertexID; };      // a: 始点と流量、b: 終点、ta と tb: 両端での流れの向き
struct RO { float4 pos : SV_Position; float3 dir : DIR; float4 k : K; float3 wp : WPOS; };
RO rvs(RI i) {
    RO o;
    float t = (i.v >> 1), s = (i.v & 1) ? 1 : -1;
    float3 d = normalize(lerp(i.a.xyz, i.b.xyz, t));
    float3 side = normalize(cross(d, t > 0.5 ? i.tb.xyz : i.ta.xyz));
    float mip = 0, h = lift(d, mip);
    float3 wp = d * (1 + h);
    float dist;
    if (FLATMAP) {
        float3 c = i.a.xyz + i.b.xyz; float mid = atan2(c.y, c.x), lon = atan2(d.y, d.x) - mid;
        lon += mid - 2 * PI * round(lon / (2 * PI)) + i.c.x;                   // 経度180度をまたぐ線分が、地図の反対側へつながらないようにする
        wp = float3(lon, asin(clamp(d.z, -1, 1)), h);
    }
    dist = length(Eye.xyz - wp);
    float q = i.a.w, km = q < 0 ? float4(0.4, 0.4, 0.8, 1.3)[uint(-q) - 1] : 0.9 * pow(abs(q) / 500, 0.42);      // q が負なら街道（-1 荒れた道、-2 支道、-3 街道、-4 幹線）
    float px = P2.w * dist, w = max(km / 6371, px * (q < 0 ? float4(0.8, 0.8, 1.35, 2.3)[uint(-q) - 1] : 0.55));
    o.k = float4(s, saturate(km / 6371 / px * 1.6) * 0.75 + 0.25 * saturate(q / 3000), min(q, 0), dist);
    if (FLATMAP) {
        float3 E, N; tangents(d, E, N);
        wp.xy += float2(dot(side, E) / max(cos(wp.y), 0.05), dot(side, N)) * s * w;
        wp.z += px * 1.5;
    } else wp += side * s * w + d * px * 1.5;
    wp += normalize(Eye.xyz - wp) * px * 3;
    o.wp = wp; o.dir = d;
    o.pos = mul(float4(wp, 1), VP);
    return o;
}
float4 rps(RO i) : SV_Target {
    float3 d = normalize(i.dir);
    float sunUp = FLATMAP ? 0.8 : dot(d, Sun.xyz), day = FLATMAP ? 1 : 0.06 + smoothstep(-0.12, 0.3, sunUp);
    float ice = M.SampleLevel(Lin, d, 0).y;
    float3 E, N; tangents(d, E, N);
    float foot = P2.w * i.k.w, cell = PI / 2 / P2.z, lake = lakeAt(d, E, N, foot, M.SampleLevel(Lin, d, max(log2(foot / cell), 0)).z);
    if (i.k.z < 0) {                                                          // 街道: 明るい線に、暗いふち。荒れた道は薄い
        uint r_ = uint(-i.k.z + 0.5) - 1;
        float near_ = smoothstep(2.6, 0.5, i.k.w), edge = smoothstep(0.35, 0.65, abs(i.k.x));
        float3 r = lerp(lin(255, 236, 190), lin(58, 36, 18), edge) * max(day, 0.35);
        return float4(r, lerp(float4(0.10, 0.40, 0.60, 0.85)[r_], float4(0.40, 0.90, 0.95, 1.0)[r_], near_) * smoothstep(1.0, 0.8, abs(i.k.x)) * (1 - lake));
    }
    float3 c = (LAYER == L_LIVING ? lin(40, 92, 116) : lin(70, 126, 176)) * day * 1.5;
    return float4(c, i.k.y * smoothstep(1.0, 0.55, abs(i.k.x)) * (1 - smoothstep(0.3, 0.6, ice)) * (1 - lake));
}
