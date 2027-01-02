// 人の計算。planet/people.py のカーネルと同じ順の引数
#include "common.hlsli"

// 種のマスから、手間の少ない順に広げて番号をぬる1歩
#ifdef k_people_spread
BUF(float, cost, 0); BUF(float, z, 1); BUF(float3, pos, 2); BUF(int, nb, 3); BUF(float, d0, 4); BUF(int, l0, 5); BUF(float, d1, 6); BUF(int, l1, 7);
PARAMS()
KERNEL {
    TID(c);
    float d = d0[c];
    int l = l0[c];
    for (int k = 0; k < 6; k++) {
        int q = nb[c * 6 + k];
        if (q >= 0 && d0[q] < 1.0e8) {
            float up = abs(z[c] - z[q]) / 120.0;
            float t = d0[q] + (0.5 * (cost[c] + cost[q]) + up) * length(pos[c] - pos[q]) * 6371.0;
            if (t < d - 1.0e-3) { d = t; l = l0[q]; }
        }
    }
    d1[c] = d;
    l1[c] = l;
}
#endif

// 国境の形のもとになる、通りにくさのむら
#ifdef k_uneven
#include "noise.hlsli"
BUF(float3, pos, 0); BUF(float, r, 1);
PARAMS(int seed;)
KERNEL {
    TID(c);
    uint s = rand_init(seed);
    float v = 0, a = 1, f = 6371.0 / 400.0;
    for (int i = 0; i < 5; i++) {
        v += a * noise3(s, pos[c] * f + float3((float)i * 7.7, 3.1, 1.7));
        f *= 2.0;
        a *= 0.75;
    }
    r[c] = v;
}
#endif
