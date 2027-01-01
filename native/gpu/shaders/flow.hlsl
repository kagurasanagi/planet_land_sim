// 川と湖の計算。planet/flow.py のカーネルと同じ名前、同じ順の引数
#include "common.hlsli"

#ifdef k_trap
BUF(int64_t, old_, 0); BUF(float, w, 1); BUF(int, anc, 2); BUF(int64_t, new_, 3); BUF(float, w2, 4);
PARAMS()
KERNEL {
    TID(c);
    int r = anc[c];
    w2[c] = 0.0;
    if (r >= 0) {
        InterlockedAdd(new_[r], (int64_t)((double)old_[c] * (double)w[c]));
        w2[c] = w[c] * w[r];
    }
}
#endif
