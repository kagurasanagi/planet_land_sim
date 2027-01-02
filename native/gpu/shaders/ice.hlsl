// 氷床。planet/ice.py のカーネルと同じ（k_sum は k_ice_top。時間の幅などは、配列 now の代わりに数で渡す）
#include "common.hlsli"

static const float R_M = 6371000.0, LAPSE = 6.0;      // LAPSE は ice.h と同じ

// 1か月の収支 m（水）。t: 月平均気温、p: その月の降水 m。降雪 - 積算暖度による融解
float month(float t, float p) {
    float x = t / 4.5;                                 // 月平均が0℃近くでも、暑い日には融ける（日々のばらつき σ=4.5℃）
    float warm = max(0.399 * exp(-0.5 * x * x) + x * 0.5 * (1.0 + tanh(1.17 * x)), 0.0);
    return p * clamp((3.0 - t) / 5.0, 0.0, 1.0) - 0.0065 * 30.4 * 4.5 * warm;
}

#ifdef k_massbal
BUF(float, tsl, 0); BUF(float, pr, 1); BUF(float, s, 2); BUF(int, land, 3); BUF(float, b, 4);
PARAMS()
// 年間の収支 m/年（氷）。tsl と pr は 月 × マス、pr は mm/日
KERNEL {
    TID(c);
    float a = 0.0;
    for (uint m = 0; m < 12; m++) a += month(tsl[m * N + c] - LAPSE * max(s[c], 0.0) / 1000.0, pr[m * N + c] * 0.0304);
    b[c] = land[c] != 0 ? a / 0.91 : -20.0;
}
#endif

#ifdef k_massbal_year
BUF(float, t, 0); BUF(float, amp, 1); BUF(float, p, 2); BUF(float, cool, 3); BUF(float, bed, 4); BUF(float, h, 5); BUF(float, b, 6);
PARAMS(float sink; float dt; float most; float r; float less; float sea;)
static const float SEASON[12] = {0.9659258, 0.7071068, 0.2588190, -0.2588190, -0.7071068, -0.9659258, -0.9659258, -0.7071068, -0.2588190, 0.2588190, 0.7071068, 0.9659258};      // cos((月 + 0.5) π / 6)
// 同じ収支を、年平均気温 t（海面）と季節の振れ幅 amp、年降水量 p m から求める。
// r: 寒くなった割合 0〜1、less: そのとき減る雨の割合、sea: 海面。海面より低い所の氷は海へ流れ出す
KERNEL {
    TID(c);
    float wet = (1.0 - less * r) / 12.0, s = max(bed[c] + (1.0 - sink) * h[c], 0.0), a = 0.0;
    for (int m = 0; m < 12; m++) a += month(t[c] - cool[c] * r + amp[c] * SEASON[m] - LAPSE * s / 1000.0, p[c] * wet);
    b[c] = bed[c] > sea ? a / 0.91 : -20.0;
}
#endif

#ifdef k_ice_top
BUF(float, a, 0); BUF(float, b, 1); BUF(float, o, 2);
PARAMS()
KERNEL { TID(c); o[c] = a[c] + b[c]; }
#endif

#ifdef k_sia_d
BUF(float, bed, 0); BUF(float, h, 1); BUF(float3, pos, 2); BUF(int, nb, 3); BUF(float, d, 4); BUF(uint, peak, 5);
PARAMS(float sink; float soft; float slide; float most;)
// 氷の広がりやすさ（変形 H^5 S^2 とすべり H^4 S^2。すべりは Weertman の3乗則）。sink: 重みで地面が沈む割合。most: 上限。
// peak: 上限をかける前の一番大きい値（正の小数は、整数として比べても大小の順が同じ）
KERNEL {
    TID(c);
    float up = 1.0 - sink, s = bed[c] + up * h[c], g2 = 0.0, n = 0.0;
    for (int k = 0; k < 6; k++) {
        int q = nb[c * 6 + k];
        if (q < 0) continue;
        float e = (bed[q] + up * h[q] - s) / (length(pos[q] - pos[c]) * R_M);
        g2 += e * e;
        n += 1.0;
    }
    float hh = h[c], v = (soft * 3.0e-5 * hh + slide) * hh * hh * hh * hh * (2.0 * g2 / n);
    InterlockedMax(peak[0], asuint(v));
    d[c] = min(v, most);
}
#endif

#ifdef k_sia
BUF(float, bed, 0); BUF(float, h, 1); BUF(float, d, 2); BUF(float, b, 3); BUF(float3, pos, 4); BUF(int, nb, 5); BUF(float, wid, 6); BUF(float, area, 7); BUF(float, h1, 8);
PARAMS(float sink; float dt;)
KERNEL {
    TID(c);
    float up = 1.0 - sink, s = bed[c] + up * h[c], f = 0.0;
    for (int k = 0; k < 6; k++) {
        int q = nb[c * 6 + k];
        if (q < 0) continue;
        float sq = bed[q] + up * h[q], dd = sq > s ? d[q] : d[c];       // 上流側の値を使う（氷のない所から流れ出さない）
        dd = 0.5 * (dd + 0.5 * (d[q] + d[c]));
        if ((sq > s && h[q] <= 0.0) || (sq <= s && h[c] <= 0.0)) dd = 0.0;
        f += dd * (sq - s) * wid[c * 6 + k] / length(pos[q] - pos[c]);
    }
    h1[c] = max(h[c] + dt * (f / (area[c] * R_M * R_M) + b[c]), 0.0);
}
#endif
