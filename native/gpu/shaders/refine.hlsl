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
