"""人口・作柄・疫病・税と国庫・技術・資源・都市。

単位: 1石 = 1人が1年に食べる穀物。生産 y = 2.1-0.8x 石/人（x = 人口/収容力）。だから人口が増えるほど、1人あたりの余りと税が減る
（Turchin & Nefedov の構造人口動態の簡単な形）。係数の多くは、次の値に合うように手で決めた。
  歳入/生産 : 明の最大8.6%、清2.1%（Broadberry, Guan & Li 2021）   軍費/歳入 : カスティーリャ 39〜72%（Drelichman & Voth）
  世界人口  : HYDE 3.2（Klein Goldewijk et al. 2017）           増加率 0.015/年（Turchin–Korotayev モデル）
"""
from __future__ import annotations

import numpy as np

from .forms import EMPIRE, F_TAX, REPUBLIC, USA

#        名前      地球での年代  広がる速さ  収容力  前提              場所の条件
TECH = [("青銅器", 5000, 0.040, 1.10, (), "銅"),
        ("文字", 5000, 0.022, 1.15, (), "人"),
        ("犂と灌漑", 4700, 0.050, 1.80, (), "人"),
        ("戦車", 3900, 0.080, 1.00, (0,), "馬"),
        ("鉄器", 3200, 0.018, 1.50, (0,), "鉄"),
        ("騎馬", 2900, 0.080, 1.00, (3,), "馬"),
        ("貨幣", 2600, 0.050, 1.05, (1,), "金"),
        ("集約農法", 2200, 0.018, 1.50, (4,), "人"),
        ("紙と印刷", 1400, 0.040, 1.00, (1,), "人"),
        ("羅針盤", 900, 0.080, 1.10, (4,), "港"),
        ("火薬", 850, 0.090, 1.00, (4,), "人"),
        ("品種改良", 900, 0.022, 1.60, (7,), "人")]
T = {t[0]: i for i, t in enumerate(TECH)}
MIL = np.array([0.10, 0, 0, 0.15, 0.20, 0.25, 0, 0, 0, 0, 0.25, 0])
RES = ["銅", "錫", "鉄", "金銀", "塩", "馬", "香料"]


class Economy:
    def __init__(self, W, res=None):
        self.W, S, K = W, W.S, W.K
        g = self.rng = np.random.default_rng([W.seed, 2])
        self.res = res[W.cell] if res is not None else self.guess()
        self.T = np.zeros((K, len(TECH)), bool)
        self.found = [None] * len(TECH)
        self.when = [W.start - t[1] + g.normal(0, 40 if t[1] >= 4700 else 130) for t in TECH]     # 発明の年（5000年前からの年数）
        self.tech(0, first=True)
        self.dmg = np.zeros(K, np.float32)
        self.N = np.where(W.ok, 0.85 * self.capa, self.capa).astype(np.float64)
        early = W.ok & (W.farm < W.start)
        self.N[early] = np.minimum(self.N[early], 0.05 * W.area[early])
        self.town = np.zeros(K)
        z = lambda v=0.0: np.full(S, v)
        self.gold, self.tau, self.paid, self.fd, self.elite = z(), z(0.25), z(1.0), z(), z(0.8)
        self.rev, self.out, self.coin, self.broke = z(), z(), z(0.95), np.zeros(S, int)
        self.land, self.trade, self.mine, self.army, self.pay = z(), z(), z(), z(), z()     # 歳入の内訳、軍費、貢納・賠償・略奪の出入り
        self.has = np.ones((S, 3))                                          # 青銅・鉄・馬が手に入るか
        # 作柄の波: 球の上の、なめらかな模様
        k = g.normal(size=(24, 3))
        k *= (6371 * 2 * np.pi / g.uniform(2500, 8000, 24) / np.linalg.norm(k, axis=1))[:, None]
        self.B = np.cos(W.pos @ k.T + g.uniform(0, 2 * np.pi, 24)).astype(np.float32) * np.sqrt(2 / 24)
        self.long = g.normal(size=24)
        self.cold = 0.0
        L = W.L
        aet = L.bio[6][W.cell]
        self.vary = (1 + 0.8 * (1 - np.clip(aet / 0.6, 0, 1)) - 0.4 * W.bigriver).astype(np.float32)
        self.sick, self.sus, self.plague = np.zeros(K, bool), np.ones(K, np.float32), None
        self.toll = np.zeros(K, np.float32)
        self.harvest = np.ones(K, np.float32)
        self.world = []                                                     # 10年ごとの、世界人口・最大都市など

    def guess(self):
        """資源の場所。地質の図がない時の代わり。"""
        W, g, L = self.W, self.rng, self.W.L
        c = W.cell
        r = np.zeros((W.K, len(RES)), np.float32)
        rel, u = L.relief[c], g.random((W.K, len(RES)))
        r[:, 0], r[:, 1], r[:, 2], r[:, 3] = (rel > 250) & (u[:, 0] < .15), (rel > 200) & (u[:, 1] < .02), u[:, 2] < .30, (rel > 300) & (u[:, 3] < .06)
        r[:, 4], r[:, 5], r[:, 6] = u[:, 4] < .08, W.steppe, (L.bio[0][c] > 24) & (L.bio[6][c] > .8)
        return r

    def start(self, s, parent, c):
        """国ができた時の、国庫など。"""
        if parent >= 0:
            k = min(self.N[c].sum() / max(self.W.pop_[parent], 1), 1.0)
            self.gold[s] = self.gold[parent] * k * 0.6
            self.gold[parent] *= 1 - k
            self.tau[s], self.coin[s], self.elite[s], self.rev[s] = 0.25, self.coin[parent], self.elite[parent] * 0.85, self.rev[parent] * k
            self.elite[parent] *= 0.85
        else:
            self.gold[s], self.tau[s], self.coin[s], self.elite[s], self.rev[s] = 0.03 * self.N[c].sum(), 0.25, 0.95, 0.8, 0.04 * self.N[c].sum()
        self.paid[s], self.fd[s], self.out[s], self.broke[s] = 1.0, 0.0, 0.0, 0

    # ---- 技術 ------------------------------------------------------------
    def tech(self, y, first=False):
        W, g = self.W, self.rng
        if first:
            self.gain = np.array([t[3] for t in TECH])
            self.T[W.ok & (W.farm > W.start + 1500)] |= np.array([t[1] >= 5000 and i == 0 for i, t in enumerate(TECH)])
        else:
            nb = W.nb
            for k, t in enumerate(TECH):
                if self.found[k] is None:
                    if y >= self.when[k] and all(self.found[q] for q in t[4]):
                        w = self.N * W.ok
                        for q in t[4]:
                            w = w * self.T[:, q]
                        w = w * {"銅": 0.05 + self.res[:, 0], "鉄": 0.1 + self.res[:, 2], "馬": 0.02 + self.res[:, 5], "金": 0.1 + self.res[:, 3], "港": W.port_ + 0.0}.get(t[5], 1.0)
                        if w.sum() > 0:
                            c = int(g.choice(W.K, p=w / w.sum()))
                            self.T[c, k] = True
                            self.T[nb[c][nb[c] >= 0], k] = True
                            self.found[k] = (y, c)
                            W.event(y, "技術", cell=c, val=k, size=300, mon=g.integers(12))
                    continue
                if g.random() < 5 / (500 if t[1] >= 4700 else 1200) and not self.T[:, k].all():      # 別の土地でも、独立に生まれる
                    w = self.N * W.ok * ~self.T[:, k]
                    for q in t[4]:
                        w = w * self.T[:, q]
                    if w.sum() > 0:
                        self.T[int(g.choice(W.K, p=w / w.sum())), k] = True
                m = (self.T[np.maximum(nb, 0), k] & (nb >= 0)).sum(1)
                q = 1.5 if t[5] == "馬" else 1.0
                p = 1 - (1 - t[2] * np.where(W.steppe, q, 1.0)) ** (5 * m)
                self.T[:, k] |= (g.random(W.K) < p) & (m > 0)
                if len(W.SI) and self.T[:, k].any():                        # 海ごしに
                    q = g.integers(0, len(W.SI), len(W.SI) // 40 + 1)
                    q = q[W.SD[q] < 200 + 0.12 * y]
                    self.T[W.SJ[q], k] |= self.T[W.SI[q], k]
                    self.T[W.SI[q], k] |= self.T[W.SJ[q], k]
        self.mil = (self.T * MIL).sum(1).astype(np.float32)
        self.mult = 0.125 * np.prod(np.where(self.T, self.gain, 1.0), 1)          # 全部そろうと約1.18
        self.capa = np.where(W.ok, W.cap0 * self.mult, W.cap0 * (0.25 + 0.35 * y / W.start))     # 農耕に向かない土地も、牧畜などで少しずつ増える

    # ---- 1年 ------------------------------------------------------------
    def year(self, y):
        W, g, S = self.W, self.rng, self.W.S
        if y % 5 == 0 and y:
            self.tech(y)
        # 作柄
        self.long = self.long * np.exp(-1 / 60) + g.normal(size=24) * np.sqrt(1 - np.exp(-2 / 60))
        if g.random() < 1 / 160:
            self.cold = g.uniform(0.08, 0.2)
            W.event(y, "冷害", val=self.cold, size=60, mon=g.integers(12))
        self.cold *= 0.6
        lat = np.abs(W.pos[:, 2])
        h = 1 + 0.13 * self.vary * (self.B @ g.normal(size=24).astype(np.float32)) + 0.05 * (self.B @ self.long.astype(np.float32)) - self.cold * (0.4 + lat)
        self.harvest = h = np.maximum(h, 0)                                   # 寒さと不作が重なっても、収穫は0より下がらない
        # 人口
        N, cap = self.N, self.capa * (1 - 0.5 * self.dmg)
        farm = W.ok & (W.farm >= W.start - y)
        cap = np.where(farm | ~W.ok, cap, 0.05 * W.area)
        x = N / np.maximum(cap, 1)
        self.x = x
        cs, os = W.cs, W.os
        chest = np.minimum(self.gold / np.maximum(self.rev, 1), 1)
        store = np.zeros(W.K)
        store[cs] = 0.08 * chest[os]
        lack = np.maximum(x - h - 0.05 - store - 0.05 * W.port_, 0) * farm
        die = np.minimum(0.4 * lack, 0.3)
        self.ratio = np.minimum((h + 0.05 + store + 0.05 * W.port_) / np.maximum(x, 0.3), 2.0) * np.where(farm, 1.0, 0.6)     # 1年の食べ物が、住む人の何年ぶんか
        N *= (1 + np.where(x < 1, 0.013 * (1 - x), 0.03 * (1 - x))) * (1 - die)
        self.dmg *= 0.95
        k = cs[W.civ[os] > 0]                                                # 内乱のあいだは、人が減り、土地が荒れる
        N[k] *= 0.985
        self.dmg[k] = np.minimum(self.dmg[k] + 0.05, 0.8)
        self.epidemic(y)
        # 国ごと: 飢饉
        A = np.flatnonzero(W.alive)
        pop = np.maximum(np.bincount(os, N[cs], S), 1)
        W.pop_ = pop
        dead = np.bincount(os, (N * die)[cs], S) / pop
        for s in A[(dead[A] > 0.035) & (W.n[A] >= 8)]:
            W.later(s, lambda s=int(s), v=dead[s]: W.event(y, "飢饉", s, cell=W.cap[s], val=v), W.season.hungry(W.cap[s]))
        # 税
        nx = np.clip(x[cs], 0, 1.4)
        per = np.maximum(2.1 - 0.8 * nx, 0.9)
        surplus = np.maximum(per - 1, 0.05)
        D = 800 + 500 * W.wri + 700 * W.bur
        near = np.where(W.port_[cs] & W.port_[W.cap[os]], 0.45, 1.0)
        dom = W.alien
        eff = np.exp(-W.way[cs] * near / D[os]) * (1 - 0.3 * dom) * (W.occ[cs] < 0)
        self.eff = eff
        adm = W.rulers.eff[:, 0]
        land = np.bincount(os, eff * N[cs] * surplus * h[cs] * (1 - 0.6 * self.dmg[cs]), S) * self.tau * (1 + 0.12 * adm) * (0.75 + 0.25 * W.bur) \
            * (1 - 0.2 * np.clip(self.elite - 1, 0, 2)) * np.where(W.civ > 0, 0.6, 1.0) * F_TAX[W.form] * np.where(W.con, 1.1, 1.0) * (0.65 + 0.35 * W.unions.force)
        tr = np.where(self.T[:, T["羅針盤"]], 1.6, 1.0) * np.where(self.T[:, T["貨幣"]], 1.4, 1.0) * (0.6 + 0.8 * y / W.start)
        goods = (self.res[:, 0] * 0.4 + self.res[:, 1] * 2.0 + self.res[:, 4] * 0.8 + self.res[:, 6] * 1.5)
        trade = np.bincount(os, (0.020 * self.town * (1 + 1.0 * W.port_) * (1 + 0.25 * W.roads.hub) + 1500 * goods)[cs] * tr[cs], S) * (0.5 + 0.5 * self.coin) * (1 + 0.5 * np.isin(W.form, (REPUBLIC, USA))) * (1 + 0.5 * W.wars.tradesum)
        mine = np.bincount(os, 9000.0 * self.res[cs, 3] * (0.4 + 0.6 * y / W.start), S)
        rev = (land + trade + mine)
        self.rev[A] = rev[A]
        self.land, self.trade, self.mine = land, trade, mine
        self.supply(y)
        # 支出
        men = W.wars.men
        lux = W.rulers.eff[:, 5]
        army = self.army = 5.0 * men * np.where(W.atwar, 1.2, 1.0)
        load = self.load = np.maximum(np.bincount(os, N[cs] * np.where(dom, 0.4, 1.0), S), 1)       # 異民族の土地は、兵も役人も少なくすませる
        rule = (0.007 * load + 0.12 * rev) * np.maximum(1 + 0.22 * np.log2(np.maximum(W.n, 1) / 8), 0.6) * (1 - 0.1 * np.clip(adm, -2, 2))
        court = (0.005 * load + 0.15 * rev) * (1 + 0.35 * np.clip(lux, -2, 2))
        out = army + rule + court
        self.out[A] = out[A]
        gold = self.gold + np.where(W.alive, rev - out + W.wars.flow, 0)
        self.pay += W.wars.flow
        W.wars.flow[:] = 0
        short = np.maximum(-gold, 0)
        # 足りない年: 貨幣の質を落とす
        money = 0.12 * pop * per_mean(per, os, S)
        coin = self.T[np.maximum(W.cap, 0), T["貨幣"]] & W.alive
        d = np.where(coin & (short > 0), np.minimum(0.06 * self.coin, short / np.maximum(money, 1)), 0)
        self.coin -= d
        gold = np.where(short > 0, np.minimum(-short + d * money, 0), gold)
        short = np.maximum(-gold, 0)
        self.paid = np.where(W.alive, np.clip(1 - short / np.maximum(army, 1), 0.2, 1), 1.0) * np.where(self.coin < 0.4, 0.9, 1)
        self.gold = np.maximum(gold, 0)
        self.fd += (np.clip(1 - self.paid, 0, 1) * 1.6 - self.fd) / 6
        self.fd = np.clip(self.fd, 0, 1)
        self.broke = np.where(short > 0.25 * rev, self.broke + 1, 0)
        for s in A[(self.broke[A] == 4) & (W.n[A] >= 5)]:
            W.later(s, lambda s=int(s): W.event(y, "破綻", s, cell=W.cap[s], val=float(self.coin[s])))
            W.leg[s] = max(W.leg[s] - 0.05, 0.05)
        self.tau = np.clip(self.tau + np.where(rev < out, 0.006, np.where(self.gold > 1.5 * rev, -0.006, 0)), 0.15, 0.42)
        rich = self.gold > 3 * rev                                            # 余りは、造営と制度の整備に使う
        W.leg += np.where(rich & W.alive, 0.01, 0)
        self.gold = np.where(rich, 3 * rev, self.gold)
        k = A[(self.coin[A] < 0.6) & (self.gold[A] > rev[A])]
        self.coin[k] = np.minimum(self.coin[k] + 0.05, 0.95)
        # 貴族の過剰と不穏
        xs = np.bincount(os, x[cs] * N[cs], S) / pop
        e = (self.elite * (1 + 0.016 * (xs - 0.6)) - 0.002 * (self.elite - 0.7)) * np.where(W.civ > 0, 0.95, 1.0) * (np.maximum(W.last_n, 1) / np.maximum(W.n, 1)) ** 0.3
        self.elite = np.clip(e, 0.5, 3)
        goal = 0.35 * np.clip((xs - 0.8) / 0.2, 0, 1.5) + 0.35 * np.clip(self.elite - 1, 0, 2) + 0.5 * self.fd + 0.15 * (self.tau / 0.25 - 1) + 0.15 * (0.95 - self.coin) - 0.3 * (W.leg - 0.5) + 0.15 * W.faith.rift \
            + 4 * dead
        W.unrest += (np.clip(goal, 0, 2) - W.unrest) / 5
        # 都市
        if y % 5 == 0:
            nb = W.nb
            same = (W.own[np.maximum(nb, 0)] == W.own[:, None]) & (nb >= 0)
            hin = N + (N[np.maximum(nb, 0)] * same).sum(1)
            peak = N >= (N[np.maximum(nb, 0)] * (nb >= 0)).max(1)                 # まわりの人を、いくつもの町で数えない
            t = 0.045 * hin * np.where(peak, 1.0, 0.15) * np.exp(0.25 * W.coast + 0.15 * W.river + 0.3 * W.bigriver) * (0.5 + 0.5 * y / W.start) * farm
            c = W.cap[A]
            t[c] += 0.28 * rev[A] * np.where(W.form[A] == EMPIRE, 1.3, 1.0)
            t = np.minimum(t, 0.5 * N + 0.35 * np.bincount(c, rev[A], W.K))
            self.town += (t - self.town) * np.where(t > self.town, 0.10, 0.12)
        if y % 5 == 2:                                                        # 混んだ所から、空いた隣へ
            nb = W.nb
            j = nb[np.arange(W.K), g.integers(0, 6, W.K)]
            k = (j >= 0) & W.ok
            i = np.flatnonzero(k)
            j = j[k]
            f = 0.02 * np.maximum(x[i] - x[j], 0) * np.minimum(N[i], self.capa[j]) * W.ok[j]
            k = f > 0
            i, j, f = i[k], j[k], f[k]
            np.subtract.at(N, i, f)
            np.add.at(N, j, f)
            W.folk.blend(j, i, f / np.maximum(N[j], 1))
        if y % 10 == 0:
            b = W.own < S
            self.world.append((y, N.sum(), self.town.max(), int((W.alive & (W.n >= 5)).sum()), int(W.wars.active()), float((N * b * (W.own >= 0)).sum() / max(N[W.own >= 0].sum(), 1))))

    def epidemic(self, y):
        """疫病。交易のある都市から始まり、密度の高い所を伝う。"""
        W, g, N = self.W, self.rng, self.N
        self.sus += (1 - self.sus) / 60                                      # 免疫のない世代が育つ
        if self.plague is None:
            big = y > 2000 and g.random() < 1 / 400
            if big or g.random() < 1 / 40:
                w = self.town * W.port_ + 1e-6
                c = int(g.choice(W.K, p=w / w.sum()))
                self.plague = dict(big=big, m0=(0.30 if big else 0.10) * np.exp(g.normal(0, 0.25)), y=y, c=c, dead=0.0, all=N.sum(), left=99 if big else 3)
                self.sick[:] = False
                self.sick[c] = True
                self.sus = np.minimum(self.sus, 1.0)
            else:
                return
        p, nb = self.plague, W.nb
        dens = N / W.area
        for _ in range(5):
            m = (self.sick[np.maximum(nb, 0)] & (nb >= 0)).any(1)
            new = m & ~self.sick & (g.random(W.K) < 0.5 * self.sus * np.minimum(1, dens / 2.0))
            if len(W.SI):
                q = g.integers(0, len(W.SI), len(W.SI) // 60 + 1)
                a, b = W.SI[q], W.SJ[q]
                new[b] |= self.sick[a] & (g.random(len(q)) < 0.3 * self.sus[b] * np.minimum(1, dens[b] / 2.0))
            if not new.any() and not self.sick.any():
                break
            r = p["m0"] * self.sus[new] * (0.5 + 0.5 * np.minimum(1, dens[new] / 5))
            p["dead"] += float((N[new] * r).sum())
            N[new] *= 1 - r
            self.town[new] *= 1 - 1.3 * np.minimum(r, .6)
            W.unrest[np.unique(W.own[new & (W.own >= 0) & (W.own < W.S)])] += 0.05
            self.sick |= new
            self.sus[new] = 0.15
            self.fresh = new
        p["left"] -= 1
        if p["left"] <= 0 or not self.fresh.any():
            r = p["dead"] / p["all"]
            if r > 0.004:
                W.event(y, "疫病", cell=p["c"], val=p["dead"], size=int(20 + 2000 * r), mon=g.integers(12))
            self.plague = None
            self.sick[:] = False

    def supply(self, y):
        """武器の材料と馬: 自分の土地にあるか、交易や同盟の相手から来るか。"""
        W, S = self.W, self.W.S
        cs, os = W.cs, W.os
        r = self.res[cs]
        own = lambda k: np.bincount(os, r[:, k], S) > 0
        w = W.wars
        if y % 5 == 0:
            i, j = w.pa, w.pb
            ok = (w.trd[i, j] > 0.3) | w.ally[i, j] if len(i) else np.zeros(0, bool)
            i, j = i[ok], j[ok]
            for n, v in enumerate((own(0) & own(1), own(2), own(5))):
                far = np.zeros(S, bool)
                far[i[v[j]]] = True
                far[j[v[i]]] = True
                self.has[:, n] = np.where(v, 1.0, np.where(far, 0.8, 0.45))

    def arms(self):
        """国ごとの軍事技術。材料がない国は、その技術を使いきれない。"""
        W = self.W
        k = np.maximum(W.cap, 0)
        t = self.T[k] * MIL
        return t[:, 0] * self.has[:, 0] + t[:, 3] * self.has[:, 2] + t[:, 4] * self.has[:, 1] + t[:, 5] * self.has[:, 2] + t[:, 10] * self.has[:, 1]


def resources(D, L, seed):
    """地質の図から、資源の場所（全球のマス × 7種）。銅・錫・金銀は造山帯、鉄は古い地殻、塩は乾いた土地に多い。割合は、ここで決めた値。"""
    from .people import parents
    g = np.random.default_rng([seed, 6])
    m, n = L.m, L.m.n
    p = parents(int(D["f"]), L.f)
    cnt = np.maximum(np.bincount(p, minlength=n), 1)
    mean = lambda k: np.bincount(p, np.asarray(D[k], float), n) / cnt
    orog, t, hc, age = mean("c_orog"), mean("orogt"), mean("c_hc"), mean("c_age")
    belt = np.clip(orog / 0.4, 0, 1)
    u = g.random((n, len(RES)))
    dry = np.clip(1 - L.bio[6] / 0.4, 0, 1)
    r = np.zeros((n, len(RES)), np.float32)
    r[:, 0] = u[:, 0] < 0.04 + 0.25 * belt * np.exp(-t / 400)                 # 銅
    r[:, 1] = u[:, 1] < 0.004 + 0.06 * belt * (hc > 38) * (t > 60)            # 錫
    r[:, 2] = u[:, 2] < 0.20 + 0.20 * (age > 900)                            # 鉄
    r[:, 3] = u[:, 3] < 0.012 + 0.09 * belt                                  # 金銀
    r[:, 4] = u[:, 4] < 0.04 + 0.20 * dry + 0.06 * L.sea_near * dry           # 塩
    r[:, 5] = np.isin(L.biome, (11, 12, 13, 16)) & (L.crop < 0.25)            # 馬
    r[:, 6] = (L.bio[0] > 24) & (L.bio[6] > 0.8) & (u[:, 6] < 0.5)            # 香料
    return r * L.land[:, None]


def per_mean(per, os, S):
    return np.bincount(os, per, S) / np.maximum(np.bincount(os, minlength=S), 1)
