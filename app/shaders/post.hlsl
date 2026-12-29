// 仕上げ: にじみ（ブルーム）、明るさの調整、輪郭のなめらかさ
#include "common.hlsli"
Texture2D<float4> Src : register(t0);
Texture2D<float4> Bloom : register(t1);
struct VO { float4 pos : SV_Position; float2 uv : TEXCOORD0; };

VO full(uint id : SV_VertexID) {
    VO o; o.uv = float2(id << 1 & 2, id & 2);
    o.pos = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
float4 down(VO i) : SV_Target {
    float2 s; Src.GetDimensions(s.x, s.y); s = 1 / s;
    float3 c = Src.SampleLevel(Clamp, i.uv, 0).rgb * 4;
    [unroll] for (int k = 0; k < 4; k++) {
        float2 o = float2(k & 1 ? 1 : -1, k & 2 ? 1 : -1);
        c += Src.SampleLevel(Clamp, i.uv + o * s, 0).rgb * 2 + Src.SampleLevel(Clamp, i.uv + float2(o.x, 0) * (k & 2 ? 2 : -2) * s, 0).rgb;
    }
    return float4(min(c / 16, 60), 1);
}
float4 up(VO i) : SV_Target {
    float2 s; Src.GetDimensions(s.x, s.y); s = 1 / s;
    float3 c = Src.SampleLevel(Clamp, i.uv, 0).rgb * 4;
    [unroll] for (int k = 0; k < 4; k++) {
        float2 o = float2(k & 1 ? 1 : -1, k & 2 ? 1 : -1);
        c += Src.SampleLevel(Clamp, i.uv + o * s, 0).rgb + Src.SampleLevel(Clamp, i.uv + (k & 1 ? float2(o.y, 0) : float2(0, o.y)) * s, 0).rgb * 2;
    }
    return float4(c / 16, 1);
}
float3 aces(float3 v) {
    static const float3x3 A = {0.59719, 0.35458, 0.04823, 0.07600, 0.90834, 0.01566, 0.02840, 0.13383, 0.83777};
    static const float3x3 B = {1.60475, -0.53108, -0.07367, -0.10208, 1.10813, -0.00605, -0.00327, -0.07276, 1.07602};
    v = mul(A, v);
    v = (v * (v + 0.0245786) - 0.000090537) / (v * (0.983729 * v + 0.4329510) + 0.238081);
    return saturate(mul(B, v));
}
float3 grade(float2 uv) {
    float3 c = Src.SampleLevel(Clamp, uv, 0).rgb;
    c = lerp(c, Bloom.SampleLevel(Clamp, uv, 0).rgb, P4.y);
    c = max(lerp(dot(c, float3(0.2126, 0.7152, 0.0722)), c, 1.18), 0);
    return pow(aces(c * P4.x * 1.15), 1 / 2.2);
}
float4 tone(VO i) : SV_Target {
    float2 s = 1 / P2.xy;
    float3 c = grade(i.uv);
    // かんたんな輪郭ならし（FXAA の考え方）
    float3 a = grade(i.uv + float2(-s.x, -s.y) * 0.5), b = grade(i.uv + float2(s.x, -s.y) * 0.5), d = grade(i.uv + float2(-s.x, s.y) * 0.5), e = grade(i.uv + s * 0.5);
    static const float3 L = {0.299, 0.587, 0.114};
    float la = dot(a, L), lb = dot(b, L), ld = dot(d, L), le = dot(e, L), lo = min(min(la, lb), min(ld, le)), hi = max(max(la, lb), max(ld, le));
    if (hi - lo > max(0.05, hi * 0.12)) {
        float2 g = float2(-(la + lb - ld - le), la + ld - lb - le);
        g = clamp(g / (min(abs(g.x), abs(g.y)) + 0.03), -4, 4) * s;
        c = 0.5 * (grade(i.uv + g * -0.166) + grade(i.uv + g * 0.166));
    }
    float2 q = i.uv - 0.5;
    c *= 1 - 0.35 * dot(q, q);
    c += (hash3(int3(i.pos.xy, 7)).x - 0.5) / 255;
    return float4(c, 1);
}
