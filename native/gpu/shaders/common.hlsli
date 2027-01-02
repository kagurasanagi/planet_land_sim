// 計算シェーダーの共通部分。1つの計算は「#ifdef 名前 … #endif」の中に書き、配列は渡す順に BUF(型, 名前, 番号) で受け取る
#define BUF(type, name, slot) RWStructuredBuffer<type> name : register(u##slot)
#define PARAMS(list) cbuffer Params : register(b0) { uint N; list }
#define KERNEL [numthreads(64, 1, 1)] void main(uint3 id : SV_DispatchThreadID)
// 点の番号。1列に並べられる数には上限があるので、多いときは2列目から先に続ける（gpu.cpp の ROW）
#define TID(i) int i = (int)(id.x + id.y * (65535u * 64u)); if ((uint)i >= N) return

// ---- 64ビットの足しこみ ----
// 64ビットの小数と、64ビットの整数の InterlockedAdd は、使えない GPU が多いので使わない。小数は決まった倍率の整数にして、この形で足す。
// 配列は BUF(uint2, 名前, 番号)（x が下の32ビット）で受け取る。CPU の側からは int64_t の配列に見える。足しこみの途中の値は、読んではいけない
#define ADD64(a, i, v) { uint2 v_ = split64(v); uint old_; InterlockedAdd((a)[i].x, v_.x, old_); InterlockedAdd((a)[i].y, v_.y + (old_ + v_.x < old_ ? 1u : 0u)); }
uint2 split64(int64_t v) { return uint2((uint)((uint64_t)v & 0xffffffffull), (uint)((uint64_t)v >> 32)); }
// 64ビットの整数を小数にする。(float)v と書くと、DXC は先に32ビットの整数に縮めてしまい、2^31 を超える値がこわれる
float real64(int64_t v) {
    uint64_t m = (uint64_t)(v < 0 ? -v : v);
    float r = (float)(uint)(m >> 32) * 4294967296.0 + (float)(uint)(m & 0xffffffffull);
    return v < 0 ? -r : r;
}
int64_t join64(uint2 v) { return (int64_t)((uint64_t)v.y << 32 | (uint64_t)v.x); }
// 64ビットの整数と、0以上1以下の小数の積（小数は 2^-31 刻み）。値が約 2^63 まで、あふれない
int64_t part64(int64_t a, float w) {
    uint64_t m = (uint64_t)(a < 0 ? -a : a), k = (uint64_t)(saturate(w) * 2147483648.0);
    uint64_t r = (m >> 32) * k * 2 + (((m & 0xffffffffull) * k) >> 31);
    return a < 0 ? -(int64_t)r : (int64_t)r;
}
