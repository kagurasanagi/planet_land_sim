"""大地の歴史に重ねて見せる、生き物の歴史（大陸の動きには影響しない）。

  生きた地表 : 雨と気温から植物の生産量を求め（Miami model、Lieth 1975）、その時代の植物が生えられる所だけを緑にする
  多様さ     : 海と陸の広さで決まる上限へ向かって増え、巨大な噴火のたびに減る
生き物の年代（植物の上陸など）は、地球の年代をそのまま借りている。計算で出したものではない。
"""
from __future__ import annotations

import numpy as np

# 目的の時代から数えた年代（百万年前）。地球の化石の記録から借りた値
ANIMALS, PLANTS, FORESTS, SEEDS = 540.0, 470.0, 385.0, 365.0
STEPS = [(ANIMALS, "目に見える大きさの動物が海で増える"), (PLANTS, "植物が陸に上がる"),
         (FORESTS, "最初の森ができる"), (SEEDS, "種子をもつ植物が、乾いた内陸へ広がる")]


def npp(T, P):
    """植物の生産量 g/m2/年（Miami model）。T: 年平均気温 ℃、P: 年降水量 m。"""
    return np.minimum(3000 / (1 + np.exp(1.315 - 0.119 * T)), 3000 * (1 - np.exp(-0.664 * P)))


def green(T, P, z, ago):
    """その時代に植物が地面をおおう割合 0〜1。ago: 目的の時代から何百万年前か。"""
    if ago > PLANTS:
        return np.zeros_like(T)
    g = np.clip(npp(T, P) / 1300.0, 0, 1)
    if ago > FORESTS:                                         # 低い湿った土地にだけ、背の低い植物
        k = (PLANTS - ago) / (PLANTS - FORESTS)
        return (0.25 + 0.3 * k) * g * np.clip((P - 0.6) / 0.6, 0, 1) * np.clip(1 - z / 600.0, 0, 1)
    if ago > SEEDS:                                           # 川や海の近くの湿った森
        return g * np.clip((P - 0.35) / 0.5, 0, 1) * np.clip(1.6 - z / 700.0, 0, 1)
    return g * np.clip(1.5 - z / 4500.0, 0, 1)


def sea_ice(T):
    """海の氷がおおう割合。T: 海面の年平均気温 ℃。"""
    return np.clip((-1.0 - T) / 6.0, 0, 1)


def surface_color(z, T, P, ice, ago):
    """宇宙から見た色（0〜255）。z: 海面からの高さ m、T: その場所の年平均気温 ℃、P: 年降水量 m、ice: 氷床か。"""
    lerp = lambda a, b, k: a + (b - a) * k[..., None]
    c = lambda *v: np.array(v, np.float32)
    dry = np.clip(1 - P / 0.9, 0, 1)
    land = lerp(c(118, 104, 92), c(206, 172, 122), dry)       # ぬれた岩は暗く、乾いた砂は明るい
    land = lerp(land, c(132, 120, 112), np.clip((z - 1800) / 2500, 0, 1))
    g = green(T, P, z, ago)
    leaf = lerp(c(142, 150, 78), c(34, 84, 42), np.clip(npp(T, P) / 2000.0, 0, 1))
    land = lerp(land, leaf, np.clip(g * 1.15, 0, 1))
    land = lerp(land, c(140, 140, 118), np.clip((2 - T) / 8, 0, 1) * 0.6)          # ツンドラ
    land = lerp(land, c(240, 244, 248), np.clip((-4 - T) / 5, 0, 1))               # 雪と氷
    land[ice] = c(244, 248, 252)
    d = np.clip(-z / 5500.0, 0, 1) ** 0.6
    sea = lerp(lerp(c(72, 150, 170), c(12, 38, 88), d), c(226, 235, 243), sea_ice(T))
    return np.clip(np.where((z > 0)[..., None], land, sea), 0, 255).astype(np.uint8)


class Life:
    """動物の多様さ（目的の時代の地球なみの広さなら1に近づく割合）。"""

    GROW = 0.12                 # 増える速さ /Myr（大量絶滅から約2千万年で戻るように決めた値）
    LAND_HALF = 0.5             # 上限は、面積の比の0.25乗（種と面積の関係）を、さらに弱めたもの
    MASS = 0.50                 # これを超えて減ったら「大量絶滅」と呼ぶ

    def __init__(self, total):
        self.total, self.n = total, 0.0

    def step(self, t, dt, shelf, lost=0.0):
        """shelf: 浅い海の広さ（地球の今を1とする）。lost: この間の噴火で消える割合。"""
        ago = self.total - t
        if ago > ANIMALS:
            return 0.0
        if self.n == 0.0:
            self.n = 0.05
        k = max(shelf, 0.05) ** (0.25 * self.LAND_HALF)
        self.n += self.GROW * dt * self.n * (1 - self.n / k)
        self.n *= 1 - lost
        return self.n


def extinction(km3_per_year):
    """巨大噴火の速さ → 絶滅する属の割合（Green et al. 2022 の回帰式 E = 4.73 + 21.02 R）。"""
    return float(np.clip((4.73 + 21.02 * km3_per_year) / 100.0, 0, 0.96))
