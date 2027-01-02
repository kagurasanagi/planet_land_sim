// 地表の侵食・運搬・堆積。planet/surface.py のカーネルと同じ（使っていない引数は除いた。k_dust は、くり返しの前に決まる分を k_dust0 に分けた）
#include "common.hlsli"

static const float R_KM = 6371.0, R_M = 6371000.0;
static const float PLAIN = 3.0;                       // 埋まった海にできる平野の高さ m（自分で決めた値）
float dust_drop(float p, float km) { return clamp(km / (900.0 / (0.3 + 2.0 * p)), 0.0, 0.9); }      // 1マス進む間に落ちるちりの割合。雨の多い所ほど落ちやすい

#ifdef k_prep
BUF(float, z, 0); BUF(int, base, 1);
PARAMS(float sea;)
KERNEL { TID(c); base[c] = z[c] <= sea ? 1 : 0; }
#endif

// 流出量と氷の収支。t は標高 tz のときの年平均気温
#ifdef k_climate
BUF(float, p, 0); BUF(float, t, 1); BUF(float, z, 2); BUF(float, tz, 3); BUF(float, area, 4); BUF(int, base, 5); BUF(float, runoff, 6); BUF(float, ice, 7); BUF(float, temp, 8);
PARAMS(float cool; float lapse;)
KERNEL {
    TID(c);
    float te = t[c] - cool - lapse * (z[c] - tz[c]) / 1000.0;
    temp[c] = te;
    // 蒸発散は Turc の式。流出 = 降水 - 蒸発散
    float pm = p[c] * 1000.0, l = max(300.0 + 25.0 * te + 0.05 * te * te * te, 200.0);
    float et = min(pm / sqrt(0.9 + (pm / l) * (pm / l)), pm);
    // 雪として積もる量 - 融ける量（年平均気温による簡単な積算暖度）
    float snow = clamp((2.0 - te) / 12.0, 0.0, 1.0), melt = 0.55 * max(te + 7.0, 0.0);
    bool land = base[c] == 0;
    runoff[c] = land ? max(pm - et, 0.02 * pm) / 1000.0 * area[c] : 0.0;
    ice[c] = land ? (p[c] * snow - melt) * area[c] : 0.0;
}
#endif

// 氷の流量。融ける場所では減り、0より小さくはならない
#ifdef k_iceflux
BUF(int, nb, 0); BUF(int, rec, 1); BUF(float, src, 2); BUF(float, a, 3); BUF(float, b, 4);
PARAMS()
KERNEL {
    TID(c);
    float s = src[c];
    for (int k = 0; k < 6; k++) {
        int q = nb[c * 6 + k];
        if (q >= 0 && rec[q] == c) s += a[q];
    }
    b[c] = max(s, 0.0);
}
#endif

#ifdef k_erodibility
BUF(float, q, 0); BUF(float, qi, 1); BUF(float, acc, 2); BUF(float, area, 3); BUF(float, hard, 4); BUF(float, sed, 5); BUF(float, runoff, 6);
BUF(float, kq, 7); BUF(float, ga, 8); BUF(float, gam, 9);
PARAMS(float kr; float kg; float g; float vl;)
KERNEL {
    TID(c);
    float k = kr * hard[c] * (sed[c] > 30.0 ? 2.2 : 1.0);              // 固まっていない堆積物は削れやすい
    // 河川と氷河: K_eff Q^m = Kf Qf^m + Kg Qi^m（Hergarten 2021 の有効侵食係数）
    kq[c] = k * (1000.0 * sqrt(max(q[c], 0.0)) + kg * (1000.0 * sqrt(max(qi[c], 0.0))));
    ga[c] = g * area[c] / max(acc[c], area[c]);
    // マスの中の支流: 流域が x^2 の川の勾配は E / (k sqrt(流出) x)。これを源流からマスの幅まで足すと対数になる。vl = 係数 × ln(幅/源流)
    gam[c] = vl / (k * (sqrt(max(runoff[c] / area[c], 1.0e-4)) + kg * sqrt(max(qi[c], 0.0) / max(acc[c], area[c]))));
}
#endif

// 海のマスは水面の高さにする（川も斜面の土も、海底ではなく海面へ向かう）
#ifdef k_water_level
BUF(float, z, 0); BUF(int, base, 1); BUF(float, zs, 2);
PARAMS(float sea;)
KERNEL { TID(c); zs[c] = base[c] != 0 ? sea : z[c]; }
#endif

// 斜面: 匍匐と崩落。隣との移動量が対称なので、土砂の量は変わらない
#ifdef k_hill
BUF(float, z, 0); BUF(int, base, 1); BUF(float3, pos, 2); BUF(int, nb, 3); BUF(float, wid, 4); BUF(float, area, 5); BUF(float, z1, 6);
PARAMS(float diff; float sc; float dt;)
KERNEL {
    TID(c);
    float s = 0.0;
    for (int k = 0; k < 6; k++) {
        int q = nb[c * 6 + k];
        if (q < 0 || (base[c] != 0 && base[q] != 0)) continue;
        float l = length(pos[q] - pos[c]), dz = z[q] - z[c], lm = l * R_M;
        float f = diff * dt * wid[c * 6 + k] / l * dz / (area[c] * R_M * R_M), lim = 0.14 * dz;
        if (abs(f) > abs(lim)) f = lim;
        if (abs(dz) / lm > sc) f += sign(dz) * (abs(dz) - sc * lm) * 0.10;      // 限界勾配を超えた分をくずす
        s += f;
    }
    z1[c] = z[c] + s;
}
#endif

#ifdef k_coast
BUF(float, z, 0); BUF(int, base, 1); BUF(int, nb, 2); BUF(float, fetch, 3); BUF(float, hard, 4); BUF(float, dz, 5);
PARAMS(float sea; float rate;)
KERNEL {
    TID(c);
    if (base[c] != 0) return;
    float n = 0.0;
    for (int k = 0; k < 6; k++) {
        int q = nb[c * 6 + k];
        if (q >= 0 && base[q] != 0) n += fetch[q];
    }
    if (n <= 0.0) return;
    float h = z[c] - sea;
    // 高い崖ほど崩す土砂が多いので、標高の下がり方は遅い
    dz[c] -= min(rate * hard[c] * (n / 3.0) * 300.0 / (h + 300.0), h + 15.0);
}
#endif

#ifdef k_fetch
BUF(int, base, 0); BUF(int, nb, 1); BUF(float, a, 2); BUF(float, b, 3);
PARAMS()
KERNEL {
    TID(c);
    float s = 0.0;
    if (base[c] != 0) {
        s = a[c];
        for (int k = 0; k < 6; k++) {
            int q = nb[c * 6 + k];
            if (q >= 0) s += a[q];
        }
    }
    b[c] = s / 7.0;
}
#endif

// 風が巻き上げる量。乾燥していて風が強いほど多い（風速の3乗）
#ifdef k_wind0
BUF(float, p, 0); BUF(float, temp, 1); BUF(float3, wind, 2); BUF(int, base, 3); BUF(float, qi, 4); BUF(float, hard, 5); BUF(float, e, 6);
PARAMS(float rate;)
KERNEL {
    TID(c);
    e[c] = 0.0;
    if (base[c] != 0 || qi[c] > 0.0) return;
    float pet = 0.25 + 0.055 * max(temp[c], 0.0), dry = clamp(1.0 - p[c] / pet / 0.25, 0.0, 1.0), u = min(length(wind[c]) / 8.0, 1.8);
    e[c] = rate * dry * u * u * u * hard[c];
}
#endif

// 砂とちりを風下へ1マスずつ運ぶ。風上の q からは、6方向のうち風の向きに近い隣へ、重み side で分ける
#if defined(k_dust0) || defined(k_dust)
BUF(float3, pos, 0); BUF(int, nb, 1); BUF(float3, wind, 2);
float side(int from, int to, float3 w) { float h = max(dot(normalize(pos[to] - pos[from]), w), 0.0); return h * h; }
float3 blow(int q) { return normalize(wind[q] + float3(1.0e-6, 0.0, 0.0)); }
#endif
#ifdef k_dust0
BUF(float, p, 3); BUF(float, pass, 4);                // pass: 落ちずに出ていく割合 ÷ 重みの合計
PARAMS(float km;)
KERNEL {
    TID(q);
    float t = 0.0;
    float3 w = blow(q);
    for (int j = 0; j < 6; j++) {
        int r = nb[q * 6 + j];
        if (r >= 0) t += side(q, r, w);
    }
    pass[q] = (1.0 - dust_drop(p[q], km)) / max(t, 1.0e-6);
}
#endif
#ifdef k_dust
BUF(float, e, 3); BUF(float, pass, 4); BUF(float, a, 5); BUF(float, b, 6);
PARAMS()
KERNEL {
    TID(c);
    float s = e[c];
    for (int k = 0; k < 6; k++) {
        int q = nb[c * 6 + k];
        if (q >= 0 && a[q] > 0.0) s += a[q] * pass[q] * side(q, c, blow(q));
    }
    b[c] = s;
}
#endif

#ifdef k_dust_sum
BUF(float, a, 0); BUF(float, e, 1); BUF(float, p, 2); BUF(float, area, 3); BUF(uint2, tot, 4);
PARAMS(float km;)
KERNEL {
    TID(c);
    ADD64(tot, 0, (int64_t)(e[c] * area[c] * 1.0e9));
    ADD64(tot, 1, (int64_t)(a[c] * dust_drop(p[c], km) * area[c] * 1.0e9));
}
#endif

// 風で運ばれた砂とちりが積もる。遠くへ運ばれる途中の分も、同じ割合で積もらせる（tot: 巻き上がった量と、落ちた量）
#ifdef k_wind1
BUF(float, a, 0); BUF(float, e, 1); BUF(float, p, 2); BUF(int, base, 3); BUF(float, temp, 4); BUF(float, hard, 5); BUF(float, dz, 6); BUF(float, mar, 7); BUF(float, area, 8); BUF(uint2, tot, 9);
PARAMS(float km; float dt; float chem;)
KERNEL {
    TID(c);
    float up = real64(join64(tot[0])), down = real64(join64(tot[1]));
    float d = a[c] * dust_drop(p[c], km) * (down > 0.0 ? up / down : 1.0);
    if (base[c] == 0) {
        float w = chem * hard[c] * min(p[c], 3.0) * exp(clamp((temp[c] - 15.0) / 14.0, -3.0, 1.2));      // 化学的風化
        dz[c] += (d - e[c] - w) * dt;
    } else
        mar[c] += d * dt * area[c];
}
#endif

#ifdef k_coastdist
BUF(float3, pos, 0); BUF(int, nb, 1); BUF(float, a, 2); BUF(float, b, 3);
PARAMS()
KERNEL {
    TID(c);
    float s = a[c];
    for (int k = 0; k < 6; k++) {
        int q = nb[c * 6 + k];
        if (q >= 0) s = min(s, a[q] + length(pos[q] - pos[c]) * R_KM);
    }
    b[c] = s;
}
#endif

// 土砂を1マス先へ。置ける量だけ置いて、残りは低い方へ流す。
// dep は隣のマスも読むので、書く先は new_ に分ける（同じ配列に書くと、計算の順番で結果が変わる）
#ifdef k_marine
BUF(float, z, 0); BUF(int, base, 1); BUF(int, nb, 2); BUF(float, area, 3); BUF(float, dist, 4); BUF(float, s0, 5); BUF(float, s1, 6); BUF(float, dep, 7); BUF(float, new_, 8); BUF(int, to, 9); BUF(int, shut, 10);
PARAMS(float sea; float slope; float phi; float fall;)
KERNEL {
    TID(c);
    float s = s0[c], d = dep[c];
    new_[c] = d;
    to[c] = -1;
    s1[c] = 0.0;
    if (s <= 0.0) return;
    if (base[c] == 0) {
        new_[c] = d + s / area[c];
        return;
    }
    float h = z[c] + d * phi;
    // 大陸棚の面（波で均される深さ）。閉じた海は、海面の上まで埋まる
    float top = shut[c] >= 0 ? sea + PLAIN : sea - 12.0 - slope * dist[c], room = max(top - h, 0.0), lo = 1.0e9;
    int b = -1;
    for (int k = 0; k < 6; k++) {
        int q = nb[c * 6 + k];
        if (q < 0 || base[q] == 0) continue;
        float e = z[q] + dep[q] * phi;
        if (e < lo) lo = e, b = q;
    }
    if (b < 0) room = max(sea - 2.0 - h, 0.0);                         // 1マスだけの海（湖のようなもの）
    else if (lo >= h) room = min(room, lo - h + 15.0);                 // くぼ地: まわりの高さまで埋めたら、あふれて隣へ
    float put = min(s / area[c], room / phi);
    if (h < sea - 1500.0) put = min(min(put, s * fall / area[c]), 250.0);          // 深海: 少しずつ落としながら遠くへ広がる
    new_[c] = d + put;
    s1[c] = max(s - put * area[c], 0.0);
    to[c] = b;
}
#endif

#ifdef k_marine_move
BUF(int, nb, 0); BUF(int, to, 1); BUF(float, s1, 2); BUF(float, s0, 3);
PARAMS()
KERNEL {
    TID(c);
    float s = to[c] < 0 ? s1[c] : 0.0;
    for (int k = 0; k < 6; k++) {
        int q = nb[c * 6 + k];
        if (q >= 0 && to[q] == c) s += s1[q];
    }
    s0[c] = s;
}
#endif

#ifdef k_dep_smooth
BUF(int, base, 0); BUF(int, nb, 1); BUF(float, a, 2); BUF(float, b, 3);
PARAMS()
KERNEL {
    TID(c);
    float s = a[c];
    if (base[c] != 0)
        for (int k = 0; k < 6; k++) {
            int q = nb[c * 6 + k];
            if (q >= 0 && base[q] != 0) s += (a[q] - a[c]) * 0.12;
        }
    b[c] = s;
}
#endif

// 暖かく浅い海の石灰岩と、深海にゆっくり積もる軟泥
#ifdef k_carb
BUF(float, z, 0); BUF(int, base, 1); BUF(float, temp, 2); BUF(float, dep, 3);
PARAMS(float sea; float rate; float dt; float phi;)
KERNEL {
    TID(c);
    if (base[c] == 0) return;
    float d = sea - z[c], r = 0.0;
    if (d < 150.0) r = min(rate * clamp((temp[c] - 17.0) / 6.0, 0.0, 1.0) * dt, max(d - 6.0, 0.0) / phi) / dt;
    dep[c] += (r + 2.0e-6) * dt;
}
#endif

#ifdef k_add
BUF(float, a, 0); BUF(float, b, 1);
PARAMS(float s;)
KERNEL { TID(c); a[c] += s * b[c]; }
#endif

// 海へ入る土砂: 河口の流量と、海岸で削れた分
#ifdef k_marine_src
BUF(float, qs, 0); BUF(int, base, 1); BUF(float, lost, 2); BUF(float, area, 3); BUF(int, nb, 4); BUF(float, mar, 5);
PARAMS()
KERNEL {
    TID(c);
    if (base[c] == 0) return;
    float s = max(qs[c], 0.0);
    for (int k = 0; k < 6; k++) {
        int q = nb[c * 6 + k];
        if (q < 0 || base[q] != 0 || lost[q] <= 0.0) continue;
        float n = 0.0;
        for (int j = 0; j < 6; j++) {
            int r = nb[q * 6 + j];
            if (r >= 0 && base[r] != 0) n += 1.0;
        }
        s += lost[q] * area[q] / n;
    }
    mar[c] += s;
}
#endif

// まだ運ばれている途中の土砂。水面の下に収まる分だけ置き、残りは濁った水として沖へ出す。閉じた海では、海ごとに集計する（k_pond で中に積む）。
// tot: [0] 沖へ出る量（2^10 倍）、[1] 深海の面積（2^10 倍）、そのあとは閉じた海ごとに、土砂の量と空き（2^20 倍）
#ifdef k_rest
BUF(float, z, 0); BUF(int, base, 1); BUF(float, mar, 2); BUF(float, area, 3); BUF(float, dep, 4); BUF(uint2, tot, 5); BUF(int, shut, 6); BUF(float, room, 7);
PARAMS(float sea; float phi;)
KERNEL {
    TID(c);
    if (base[c] == 0) return;
    int i = shut[c];
    if (i >= 0) {
        float r = max(sea + PLAIN - z[c] - dep[c] * phi, 0.0) / phi;
        room[c] = r;
        ADD64(tot, 2 + i * 2, (int64_t)(mar[c] * 1048576.0));
        ADD64(tot, 3 + i * 2, (int64_t)(r * area[c] * 1048576.0));
        return;
    }
    float s = mar[c] / area[c], put = min(min(s, max(sea - 5.0 - z[c] - dep[c] * phi, 0.0) / phi), 100.0);
    dep[c] += put;
    ADD64(tot, 0, (int64_t)((s - put) * area[c] * 1024.0));
    if (z[c] < sea - 2000.0) ADD64(tot, 1, (int64_t)(area[c] * 1024.0));
}
#endif

// 閉じた海に残った土砂を、深い所ほど厚く積む
#ifdef k_pond
BUF(int, shut, 0); BUF(float, room, 1); BUF(uint2, tot, 2); BUF(float, dep, 3);
PARAMS()
KERNEL {
    TID(c);
    int i = shut[c];
    if (i >= 0) dep[c] += min(real64(join64(tot[2 + i * 2])) / max(real64(join64(tot[3 + i * 2])), 1.0), 1.0) * room[c];
}
#endif

#ifdef k_blanket
BUF(float, z, 0); BUF(int, base, 1); BUF(float, dep, 2);
PARAMS(float sea; float h;)
KERNEL { TID(c); if (base[c] != 0 && z[c] < sea - 2000.0) dep[c] += h; }
#endif

#ifdef k_scale
BUF(float, a, 0);
PARAMS(float s;)
KERNEL { TID(c); a[c] *= s; }
#endif

#ifdef k_one
BUF(int, base, 0); BUF(float, a, 1);
PARAMS()
KERNEL { TID(c); a[c] = base[c] != 0 ? 1.0 : 0.0; }
#endif

#ifdef k_dist_init
BUF(int, base, 0); BUF(float, a, 1);
PARAMS()
KERNEL { TID(c); a[c] = base[c] != 0 ? 1.0e6 : 0.0; }
#endif
