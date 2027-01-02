// プレートの計算のうち、格子の上のもの。planet/tectonics.py と planet/pipeline.py のカーネルと同じ
#include "common.hlsli"

static const int NP = 64;
static const float FX = 16777216.0, R_KM = 6371.0, SIDES = 1.7320508075688772;
static const float RHO_M = 3300.0, RHO_O = 2950.0, RHO_S = 2400.0, RHO_W = 1030.0;
float3 unit(float3 v) { float l = length(v); return l > 0 ? v / l : float3(0, 0, 0); }
float3 tangent(float3 v, float3 r) { return v - r * dot(v, r); }

#ifdef k_gap
BUF(float, dist, 0); BUF(int, f, 1);
PARAMS(float rnew;)
KERNEL { TID(c); f[c] = dist[c] > rnew ? 1 : 0; }
#endif

// ---- 自分より前にある値の合計。256個ずつの組に分けて、組の合計を求め（up）、上の段の合計から順に足していく（down） ----
#ifdef k_scan_up
BUF(int, a, 0); BUF(int, sum, 1);
PARAMS(int n;)
KERNEL {
    TID(b);
    int s = 0, to = min((b + 1) * 256, n);
    for (int i = b * 256; i < to; i++) s += a[i];
    sum[b] = s;
}
#endif
#ifdef k_scan_down
BUF(int, a, 0); BUF(int, before, 1); BUF(int, o, 2);
PARAMS(int n;)
KERNEL {
    TID(b);
    int s = before[b], to = min((b + 1) * 256, n);
    for (int i = b * 256; i < to; i++) { int v = a[i]; o[i] = s; s += v; }
}
#endif
#ifdef k_list
BUF(int, f, 0); BUF(int, s, 1); BUF(int, o, 2);
PARAMS()
KERNEL { TID(i); if (f[i] != 0) o[s[i]] = i; }
#endif

// 番号の並び at の所に、値を入れる
#ifdef k_put
BUF(int, at, 0); BUF(float, v, 1); BUF(float, o, 2);
PARAMS()
KERNEL { TID(i); o[at[i]] = v[i]; }
#endif

// 境界の種類: 1 沈み込む側 2 上側 3 大陸衝突 4 離れる 5 すれ違い。vn は近づく速さ km/Myr
#ifdef k_boundary
BUF(float3, pos, 0); BUF(int, nb, 1); BUF(int, plate, 2); BUF(int, kind, 3); BUF(float3, w, 4); BUF(int, pol, 5); BUF(int, btype, 6); BUF(float, vn, 7); BUF(float3, nrm, 8);
PARAMS()
KERNEL {
    TID(c);
    int a = plate[c];
    float3 x = pos[c], n = 0;
    float v = 0, m = 0, sub = 0, up = 0, col = 0;
    for (int k = 0; k < 6; k++) {
        int q = nb[c * 6 + k];
        if (q < 0 || plate[q] == a) continue;
        int b = plate[q];
        float3 d = unit(tangent(pos[q] - x, x));
        v += dot(cross(w[a] - w[b], x), d) * R_KM;
        m += 1;
        n += d;
        if (kind[c] == 1 && kind[q] == 1) col += 1;
        else if (kind[c] != kind[q]) {
            if (kind[c] == 0) sub += 1; else up += 1;
        } else {
            int t = pol[a * NP + b];
            if (t > 0 || (t == 0 && a > b)) sub += 1; else up += 1;
        }
    }
    btype[c] = 0;
    vn[c] = 0;
    nrm[c] = 0;
    if (m == 0) return;
    v /= m;
    vn[c] = v;
    nrm[c] = unit(n + float3(1.0e-12, 0, 0));
    btype[c] = v < -4.0 ? 4 : v < 4.0 ? 5 : col >= sub && col >= up ? 3 : sub >= up ? 1 : 2;
}
#endif

// プレートを動かすトルクと、境界のこすれ合い。力の単位は UNIT。t: プレートごとに [トルク3, 広さ, 大陸の広さ]。
// 全部のマスが同じ所に足すと待ちが長いので、COPIES 組に分けて足し、あとで合わせる
#ifdef k_torque
static const int COPIES = 32;
BUF(float3, pos, 0); BUF(int, nb, 1); BUF(float, area, 2); BUF(int, plate, 3); BUF(int, kind, 4); BUF(float, age, 5); BUF(float, hc, 6); BUF(int, pol, 7); BUF(float3, w, 8);
BUF(float, young, 9); BUF(float, hang, 10); BUF(float3, tow, 11); BUF(uint2, t, 12); BUF(uint2, pair, 13); BUF(int, stat, 14);
PARAMS(float mean_area; float sp; float rp; float suction; float fric; float jam;)
KERNEL {
    TID(c);
    int a = plate[c], T = (a * COPIES + (c & (COPIES - 1))) * 5;
    float3 x = pos[c], g = 0, f = 0;
    float ar = area[c] / mean_area;
    ADD64(t, T + 3, (int64_t)(FX * ar))
    if (kind[c] == 1) ADD64(t, T + 4, (int64_t)(FX * ar))
    for (int k = 0; k < 6; k++) {
        int q = nb[c * 6 + k];
        if (q < 0) continue;
        int b = plate[q], ab = a * NP + b;
        float3 d = unit(tangent(pos[q] - x, x));
        if (b == a) {
            if (kind[c] == 0 && kind[q] == 0) g += d * (min(age[q], 100.0) - min(age[c], 100.0)) / 3.0;     // 海嶺の押し: 若い側から古い側へ
            continue;
        }
        float v = dot(cross(w[a] - w[b], x), d) * R_KM, kc = fric;       // プレートどうしのこすれ合い
        if (kind[c] == 1 && kind[q] == 1) {
            InterlockedAdd(stat[ab * 5], 1);                             // 大陸どうしの接触
            if (v > 0.0) kc = jam * max(hc[c] + hc[q] - 60.0, 4.0) / 45.0;      // 厚くなった山脈ほど、押し広がろうとして押し返す
        }
        // k (I - r r^T) の上三角
        ADD64(pair, ab * 6, (int64_t)(FX * kc * (1.0 - x.x * x.x)))
        ADD64(pair, ab * 6 + 1, (int64_t)(FX * kc * (1.0 - x.y * x.y)))
        ADD64(pair, ab * 6 + 2, (int64_t)(FX * kc * (1.0 - x.z * x.z)))
        ADD64(pair, ab * 6 + 3, (int64_t)(-FX * kc * x.x * x.y))
        ADD64(pair, ab * 6 + 4, (int64_t)(-FX * kc * x.x * x.z))
        ADD64(pair, ab * 6 + 5, (int64_t)(-FX * kc * x.y * x.z))
        InterlockedAdd(stat[ab * 5 + 1], 1);
        InterlockedAdd(stat[ab * 5 + 2], (int)(v * 16.0));
        if (kind[c] == 0 && kind[q] == 0) {
            InterlockedAdd(stat[ab * 5 + 3], (int)age[c]);
            InterlockedAdd(stat[ab * 5 + 4], 1);
        }
        float on = clamp((v + 12.0) / 16.0, 0.0, 1.0);
        if (young[ab] > 0.0) {                                           // 始まったばかりの裂け目: マントルの上昇流が押し広げる
            f -= d * (0.12 * sp * young[ab]);
            on = 0.0;
        }
        int sub = 0;                                                     // 1: c が沈む -1: q が沈む
        if (kind[c] == 0 && kind[q] == 1) sub = 1;
        else if (kind[c] == 1 && kind[q] == 0) sub = -1;
        else if (kind[c] == 0) sub = pol[ab] > 0 ? 1 : pol[ab] < 0 ? -1 : 0;
        // ぶら下がっている板の重さの分だけ引く
        if (sub == 1) f += d * (hang[c] * sp * sqrt(clamp(age[c], 0.0, 80.0) / 80.0) * on / SIDES);
        else if (sub == -1) f += d * (hang[q] * suction * sp * sqrt(clamp(age[q], 0.0, 80.0) / 80.0) * on / SIDES);
    }
    f += g * (rp * ar);
    f += tangent(tow[c], x) * ar;                                        // 深い板が起こす流れが、底を引く
    float3 r = cross(x, f);
    ADD64(t, T, (int64_t)(FX * r.x))
    ADD64(t, T + 1, (int64_t)(FX * r.y))
    ADD64(t, T + 2, (int64_t)(FX * r.z))
}
#endif

// 海溝での値 v = [収束の速さ, 背後の大陸が縮む速さ] km/Myr。
// 縮むか広がるかは、上側と沈む側のプレートの、マントルに対する速さで決まる。境目は 上側 + 0.32 沈む側 = 19 km/Myr
// （どちらも海溝へ向かう向きを正とする。Lallemand et al. 2008 の166か所の統計。全体の回転がない座標での回帰線）
#ifdef k_dist0
BUF(float3, pos, 0); BUF(int, plate, 1); BUF(int, btype, 2); BUF(float, vn, 3); BUF(float3, nrm, 4); BUF(float3, w, 5); BUF(float, d, 6); BUF(float2, v, 7);
PARAMS(float squeeze;)
KERNEL {
    TID(c);
    d[c] = 1.0e9;
    v[c] = 0;
    if (btype[c] != 2) return;
    d[c] = 0;
    float u = dot(cross(w[plate[c]], pos[c]), nrm[c]) * R_KM;
    v[c] = float2(vn[c], squeeze * max(u + 0.32 * (vn[c] - u) - 19.0, 0.0));
}
#endif

// 海溝からの距離 km（同じプレートの中だけ）と、一番近い海溝での値
#ifdef k_dist
BUF(float3, pos, 0); BUF(int, nb, 1); BUF(int, plate, 2); BUF(float, d0, 3); BUF(float2, v0, 4); BUF(float, d1, 5); BUF(float2, v1, 6);
PARAMS()
KERNEL {
    TID(c);
    float b = d0[c];
    int from = c;
    for (int k = 0; k < 6; k++) {
        int q = nb[c * 6 + k];
        if (q < 0 || plate[q] != plate[c] || d0[q] >= b) continue;
        float e = d0[q] + length(pos[q] - pos[c]) * R_KM;
        if (e < b) { b = e; from = q; }
    }
    d1[c] = b;
    v1[c] = v0[from];
}
#endif

// 合計を変えずに、mask の中だけで広げる
#ifdef k_smooth_cons
BUF(int, nb, 0); BUF(int, mask, 1); BUF(float, a, 2); BUF(float, b, 3);
PARAMS()
KERNEL {
    TID(c);
    float s = a[c];
    if (mask[c] != 0)
        for (int k = 0; k < 6; k++) {
            int q = nb[c * 6 + k];
            if (q >= 0 && mask[q] != 0) s += (a[q] - a[c]) / 7.0;
        }
    b[c] = s;
}
#endif

// 厚くなりすぎた地殻は下部が流れて横へ広がる（チベットのような高原ができる）
#ifdef k_flow_crust
BUF(int, nb, 0); BUF(int, kind, 1); BUF(float, h, 2); BUF(float, h2, 3);
PARAMS(float base; float rate; float thick;)
KERNEL {
    TID(c);
    float s = h[c];
    for (int k = 0; k < 6; k++) {
        int q = nb[c * 6 + k];
        if (q < 0) continue;
        bool land = kind[c] == 1 && kind[q] == 1;
        float lim = land ? thick : thick + 10.0;                         // 海へは、よほど厚くならないとはみ出さない
        float k0 = rate * clamp((max(h[c], h[q]) - lim) / 14.0, 0.0, 1.0);
        if (land) k0 = max(k0, base);                                    // 地殻の凸凹がゆっくりならされる
        s += (h[q] - h[c]) * k0;
    }
    h2[c] = s;
}
#endif

#ifdef k_unfix
BUF(uint2, a, 0); BUF(float, b, 1);
PARAMS(float s;)
KERNEL { TID(c); b[c] = b[c] + s * ((float)join64(a[c]) / FX); }
#endif

// 海溝の背後の大陸の縮み。縮んだ分だけ縁が後退し（cut）、同じ体積が背後を厚くする（gain。合計は後でそろえる）。km/Myr
#ifdef k_squeeze
BUF(int, kind, 0); BUF(float, hc, 1); BUF(float, dtr, 2); BUF(float2, vtr, 3); BUF(float, gain, 4); BUF(float, cut, 5);
PARAMS(float back; float wide;)
KERNEL {
    TID(c);
    gain[c] = 0;
    cut[c] = 0;
    if (kind[c] != 1 || dtr[c] >= 900.0) return;
    float y = (dtr[c] - 1.3 * back) / back;
    gain[c] = vtr[c].y * exp(-y * y);
    if (dtr[c] == 0.0) cut[c] = vtr[c].y * hc[c] / wide;
}
#endif

// 広さをかけた合計を3つ求める: 大陸の地殻の量、gain、cut。2^40 倍の整数にして、256か所に分けて足す
#ifdef k_tally
BUF(float, area, 0); BUF(int, kind, 1); BUF(float, hc, 2); BUF(float, sed, 3); BUF(float, gain, 4); BUF(float, cut, 5); BUF(uint2, sum, 6);
PARAMS()
KERNEL {
    TID(c);
    const float BIG = 1099511627776.0;
    int s = (c & 255) * 3;
    if (kind[c] == 1) ADD64(sum, s, (int64_t)(BIG * ((hc[c] + sed[c]) * area[c])))
    if (gain[c] != 0) ADD64(sum, s + 1, (int64_t)(BIG * (gain[c] * area[c])))
    if (cut[c] != 0) ADD64(sum, s + 2, (int64_t)(BIG * (cut[c] * area[c])))
}
#endif

#ifdef k_thicken
BUF(float3, pos, 0); BUF(int, nb, 1); BUF(int, kind, 2); BUF(float, hc, 3); BUF(float, dtr, 4); BUF(float2, vtr, 5); BUF(float4, hot, 6); BUF(float, hrad, 7); BUF(float, gain, 8); BUF(float, cut, 9); BUF(float, dh, 10); BUF(float, er, 11);
PARAMS(int H; float arc; float eat; float fill; float scale; float dt;)
KERNEL {
    TID(c);
    float s = 0, e = 0;
    if (dtr[c] < 900.0) {
        float v = clamp(vtr[c].x / 50.0, 0.0, 2.0), x = (dtr[c] - 170.0) / 75.0;
        s += arc * v * exp(-x * x);                                      // 火山弧のマグマ
        s += scale * gain[c];                                            // 背後の短縮（アンデス型）
        if (kind[c] == 1 && dtr[c] == 0.0) e = eat * v + cut[c];         // 海溝側の縁が削り取られ、縮んだ分も後退する
    }
    s *= clamp((68.0 - hc[c]) / 14.0, 0.0, 1.0);                         // 厚くなりすぎると下部がはがれ落ちる
    float room = clamp(((kind[c] == 1 ? 52.0 : 27.0) - hc[c]) / 10.0, 0.0, 1.0);
    for (int i = 0; i < H; i++) {
        float4 q = hot[i];
        float d = length(pos[c] - q.xyz) * R_KM;
        if (d < 3.0 * hrad[i]) s += q.w * room * exp(-(d / hrad[i]) * (d / hrad[i]));
    }
    if (kind[c] == 0) {                                                  // 大陸の中で止まった裂け目は、マグマと土砂で埋まる
        int n = 0;
        for (int k = 0; k < 6; k++) {
            int o = nb[c * 6 + k];
            if (o >= 0 && kind[o] == 1) n++;
        }
        if (n >= 4) s += fill;
    }
    dh[c] = dh[c] + s * dt;
    er[c] = e * dt;
}
#endif

// 標高 m と、海面を決めるための高さごとの広さ（6m 刻み。-13000m から 4000個）
#ifdef k_elev
BUF(int, kind, 0); BUF(float, hc, 1); BUF(float, sed, 2); BUF(float, age, 3); BUF(int, btype, 4); BUF(int, nb, 5); BUF(float3, pos, 6); BUF(float2, tab, 7); BUF(float, area, 8); BUF(float, z, 9); BUF(uint2, hist, 10);
PARAMS(float sea; float trench; int tabs; float m00; float m01; float m02; float m10; float m11; float m12; float m20; float m21; float m22;)
float plate_depth(float a) { return a < 81.0 ? 2600.0 + 345.0 * sqrt(max(a, 0.0)) : 6586.0 - 3200.0 * exp(-a / 62.8); }      // 海の深さ m（Clennett et al. 2023 式2 の冷却モデル）
float crust_height(float h) {
    int i = 0;
    while (i < tabs - 2 && h > tab[i + 1].x) i++;
    float2 a = tab[i], b = tab[i + 1];
    return a.y + (b.y - a.y) * (h - a.x) / (b.x - a.x);
}
KERNEL {
    TID(c);
    float3 x = pos[c];
    float up = dot(x, float3(dot(float3(m00, m01, m02), x), dot(float3(m10, m11, m12), x), dot(float3(m20, m21, m22), x))), h;      // 極移動による、その場所の海面のずれ
    if (kind[c] == 1) {
        h = crust_height(hc[c]) + (RHO_M - RHO_S) * sed[c] / RHO_M * 1000.0 - up;
        if (h < sea) h = sea + (h - sea) * RHO_M / (RHO_M - RHO_W);      // 海の下では水の重さが加わる
    } else
        h = -plate_depth(age[c]) + ((RHO_M - RHO_O) * (hc[c] - 7.0) + (RHO_M - RHO_S) * sed[c]) / (RHO_M - RHO_W) * 1000.0 - up;
    if (btype[c] == 1) h -= trench;                                      // 海溝
    else if (kind[c] == 0)
        for (int k = 0; k < 6; k++) {
            int q = nb[c * 6 + k];
            if (q >= 0 && btype[q] == 1) h -= 250.0;
        }
    z[c] = h;
    if (h >= -13000.0 && h <= 11000.0) ADD64(hist, min((int)((h + 13000.0) / 6.0), 3999), (int64_t)(area[c] * 1099511627776.0))
}
#endif

#ifdef k_axpy
BUF(float, a, 0); BUF(float, h, 1); BUF(float, h0, 2);
PARAMS()
KERNEL { TID(c); a[c] = a[c] + h[c] - h0[c]; }
#endif

// ---- 侵食（planet/pipeline.py） ----
// 標高の変化を堆積物（km）と基盤（km）に分ける。削るときは堆積物から
#ifdef k_split
BUF(float, dz, 0); BUF(float, dep, 1); BUF(float, sed, 2); BUF(float, dsed, 3); BUF(float, dbase, 4);
PARAMS()
KERNEL {
    TID(c);
    float d = (dz[c] + dep[c]) / 1000.0, s = d >= 0.0 ? 0.0 : min(-d, sed[c]);
    dsed[c] = d >= 0.0 ? d : -s;
    dbase[c] = d >= 0.0 ? 0.0 : d + s;
}
#endif

#ifdef k_hardness
BUF(float, hard, 0); BUF(float, orogt, 1); BUF(int, own, 2); BUF(float, sed, 3); BUF(float, h, 4); BUF(float, sm, 5);
PARAMS()
KERNEL {
    TID(c);
    h[c] = hard[c] * (0.22 + 0.9 * exp(-orogt[own[c]] / 90.0));          // 長く安定した大陸（楯状地）は、風化しやすい岩が失われて硬い岩だけが残っている
    sm[c] = sed[c] * 1000.0;
}
#endif

#ifdef k_level
BUF(int, nb, 0); BUF(int, kind, 1); BUF(float, a, 2); BUF(float, b, 3);
PARAMS(float rate;)
KERNEL {
    TID(c);
    float s = a[c];
    if (kind[c] == 1)
        for (int k = 0; k < 6; k++) {
            int q = nb[c * 6 + k];
            if (q >= 0 && kind[q] == 1) s += (a[q] - a[c]) * rate;
        }
    b[c] = s;
}
#endif
