// 植生と湿地。planet/world.py のカーネルと同じ
#include "common.hlsli"

#ifdef k_month
BUF(float, a, 0); BUF(float, all, 1);
PARAMS(int m;)
// 1か月分の値を、月 × マスの配列に入れる
KERNEL { TID(c); all[m * N + c] = a[c]; }
#endif

#ifdef k_biome
BUF(float, tsl, 0); BUF(float, pr, 1); BUF(float, z, 2); BUF(float, zref, 3); BUF(int, base, 4); BUF(float, ice, 5); BUF(float3, pos, 6); BUF(float, pft, 7); BUF(float2, decl, 8);
BUF(int, combo, 9); BUF(int, biome, 10); BUF(float, bio, 11); BUF(float, runoff, 12);
PARAMS(int all; int from; int combos;)
// Abramowitz & Stegun 4.4.46（誤差は 2e-8）。acos の精度は GPU ごとに違い、植生の境目が動くので、自分で計算する
float arc(float x) {
    float a = abs(x);
    float r = sqrt(1.0 - a) * (1.5707963050 + a * (-0.2145988016 + a * (0.0889789874 + a * (-0.0501743046 + a * (0.0308918810 + a * (-0.0170881256 + a * (0.0066700901 - a * 0.0012624911)))))));
    return x < 0.0 ? 3.14159265 - r : r;
}
// マスは少しずつ送る（from から）。tsl, pr: 月 × マス。decl: 日ごとの、太陽の赤緯の正弦と余弦。
// bio: 0 年平均気温 1 年降水量mm 2 最寒月 3 最暖月 4 gdd5 5 gdd0 6 AET/PET 7 NPP 8 PET mm 9 雪の日数
KERNEL {
    TID(t0);
    int c = t0 + from;
    runoff[c] = 0.0;
    if (base[c] != 0) {
        biome[c] = 0;
        return;
    }
    float sl = pos[c].z, cl = sqrt(max(1.0 - sl * sl, 1.0e-8));
    float oro = clamp(1.0 + (z[c] - zref[c]) / 2500.0, 0.6, 1.7);              // 山はまわりより雨が多く、谷は少ない
    float tc = 1.0e9, tw = -1.0e9, tm = 0.0, pm = 0.0, w = 75.0, snow = 0.0, g0 = 0.0, g5 = 0.0, aet = 0.0, pet = 0.0, ro = 0.0, sd = 0.0, lap = 6.0 * z[c] / 1000.0;      // 6.0: ice.h の LAPSE
    float ts[12], ps[12];
    int m;
    for (m = 0; m < 12; m++) ts[m] = tsl[m * all + c], ps[m] = pr[m * all + c];
    for (int day = 0; day < 730; day++) {
        float x = (float(day % 365) + 0.5) / 365.0 * 12.0 - 0.5;
        if (x < 0.0) x += 12.0;
        int i = int(x) % 12, j = (i + 1) % 12;
        float f = x - floor(x), t = ts[i] * (1.0 - f) + ts[j] * f - lap, p = (ps[i] * (1.0 - f) + ps[j] * f) * oro;
        float sd1 = decl[day % 365].x, cd1 = decl[day % 365].y, ch = clamp(-sl * sd1 / (cl * cd1), -1.0, 1.0), ho = arc(ch);
        float q0 = 1361.0 / 3.14159265 * (ho * sl * sd1 + cl * cd1 * sqrt(max(1.0 - ch * ch, 0.0)));       // 1日平均の日射 W/m2
        float ni = 0.18 + 0.62 * exp(-p / 6.0);                                                            // 日照率（雨から推定）
        float dl = ho / 3.14159265;                                                                         // 昼の割合
        float rn = 0.83 * (0.25 + 0.5 * ni) * q0 - (0.2 + 0.8 * ni) * (107.0 - t) * max(dl, 0.25);
        float s = 2.503e6 * exp(17.269 * t / (237.3 + t)) / ((237.3 + t) * (237.3 + t));
        float e = max(rn, 0.0) * s / (s + 66.0) * 86400.0 / 2.45e6;                                         // 可能蒸発散 mm/日
        float rain = p;
        if (t < 0.0) {
            snow += p;
            rain = 0.0;
        } else if (snow > 0.0) {
            float ml = min(snow, 3.0 * t);
            snow -= ml;
            rain += ml;
        }
        float a = min(e, w / 150.0 * 1.0 * 24.0 * max(dl, 0.05));
        w = w + rain - a;
        float over = max(w - 150.0, 0.0);
        w = clamp(w - over, 0.0, 150.0);
        if (day >= 365) {
            tm += t / 365.0, pm += p, g0 += max(t, 0.0), g5 += max(t - 5.0, 0.0), aet += a, pet += e, ro += over;
            if (snow > 10.0) sd += 1.0;
        }
    }
    for (m = 0; m < 12; m++) tc = min(tc, ts[m] - lap), tw = max(tw, ts[m] - lap);
    float al = pet > 1.0 ? aet / max(pet, 1.0) : 1.0;
    float npp = min(3000.0 / (1.0 + exp(1.315 - 0.119 * tm)), 3000.0 * (1.0 - exp(-0.000664 * pm)));
    float v[10] = {tm, pm, tc, tw, g5, g0, al, npp * clamp(al / 0.5, 0.0, 1.0), pet, sd};
    for (m = 0; m < 10; m++) bio[m * all + c] = v[m];
    runoff[c] = ro + (snow > 400.0 ? 0.3 * pm : 0.0);
    if (ice[c] > 20.0) {
        biome[c] = 18;
        bio[7 * all + c] = 0.0;
        runoff[c] = 0.5 * pm;
        return;
    }
    int best = 99, bits = 0, r = 17, k;
    for (k = 0; k < 14; k++) {
        int o = k * 8;
        if (!(tc >= pft[o] && tc < pft[o + 1] && g0 >= pft[o + 2] && g5 >= pft[o + 3] && tw >= pft[o + 4] && al >= pft[o + 5] && al < pft[o + 6])) continue;
        int dom = int(pft[o + 7]);
        if (dom < best) best = dom, bits = 0;
        if (dom == best) bits |= 1 << k;
    }
    for (k = 0; k < combos; k++)
        if (combo[k * 3] == best && combo[k * 3 + 1] == bits) r = combo[k * 3 + 2];
    biome[c] = r;
}
#endif

#ifdef k_wet
BUF(float, z, 0); BUF(float, q, 1); BUF(float3, pos, 2); BUF(int, nb, 3); BUF(float, wid, 4); BUF(float, wet, 5);
PARAMS()
// 地形の湿りやすさ ln(幅あたりの流量 / 傾き)（Beven & Kirkby 1979）
KERNEL {
    TID(c);
    const float R_M = 6371000.0;
    float s = 0.0, n = 0.0;
    for (int k = 0; k < 6; k++) {
        int j = nb[c * 6 + k];
        if (j < 0) continue;
        s += abs(z[j] - z[c]) / (length(pos[j] - pos[c]) * R_M);
        n += 1.0;
    }
    wet[c] = log(max(q[c], 1.0e-3) / (wid[c * 6] * R_M) * 3.156e7 / (s / n + 3.0e-5));
}
#endif
