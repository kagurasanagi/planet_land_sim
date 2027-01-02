// 格子の計算。planet/mesh.py のカーネルと同じ
#include "common.hlsli"

#ifdef k_locate
BUF(float3, p, 0); BUF(float3, seeds, 1); BUF(int, seed_id, 2); BUF(float3, pos, 3); BUF(int, nb, 4); BUF(int, tri, 5); BUF(float3, wt, 6);
PARAMS(int S; int from;)
#include "mesh.hlsli"
KERNEL {
    TID(i);
    int t = i + from;
    float3 x = p[t];
    int b = 0;
    float bd = -2.0;
    for (int s = 0; s < S; s++) {
        float d = dot(x, seeds[s]);
        if (d > bd) { bd = d; b = s; }
    }
    int c = nearest_cell(x, seed_id[b]), m = nb[c * 6 + 5] < 0 ? 5 : 6;
    tri[t * 3] = tri[t * 3 + 1] = tri[t * 3 + 2] = c;
    wt[t] = float3(1, 0, 0);
    float best = -1.0e9;
    float3 o = pos[c], r = x - o;                    // 桁落ちを避けるため、c からの差で面積を計算する
    for (int k = 0; k < m; k++) {
        int i1 = nb[c * 6 + k], i2 = nb[c * 6 + (k + 1) % m];
        float3 e1 = pos[i1] - o, e2 = pos[i2] - o, nn = cross(e1, e2);
        float den = dot(nn, nn), w1 = dot(cross(r, e2), nn) / den, w2 = dot(cross(e1, r), nn) / den, w0 = 1.0 - w1 - w2, lo = min(w0, min(w1, w2));
        if (lo > best) {
            best = lo;
            tri[t * 3 + 1] = i1, tri[t * 3 + 2] = i2;
            w0 = max(w0, 0.0), w1 = max(w1, 0.0), w2 = max(w2, 0.0);
            wt[t] = float3(w0, w1, w2) / (w0 + w1 + w2);
        }
    }
}
#endif
