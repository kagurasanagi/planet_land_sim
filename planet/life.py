"""大地の歴史に重ねて見せる、生き物の歴史（大陸の動きには影響しない）。

  生きた地表 : 気温に対して雨が足りるかを、ケッペンの気候区分の乾燥限界で測り、その時代の植物が生えられる所だけを緑にする
  多様さ     : 海の動物（化石に残る、貝やサンゴなどの属の数）。浅い海の広さで決まる上限へ向かって増え、大きな災害（peril.py）のたびに減る。
               陸の動物、植物、プランクトン、微生物は数えていない
生き物の年代（植物の上陸など）は、地球の年代をそのまま借りている。計算で出したものではない。
"""
from __future__ import annotations

import numpy as np

# 目的の時代から数えた年代（百万年前）。地球の化石の記録から借りた値
ANIMALS, PLANTS, FORESTS, SEEDS = 540.0, 470.0, 385.0, 365.0
STEPS = [(ANIMALS, "動物が海で増え始める", "骨や殻をもつ大きな動物が現れる節目。生物多様性は、ここから数え始める"),
         (PLANTS, "植物が陸に上がる", "背の低い植物が、低く湿った土地に広がる節目。根と土の酸で岩の風化が速まり、二酸化炭素が減っていく"),
         (FORESTS, "最初の森ができる", "幹と深い根をもつ木が現れる節目。川や海に近い湿った土地が森になる"),
         (SEEDS, "種子植物が内陸へ広がり始める", "水辺から離れても増えられる種子が現れる節目。乾いた内陸と高地も、少しずつ緑になる")]
# 植物の広がり方: 何百万年前に、(おおう割合の上限, 生えられる雨の下限 m/年, 生えられる高さの目安 m)。節目の間は、なめらかにつなぐ（広がりきる年代と値は、自分で決めた）
SPREAD = ((PLANTS, 430.0, FORESTS, SEEDS, 300.0), (0.0, 0.25, 0.60, 0.80, 1.0), (1.2, 0.8, 0.45, 0.25, -0.5), (150.0, 400.0, 1000.0, 1700.0, 4500.0))
BORROWED = "。時期は計算せず、地球の化石の年代を借りている"


def wetness(T, P):
    """雨の足り方。T: 年平均気温 ℃、P: 年降水量 m。

    ケッペンの気候区分の乾燥限界 20(T+7) mm/年（雨が一年を通して降るとき）を1とする。0.5より下は砂漠、1までは草原と低木、上は森。"""
    return P / (0.02 * np.maximum(T + 7, 3))


def green(T, P, z, ago):
    """その時代に植物が地面をおおう割合 0〜1。ago: 目的の時代から何百万年前か。

    低く湿った土地に生え始め、乾いた土地と高い土地へ、少しずつ広がる。app/shaders/terrain.hlsl の greenOf と同じ式。"""
    dens, dry, top = (np.interp(-ago, -np.array(SPREAD[0]), k) for k in SPREAD[1:])
    return dens * np.clip((wetness(T, P) - 0.15) / 0.75, 0, 1) * np.clip((T + 17) / 7, 0, 1) * np.clip((P - dry) / 0.5, 0, 1) * np.clip(1.5 - z / top, 0, 1)


def sea_ice(T):
    """海の氷がおおう割合。T: 海面の年平均気温 ℃。"""
    return np.clip((-1.0 - T) / 6.0, 0, 1)


def surface_color(z, T, P, ice, ago):
    """宇宙から見た色（0〜255）。z: 海面からの高さ m、T: その場所の年平均気温 ℃、P: 年降水量 m、ice: 氷床か。"""
    lerp = lambda a, b, k: a + (b - a) * k[..., None]
    c = lambda *v: np.array(v, np.float32)
    W = wetness(T, P)
    dry = np.clip((1.1 - W) / 0.8, 0, 1)
    land = lerp(c(118, 104, 92), c(206, 172, 122), dry)       # ぬれた岩は暗く、乾いた砂は明るい
    land = lerp(land, c(132, 120, 112), np.clip((z - 1800) / 2500, 0, 1))
    g = green(T, P, z, ago)
    leaf = lerp(c(150, 146, 82), c(34, 84, 42), np.clip((W - 0.45) / 1.8, 0, 1))
    leaf = lerp(leaf, c(112, 110, 74), np.clip((-3 - T) / 6, 0, 1))                # ツンドラの、こけと草
    land = lerp(land, leaf, np.clip(g * 1.15, 0, 1))
    top = -9 + 5.5 * np.clip((z - 1000) / 2500, 0, 1)                              # 低い土地は夏に雪がとけるので、高山より寒くないと白くしない
    land = lerp(land, c(240, 244, 248), np.clip((top - T) / 3.5, 0, 1))               # 雪と氷
    land[ice] = c(244, 248, 252)
    d = np.clip(-z / 5500.0, 0, 1) ** 0.6
    sea = lerp(lerp(c(72, 150, 170), c(12, 38, 88), d), c(226, 235, 243), sea_ice(T))
    return np.clip(np.where((z > 0)[..., None], land, sea), 0, 255).astype(np.uint8)


class Life:
    """海の動物の多様さ（浅い海が今の地球なみの広さなら、1に近づく割合）。"""

    GROW = 0.12                 # 増える速さ /Myr（大量絶滅から約2千万年で戻るように決めた値）
    LAND_HALF = 0.5             # 上限は、面積の比の0.25乗（種と面積の関係）を、さらに弱めたもの
    MASS = 0.40                 # これを超えて減ったら「大量絶滅」と呼ぶ（白亜紀末の約40%を境目にした）
    REFUGE = 0.15               # 全球凍結の間は、多様さの上限がこの倍率になる（氷の割れ目や温泉のまわりだけ。自分で決めた）

    def __init__(self, total):
        self.total, self.n = total, 0.0
        self.seen = 0                                         # 節目（STEPS）を、いくつ過ぎたか

    def news(self, t):
        """時刻 t までに新しく過ぎた節目。(時刻, 文, 理由) を返す。"""
        out = []
        while self.seen < len(STEPS) and self.total - STEPS[self.seen][0] <= t:
            ago, text, why = STEPS[self.seen]
            out.append((self.total - ago, text, why + BORROWED))
            self.seen += 1
        return out

    def step(self, t, dt, shelf, lost=0.0, frozen=False):
        """shelf: 浅い海の広さ（地球の今を1とする）。lost: この間の災害で消える割合。"""
        ago = self.total - t
        if ago > ANIMALS:
            return 0.0
        if self.n == 0.0:
            self.n = 0.05
        k = max(shelf, 0.05) ** (0.25 * self.LAND_HALF) * (self.REFUGE if frozen else 1.0)
        self.n = k / (1 + (k / self.n - 1) * np.exp(-self.GROW * dt))      # n' = GROW n (1 - n/k) の解。上限が急に下がっても、下から行き過ぎない
        self.n *= 1 - lost
        return self.n


def extinction(km3_per_year):
    """巨大噴火の速さ → 絶滅する属の割合（Green et al. 2022 の回帰式 E = 4.73 + 21.02 R）。"""
    return float(np.clip((4.73 + 21.02 * km3_per_year) / 100.0, 0, 0.96))
