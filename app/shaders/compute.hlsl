// 前もって行う計算: 格子の値 → 立方体の図、コマの間の補間、傾き、誕生の場面
#include "common.hlsli"

cbuffer Job : register(b1) { uint N; uint Aux; float S; float Pad; };

struct Grid { uint a, b, c, w; };
StructuredBuffer<Grid> Table : register(t0);
StructuredBuffer<uint2> Cells : register(t1);
RWTexture2DArray<float> OutH : register(u0);
RWTexture2DArray<float4> OutM : register(u1);
RWTexture2DArray<uint4> OutI : register(u2);

float zOf(uint2 c) { return (float)((int)(c.x << 16) >> 16) * 2.0; }

// 格子の値を立方体へ写す（大地の歴史）
[numthreads(8, 8, 1)]
void cells(uint3 id : SV_DispatchThreadID) {
    Grid g = Table[id.z * N * N + id.y * N + id.x];
    float wa = (g.w & 0xffff) / 65535.0, wb = (g.w >> 16) / 65535.0, wc = max(1 - wa - wb, 0);
    uint2 a = Cells[g.a], b = Cells[g.b], c = Cells[g.c];
    OutH[id] = zOf(a) * wa + zOf(b) * wb + zOf(c) * wc;
    float4 qa = float4(a.y & 255, a.y >> 8 & 255, 0, 0), qb = float4(b.y & 255, b.y >> 8 & 255, 0, 0), qc = float4(c.y & 255, c.y >> 8 & 255, 0, 0);
    float ka = a.x >> 24 & 1, kb = b.x >> 24 & 1, kc = c.x >> 24 & 1;
    OutM[id] = float4(((qa * wa + qb * wb + qc * wc) / 255.0).xy, ka * wa + kb * wb + kc * wc, 1);
    OutI[id] = uint4(a.x >> 16 & 255, a.x >> 24, a.y >> 16 & 255, 0);           // プレート、陸海と境界、出身
}
// 気候とマントル（粗い格子）
RWTexture2DArray<float4> OutQ : register(u3);
[numthreads(8, 8, 1)]
void coarse(uint3 id : SV_DispatchThreadID) {
    Grid g = Table[id.z * N * N + id.y * N + id.x];
    float wa = (g.w & 0xffff) / 65535.0, wb = (g.w >> 16) / 65535.0;
    float3 w = float3(wa, wb, max(1 - wa - wb, 0));
    uint3 k = uint3(g.a, g.b, g.c);
    float2 climate = 0;
    float3 deep = 0;
    [unroll] for (int i = 0; i < 3; i++) {
        uint2 c = Cells[k[i]];
        float r = (c.x >> 16 & 255) / 100.0;
        climate += w[i] * float2((float)((int)(c.x << 16) >> 16) / 100.0, r * r);
        deep += w[i] * float3(c.y & 255, c.y >> 8 & 255, c.y >> 16 & 255) / 255.0;
    }
    OutM[id] = float4(climate, 0, 0);
    OutQ[id] = float4(deep, 0);
}

// ---- 2つのコマの間を、プレートの回転に沿って補う ----
TextureCube<float> HA : register(t2);
TextureCube<float> HB : register(t3);
TextureCube<float4> MA : register(t4);
TextureCube<float4> MB : register(t5);
Texture2DArray<uint4> IA : register(t6);
Texture2DArray<uint4> IB : register(t7);
StructuredBuffer<float4> RotOld : register(t8);                 // 前のコマの番号ごとの回転
StructuredBuffer<float4> RotNew : register(t9);                 // 次のコマの番号ごとの回転

float3 back(Texture2DArray<uint4> I, StructuredBuffer<float4> R, float3 d, float s, bool inv, out uint4 ids) {
    uint p = I.Load(cubeTexel(d, N)).x;
    float4 q = qpart(R[p], s);
    float3 x = qrot(inv ? qconj(q) : q, d);
    ids = I.Load(cubeTexel(x, N));
    if (ids.x != p) {                                            // 境目の近く: 行った先のプレートの動きで試し直す
        float4 q2 = qpart(R[ids.x], s);
        float3 x2 = qrot(inv ? qconj(q2) : q2, d);
        uint4 i2 = I.Load(cubeTexel(x2, N));
        if (i2.x == ids.x) { x = x2; ids = i2; }
    }
    return x;
}
[numthreads(8, 8, 1)]
void compose(uint3 id : SV_DispatchThreadID) {
    float3 d = cubeDir(id.z, (id.xy + 0.5) / N);
    uint4 ia, ib;
    float3 a = back(IA, RotOld, d, S, true, ia), b = back(IB, RotNew, d, 1 - S, false, ib);
    OutH[id] = lerp(HA.SampleLevel(Clamp, a, 0), HB.SampleLevel(Clamp, b, 0), S);
    OutM[id] = lerp(MA.SampleLevel(Clamp, a, 0), MB.SampleLevel(Clamp, b, 0), S);
    OutI[id] = uint4(ia.xyz, 0);
}
[numthreads(8, 8, 1)]
void blend(uint3 id : SV_DispatchThreadID) {
    float3 d = cubeDir(id.z, (id.xy + 0.5) / N);
    OutM[id] = lerp(MA.SampleLevel(Clamp, d, 0), MB.SampleLevel(Clamp, d, 0), S);
}

// ---- 標高の傾き（m/m、惑星の座標のベクトル） ----
TextureCube<float> H : register(t2);
[numthreads(8, 8, 1)]
void slope(uint3 id : SV_DispatchThreadID) {
    float3 d = cubeDir(id.z, (id.xy + 0.5) / N), e, n;
    tangents(d, e, n);
    float r = PI * 0.5 / N;
    float a = H.SampleLevel(Clamp, d + e * r, 0), b = H.SampleLevel(Clamp, d - e * r, 0);
    float c = H.SampleLevel(Clamp, d + n * r, 0), f = H.SampleLevel(Clamp, d - n * r, 0);
    float h = H.SampleLevel(Clamp, d, 0);
    // w: まわりより低いほど正（谷）、高いほど負（尾根）
    OutM[id] = float4((e * (a - b) + n * (c - f)) / (2 * r * RM), ((a + b + c + f) * 0.25 - h) / (r * RM));
}

// ---- 誕生の場面の地表（演出。計算の結果ではない） ----
struct Hit { float3 dir; float size; float age; float heat; float2 pad; };         // 落ちた天体の跡。size: くぼみの半径（ラジアン）、age: たった時間
StructuredBuffer<Hit> Hits : register(t0);
TextureCube<float> First : register(t2);                                             // はじめの大地
TextureCube<float4> FirstC : register(t4);
float craters(float3 p, float keep) {                                                 // 古いくぼみ
    float s = 0;
    float3 i = floor(p), f = p - i;
    for (int k = 0; k < 27; k++) {
        float3 o = float3(k % 3, k / 3 % 3, k / 9) - 1, r = hash3((int3)(i + o)), v = o + 0.15 + 0.7 * r - f;
        float R = 0.16 + 0.34 * r.x * r.y, x = length(v) / R;
        if (r.z > keep || x > 2) continue;
        s += R * (x < 1 ? 1.25 * (x * x - 1) + 0.25 : 0.25 * exp(-(x - 1) * 3.2));
    }
    return s;
}
[numthreads(8, 8, 1)]
void young(uint3 id : SV_DispatchThreadID) {
    float3 d = cubeDir(id.z, (id.xy + 0.5) / N);
    float eye = length(Eye.xyz);
    if (!FLATMAP && dot(d, Eye.xyz) / eye < 1 / eye - 0.30) {              // 見えない裏側は計算しない
        OutH[id] = P0.y; OutM[id] = 0; OutQ[id] = 0;
        return;
    }
    float t = P9.x, melt = smoothstep(0.35, 0.95, P7.w), lump = 1 - smoothstep(0.02, 0.26, t);
    float h = fbm(d * 1.7 + 4, 5) * 34000 * lump + fbm(d * 4 + 9, 4) * 9000 * lump;       // 集まりかけの、でこぼこのかたまり
    float solid = 1 - melt;
    [branch] if (solid > 0.01) h += (craters(d * 3, 0.75) * 5200 + craters(d * 8 + 5, 0.75) * 2300 + craters(d * 21 + 9, 0.8) * 1000) * solid * lerp(1, 0.35, smoothstep(0.5, 0.75, t));
    float plain = -3400 + fbm(d * 2.3 + 2, 6) * 2600 + fbm(d * 11, 4) * 700;             // 冷えた溶岩の台地
    float2 c = cellular(d * 5.5 + 3);
    plain += max(1 - c.x * 3.4, 0) * max(1 - c.x * 3.4, 0) * 7500;                       // 火山
    h += plain * smoothstep(0.30, 0.55, t);
    float heat = 0;
    for (uint k = 0; k < Aux; k++) {
        Hit q = Hits[k];
        float a = acos(clamp(dot(d, q.dir), -1, 1)), x = a / q.size * (1 + 0.12 * fbm(d * 9 + k, 3));
        float fresh = solid * exp(-q.age * 5);
        if (x < 3) h += q.size * 60000 * fresh * (x < 1 ? 1.2 * (x * x - 1) + 0.3 : 0.3 * exp(-(x - 1) * 2.5));
        heat += q.heat * (exp(-x * x * 1.3) * exp(-q.age * 2.2) + 0.55 * exp(-pow((a - q.age * 1.6) / (0.05 + q.age * 0.25), 2)) * exp(-q.age * 5) * saturate(q.size * 4));
    }
    float grow = saturate(P9.y * 2.2 - 0.6 - 0.6 * fbm(d * 3 + 1, 4));                   // 大陸は、あちこちの核から育つ
    float2 cl = FirstC.SampleLevel(Clamp, d, 0).xy;
    OutH[id] = lerp(h, First.SampleLevel(Clamp, d, 0), smoothstep(0, 1, grow));
    OutM[id] = float4(lerp(float2(45, 2.5), cl, smoothstep(0.3, 1, P9.y)), 0, 0);
    OutQ[id] = float4(heat, grow, 0, 0);
}
