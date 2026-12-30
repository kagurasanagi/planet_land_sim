"""地質時代の気候: 太陽・二酸化炭素・氷の歴史と、氷の分だけ下がる海面。

  1. 太陽は今より暗く、10億年で約9%明るくなる（Gough 1981）
  2. 緯度ごとのエネルギー収支で気温を解く。前の時代の気温から始めるので、同じ条件でも凍った状態と溶けた状態の両方が残る
     （係数は、地球の緯度ごとの年平均気温に、南緯50度より北で合わせた。誤差は1.5℃以内。南極は、まわりを回る海流で
     切り離されている効果が入らないので、4〜12℃暖かく出る）
  3. 二酸化炭素は、火山が出し、岩の風化が減らす（Walker et al. 1981）。暖かく雨の多い陸が多いほど風化が進む
     （Donnadieu et al. 2004: 大陸の分裂で雨が増えると寒冷化する）。侵食が速いほど新しい岩が地表に出て、風化も速い
     （West et al. 2005）。植物が陸に広がる前は、根や土の酸がないので風化が遅い。地球の今の地形と侵食の速さで 280ppm になるように合わせてある
  4. 氷河時代には、約10万年ごとの氷期と間氷期がある。1ステップ（100万年）より短いので、両方の氷と海面を求める
     氷の量は、降る雪と融ける量から氷床の流れを解いて決める（ice.py）。氷期の氷は、間氷期の氷から始めて9万年かけて
     寒くなる間に育った分、間氷期の氷は、それが2万1千年の間に融け残った分（どちらも地球の最近の氷期の長さ）
     氷期の冷え方は、二酸化炭素が濃い時代や、氷床の広がる陸がない時代には小さい
  5. 日光をはね返す割合（反射率、アルベド）は、陸・海・植物・雪・氷の広さと、それがある緯度で変わる。陸は海より明るいので、
     日ざしの強い低緯度に陸が集まると冷える。雲と空気が間にあるので、地表の明るさの違いは約3分の1に弱まって効く
     （Donohoe & Battisti 2011）。雲の量は緯度だけで決め、大陸の配置では変えない。地球の今の地形で、足し引きが0になる
"""
from __future__ import annotations

import numpy as np

from .climate import ClimateParams, to_mesh
from .ice import CoarseIce
from .life import green
from .mesh import R_KM, get_mesh

NB = 60
ICE_TO_WATER = 0.917 / 1.028
SPHERE = 4 * np.pi * R_KM ** 2


def greenhouse(co2):
    """二酸化炭素による温室効果の増え方 W/m2（280ppm との差）。濃いほど、対数よりも強く効く（Byrne & Goldblatt 2014）。"""
    x = np.log(co2 / 280.0)
    return 5.32 * x + 0.39 * x * abs(x)


class Ages:
    ALBEDO = (0.270, 0.017)     # 反射率 = a + b (3x^2 - 1) / 2（雲を含む。x は緯度の正弦）
    SNOW, SEA_ICE = 0.51, 0.56  # 雪に覆われた陸と、氷の張った海の反射率（同上）
    GROUND = (0.06, 0.15, 0.17, 0.38)       # 地表だけの反射率: 海、植物におおわれた陸、湿った裸地、乾いた裸地（よく使われる値の範囲から決めた）
    THROUGH = 0.32              # 地表の反射率の違いのうち、宇宙から見える割合（Donohoe & Battisti 2011: 雲と空気が、全球平均で68%弱める）
    SPREAD = (0.45, 0.30, 0.56) # 熱の南北の運ばれやすさ W/m2/K: 陸、海、低緯度の海への上乗せ
    OUTGAS = 21000.0            # 火山が出す二酸化炭素のうち、大気に残る分 ppm/Myr（全球凍結が数百万年続くように逆算した値）
    WEAR = 0.42                 # 風化の速さ ∝ 侵食の速さの何乗か（West et al. 2005 の 0.42±0.15）
    BARE = 0.25                 # 植物がないときの風化の速さ（今を1とする。GEOCARB III の値。COPSE は 0.15。Lenton et al. 2018）
    SPREAD_AGO = ((470, 445, 400, 350), (0.0, 0.15, 0.15, 1.0))     # 何百万年前に、植物の働きが今の何割まで広がったか（同上）
    GLACIAL = 6.2               # 地球の最寒期に、今より下がった気温の全球平均 ℃（Tierney et al. 2020 の約6℃）
    PARTS = (0.35, 0.25, 0.40)  # その内訳: 二酸化炭素など、ちりと植生、氷床と海面（IPCC 2007 の 2.8、約2、3.2 W/m2 の比）
    LGM_ICE = 26e6              # 地球の最寒期に増えていた氷床の広さ km2。氷床の分は、この惑星で増えた氷の広さに比例させる（地球の最寒期を上限とする）
    POLAR = (0.56, 2.2, 4)      # 寒くなり方の、緯度による違い = a + b |sin(緯度)|^n（全球平均が1）
    LAND = 1.50                 # 陸は海より冷えやすい。全球平均に対する陸の倍率（地球の最寒期の海面に合わせた）
    GROW = 90000.0              # 間氷期から最寒期までの年数（地球の最近の氷期）
    MELT = 21000.0              # 最寒期から今までの年数（同上）。最寒期の氷がこの間に融け、残ったものが間氷期の氷になる
    SEASON = (-5.0, 34.0)       # 季節の気温の振れ幅 ℃ = sin(緯度) × (a + b × 半径約2000km内の陸の割合)。climate.py の結果に合わせた

    def __init__(self, f=64, total=1000.0):
        self.m, self.total = get_mesh(f), total
        self.x = (np.arange(NB) + 0.5) / NB * 2 - 1                                   # sin(緯度)。どの帯も面積が等しい
        self.band = np.minimum(((np.sin(self.m.lat) + 1) / 2 * NB).astype(int), NB - 1)
        self.T = 28.0 - 46.0 * self.x ** 2
        self.co2, self.par = 400.0, ClimateParams()
        self.ref, self.earth = 1.0, 15.0                                             # 地球の風化の速さと、平均気温
        self.frozen = self.house = False
        self._land = self._M = None
        self.tone, self.plain = (np.zeros(NB), np.zeros(NB)), None                   # 陸と海の反射率の、地球の今の平均との差と、その平均
        self.albedo = self.albedo_bare = 0.3                                         # 惑星の反射率と、そのうち雪と氷を除いた分
        self.sheet = CoarseIce()                                                     # 氷床を解く粗い格子（約220km）
        g = self.sheet.m
        c = get_mesh(16)
        w = np.exp((c.pos_np.astype(float) @ c.pos_np.T - 1) / (1 - np.cos(2000 / R_KM))) * c.area_np
        self.near = w / w.sum(1, keepdims=True)
        self.lat32, self.band32 = g.lat, np.minimum(((np.sin(g.lat) + 1) / 2 * NB).astype(int), NB - 1)
        self.h_warm, self.h_cold, self.fall = np.zeros(g.n, np.float32), np.zeros(g.n, np.float32), 0.0
        self.v_warm = self.v_cold = 0.0
        self.look()

    def solar(self, t):
        return self.par.solar / (1 + 0.4 * (self.total - t) / 4570.0)

    def solve(self, S, co2, land, high, n=3):
        """緯度ごとの年平均気温（海面）を釣り合いへ進める。land: 帯ごとの陸の割合、high: 陸の平均の高さ m。"""
        x, P = self.x, self.par
        s2 = lambda deg: 2 - 3 * np.sin(np.radians(deg)) ** 2
        tilt = 0.477 * (s2(P.obliquity) / s2(23.44))                                 # 緯度による日射の差（傾きが大きいほど小さくなる）
        q = S / 4 * (1 - tilt * 0.5 * (3 * x * x - 1))
        ghg = greenhouse(co2)
        cap = 6.0                                                                    # 1回に進む幅（W/m2/K。小さいほど速い）
        base = self.ALBEDO[0] + self.ALBEDO[1] * (1.5 * x * x - 0.5)
        dry, wet = base + self.tone[0], base + self.tone[1]
        if self._land is None or not np.array_equal(self._land, land):               # 大陸の並びが変わったときだけ作り直す
            e = np.linspace(-1, 1, NB + 1)
            lf = np.interp(e, x, land)
            D = self.SPREAD[0] * lf + (self.SPREAD[1] + self.SPREAD[2] * (1 - e * e)) * (1 - lf)
            k = D * (1 - e * e) / (2 / NB) ** 2
            M = np.diag(k[:-1] + k[1:] + P.olr_b + cap) - np.diag(k[1:-1], 1) - np.diag(k[1:-1], -1)
            self._land, self._M = land.copy(), np.linalg.inv(M)
        M = self._M
        for _ in range(n):
            T = self.T
            snow, sea = self.white(T, high)
            al = (dry + snow * (self.SNOW - dry) + 0.16 * np.clip((-18 - T + 0.006 * high) / 12, 0, 1)) * land + (wet + sea * (self.SEA_ICE - wet)) * (1 - land)
            self.T = M @ (q * (1 - al) - P.olr_a + ghg + cap * T)
        self.albedo, self.albedo_bare = (float((q * a).sum() / q.sum()) for a in (al, dry * land + wet * (1 - land)))

    @staticmethod
    def white(T, high):
        """陸が雪に、海が氷におおわれる割合。T: 海面の気温、high: 陸の平均の高さ m。"""
        return np.clip((-1 - T + 0.006 * high) / 10, 0, 1), np.clip((-1 - T) / 5, 0, 1)

    def paint(self, z, rain, ago):
        """雪と氷のない地表の反射率を、緯度の帯ごとに求める。大陸の位置と広さ、砂漠と植物の広がりで変わる。"""
        on = np.flatnonzero(z > 0)
        b, a = self.band[on], self.m.area_np[on]
        P = rain[on] * np.clip(1 + 0.025 * (self.T.mean() - 15), 0.05, 2)
        g = green(self.T[b] - 0.006 * z[on], P, z[on], ago)
        sea, leaf, soil, sand = self.GROUND
        v = leaf * g + (soil + (sand - soil) * np.clip(1 - P / 0.6, 0, 1)) * (1 - g)
        return np.bincount(b, a * v, NB) / np.maximum(np.bincount(b, a, NB), 1e-12)

    def shade(self, z, rain, ago):
        """地表の反射率の、地球の今との差を、気温の式に渡す。"""
        self.tone = tuple(self.THROUGH * (v - self.plain) for v in (self.paint(z, rain, ago), self.GROUND[0]))

    def weather(self, z, rain):
        """岩の風化の速さ（地球の今を1とする）。z: 高さ m、rain: 平均気温15℃のときの雨 m/年（格子 f）。"""
        on = np.flatnonzero(z > 0)
        T, rain = self.T[self.band[on]] - 0.006 * z[on], rain[on]
        p = rain * 1000 * np.clip(1 + 0.025 * (self.T.mean() - 15), 0.05, 2)         # 寒いほど水のめぐりが弱い
        l = np.maximum(300 + 25 * T + 0.05 * T ** 3, 200)
        runoff = np.maximum(p - p / np.sqrt(0.9 + (p / l) ** 2), 0.02 * p) / 1000    # 蒸発散は Turc の式（surface.py と同じ）
        w = runoff ** 0.65 * np.exp((T - 15) / 13.7) * (T > -8)
        return float((w * self.m.area_np[on]).sum()) / self.ref

    def zones(self, z):
        land = z > 0
        a = np.bincount(self.band, self.m.area_np, NB)
        l = np.bincount(self.band, self.m.area_np * land, NB)
        return l / a, np.bincount(self.band, self.m.area_np * np.maximum(z, 0), NB) / np.maximum(l, 1e-9)

    def calibrate(self, z, rain):
        """地球の今の地形で、280ppm のときの風化を1とする。"""
        self.T, self.tone = 28.0 - 46.0 * self.x ** 2, (np.zeros(NB), np.zeros(NB))
        land, high = self.zones(z)
        self.solve(self.par.solar, 280.0, land, high, n=200)
        # 地球の今の、雪と氷のない所の平均の反射率。これとの差だけを足すので、ALBEDO を合わせ直さなくてよい
        snow, ice = self.white(self.T, high)
        w, s = land * (1 - snow), (1 - land) * (1 - ice)
        r = w * self.paint(z, rain, 0.0) + s * self.GROUND[0]
        self.plain = (r + 0.02 * r.sum() / (w + s).sum()) / (w + s + 0.02)           # 一面が雪の帯（南極）では、全体の平均に近づける
        self.shade(z, rain, 0.0)
        self.solve(self.par.solar, 280.0, land, high, n=200)
        self.ref, self.earth = 1.0, float(self.T.mean())
        self.ref = self.weather(z, rain)

    def step(self, t, dt, z, rain, volcano=1.0, wear=1.0):
        """1ステップ進める。volcano: 火山の盛んさ。wear: 陸の侵食の速さ（どちらも地球の今を1とする）。"""
        S, (land, high) = self.solar(t + dt), self.zones(z)
        self.at = S, land, high
        ago, k = self.SPREAD_AGO
        self.shade(z, rain, max(self.total - t - dt, 0.0))
        speed = wear ** self.WEAR * (self.BARE + (1 - self.BARE) * np.interp(t + dt - self.total, -np.array(ago), k))
        n = 24
        for _ in range(n):
            self.solve(S, self.co2, land, high, 6)
            w = self.weather(z, rain) * (self.co2 / 280.0) ** 0.3 * speed
            a = self.OUTGAS * dt / n
            self.co2 = float(np.clip((self.co2 + a * volcano) / (1 + a * w / self.co2), 5.0, 4e5))
        self.ice_step(z, rain)
        self.look()
        return self

    def probe(self, co2):
        """二酸化炭素が急に co2 ppm になって釣り合ったら、全球平均気温が何度変わるか。1ステップより短い変化を調べるためのもので、今の状態は変えない。"""
        keep, out = (self.T, self.albedo, self.albedo_bare), []
        for c in (self.co2, co2):
            self.solve(self.at[0], c, *self.at[1:], n=200)
            out.append(float(self.T.mean()))
        self.T, self.albedo, self.albedo_bare = keep
        return out[1] - out[0]

    def settle(self, t, z, rain):
        """はじめの二酸化炭素と気温を、その時代の太陽と大陸で釣り合う値にする（適当な値から始めると、すぐに全球凍結することがある）。"""
        self.co2, self.T = 3000.0, 28.0 - 46.0 * self.x ** 2
        for _ in range(20):
            self.step(t, 1.0, z, rain)

    def ice_step(self, z, rain):
        """間氷期と、氷期の最寒期の氷床。z: 海面からの高さ m、rain: 平均気温15℃のときの雨 m/年（どちらも格子 f）。"""
        S, f = self.sheet, self.m.f
        z = to_mesh(z.astype(np.float32), f, S.m.f)
        land = to_mesh((z > 0).astype(np.float32), S.m.f, 16)
        s = np.abs(np.sin(self.lat32))
        amp = s * np.maximum(self.SEASON[0] + self.SEASON[1] * to_mesh((self.near @ land).astype(np.float32), 16, S.m.f), 0)
        t = self.T[self.band32]
        wet = lambda T: np.clip(1 + 0.025 * (T - 15), 0.05, 2)                       # 寒いほど雨が少ない（weather と同じ）
        T = self.T.mean()
        p = to_mesh(rain.astype(np.float32), f, S.m.f) * wet(T)
        self.h_warm = S.grow(self.h_cold, z, t, amp, p, self.MELT)
        # 氷期の冷え方の全球平均。氷床が広がらなければ、氷の反射による分は冷えない（広さは前のステップの答えを使う）
        new = float(S.km2[(self.h_cold > 10) & (self.h_warm <= 10)].sum())
        gas = np.log(max(1 - 90 / self.co2, 190 / 280)) / np.log(190 / 280)          # 下がる量は 90ppm。もとが濃いほど効かない
        a, b, c = self.PARTS
        self.chill = self.GLACIAL * (a * gas + b + c * min(new / self.LGM_ICE, 1.0))
        cool = self.chill * self.LAND * (self.POLAR[0] + self.POLAR[1] * s ** self.POLAR[2])    # 高緯度ほど大きい
        # 最寒期には海が引いて、浅い海の底も陸になる（引く深さは、前のステップの答えを使う）
        self.h_cold = S.grow(self.h_warm, z, t, amp, p, self.GROW, sea=-self.fall, cool=cool, dry=1 - wet(T - self.chill) / wet(T))
        self.v_warm, self.v_cold = (float((h * S.km2).sum()) / 1000 for h in (self.h_warm, self.h_cold))
        self.fall = min(self.drop_of(float(S.km2[z <= 0].sum())), 1000.0)

    def look(self):
        """一覧や出来事に使う値。"""
        cold = self.T < -2.0
        self.ice_frac = float(self.sheet.km2[self.h_warm > 10].sum() / SPHERE)
        self.edge = float(np.degrees(np.arcsin(np.clip(1 - cold.mean(), 0, 1))))       # 海の氷の縁の緯度（南北の平均）
        self.frozen = bool(cold.all())
        self.mean = float(self.T.mean())

    @property
    def warmer(self):
        """地球の今より何度暖かいか（細かい地形づくりに渡す。極端な時代でも地図が作れる範囲に収める）。"""
        return float(np.clip(self.mean - self.earth, -3, 6))

    def drop_of(self, sea_km2):
        return max(self.v_cold - self.v_warm, 0.0) * ICE_TO_WATER / max(sea_km2, 1.0) * 1000.0

    def drop(self, area_np, ocean):
        """氷期の最寒期に、間氷期より海面が下がる高さ m。"""
        return self.drop_of(float(area_np[ocean].sum() / area_np.sum() * SPHERE))
