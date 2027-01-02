// つながった領域の番号付け。planet/label.py のカーネルと同じ（k_jump は k_label_jump）
#include "common.hlsli"

#ifdef k_init
BUF(int, lab, 0);
PARAMS()
KERNEL { TID(c); lab[c] = c; }
#endif

#ifdef k_hook
BUF(int, v, 0); BUF(int, nb, 1); BUF(int, lab, 2); BUF(int, new_, 3); BUF(int, more, 4);
PARAMS(int turn;)
KERNEL {
    TID(c);
    int m = lab[c];
    for (int k = 0; k < 6; k++) {
        int q = nb[c * 6 + k];
        if (q >= 0 && v[q] == v[c]) m = min(m, lab[q]);
    }
    if (m < lab[c]) {
        InterlockedMin(new_[lab[c]], m);
        InterlockedMin(new_[c], m);
        more[turn] = 1;
    }
}
#endif

#ifdef k_label_jump
BUF(int, a, 0); BUF(int, b, 1);
PARAMS()
KERNEL { TID(c); b[c] = a[a[c]]; }
#endif

#ifdef k_count
BUF(int, lab, 0); BUF(int, n, 1);
PARAMS()
KERNEL { TID(c); InterlockedAdd(n[lab[c]], 1); }
#endif

#ifdef k_big
BUF(int, lab, 0); BUF(int, n, 1); BUF(int, v, 2);
PARAMS(int small_;)
KERNEL { TID(c); if (n[lab[c]] < small_) v[c] = 0; }
#endif
