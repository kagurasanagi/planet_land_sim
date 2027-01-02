// 細かい地形の計算。planet/refine.py のカーネルと同じ
#include "common.hlsli"

#ifdef k_up
BUF(int, par, 0); BUF(float, a, 1); BUF(float, b, 2);
PARAMS()
KERNEL { TID(c); b[c] = 0.5 * (a[par[c * 2]] + a[par[c * 2 + 1]]); }
#endif

#ifdef k_down
BUF(int, idx, 0); BUF(int, nb, 1); BUF(float, a, 2); BUF(float, b, 3);
PARAMS()
KERNEL {
    TID(c);
    int i = idx[c];
    float s = a[i];
    for (int k = 0; k < 6; k++) {
        int q = nb[i * 6 + k];
        s += 0.5 * (q >= 0 ? a[max(q, 0)] : a[i]);
    }
    b[c] = s / 4.0;
}
#endif

#ifdef k_smooth
BUF(int, nb, 0); BUF(float, a, 1); BUF(float, b, 2);
PARAMS()
KERNEL {
    TID(c);
    float s = a[c], m = 1.0;
    for (int k = 0; k < 6; k++) {
        int q = nb[c * 6 + k];
        if (q >= 0) s += a[q], m += 1.0;
    }
    b[c] = s / m;
}
#endif

#include "noise.hlsli"

#ifdef k_noise
BUF(float3, pos, 0); BUF(float, out_, 1);
PARAMS(int seed; float freq; int octaves; float gain;)
KERNEL {
    TID(c);
    float s = 0.0, a = 1.0, n = 0.0, f = freq;
    for (int o = 0; o < octaves; o++) {
        s += a * noise3(rand_init(seed, o), pos[c] * f + float3(13.7, 5.1, 9.3) * (float)(o + 1));
        n += a * a;
        a *= gain;
        f *= 2.03;
    }
    out_[c] = s / sqrt(n) * 3.2;
}
#endif

// d の向きにだけならす。くり返すと、向きのそろった細長い模様になる
#ifdef k_along
BUF(float3, pos, 0); BUF(int, nb, 1); BUF(float3, d, 2); BUF(float, a, 3); BUF(float, b, 4);
PARAMS()
KERNEL {
    TID(c);
    float s = a[c], w = 1.0;
    for (int k = 0; k < 6; k++) {
        int q = nb[c * 6 + k];
        if (q < 0) continue;
        float e = dot(normalize(pos[q] - pos[c]), d[c]), h = 1.6 * e * e * e * e;
        s += a[q] * h;
        w += h;
    }
    b[c] = s / w;
}
#endif

// 標高 z に、起伏を加える。fold: しゅう曲や海嶺の向きにそろった模様、n: 不規則な模様（どちらも平均0、標準偏差1。渡すのは割る前の値）
#ifdef k_relief
BUF(float, z, 0); BUF(float, kind, 1); BUF(float, up, 2); BUF(float, orogt, 3); BUF(float, age, 4); BUF(float, fold_, 5); BUF(float, n_, 6);
PARAMS(float amp; float fold_sd; float n_sd;)
KERNEL {
    TID(c);
    float fold = fold_[c] / fold_sd, n = n_[c] / n_sd, h = z[c];
    // 山地: 標高に比例した起伏。平野と浅い海: 数十m
    float relief = clamp(up[c] * 1.0e6 / 60.0, 0.0, 1.0) * 0.6 + exp(-orogt[c] / 60.0) * 0.4;
    float land = clamp((h + 100.0) / 400.0, 0.0, 1.0), top = clamp(h, 0.0, 5000.0);
    float dz = land * relief * (0.16 * top + 60.0) * (0.75 * fold + 0.45 * n) + land * (0.05 * top + 14.0) * n;
    if (kind[c] > 0.5) {
        if (h <= 0.0) dz += (10.0 + 0.03 * min(-h, 2500.0)) * n;
    } else {
        // 海底: 海嶺に平行な丘（若いほど大きい）と海山
        dz += (70.0 + 190.0 * exp(-age[c] / 25.0)) * fold + 60.0 * n;
        if (h < -2500.0) dz += clamp(n - 2.6, 0.0, 1.2) * 1500.0;
    }
    z[c] = h + amp * dz;
}
#endif

// 削れて軽くなった分だけ浮き、積もって重くなった分だけ沈む高さ
#ifdef k_isos
BUF(float, dz, 0); BUF(float, dep, 1); BUF(float, out_, 2);
PARAMS(float rock; float mud;)
KERNEL { TID(c); out_[c] = -rock * dz[c] - mud * dep[c]; }
#endif

#ifdef k_update
BUF(float, z, 0); BUF(float, dz, 1); BUF(float, dep, 2); BUF(float, iso, 3); BUF(float, up, 4); BUF(float, sed, 5);
PARAMS(float dt;)
KERNEL {
    TID(c);
    float d = dz[c] + dep[c];
    z[c] = z[c] + d + iso[c] + up[c] * dt;
    sed[c] = max(sed[c] + d, 0.0);
}
#endif
