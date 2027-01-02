"""地震。プレートの境目の近くで起き、人、町、国庫、国の落ち着きに被害を出す。

  起きやすさ : 境目の長さ × ずれる速さに比例させる（hazard）。沈み込む所と大陸どうしが押しあう所で多く、海底が広がる所では少ない
  大きさ     : マグニチュードが1大きいと、回数は10分の1（Gutenberg & Richter の関係）。境目の種類ごとに上限がある
  被害       : 強く揺れる広さが、マグニチュード1ごとに10倍になる。沈み込む所の巨大地震は、津波も起こす
地球の平均（M7以上が年に約16回、M8以上が約1回。USGS）に合うように、回数の係数を決めた。強く揺れる広さと、亡くなる割合は、ここで決めた値。
C++ の同じ計算は native/src/quake.cpp。
"""
from __future__ import annotations

import math

import numpy as np

from .mesh import R_KM, get_mesh

KIND = ("", "沈み込む境目", "大陸どうしが押しあう境目", "すれ違う境目", "裂けて広がる境目")
RATE = (0.0, 3.3e-6, 3.3e-6, 2.0e-6, 0.9e-6)      # M7以上の回数 /年。境目の長さ1km、ずれる速さ1mm/年あたり
SEA = (0.0, 1.0, 1.0, 0.2, 0.03)                  # 両側が海底のときの倍率（薄く熱い海底では、大きな地震が少ない）
TOP = (0.0, 9.3, 8.6, 8.0, 7.2)                   # マグニチュードの上限
LEAST = 6.5                                       # 数えるマグニチュードの下限
REACH = 250.0                                     # 境目から、震源になる土地までの距離の上限 km


def hazard(D, L):
    """地質の図 D（tect.npz）から、国の格子 L のマスごとの (M6.5以上の回数 /年, 境目の種類)。震源は、境目から250km以内の陸に割りふる。"""
    from scipy.spatial import cKDTree
    f, p = int(D["f"]), np.asarray(D["c_plate"])
    m, x = get_mesh(f), get_mesh(f).pos_np.astype(float)
    nb = m.nb_np
    k = (nb >= 0) & (p[np.maximum(nb, 0)] != p[:, None])
    c, i = np.nonzero(k)
    w = np.asarray(D["w"], float)
    v = np.linalg.norm(np.cross(w[p[c]] - w[p[nb[c, i]]], x[c]), axis=1) * R_KM       # ずれる速さ km/100万年 = mm/年
    cnt = k.sum(1)
    speed = np.bincount(c, v, m.n) / np.maximum(cnt, 1)
    kind = np.array([0, 1, 1, 2, 4, 3])[np.asarray(D["c_btype"])] * (cnt > 0)
    sea = np.asarray(D["c_kind"]) == 0
    sea &= ~(k & ~sea[np.maximum(nb, 0)]).any(1)
    rate = np.array(RATE)[kind] * np.where(sea, np.array(SEA)[kind], 1.0) * speed * m.dx_km / 2       # 境目の両側のマスを数えるので、長さは半分ずつ
    b = np.flatnonzero(rate > 0)
    land = np.flatnonzero(np.asarray(L.land))
    out, by = np.zeros(L.m.n), np.zeros((L.m.n, len(KIND)))
    if not len(b) or not len(land):
        return out, by.argmax(1).astype(np.int8)
    d, j = cKDTree(L.m.pos_np[land]).query(x[b], k=min(4, len(land)))
    d, j = d.reshape(len(b), -1) * R_KM, j.reshape(len(b), -1)
    slab = (kind[b] == 1)[:, None]                                                     # 沈み込む面は、陸の下へ斜めに続く
    near = np.where(d < REACH, np.exp(-np.maximum(d - np.where(slab, 120, 0), 0) / 80), 0)
    share = near / np.maximum(near.sum(1, keepdims=True), 1e-9) * near.max(1, keepdims=True)
    for q in range(j.shape[1]):
        r = rate[b] * share[:, q] * 10 ** (7 - LEAST)
        np.add.at(out, land[j[:, q]], r)
        np.add.at(by, (land[j[:, q]], kind[b]), r)
    return out, np.where(out > 0, by.argmax(1), 0).astype(np.int8)


class Quake:
    def __init__(self, W, risk=None):
        """risk: hazard の答え。なければ、地震は起きない。"""
        self.W = W
        self.rng = np.random.default_rng([W.seed, 16])
        self.rate = np.asarray(risk[0], float)[W.cell] if risk is not None else np.zeros(W.K)
        self.kind = np.asarray(risk[1])[W.cell].astype(np.int8) if risk is not None else np.zeros(W.K, np.int8)
        self.sum = np.cumsum(self.rate)

    def year(self, y):
        g = self.rng
        if not self.W.K or self.sum[-1] <= 0:
            return
        for _ in range(int(g.poisson(self.sum[-1]))):
            c = min(int(np.searchsorted(self.sum, g.random() * self.sum[-1], side="right")), self.W.K - 1)
            M = LEAST - math.log10(1 - g.random())
            self.strike(y, c, min(M, TOP[int(self.kind[c])]), math.exp(0.6 * g.normal()), g.random(), int(g.integers(12)))

    def strike(self, y, c, M, harsh, wave, mon):
        """マス c の地震。harsh: 被害の出やすさ（地盤、家のつくり、時刻）、wave: 津波が起きるかを決める数。"""
        W, e = self.W, self.W.eco
        area = 10 ** (M - 3.4)                                                # 強く揺れる広さ km2（M7 で4000、M8 で4万）
        ring = [int(n) for n in W.nb[c] if n >= 0]
        wet = int(self.kind[c]) == 1 and M >= 7.8 and wave < 0.6
        wide = 0.0
        for n in ring:
            wide += float(W.area[n])
        here, rest = min(area / float(W.area[c]), 1.0), max(area - float(W.area[c]), 0.0)
        around = min(rest / wide, 1.0) if wide > 0 else 0.0
        dead, sea, lost, seat = 0.0, False, {}, False
        for n, f in [(c, here)] + [(n, around) for n in ring]:
            hit = 0.03 * harsh * f
            if wet and W.coast[n]:
                hit += 0.015 * harsh
                sea = True
            hit = min(hit, 0.3)
            if hit <= 0:
                continue
            k = float(e.N[n]) * hit
            dead += k
            e.N[n] -= k
            e.town[n] *= 1 - min(3 * hit, 0.7)                                # 家の建てこんだ町ほど、火事も出て被害が大きい
            e.dmg[n] = min(float(e.dmg[n]) + 0.35 * f + (0.1 if sea and W.coast[n] else 0.0), 0.8)
            s = int(W.own[n])
            if s >= 0 and s < W.S:
                lost[s] = lost.get(s, 0.0) + k
                seat = seat or (n == int(W.cap[s]) and f > 0.3)
                if n == int(W.cap[s]) and f > 0.3:                            # 都が崩れると、建て直しに国庫を使い、天に見放されたと言われる
                    e.gold[s] *= 1 - 0.3 * f
                    W.leg[s] = max(float(W.leg[s]) - 0.04 * f, 0.05)
        for s in sorted(lost):
            W.unrest[s] += min(4 * lost[s] / max(float(W.pop_[s]), 1.0), 0.15)
        s = int(W.own[c])
        if 0 <= s < W.S and (dead >= 1500 or M >= 7.8 and dead >= 300):
            W.event(y, "地震", s, cell=c, val=dead, size=int(8 + dead / 1500), mon=mon,
                    hint=f"{KIND[int(self.kind[c])]}の近くで起きた、マグニチュード{M:.1f}の地震" + ("。津波が海岸をおそった" if sea else "") + ("。都も大きな被害を受けた" if seat else ""))
