// プレートの計算。planet/tectonics.py のカーネルと同じ名前、同じ順の引数
#include "common.hlsli"

static const int NP = 64, KB = 6;
static const float FX = 16777216.0;

#define PARTS \
    BUF(float3, p_pos, 0); BUF(int, p_cell, 1); BUF(int, p_plate, 2); BUF(int, p_kind, 3); BUF(float, p_hc, 4); BUF(float, p_sed, 5); \
    BUF(float, p_age, 6); BUF(float, p_orog, 7); BUF(float, p_orogt, 8); BUF(float, p_hard, 9); BUF(float3, p_fdir, 10); BUF(int, p_prov, 11);
PARTS

#ifdef k_move
BUF(float3, w, 12); BUF(float3, pos, 13); BUF(int, nb, 14);
PARAMS(float dt; float m00; float m01; float m02; float m10; float m11; float m12; float m20; float m21; float m22;)

int nearest_cell(float3 p, int c) {
    float best = dot(p, pos[c]);
    for (int t = 0; t < 4096; t++) {
        int nxt = c;
        for (int k = 0; k < 6; k++) {
            int q = nb[c * 6 + k];
            if (q >= 0) {
                float d = dot(p, pos[q]);
                if (d > best) { best = d; nxt = q; }
            }
        }
        if (nxt == c) break;
        c = nxt;
    }
    return c;
}
float3 rotate(float4 q, float3 x) { return x * (2.0 * q.w * q.w - 1.0) + cross(q.xyz, x) * q.w * 2.0 + q.xyz * dot(q.xyz, x) * 2.0; }

KERNEL {
    TID(i);
    int q = p_plate[i];
    if (q < 0) return;
    float3 om = w[q], x = p_pos[i], f = p_fdir[i];
    float s = length(om);
    if (s > 1.0e-9) {
        float h = 0.5 * s * dt;
        float4 r = float4(om / s * sin(h), cos(h));
        x = normalize(rotate(r, x));
        f = rotate(r, f);
    }
    float3 a = float3(m00, m01, m02), b = float3(m10, m11, m12), c = float3(m20, m21, m22);
    x = normalize(float3(dot(a, x), dot(b, x), dot(c, x)));
    p_pos[i] = x;
    p_fdir[i] = float3(dot(a, f), dot(b, f), dot(c, f));
    p_cell[i] = nearest_cell(x, p_cell[i]);
    p_age[i] += dt;
    p_orogt[i] += dt;
}
#endif

#ifdef k_bucket
BUF(int, cnt, 12); BUF(int, bucket, 13);
PARAMS()
KERNEL {
    TID(i);
    if (p_plate[i] < 0) return;
    int c = p_cell[i], s;
    InterlockedAdd(cnt[c], 1, s);
    if (s < KB) bucket[c * KB + s] = i;
}
#endif

#ifdef k_own
BUF(float3, pos, 12); BUF(int, nb, 13); BUF(int, cnt, 14); BUF(int, bucket, 15); BUF(int, own, 16); BUF(float, dist, 17);
PARAMS()
KERNEL {
    TID(c);
    float best = 1.0e9;
    int b = -1;
    for (int k = 0; k < 7; k++) {
        int q = k < 6 ? nb[c * 6 + k] : c;
        if (q < 0) continue;
        int m = min(cnt[q], KB);
        for (int s = 0; s < m; s++) {
            int i = bucket[q * KB + s];
            float d = length(p_pos[i] - pos[c]);
            if (d < best || (d == best && i < b)) { best = d; b = i; }
        }
    }
    own[c] = b;
    dist[c] = best;
}
#endif

#ifdef k_overlap
BUF(int, nb, 12); BUF(int, cnt, 13); BUF(int, bucket, 14); BUF(int, pol, 15); BUF(int, lose, 16);
PARAMS(float rov;)
bool beats(int j, int i) {
    if (p_kind[i] != p_kind[j]) return p_kind[j] == 1;
    int s = pol[p_plate[i] * NP + p_plate[j]];
    return s != 0 ? s > 0 : p_plate[i] > p_plate[j];
}
KERNEL {
    TID(i);
    lose[i] = 0;
    int a = p_plate[i];
    if (a < 0) return;
    int c = p_cell[i], r = -1;
    float best = rov;
    for (int k = 0; k < 7; k++) {
        int q = k < 6 ? nb[c * 6 + k] : c;
        if (q < 0) continue;
        int m = min(cnt[q], KB);
        for (int s = 0; s < m; s++) {
            int j = bucket[q * KB + s];
            if (p_plate[j] == a) continue;
            float d = length(p_pos[i] - p_pos[j]);
            if ((d < best || (d == best && j < r)) && beats(j, i)) { best = d; r = j; }
        }
    }
    lose[i] = r + 1;
}
#endif

#ifdef k_remove
BUF(int, lose, 12); BUF(int64_t, coll, 13); BUF(int64_t, accr, 14); BUF(int, loss, 15); BUF(int64_t, lostv, 16); BUF(int64_t, slab, 17);
PARAMS(float keep; float sink;)
KERNEL {
    TID(i);
    if (lose[i] == 0) return;
    int j = lose[i] - 1, c = p_cell[i];
    InterlockedAdd(loss[p_plate[i] * NP + p_plate[j]], 1);
    if (p_kind[i] == 1) {
        if (p_kind[j] == 1) InterlockedAdd(coll[c], (int64_t)(FX * ((1.0 - sink) * p_hc[i] + p_sed[i])));
        else InterlockedAdd(accr[c], (int64_t)(FX * p_hc[i]));
    } else {
        float v = keep * p_sed[i] + 0.6 * max(p_hc[i] - 9.0, 0.0);
        InterlockedAdd(accr[c], (int64_t)(FX * v));
        InterlockedAdd(lostv[0], (int64_t)(FX * (1.0 - keep) * p_sed[i]));
        InterlockedAdd(slab[c], (int64_t)(FX * sqrt(clamp(p_age[i], 0.0, 80.0))));
    }
}
#endif
