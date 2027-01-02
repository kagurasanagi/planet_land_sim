// 気候の計算。planet/climate.py のカーネルと同じ（k_smooth は k_air_smooth）
#include "common.hlsli"

static const float R_M = 6371000.0;
#define MOIST float kd; float eddy; float jet; float low; float rate; float crit; float front; float sub; float sub_lo; float sub_hi; \
    float oro; float evap; float storm; float turn; float wet; float life; float side; float gust; float bake; float dry;      // climate.h の Moist

float3x3 outer(float3 a, float3 b) { return float3x3(a.x * b, a.y * b, a.z * b); }
float3x3 inverse(float3x3 m) {
    float3x3 r = float3x3(cross(m[1], m[2]), cross(m[2], m[0]), cross(m[0], m[1]));
    return transpose(r) / dot(m[0], r[0]);
}
// 勾配（単位球の1ラジアンあたり、接平面のベクトル）。最小二乗なので、格子がゆがんだ所でも模様が出ない
#define GRAD(name, p) float3 name(int c) { \
    float3 x = pos[c], g = 0, e = pos[nb[c * 6]] - x; \
    float l2 = dot(e, e); \
    float3x3 m = outer(x, x); \
    for (int k = 0; k < 6; k++) { \
        int q = nb[c * 6 + k]; \
        if (q < 0) continue; \
        float3 d = pos[q] - x; \
        d = d - x * dot(d, x); \
        m += outer(d, d) / l2; \
        g += d * ((p[q] - p[c]) / l2); \
    } \
    return mul(inverse(m), g); \
}
float qsat(float t) { return 0.622 * 6.112 * exp(17.67 * t / (t + 243.5)) / 1000.0; }        // 飽和比湿 kg/kg（t は℃）

#ifdef k_ebm
BUF(int, nb, 0); BUF(float, cond, 1); BUF(float, adv, 2); BUF(int, ocean, 3); BUF(float, z, 4); BUF(float, sl, 5); BUF(float, q, 6); BUF(float, qf, 7); BUF(float, t0, 8); BUF(float, t1, 9);
PARAMS(float a0; float b0; float dt;)
// sl: 緯度の正弦。GPU ごとの sin の違いが出ないように、CPU で計算して渡す
KERNEL {
    TID(c);
    float t = t0[c], s = sl[c], ab = 0.295 + 0.08 * (1.5 * s * s - 0.5), cap = 2.1e8;
    if (ocean[c] != 0) {
        float ice = clamp((-1.0 - t) / 5.0, 0.0, 1.0);
        ab = ab - 0.02 + ice * (0.52 - ab);
        cap = 2.1e8 + ice * (4.0e7 - 2.1e8);
    } else {
        float ts = t - 0.006 * z[c];                                    // 雪は、その標高での気温で決まる
        float snow = clamp((-1.0 - ts) / 10.0, 0.0, 1.0);
        ab = ab - 0.02 + snow * (0.54 - ab);
        ab = ab + 0.16 * clamp((-18.0 - ts) / 12.0, 0.0, 1.0);          // 年中凍った雪原
        cap = 0.9e7;                                                    // climate.cpp の CAP_LAND
    }
    float f = q[c] * (1.0 - ab) - a0 - b0 * t + qf[c];
    for (int k = 0; k < 6; k++) {
        int n = nb[c * 6 + k];
        if (n >= 0) f += (cond[c * 6 + k] + adv[c * 6 + k]) * (t0[n] - t);      // adv: 流れ込む海流と風（風上差分）
    }
    t1[c] = t + dt * f / cap;
}
#endif

#ifdef k_air_smooth
BUF(int, nb, 0); BUF(float, w, 1); BUF(float, a, 2); BUF(float, b, 3);
PARAMS()
// 拡散の式でならす。重みにマスの形を入れてあるので、格子のゆがみが模様にならない
KERNEL {
    TID(c);
    float s = a[c];
    for (int k = 0; k < 6; k++) {
        int q = nb[c * 6 + k];
        if (q >= 0) s += w[c * 6 + k] * (a[q] - a[c]);
    }
    b[c] = s;
}
#endif

#ifdef k_wind
BUF(float3, pos, 0); BUF(int, nb, 1); BUF(float, p, 2); BUF(int, ocean, 3); BUF(float3, u, 4);
PARAMS()
GRAD(grad, p)
KERNEL {
    TID(c);
    float3 x = pos[c], g = grad(c) * (-100.0 / 1.2 / R_M);
    float f = 1.458e-4 * x.z, e = ocean[c] != 0 ? 2.2e-5 : 3.6e-5;
    u[c] = (g * (0.5 * e) - cross(x, g) * f) / (e * e + f * f);         // 0.5: 収束は地表近くの層だけで起こる
}
#endif

#ifdef k_steer
BUF(float, lat, 0); BUF(float3, pos, 1); BUF(float3, u, 2); BUF(float3, um, 3);
PARAMS(MOIST float itcz;)
// 水蒸気を運ぶ風。地表の風に、中緯度の上空の西風を足す
KERNEL {
    TID(c);
    float y = (abs(lat[c] - 0.35 * itcz) - 0.82) / 0.36;
    float3 e = cross(float3(0, 0, 1), pos[c]) + float3(1.0e-9, 0, 0);
    um[c] = u[c] * low + e / length(e) * (jet * exp(-y * y));
}
#endif

#ifdef k_storm
BUF(float3, pos, 0); BUF(int, nb, 1); BUF(float, t, 2); BUF(float, st, 3);
PARAMS(MOIST)
GRAD(grad, t)
// 温帯低気圧の強さ。極へ向かって冷える傾きと自転の効き（緯度）に比例して発達する（Eady の成長率の形）。
// 西が冷たく東が暖かい所（冬の大陸の東岸）では強まり、その逆（西岸）では弱まる
KERNEL {
    TID(c);
    float3 x = pos[c], up = float3(0, 0, 1), tiny = float3(1.0e-9, 0, 0);
    float3 pole = normalize(up - x * x.z + tiny) * (x.z < 0.0 ? -1.0 : 1.0), west = normalize(cross(x, up) + tiny);
    float g = max(-dot(grad(c), pole + west * side), 0.0) / (R_M * 1.0e-6);       // K/1000km
    st[c] = min(g / storm, 2.0) * min(abs(x.z) / 0.6, 1.0);
}
#endif

#ifdef k_edge
BUF(float3, pos, 0); BUF(int, nb, 1); BUF(float, wid, 2); BUF(float, area, 3); BUF(float3, um, 4); BUF(float, z, 5); BUF(float, st, 6);
BUF(float, inflow, 7); BUF(float, dif, 8); BUF(float, leave, 9); BUF(float, div, 10); BUF(float, lift, 11);
PARAMS(MOIST)
GRAD(grad, z)
// マスの境を通る風の量（1/秒）。leave は出ていく分、lift は斜面を上がる速さ m/s
KERNEL {
    TID(c);
    float3 x = pos[c];
    float o = 0.0, dv = 0.0, spread = kd * (1.0 + eddy * st[c]);
    int k;
    for (k = 0; k < 6; k++) {
        int i = c * 6 + k, q = nb[i];
        inflow[i] = 0.0;
        dif[i] = 0.0;
        if (q < 0) continue;
        float3 d = pos[q] - x;
        float l = length(d), v = dot((um[c] + um[q]) * 0.5, d / l);
        float block = clamp(1.0 - (max(z[q], z[c]) - 1500.0) / 6000.0, 0.3, 1.0);           // 高い山脈は低い層の水蒸気を通しにくい
        float g = v * wid[i] / area[c] / R_M * block;
        dv += v * wid[i] / area[c] / R_M;
        if (g > 0.0) o += g;
        else inflow[i] = -g;
        dif[i] = spread * wid[i] / l / area[c] / (R_M * R_M) * block;
    }
    // 格子がゆがんだ所では、マスの境で数えた発散 dv に偽の模様が出る。最小二乗で求めた値 tr との差を打ち消す
    float3 e = pos[nb[c * 6]] - x;
    float l2 = dot(e, e);
    float3x3 m = outer(x, x), a = 0;
    for (k = 0; k < 6; k++) {
        int q = nb[c * 6 + k];
        if (q < 0) continue;
        float3 d = pos[q] - x;
        d = d - x * dot(d, x);
        m += outer(d, d) / l2;
        a += outer(um[q] - um[c], d) / l2;
    }
    a = mul(a, inverse(m));
    float tr = (a[0][0] + a[1][1] + a[2][2]) / R_M;
    leave[c] = o + (tr - dv);
    div[c] = tr;
    lift[c] = max(dot(um[c], grad(c) / R_M), 0.0);
}
#endif

#ifdef k_moist
BUF(int, nb, 0); BUF(float, inflow, 1); BUF(float, dif, 2); BUF(float, leave, 3); BUF(float, div, 4); BUF(float, lift, 5); BUF(float, ts, 6); BUF(float3, us, 7); BUF(int, ocean, 8);
BUF(float, w0, 9); BUF(float, w1, 10); BUF(float, soil, 11); BUF(float, pr, 12); BUF(float3, pos, 13); BUF(float, st, 14);
PARAMS(MOIST float dt; float acc;)
// 水蒸気の柱 W（mm）。P, E は mm/秒
KERNEL {
    TID(c);
    float w = w0[c], q = qsat(ts[c]), ws = q * 1.2 * 2300.0, rr = min(w / ws, 1.1);
    float e = evap * 1.2 * 1.25e-3 * (length(us[c]) + 2.6 + gust * st[c]) * q * (0.36 - 0.24 * rr);     // 地表近くの湿度は、柱が乾いていても65%ほどある
    e = min(e, 6.5 / 86400.0);                                          // 蒸発に使える熱の上限
    if (ocean[c] == 0) {
        e = e * clamp(soil[c], 0.0, 1.0) * wet;
        ws = qsat(ts[c] + bake * (1.0 - soil[c]) * clamp(ts[c] / 20.0, 0.0, 1.0)) * 1.2 * 2300.0;       // 乾いた土は蒸発で冷えないので、空気が暖まって雨になりにくくなる
    } else if (ts[c] < -2.0) e = e * 0.25;                              // 海氷
    float r = min(w / ws, 1.5);
    // 下降する空気では雨が減る。極へ向かう風（亜熱帯高気圧の西側）は暖かい空気を運んで上昇し、赤道へ向かう風（東側）は下降する
    float3 x = pos[c];
    float s = x.z;
    float up = dot(us[c], float3(0, 0, 1) - x * s) / max(sqrt(1.0 - s * s), 0.05) * clamp(s / 0.35, -1.0, 1.0);
    float sink = clamp(1.0 - div[c] / sub + up / turn, sub_lo, sub_hi);
    float p = ((exp(rate * (r - crit)) - exp(-rate * crit)) * sink + front * w * r * st[c] * (dry + (1.0 - dry) * sink)) / 86400.0;
    p += min(oro * 1.2 * q * lift[c] * r * r, 8.0 / 86400.0);
    p = min(p, w / (life * 86400.0));
    float f = e - p - leave[c] * w;
    for (int k = 0; k < 6; k++) {
        int n = nb[c * 6 + k];
        if (n >= 0) f += inflow[c * 6 + k] * w0[n] + dif[c * 6 + k] * (w0[n] - w);
    }
    w1[c] = max(w + dt * f, 0.0);
    pr[c] = pr[c] + acc * p;
    if (ocean[c] == 0) soil[c] = clamp(soil[c] + dt * (p - e) / 150.0, 0.0, 1.0);                       // 土壌の水分: 雨と蒸発の差でゆっくり変わる
}
#endif
