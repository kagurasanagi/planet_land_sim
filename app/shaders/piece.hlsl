// 地図の上の軍の駒と、その影、進んだ道
#include "common.hlsli"
struct VI { float3 p : POSITION; float3 n : NORMAL; float4 c : COLOR; };
struct VO { float4 pos : SV_Position; float3 wp : WPOS; float3 n : NORMAL; float4 c : COLOR; };

VO pvs(VI i) {
    VO o; o.wp = i.p; o.n = i.n; o.c = i.c;
    o.pos = mul(float4(i.p, 1), VP);
    return o;
}
float4 pps(VO i) : SV_Target {
    float3 col = pow(abs(i.c.rgb), 2.2), up = FLATMAP ? float3(0, 0, 1) : normalize(i.wp);
    float sunUp = FLATMAP ? dot(dirOfLonLat(i.wp.xy), P10.xyz) : dot(up, Sun.xyz), day = P8.z > 0.5 ? 1 : lerp(0.22, 1, smoothstep(-0.12, 0.16, sunUp));      // 夜の側でも、見えるだけの明るさは残す
    if (dot(i.n, i.n) < 0.25) return float4(col * day, i.c.a);
    float3 n = normalize(i.n), V = normalize(Eye.xyz - i.wp), L = Sun.xyz, Hv = normalize(V + L);
    float NL = saturate(dot(n, L)), sky = 0.5 + 0.5 * dot(n, up);
    float3 o = col * (0.12 + 0.28 * sky + 0.92 * NL) * P5.rgb * day;
    o += P5.rgb * day * (0.16 * pow(saturate(dot(n, Hv)), 48) + 0.06 * pow(1 - saturate(dot(n, V)), 4));       // 塗った木のような、弱いつや
    return float4(o, 1);
}
