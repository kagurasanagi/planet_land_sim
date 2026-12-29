// 大気と星。地形を描いた後に、画面全体にかける
#include "common.hlsli"
Texture2D<float4> Scene : register(t0);
Texture2DMS<float> Depth : register(t1);

// 大気。厚さは P5.w 倍に誇張できる（1倍のときでも、見やすいよう実際の約7倍の厚さ）
#define RA (1 + 0.045 * P5.w)                                          // 上の端
#define HR (0.0085 * P5.w)                                             // 濃さが1/eになる高さ
#define HM (0.0042 * P5.w)
#define TR (P6.rgb * P3.z)                                             // 真上を通るときの散乱の量
#define TM (P6.w * P3.z)

float2 sphere(float3 o, float3 d, float r) {
    float b = dot(o, d), c = dot(o, o) - r * r, q = b * b - c;
    if (q < 0) return float2(1e9, -1e9);
    q = sqrt(q);
    return float2(-b - q, -b + q);
}
float2 toSun(float3 p, float3 L) {                                      // 太陽までの空気の量
    float r = length(p), mu = dot(p, L) / r;
    if (sphere(p, L, 0.996).x > 0 && sphere(p, L, 0.996).x < 1e8) return 1e3;
    float t = sphere(p, L, RA).y, ds = t / 5;
    float2 s = 0;
    for (int i = 0; i < 5; i++) { float h = max(length(p + L * (i + 0.5) * ds) - 1, 0); s += exp(-h / float2(HR, HM)); }
    return s * ds / float2(HR, HM);
}
float3 stars(float3 d) {
    float3 s = 0;
    for (int k = 0; k < 2; k++) {
        float f = k ? 210 : 95;
        float3 q = d * f, i = floor(q), r = hash3((int3)i + k * 77);
        float3 c = normalize(i + 0.2 + 0.6 * r) - d;
        float w = max(P2.w * 0.75, 0.00035), m = pow(hash3((int3)i + 31 + k).x, k ? 9 : 22) * (k ? 0.9 : 5.0);      // 大きさは画素1つぶんほど
        s += m * exp(-dot(c, c) / (w * w)) * lerp(float3(1, 0.75, 0.55), float3(0.65, 0.8, 1), r.y);
    }
    float mw = exp(-pow(dot(d, normalize(float3(0.3, 0.5, 0.8))) / 0.22, 2));
    s += mw * max(fbm(d * 5, 5) + 0.35, 0) * float3(0.010, 0.011, 0.016);
    return s;
}
struct VO { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
// 飛んでくる天体と、その尾
void rocks(float3 o, float3 d, float3 L, inout float far, inout float3 col) {
    float3 glow = 0;
    for (int k = 0; k < (int)P9.w; k++) {
        float3 c = Rock[k].xyz; float r = Rock[k].w;
        float b = dot(c - o, d), near2 = dot(c - o, c - o) - b * b;
        if (b < 0) continue;
        float air = smoothstep(1.35, 1.0, length(c));                    // 地面が近いほど熱く光る
        if (b < far) glow += glowing(0.6) * air * 0.5 * exp(-near2 / (r * r * 5));
        if (near2 > r * r * 1.3) continue;
        float2 s = sphere(o - c, d, r * (0.9 + 0.1 * sin(k * 7.0)));
        if (s.x <= 0 || s.x > far || s.x > 1e8) continue;
        float3 p = o + d * s.x, n = (p - c) / r;
        float4 g = gnoise(n * 2.2 + k * 5), g2 = gnoise(n * 6 + k * 9);
        float3 m = normalize(n - 0.55 * g.yzw - 0.25 * g2.yzw);
        float dark = length(cross(p, L)) < 1 && dot(p, L) < 0 ? 0.03 : 1;
        col = lerp(0.10, 0.22, saturate(g.x + 0.5)) * float3(1, 0.9, 0.8) * (saturate(dot(m, L)) * 3.2 * dark + 0.04) * P5.rgb + glowing(0.35 + g2.x * 0.5) * air * air;
        far = s.x;
    }
    col += glow;
}
// 惑星のまわりを回る、ちりと小さな岩の円盤
float4 dust(float3 o, float3 d, float3 L, float far) {
    float t = -o.z / (abs(d.z) < 1e-5 ? 1e-5 : d.z);
    if (t <= 0 || t > far) return 0;
    float3 p = o + d * t;
    float r = length(p.xy), a = atan2(p.y, p.x) + Eye.w * 0.10 / pow(max(r, 1), 1.5);
    float k = smoothstep(1.25, 1.9, r) * smoothstep(9, 3, r);
    if (k <= 0) return 0;
    float3 q = float3(cos(a) * r, sin(a) * r, 0);
    float n = fbm(float3(r * 5, 3.1, 0), 4) * 0.7 + fbm(q * 2.2, 5) * 0.8 + 0.42;
    float grain = pow(saturate(gnoise(q * 60).x * 0.7 + 0.35), 4) * 3 * saturate(1.5 - t * P2.w * 200);
    float al = saturate(n) * k * P9.z;
    float lit = length(cross(p, L)) < 1 && dot(p, L) < 0 ? 0.05 : 1;
    float ph = 0.35 + 0.9 * pow(saturate(dot(d, L) * 0.5 + 0.5), 5);
    return float4(float3(0.85, 0.62, 0.44) * P5.rgb * lit * ph * (0.75 + grain), saturate(al * (0.45 + grain * 0.6)));
}
float4 sky(VO i) : SV_Target {
    int2 px = (int2)i.pos.xy;
    float3 col = Scene.Load(int3(px, 0)).rgb;
    float z = Depth.Load(px, 0);
    float4 a = mul(float4(i.uv.x * 2 - 1, 1 - i.uv.y * 2, max(z, 1e-6), 1), IVP);
    float3 p = a.xyz / a.w, o = Eye.xyz, d = normalize(p - o), L = Sun.xyz;
    float far = z > 0 ? length(p - o) : 1e8;
    if (FLATMAP) {
        if (z > 0) return float4(col, 1);
        return float4(lerp(float3(0.004, 0.007, 0.013), float3(0.010, 0.016, 0.028), saturate(1 - length(i.uv - 0.5) * 1.4)), 1);
    }
    if (z <= 0) {
        float sn, cn; sincos(P4.w, sn, cn);
        col = stars(float3(d.x * cn - d.y * sn, d.x * sn + d.y * cn, d.z)) * P4.z;
        if (P8.x > 0) {                                                  // 恒星。ふちは少し暗い
            float x = length(cross(d, L)) / P8.x;
            if (dot(d, L) > 0 && x < 1.1) col += P5.rgb * 90 * smoothstep(1.03, 0.97, x) * (0.45 + 0.55 * sqrt(saturate(1 - x * x)));
        }
    }
    if (P9.w > 0) rocks(o, d, L, far, col);
    if (P9.z > 0) { float4 q = dust(o, d, L, far); col = lerp(col, q.rgb, q.a); }
    // 大気の散乱
    float2 as = sphere(o, d, RA);
    float t0 = max(as.x, 0), t1 = min(as.y, far);
    if (t1 > t0 && P3.z > 0) {
        const int n = 14;
        float ds = (t1 - t0) / n, mu = dot(d, L);
        float jit = hash3(int3(px, 11)).x;
        float3 sumR = 0, sumM = 0; float2 od = 0;
        for (int k = 0; k < n; k++) {
            float3 x = o + d * (t0 + (k + 0.3 + 0.4 * jit) * ds);
            float h = max(length(x) - 1, 0);
            float2 den = exp(-h / float2(HR, HM)) * ds / float2(HR, HM);
            od += den;
            float2 s = toSun(x, L);
            float3 att = exp(-(TR * (od.x + s.x) + TM * 1.1 * (od.y + s.y)));
            sumR += den.x * att; sumM += den.y * att;
        }
        float pr = 3 / (16 * PI) * (1 + mu * mu), g = 0.78, pm = 3 / (8 * PI) * (1 - g * g) * (1 + mu * mu) / ((2 + g * g) * pow(max(1 + g * g - 2 * g * mu, 1e-3), 1.5));
        float3 T = exp(-(TR * od.x + TM * 1.1 * od.y));
        col = col * T + (sumR * TR * pr + sumM * TM * pm) * 13 * P5.rgb;
        col += P7.rgb * (1 - exp(-od.y * 0.25));                         // 溶岩に照らされた大気の光
    }
    if (P8.y > 0) {                                                      // 恒星のまぶしさ。惑星のふちに隠れると消える
        float b = -dot(o, L), rim = sqrt(max(dot(o, o) - b * b, 0)) - 1;
        float vis = b > 0 ? smoothstep(-0.004, 0.02, rim) : 1, ang = acos(clamp(dot(d, L), -1, 1));
        float3 g = 0.0016 / (ang * ang + 0.0011) * 0.55 + 0.055 * exp(-ang * 4.5);
        col += P5.rgb * g * vis * P8.y;
    }
    return float4(col, 1);
}
