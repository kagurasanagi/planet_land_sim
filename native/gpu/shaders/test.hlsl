// 試験（native/test/test_mesh.cpp）だけで使う計算
#include "common.hlsli"

#ifdef k_test_sum
BUF(int, a, 0); BUF(uint2, sum, 1);
PARAMS(float k;)
KERNEL {
    TID(i);
    ADD64(sum, i % 4, (int64_t)a[i] * (int64_t)k);
}
#endif
