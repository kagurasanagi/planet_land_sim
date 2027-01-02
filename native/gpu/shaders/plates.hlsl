// プレートの計算のうち、粒子を動かすもの。planet/tectonics.py のカーネルと同じ（k_spread は k_claim）
#include "common.hlsli"

static const int NP = 64, KB = 6, NEW_LAND = 255;
static const float FX = 16777216.0;

#define PARTS \
    BUF(float3, p_pos, 0); BUF(int, p_cell, 1); BUF(int, p_plate, 2); BUF(int, p_kind, 3); BUF(float, p_hc, 4); BUF(float, p_sed, 5); \
    BUF(float, p_age, 6); BUF(float, p_orog, 7); BUF(float, p_orogt, 8); BUF(float, p_hard, 9); BUF(float3, p_fdir, 10); BUF(int, p_prov, 11);
PARTS

// 長さが0なら0を返す normalize
float3 unit(float3 v) { float l = length(v); return l > 0 ? v / l : float3(0, 0, 0); }

// プレートごとに回し、そのあと全体を極移動の分だけ回す。sin と cos の精度は GPU ごとに違うので、回転（四元数）は CPU で求めて渡す
#ifdef k_move
BUF(float4, turn, 12); BUF(float3, pos, 13); BUF(int, nb, 14);
PARAMS(float dt; float m00; float m01; float m02; float m10; float m11; float m12; float m20; float m21; float m22;)
#include "mesh.hlsli"
float3 rotate(float4 q, float3 x) { return x * (2.0 * q.w * q.w - 1.0) + cross(q.xyz, x) * q.w * 2.0 + q.xyz * dot(q.xyz, x) * 2.0; }

KERNEL {
    TID(i);
    int q = p_plate[i];
    if (q < 0) return;
    float3 x = unit(rotate(turn[q], p_pos[i])), f = rotate(turn[q], p_fdir[i]);
    float3 a = float3(m00, m01, m02), b = float3(m10, m11, m12), c = float3(m20, m21, m22);
    x = unit(float3(dot(a, x), dot(b, x), dot(c, x)));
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

// 一番近い粒子。周りにいなければ -1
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

// lose[i] = 自分を負かした粒子の番号+1
#ifdef k_overlap
BUF(int, nb, 12); BUF(int, cnt, 13); BUF(int, bucket, 14); BUF(int, pol, 15); BUF(int, lose, 16);
PARAMS(float rov;)
bool beats(int j, int i) {                           // 重なったとき j が上に残るなら true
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
            if ((d < best || (d == best && j < r)) && beats(j, i)) { best = d; r = j; }      // 同じ距離なら番号で決める（一覧の並び順は毎回変わる）
        }
    }
    lose[i] = r + 1;
}
#endif

#ifdef k_remove
BUF(int, lose, 12); BUF(uint2, coll, 13); BUF(uint2, accr, 14); BUF(int, loss, 15); BUF(uint2, lostv, 16); BUF(uint2, slab, 17);
PARAMS(float keep; float sink;)
KERNEL {
    TID(i);
    if (lose[i] == 0) return;
    int j = lose[i] - 1, c = p_cell[i];
    InterlockedAdd(loss[p_plate[i] * NP + p_plate[j]], 1);
    if (p_kind[i] == 1) {
        if (p_kind[j] == 1) ADD64(coll, c, (int64_t)(FX * ((1.0 - sink) * p_hc[i] + p_sed[i])))       // 大陸どうし: 一部は沈み、残りは相手を厚くする
        else ADD64(accr, c, (int64_t)(FX * p_hc[i]))                                                  // 起こらない（海洋は大陸に負ける）
    } else {
        // 沈み込む堆積物の一部と、厚い海台・島弧は上側に付け加わる
        float v = keep * p_sed[i] + 0.6 * max(p_hc[i] - 9.0, 0.0);
        ADD64(accr, c, (int64_t)(FX * v))
        ADD64(lostv, 0, (int64_t)(FX * (1.0 - keep) * p_sed[i]))
        ADD64(slab, c, (int64_t)(FX * sqrt(clamp(p_age[i], 0.0, 80.0))))                              // 冷えて重くなった分
    }
}
#endif

// 粒子のないマスに、隣が見つけた粒子を伝える。まだ残っていれば、left[turn] を1にする
#ifdef k_claim
BUF(float3, pos, 12); BUF(int, nb, 13); BUF(int, a, 14); BUF(int, b, 15); BUF(float, dist, 16); BUF(int, left, 17);
PARAMS(int turn;)
KERNEL {
    TID(c);
    b[c] = a[c];
    if (a[c] >= 0) return;
    float best = 1.0e9;
    int r = -1;
    for (int k = 0; k < 6; k++) {
        int q = nb[c * 6 + k];
        if (q < 0 || a[q] < 0) continue;
        float d = length(p_pos[a[q]] - pos[c]);
        if (d < best || (d == best && a[q] < r)) { best = d; r = a[q]; }
    }
    b[c] = r;
    dist[c] = best;
    if (r < 0) left[turn] = 1;
}
#endif

#ifdef k_kill
BUF(int, lose, 12);
PARAMS()
KERNEL { TID(i); if (lose[i] != 0) p_plate[i] = -1; }
#endif

#ifdef k_dead
BUF(int, f, 12);
PARAMS()
KERNEL { TID(i); f[i] = p_plate[i] < 0 ? 1 : 0; }
#endif

// すき間に新しい粒子を置く。大陸地殻は無から増やさない。
//   離れる境界: 新しい海洋地殻（割れ始めた大陸なら、両側から引き伸ばされた薄い地殻）
//   近づく境界: 削られた大陸の縁なら、海のプレートが入ってくる。大陸どうしなら、じきに閉じるので埋めない
//   プレートの内側: 隣と同じ地殻。大陸なら、同じ体積をまわりから減らす
// 書き込み先は空き粒子だけなので、読み出しとは重ならない
#ifdef k_create
BUF(float3, pos, 12); BUF(int, nb, 13); BUF(int, own, 14); BUF(float3, w, 15); BUF(int, gap, 16); BUF(int, slot, 17); BUF(int, free_, 18); BUF(uint2, thin, 19);
PARAMS(float dt; float breakup;)
KERNEL {
    TID(c);
    if (gap[c] == 0) return;
    float3 x = pos[c];
    int o = own[c], a = p_plate[o], b = -1, ob = -1, sea = -1;
    for (int k = 0; k < 6; k++) {                    // 2つ先まで見て、別のプレート（と、そのうち海のもの）があるか調べる
        int q = nb[c * 6 + k];
        if (q < 0) continue;
        int i = own[q];
        if (b < 0 && p_plate[i] != a) { b = p_plate[i]; ob = i; }
        if (sea < 0 && p_plate[i] != a && p_kind[i] == 0) sea = i;
        for (int m = 0; m < 6; m++) {
            int r = nb[q * 6 + m];
            if (r < 0) continue;
            int j = own[r];
            if (p_plate[j] == a) continue;
            if (b < 0) { b = p_plate[j]; ob = j; }
            if (sea < 0 && p_kind[j] == 0) sea = j;
        }
    }
    int s = free_[slot[c]];
    bool ridge = false;
    float3 fd = p_fdir[o];
    if (b >= 0) {
        float3 v = cross(w[a] - w[b], x), d = p_pos[o] - p_pos[ob], n = d - x * dot(d, x);
        if (dot(v, n) > 0.0) {
            ridge = true;
            fd = unit(cross(n, x) + float3(1.0e-9, 0, 0));
        } else if (p_kind[o] == 1) {
            if (sea < 0) return;
            o = sea;
            a = p_plate[o];
            fd = p_fdir[o];
        }
    }
    p_pos[s] = x;
    p_cell[s] = c;
    p_plate[s] = a;
    p_fdir[s] = fd;
    p_orogt[s] = p_orogt[o];
    p_orog[s] = 0.0;
    p_sed[s] = 0.0;
    if (ridge && p_kind[o] == 1 && p_kind[ob] == 1 && p_hc[o] > breakup && p_hc[ob] > breakup) {
        // 裂け始めた大陸: すき間も大陸のまま。その分の地殻は、両側の広い幅が引き伸ばされて薄くなって出す
        float h = 0.5 * (p_hc[o] + p_hc[ob]);
        p_hard[s] = p_hard[o];
        p_kind[s] = 1;
        p_prov[s] = p_prov[o];
        p_hc[s] = h;
        p_age[s] = 0.0;
        ADD64(thin, p_cell[o], (int64_t)(FX * h * 0.5))
        ADD64(thin, p_cell[ob], (int64_t)(FX * h * 0.5))
    } else if (ridge) {
        p_hard[s] = 1.0;
        p_kind[s] = 0;
        p_prov[s] = 0;
        p_hc[s] = 7.0;
        p_age[s] = 0.5 * dt;
    } else {
        p_hard[s] = p_hard[o];
        p_kind[s] = p_kind[o];
        p_prov[s] = p_prov[o];
        p_hc[s] = p_hc[o];
        p_age[s] = p_age[o];
        if (p_kind[o] == 1) ADD64(thin, p_cell[o], (int64_t)(FX * p_hc[o]))
    }
}
#endif

#ifdef k_sample
BUF(int, own, 12); BUF(int, plate, 13); BUF(int, kind, 14); BUF(float, hc, 15); BUF(float, sed, 16); BUF(float, age, 17); BUF(float, hard, 18); BUF(float, orog, 19); BUF(int, prov, 20);
PARAMS()
KERNEL {
    TID(c);
    int i = own[c];
    prov[c] = p_prov[i];
    plate[c] = p_plate[i];
    kind[c] = p_kind[i];
    hc[c] = p_hc[i];
    sed[c] = p_sed[i];
    age[c] = p_age[i];
    hard[c] = p_hard[i];
    orog[c] = p_orog[i];
}
#endif

#ifdef k_apply
BUF(float, dh, 12); BUF(float, er, 13); BUF(int, btype, 14); BUF(float3, nrm, 15); BUF(uint2, left, 16);
PARAMS(float dt;)
KERNEL {
    TID(i);
    if (p_plate[i] < 0) return;
    int c = p_cell[i];
    float d = dh[c], h = max(p_hc[i] + d - er[c], 4.0);
    p_hc[i] = h;
    if (p_kind[i] == 1 && er[c] > 0.0 && h < 13.0) {                     // 削り尽くされた大陸の縁はなくなり（海溝が後退する）、残りは内側に付く
        ADD64(left, c, (int64_t)(FX * (h + p_sed[i])))
        p_plate[i] = -1;
        return;
    }
    float r = d / dt;
    p_orog[i] = p_orog[i] + (r - p_orog[i]) * min(dt / 12.0, 1.0);
    if (r > 0.05) p_orogt[i] = 0.0;
    if (p_kind[i] == 1 && btype[c] > 0 && dot(nrm[c], nrm[c]) > 0.5) {
        float3 g = cross(nrm[c], p_pos[i]);
        if (dot(g, p_fdir[i]) < 0.0) g = -g;
        p_fdir[i] = unit(p_fdir[i] * 0.7 + g * 0.3 + float3(1.0e-9, 0, 0));
    }
    if (p_kind[i] == 0 && h > 21.0) {                                    // 厚くなった島弧は大陸地殻になる
        p_kind[i] = 1;
        p_prov[i] = NEW_LAND;
    }
}
#endif

#ifdef k_apply_surface
BUF(float, dsed, 12); BUF(float, dbase, 13);
PARAMS()
KERNEL {
    TID(i);
    if (p_plate[i] < 0) return;
    int c = p_cell[i];
    float s = p_sed[i] + dsed[c], b = dbase[c];
    if (s < 0.0) { b += s; s = 0.0; }
    float h = min(max(p_hc[i] + b, 4.0), 78.0);
    if (s > 12.0) { h += s - 12.0; s = 12.0; }                           // 深く埋まった堆積物は変成して基盤になる
    p_sed[i] = s;
    p_hc[i] = h;
    if (p_kind[i] == 0 && h + s > 24.0) {
        p_kind[i] = 1;
        p_prov[i] = NEW_LAND;
    }
}
#endif

#ifdef k_set_plate
BUF(int, plate, 12);
PARAMS()
KERNEL { TID(i); if (p_plate[i] >= 0) p_plate[i] = plate[p_cell[i]]; }
#endif
