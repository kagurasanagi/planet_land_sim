// 川と湖の計算。planet/flow.py のカーネルと同じ（k_jump は k_flow_jump。k_saddle は、64ビットの整数の最小値を使わずに、2回に分けて求める）
// 水と土砂の量は、2^20 倍した64ビットの整数で足す。足す順番によらず、毎回同じ答えになる
#include "common.hlsli"

static const float FIX = 1048576.0, R_M = 6371000.0;
static const float TRAP = 0.95;                       // 大きな湖が、入ってきた土砂をためる割合
static const uint NONE = 0xffffffff;
uint2 to_fix(float v) { return split64((int64_t)(v * FIX)); }          // 2のべき乗倍なので、丸めはない
float from_fix(uint2 s) { return real64(join64(s)) / FIX; }

#ifdef k_receiver
BUF(float, z, 0); BUF(int, base, 1); BUF(float3, pos, 2); BUF(int, nb, 3); BUF(int, rec, 4);
PARAMS()
KERNEL {
    TID(c);
    int r = c;
    if (base[c] == 0) {
        float best = 0.0;
        for (int k = 0; k < 6; k++) {
            int q = nb[c * 6 + k];
            if (q < 0) continue;
            float s = (z[c] - z[q]) / length(pos[c] - pos[q]);
            if (s > best) best = s, r = q;
        }
    }
    rec[c] = r;
}
#endif

#ifdef k_flow_jump
BUF(int, a, 0); BUF(int, b, 1); BUF(int, more, 2);
PARAMS(int turn;)
KERNEL {
    TID(c);
    int r = a[a[c]];
    b[c] = r;
    if (r != a[c]) more[turn] = 1;
}
#endif

// 行き止まりの水たまり（根 r）ごとに、まわりの水たまりとの境で一番低い峠の高さ low と、その辺の番号 edge（点 × 6 + 向き。両側から見て同じ番号）
#if defined(k_saddle) || defined(k_saddle_edge)
BUF(float, z, 0); BUF(int, nb, 1); BUF(int, root, 2); BUF(int, base, 3); BUF(uint, low, 4); BUF(uint, edge, 5);
PARAMS()
// 大小の順を保ったまま float を32ビットの整数にする
uint sortable(float x) { int i = asint(x); return i < 0 ? (uint)-i : (uint)i + 0x80000000u; }
#endif
#ifdef k_saddle
KERNEL {
    TID(c);
    int r = root[c];
    if (base[r] != 0) return;
    uint best = NONE;
    for (int k = 0; k < 6; k++) {
        int q = nb[c * 6 + k];
        if (q >= 0 && root[q] != r) best = min(best, sortable(max(z[c], z[q])));
    }
    if (best != NONE) InterlockedMin(low[r], best);
}
#endif
#ifdef k_saddle_edge
KERNEL {
    TID(c);
    int r = root[c];
    if (base[r] != 0) return;
    uint best = NONE;
    for (int k = 0; k < 6; k++) {
        int q = nb[c * 6 + k];
        if (q < 0 || root[q] == r || sortable(max(z[c], z[q])) != low[r]) continue;
        int a = c, s = k;
        if (q < c) {
            a = q;
            for (int j = 0; j < 6; j++)
                if (nb[q * 6 + j] == c) s = j;
        }
        best = min(best, (uint)(a * 6 + s));
    }
    if (best != NONE) InterlockedMin(edge[r], best);
}
#endif

#ifdef k_link
BUF(int, nb, 0); BUF(int, root, 1); BUF(int, base, 2); BUF(uint, edge, 3); BUF(int, saddle, 4); BUF(int, outlet, 5); BUF(int, tag, 6); BUF(int, more, 7);
PARAMS(int left;)
KERNEL {
    TID(r);
    saddle[r] = -1;
    if (root[r] != r || base[r] != 0) return;
    more[left] = 1;
    if (edge[r] == NONE) return;
    int a = (int)(edge[r] / 6), b = nb[edge[r]];
    if (root[a] != r) { int t = a; a = b; b = t; }
    int o = root[b];
    if (base[o] == 0 && edge[o] == edge[r] && o < r) return;           // 互いに指し合うときは片方だけ残す
    saddle[r] = a;
    outlet[r] = b;
    tag[a] = 1;
}
#endif

#ifdef k_tag
BUF(int, tag, 0); BUF(int, jump, 1);
PARAMS()
KERNEL { TID(c); if (tag[c] != 0) tag[jump[c]] = 1; }
#endif

#ifdef k_reverse
BUF(int, tag, 0); BUF(int, rec, 1); BUF(int, out_, 2);
PARAMS()
KERNEL { TID(c); if (tag[c] != 0 && rec[c] != c) out_[rec[c]] = c; }
#endif

#ifdef k_outlet
BUF(int, saddle, 0); BUF(int, outlet, 1); BUF(int, out_, 2);
PARAMS()
KERNEL { TID(r); if (saddle[r] >= 0) out_[saddle[r]] = outlet[r]; }
#endif

#ifdef k_anc0
BUF(int, rec, 0); BUF(int, anc, 1);
PARAMS()
KERNEL { TID(c); anc[c] = rec[c] == c ? -1 : rec[c]; }
#endif

#ifdef k_anc
BUF(int, a, 0); BUF(int, b, 1); BUF(int, more, 2);
PARAMS()
KERNEL {
    TID(c);
    int r = a[c];
    if (r >= 0) {
        r = a[r];
        if (r >= 0) more[0] = 1;
    }
    b[c] = r;
}
#endif

#ifdef k_to_fix
BUF(float, v, 0); BUF(uint2, s, 1);
PARAMS()
KERNEL { TID(c); s[c] = to_fix(v[c]); }
#endif

#ifdef k_from_fix
BUF(uint2, s, 0); BUF(float, v, 1);
PARAMS()
KERNEL { TID(c); v[c] = from_fix(s[c]); }
#endif

#ifdef k_scatter
BUF(uint2, old, 0); BUF(int, anc, 1); BUF(uint2, new_, 2);
PARAMS()
KERNEL { TID(c); if (anc[c] >= 0) ADD64(new_, anc[c], join64(old[c])); }
#endif

#ifdef k_maxup
BUF(float, old, 0); BUF(int, anc, 1); BUF(float, new_, 2);
PARAMS()
KERNEL {
    TID(c);
    float v = old[c];
    if (anc[c] >= 0) v = max(v, old[anc[c]]);
    new_[c] = v;
}
#endif

#ifdef k_affine
BUF(float, a, 0); BUF(float, b, 1); BUF(int, anc, 2); BUF(float, a2, 3); BUF(float, b2, 4);
PARAMS()
KERNEL {
    TID(c);
    int r = anc[c];
    a2[c] = r >= 0 ? a[c] + b[c] * a[r] : a[c];
    b2[c] = r >= 0 ? b[c] * b[r] : b[c];
}
#endif

// 川の高さの式 h_c = (1 - w) z' + w h_r の w。水面より下（窪地）と海では侵食しない（w = 0）。
// E = kq (h_c - h_r) / d、z1 = z' - phi dt E、h_c = z1 - gam E から、w = B kq / (d + B kq)、B = phi dt + gam
#ifdef k_sp_setup
BUF(float, z0, 0); BUF(float, zfill, 1); BUF(int, rec, 2); BUF(int, base, 3); BUF(float3, pos, 4); BUF(float, kq, 5); BUF(float, gam, 6); BUF(float, w, 7);
PARAMS(float phi; float dt;)
KERNEL {
    TID(c);
    int r = rec[c];
    float f = 0.0;
    if (base[c] == 0 && r != c && z0[c] > zfill[r]) {
        float d = length(pos[c] - pos[r]) * R_M, b = (phi * dt + gam[c]) * kq[c];
        f = b / (d + b);
    }
    w[c] = f;
}
#endif

// zp = z' は、土砂が積もったあと、削れる前の標高。part: 湖ごとの、この間に埋まる割合
#ifdef k_sp_rhs
BUF(float, z0, 0); BUF(float, zfill, 1); BUF(float, w, 2); BUF(int, base, 3); BUF(float, qs, 4); BUF(float, ga, 5); BUF(float, area, 6);
BUF(int, lake, 7); BUF(float, part, 8); BUF(float, zp, 9); BUF(float, a, 10); BUF(float, b, 11);
PARAMS(float phi;)
KERNEL {
    TID(c);
    if (base[c] != 0) {
        zp[c] = a[c] = z0[c];
        b[c] = 0.0;
        return;
    }
    if (lake[c] >= 0) {                               // 湖: 入ってきた土砂が、湖の底全体に、深さに比例して積もる
        zp[c] = a[c] = z0[c] + part[lake[c]] * (zfill[c] - z0[c]);
        b[c] = 0.0;
        return;
    }
    float p = z0[c] + (qs[c] > 0.0 ? phi * min(ga[c], 0.95) * qs[c] / area[c] : 0.0);
    zp[c] = p;
    a[c] = (1.0 - w[c]) * p;
    b[c] = w[c];
}
#endif

// 湖の中の行き先。湖の出口（次が湖でないマス）と、湖でないマスでは自分
#ifdef k_lake0
BUF(float, z0, 0); BUF(float, zfill, 1); BUF(int, base, 2); BUF(int, rec, 3); BUF(int, to, 4);
PARAMS()
KERNEL {
    TID(c);
    int r = rec[c];
    to[c] = base[c] == 0 && zfill[c] > z0[c] && base[r] == 0 && zfill[r] > z0[r] ? r : c;
}
#endif

// lake: 湖の番号（出口のマス。湖でなければ -1）。room: 湖ごとの、水面までの体積 km2・m
#ifdef k_lake1
BUF(float, z0, 0); BUF(float, zfill, 1); BUF(int, base, 2); BUF(float, area, 3); BUF(int, to, 4); BUF(int, lake, 5); BUF(uint2, room, 6);
PARAMS()
KERNEL {
    TID(c);
    lake[c] = -1;
    if (base[c] == 0 && zfill[c] > z0[c]) {
        lake[c] = to[c];
        ADD64(room, to[c], join64(to_fix((zfill[c] - z0[c]) * area[c])));
    }
}
#endif

// v: 湖の外で削れた土砂。w: 下流へ渡す割合（湖の出口でだけ 1 より小さい）
#ifdef k_trap0
BUF(int, lake, 0); BUF(float, s, 1); BUF(float, keep, 2); BUF(uint2, v, 3); BUF(float, w, 4);
PARAMS()
KERNEL {
    TID(c);
    v[c] = lake[c] >= 0 ? uint2(0, 0) : to_fix(s[c]);
    w[c] = lake[c] == c ? 1.0 - keep[c] : 1.0;
}
#endif

#ifdef k_trap
BUF(uint2, old, 0); BUF(float, w, 1); BUF(int, anc, 2); BUF(uint2, new_, 3); BUF(float, w2, 4);
PARAMS()
KERNEL {
    TID(c);
    int r = anc[c];
    w2[c] = 0.0;
    if (r >= 0) {
        ADD64(new_, r, part64(join64(old[c]), w[c]));
        w2[c] = w[c] * w[r];
    }
}
#endif

// keep: 湖がためる割合、part: 湖が埋まる割合。水面まで埋まったら、残りは下流へ流れる
#ifdef k_trap1
BUF(int, lake, 0); BUF(uint2, v, 1); BUF(uint2, room, 2); BUF(float, keep, 3); BUF(float, part, 4);
PARAMS(float phi;)
KERNEL {
    TID(c);
    keep[c] = part[c] = 0.0;
    if (lake[c] == c) {
        float q = max(real64(join64(v[c])) * phi, 1.0), d = max(real64(join64(room[c])), 1.0);
        keep[c] = min(d / q, TRAP);
        part[c] = min(TRAP * q / d, 1.0);
    }
}
#endif

// 川の高さ h（z1 に入っている）を、マスの平均の標高に直す
#ifdef k_sp_mean
BUF(float, zp, 0); BUF(float, gam, 1); BUF(float, z1, 2);
PARAMS(float phi; float dt;)
KERNEL { TID(c); z1[c] = zp[c] - (zp[c] - z1[c]) * phi * dt / (phi * dt + gam[c]); }
#endif

#ifdef k_supply
BUF(float, z0, 0); BUF(float, z1, 1); BUF(float, area, 2); BUF(int, base, 3); BUF(float, s, 4);
PARAMS(float phi;)
KERNEL { TID(c); s[c] = base[c] == 0 ? (z0[c] - z1[c]) / phi * area[c] : 0.0; }
#endif
