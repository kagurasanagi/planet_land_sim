"""季節: 月ごとの行軍のしやすさ、収穫の月、食べ物の蓄え。

気温と雨は、気候の計算の月ごとの値（climate.npz）を使う。ないとき（試験など）は、緯度から簡単に作る。
境目の値（雪は -2℃、雨季は1日6mm、作物が育つのは5℃から）は、ここで決めた値。冬に戦争が少ないことは、農耕の社会で広く知られている。
"""
from __future__ import annotations

import numpy as np


class Season:
    def __init__(self, W):
        self.W = W
        got = getattr(W.L, "season", None)
        if got is None:
            lat = np.arcsin(np.clip(W.pos[:, 2], -1, 1))
            m = np.cos((np.arange(12) - 0.7) / 12 * 2 * np.pi)[:, None]      # 1月の終わりが、北半球で一番寒い
            T = 28 - 42 * np.abs(np.sin(lat)) ** 1.6 - 16 * np.sin(lat) * m
            P = np.full((12, W.K), 2.5) * (1 - 0.5 * np.sign(lat) * np.minimum(np.abs(lat) / 0.3, 1) * m)
        else:
            T, P = (np.asarray(a, float)[:, W.cell] for a in got)
        self.T, self.P = T.astype(np.float32), P.astype(np.float32)
        ramp = lambda v, a, b: np.clip((v - a) / (b - a), 0, 1)
        snow = 1 - 0.65 * ramp(-T, -3, 6)                                    # 3℃から遅くなり、-6℃で3分の1
        rain = 1 - 0.55 * ramp(P, 5, 12) * (T > -2)                          # 雨季のぬかるみ
        flood = np.where(W.river & (P > 1.4 * P.mean(0)) & (P > 2.5), 0.8, 1.0)     # 川の増水
        heat = 1 - 0.35 * ramp(T, 31, 38)
        self.speed = (snow * rain * flood * heat).astype(np.float32)         # 行軍のしやすさ。よい季節の平地で1
        self.ease = self.speed / np.maximum(self.speed.mean(0), 1e-6)        # 1年の平均を1にしたもの
        grow = ramp(T, 5, 20) * ramp(P, 0.2, 2.5)
        four = sum(np.roll(grow, -k, 0) for k in range(4))                  # その月から4か月の育ち
        self.reap = ((four.argmax(0) + 4) % 12).astype(np.int8)              # おもな収穫の月
        k = np.arange(W.K)
        half = four[(four.argmax(0) + 6) % 12, k] / np.maximum(four.max(0), 1e-6)
        self.twice = (half > 0.6) & (four.max(0) > 0.5)                      # 1年に2度とれる土地
        self.food = np.full(W.K, 0.6, np.float32)                            # 蓄え（その土地の人が食べる1年ぶんを1とする）

    def quarter(self, m, ratio):
        """3か月ぶんの収穫と消費。ratio: 1年の収穫が、住む人の1年ぶんの何倍か。"""
        d = (self.reap - m) % 12
        d2 = (self.reap + 6 - m) % 12
        got = np.where(self.twice, 0.6 * (d < 3) + 0.4 * (d2 < 3), d < 3)
        self.food = np.clip(self.food + got * ratio - 0.25, 0, 1.5).astype(np.float32)

    def hungry(self, c):
        """マス c で、前の収穫を食べつくす月（つぎの収穫の前の3か月のどれか）。"""
        return int(self.reap[c] - 1 - self.W.rng.integers(3)) % 12
