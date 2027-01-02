"""国どうしの関係・外交の方針・戦争・講和・同盟・朝貢。

合わせた数字: 列強が戦争をしている年の割合 約48%、長さの平均 約3.4年（Woods & Baltzly 1915）、始めた側の勝ち 約55%（Lindley & Schildkraut）、
同盟が守られる割合 約75%（Leeds 2003）、1年に切れる割合 約7%（Jackson & Nei）。重みの多くは、ここで決めた値。
宣戦には大義がいる。国境・征服・資源・朝貢の戦争は、先に何年かかけて口実を整える（正当化）。しくみは歴史戦略ゲーム（Hearts of Iron IV の正当化、
Europa Universalis IV の請求権、Victoria 3 の開戦前の譲歩）を参考にした。年数や率は、ここで決めた値。
戦争で取ったマスは「占領」で、持ち主が変わるのは講和の時。だから国境は毎年ちらつかず、何年に誰がどこを得たかが残る。
時刻はすべて年の小数（1か月 = 1/12）。小さな戦争は3か月ぶんをまとめて引いて月を割りあて、口実づくりは毎月進める。1年ぶんの率は、1年ずつ計算していたときと同じ。
"""
from __future__ import annotations

import numpy as np

from .forms import ELECTED, F_ATT, F_DEF, KHAN, PAPAL
from .mesh import R_KM

STANCE = ["拡張", "守勢", "恭順", "内治", "通商"]
CB = ["国境", "征服", "奪回", "同胞", "朝貢", "独立", "内戦", "継承", "連合", "資源", "聖戦"]
CBI = {k: i for i, k in enumerate(CB)}
PACT = ["同盟", "朝貢", "属国", "合同", "封土"]                                  # 0 のほかは、lordk の番号と同じ
EASY = np.array([1.3, 0.7, 1.2, 1.1, 1.2, 0.6, 0.5, 0.8, 0.9, 1.2, 0.8])          # 終わりやすさ
JUST = ("奪回", "同胞", "聖戦", "継承")                                             # はじめから大義のある目的
LAPSE, BREAK, ABSORB, LOOSE = range(4)                                      # 主従の終わり方: 離れる、戦って離れる、主君の国に入る、同君連合が解ける
CLAIM = 25                                                                # 整えた口実が通用する年数
W_MAX = 2000


def part(p, n):
    """1年に起きる率 p を、1年の n 分の1の期間の率に直す。n 回くり返すと、もとの率になる。"""
    return 1 - (1 - np.minimum(p, 1.0)) ** (1 / n)


def long(t):
    """年の小数 → 「3年2か月」。"""
    n = max(int(round(t * 12)), 1)
    return (f"{n // 12}年" if n >= 12 else "") + (f"{n % 12}か月" if n % 12 else "")


def sig(x):
    return 1 / (1 + np.exp(-np.clip(x, -30, 30)))


class Wars:
    def __init__(self, W):
        self.W, S = W, W.S
        self.rng = np.random.default_rng([W.seed, 4])
        self.war = np.zeros((S, S), np.int16)
        self.truce = np.full((S, S), -1, np.float32)                         # 休戦の終わる時刻
        self.fr, self.gr, self.kin, self.trd = (np.zeros((S, S), np.float32) for _ in range(4))
        self.ally = np.zeros((S, S), bool)
        self.lord, self.lordk, self.lsince = np.full(S, -1), np.zeros(S, int), np.zeros(S)
        self.men, self.P, self.F, self.q = np.zeros(S), np.zeros(S), np.zeros(S), np.ones(S)
        self.flow, self.tradesum = np.zeros(S), np.zeros(S)
        self.stance, self.mom, self.foe, self.thr = np.zeros(S, int), np.zeros(S), np.full(S, -1), np.full(S, -2.0)
        self.old_n, self.grow = np.zeros(S), None                            # 30年ごとの国の広さと、その間の広がり方
        self.pairs, self.gr0, self.fr0 = None, 0.0, 0.0                       # 同盟の組、宣戦のときの恨みと仲（理由を書くため）
        self.id, self.count = {}, 0                                          # 戦争の番号 → 中身。番号は使い回すので、何番目の戦争かを no に持つ
        self.side = np.zeros((W_MAX, S), np.int8)                            # 戦争ごとの、国の側（1 攻めた側、2 守った側、0 関係なし）
        self.free = list(range(W_MAX - 1, 0, -1))
        self.soon = [[] for _ in range(12)]                                  # 月ごとの、これから起きる占領
        self.odds = {}                                                       # (国, 相手) → 国力の比。年の初めの値
        self.pay = []                                                        # 賠償 (払う uid, 席, 受ける uid, 席, 額, 終わる年)
        self.wlog, self.pacts, self.open = [], [], {}
        self.pa = self.pb = np.zeros(0, int)
        self.sea = np.zeros(0, int)                                          # 海ごしに近い国の組（小さい席 × S + 大きい席）
        self.lost = np.full(W.K, -1)                                         # 前の持ち主（uid）と、失った年
        self.lost_y = np.zeros(W.K, int)
        self.armies = None                                                   # 大きな戦争の軍（armies.py）。国の準備ができてから作る
        self.plot, self.claim = {}, {}                                       # 口実を作っている国の席 → 中身、(国, 相手) → 口実が通用する最後の年

    def active(self):
        return len(self.id)

    # ---- 国の出入り --------------------------------------------------------
    def start(self, s, parent, y):
        W = self.W
        self.fr[s], self.fr[:, s], self.gr[s], self.gr[:, s] = -0.1, -0.1, 0, 0
        self.lord[s], self.stance[s], self.mom[s], self.foe[s], self.old_n[s] = -1, 3, 0, -1, W.n[s]
        self.men[s] = 0.006 * W.pop_[s]
        if parent >= 0:
            self.fr[s, parent] = self.fr[parent, s] = -0.3
            self.gr[parent, s] = 0.4

    def end_state(self, s, y):
        for w in {int(v) for v in np.unique(self.war[s]) if v}:
            if w in self.id:
                a, b = self.id[w]["A"], self.id[w]["B"]
                if s in (a[0], b[0]):
                    self.finish(w, y, 0.0, gone=s)
                else:
                    self.leave(w, s)
        self.war[s], self.war[:, s] = 0, 0
        for t in np.flatnonzero(self.ally[s]):
            self.pact(0, s, int(t), y, False)
        self.ally[s], self.ally[:, s] = False, False
        self.truce[s], self.truce[:, s] = -1, -1
        self.kin[s], self.kin[:, s], self.trd[s], self.trd[:, s] = 0, 0, 0, 0
        if self.lord[s] >= 0:
            self.unbind(s, y)
        for t in np.flatnonzero(self.lord == s):
            self.unbind(int(t), y)
        self.men[s] = self.P[s] = self.F[s] = 0
        self.foe[self.foe == s] = -1
        self.pay = [p for p in self.pay if s not in (p[1], p[3])]

    def neighbors(self, s):
        return [int(t) for t in np.r_[self.pb[self.pa == s], self.pa[self.pb == s]] if self.W.alive[t] and t != s]

    def pact(self, kind, a, b, y, on):
        """盟約や従属の、期間の記録。kind: PACT の番号。"""
        W = self.W
        k = (kind, int(W.uid[a]), int(W.uid[b]))
        if kind == 0 and k[1] > k[2]:
            k = (kind, k[2], k[1])
        if on:
            self.open.setdefault(k, W.now)
        elif k in self.open:
            self.pacts.append((k[0], k[1], k[2], self.open.pop(k), W.now))

    def rename(self, old, new, y):
        """国の番号が替わったとき、続いている戦争・盟約・貢納・失地の記録を引き継ぐ。"""
        for d in self.id.values():
            for k in ("ua", "ud"):
                if d[k] == old:
                    d[k] = new
        for k in [k for k in self.open if old in k[1:]]:
            self.pacts.append((*k, self.open.pop(k), self.W.now))
            a, b = (new if v == old else v for v in k[1:])
            self.open[(k[0], min(a, b), max(a, b)) if k[0] == 0 else (k[0], a, b)] = self.W.now
        self.pay = [tuple(new if i in (0, 2) and v == old else v for i, v in enumerate(p)) for p in self.pay]
        for p in self.armies.taken:
            p[0], p[2] = (new if v == old else v for v in (p[0], p[2]))
        self.lost[self.lost == old] = new
        for p in self.plot.values():
            for k in ("ua", "ud"):
                if p[k] == old:
                    p[k] = new
        self.claim = {tuple(new if v == old else v for v in k): z for k, z in self.claim.items()}

    def bind(self, s, lord, kind, y):
        """従属: 1 朝貢、2 属国、3 同君連合、4 封土（主君から任された領地）。"""
        if self.lord[lord] >= 0:
            lord = int(self.lord[lord])
        if lord == s or self.war[s, lord]:
            return
        for t in np.flatnonzero(self.lord == s):                              # 入れ子は1段まで
            self.unbind(int(t), y)
            if t != lord and not self.war[t, lord] and self.lord[lord] < 0:
                self.lord[t], self.lordk[t], self.lsince[t] = lord, 1, self.W.now
                self.pact(1, int(t), lord, y, True)
        if self.lord[s] >= 0:
            self.unbind(s, y)
        if self.ally[s, lord]:
            self.pact(0, s, lord, y, False)
            self.ally[s, lord] = self.ally[lord, s] = False
        self.lord[s], self.lordk[s], self.lsince[s] = lord, kind, self.W.now
        self.pact(kind, s, lord, y, True)

    def unbind(self, s, y):
        l = int(self.lord[s])
        if l >= 0:
            self.pact(int(self.lordk[s]), s, l, y, False)
        self.lord[s], self.lordk[s] = -1, 0

    # ---- 戦争の始まり --------------------------------------------------------
    def begin(self, a, d, y, cb, goal, why="", more=()):
        W, g = self.W, self.rng
        if a == d or self.war[a, d] or not self.free or not len(goal):
            return 0
        w = self.free.pop()
        for s, t in ((a, d), (d, a)):
            if self.lord[s] == t:
                self.unbind(s, y)
        if self.ally[a, d]:
            self.ally[a, d] = self.ally[d, a] = False
            self.pact(0, a, d, y, False)
        self.count += 1
        self.id[w] = dict(no=self.count, big=False, bs=0.0, A=[a], B=[d], y=W.now, cb=CBI[cb], hw=0.28 * np.exp(g.normal(0, 0.6)) * EASY[CBI[cb]], goal=np.asarray(goal), V=float(self.value(goal).sum()),
                          VA=float(self.value(W.cells_of(a)).sum()), VB=float(self.value(W.cells_of(d)).sum()), za=g.normal(0, 0.45), zd=g.normal(0, 0.45), ea=0.0, ed=0.0,
                          ua=int(W.uid[a]), ud=int(W.uid[d]), na=int(W.n[a]), nd=int(W.n[d]))
        self._link(w)
        self.gr0, self.fr0 = float(self.gr[a, d]), float(self.fr[a, d])         # 宣戦の理由を書くための、開戦前の恨みと仲
        self.gr[d, a] = min(self.gr[d, a] + 0.2, 1)
        self.fr[a, d] = self.fr[d, a] = min(self.fr[a, d], -0.4)
        self.trd[a, d] = self.trd[d, a] = 0
        W.atwar[[a, d]] = True
        civil = cb in ("内戦", "独立")
        if not civil and max(W.n[a], W.n[d]) >= 5:
            W.event(y, "宣戦", a, d, cell=int(goal[0]), val=CBI[cb], hint=why)
        # 味方
        for side, lead, other, p0 in (("B", d, a, 0.75), ("A", a, d, 0.30)):
            m = [(int(t), p0) for t in np.flatnonzero(self.ally[lead])] + [(int(t), 1.0) for t in np.flatnonzero((self.lord == lead) & (self.lordk >= 2))]
            if self.lord[lead] >= 0 and side == "B" and not civil:
                m.append((int(self.lord[lead]), 0.7 if self.lordk[lead] == 1 else 0.95))
            for t, p in m:
                if t in (a, d) or not W.alive[t] or self.war[t].any() and g.random() < 0.5 or self.ally[t, other] or self.lord[t] == other or self.lord[other] == t:
                    continue
                if civil and p < 1:
                    p = 0.15
                if t in self.id[w]["A"] or t in self.id[w]["B"] or self.war[t, other]:
                    continue
                if any(self.lord[t] == e or self.lord[e] == t or self.ally[t, e] for e in self.id[w]["A" if side == "B" else "B"]):
                    continue
                if g.random() < p:
                    self.id[w][side].append(t)
                    self._link(w)
                    W.atwar[t] = True
                    if W.n[t] >= 8:
                        W.event(y, "参戦", t, lead, cell=W.cap[t], hint="同盟の約束" if self.ally[t, lead] else "主君への務め" if self.lord[t] == lead and self.lordk[t] == 4 else "同じ君主をいただく国" if self.lord[t] == lead and self.lordk[t] == 3 else "属国のつとめ" if self.lord[t] == lead else "従う国を守るため")
                elif side == "B" and p0 == p and self.ally[t, lead]:             # 見捨てた
                    self.ally[t, lead] = self.ally[lead, t] = False
                    self.pact(0, t, lead, y, False)
                    self.fr[t, lead] = self.fr[lead, t] = -0.3
        for t in more:                                                       # 一緒に攻める国（連合、聖戦）
            r = self.id[w]
            if self.war[t, d] == 0 and t not in r["A"] + r["B"] and not any(self.war[t, e] for e in r["A"]) and not any(self.ally[t, e] or self.lord[t] == e or self.lord[e] == t for e in r["B"]):
                r["A"].append(t)
                self._link(w)
                W.atwar[t] = True
        self.armies.raise_(w)
        return w

    def _link(self, w):
        r = self.id[w]
        self.side[w, r["A"]], self.side[w, r["B"]] = 1, 2
        for s in r["A"]:
            for t in r["B"]:
                if self.war[s, t] == 0:
                    self.war[s, t] = self.war[t, s] = w

    def leave(self, w, s):
        r = self.id[w]
        for k in "AB":
            if s in r[k]:
                r[k].remove(s)
        self.armies.leave(w, s)
        self.side[w, s] = 0
        self.war[s][self.war[s] == w] = 0
        self.war[:, s][self.war[:, s] == w] = 0
        W = self.W
        c = np.flatnonzero((self.W.occw == w) & ((W.occ == s) | (W.own == s)))
        W.occ[c], W.occw[c] = -1, 0
        W.atwar[s] = self.war[s].any()

    def value(self, c):
        return self.W.eco.N[c] + 4000

    # ---- 1年 ------------------------------------------------------------
    def year(self, y):
        W, g, S = self.W, self.rng, self.W.S
        own = W.own
        a = np.flatnonzero(W.alive)
        eff = W.rulers.eff
        # 隣り合う国の組
        x, z = own[W.EI], own[W.EJ]
        k = (x != z) & (x >= 0) & (z >= 0) & (x < S) & (z < S)
        x, z = x[k], z[k]
        key, i = np.unique(np.minimum(x, z).astype(np.int64) * S + np.maximum(x, z), return_inverse=True)
        road = np.bincount(i, W.roads.q[k] > 0.4, len(key)) > 0             # 街道が国境をこえている
        if y % 10 == 0 and len(W.SI):
            x, z = own[W.SI], own[W.SJ]
            k = (x != z) & (x >= 0) & (z >= 0) & (x < S) & (z < S) & (W.SD < 250 + 0.12 * y)
            self.sea = np.unique(np.minimum(x, z)[k].astype(np.int64) * S + np.maximum(x, z)[k])
        if len(self.sea):
            q = self.sea[~np.isin(self.sea, key)]
            q = q[W.alive[q // S] & W.alive[q % S]]
            key, road = np.r_[key, q], np.r_[road, np.zeros(len(q), bool)]
        self.pa, self.pb = key // S, key % S
        pa, pb = self.pa, self.pb
        near = W.folk.near(W.rul[pa], W.rul[pb]) if len(pa) else np.zeros(0)
        # 気持ちの移り変わり
        gr = np.maximum(self.gr[pa, pb], self.gr[pb, pa])
        R = W.faith
        goal = 0.35 * near + 0.20 * R.near(R.sf[pa], R.sf[pb]) - 0.25 * R.clash(R.sf[pa], R.sf[pb]) + 0.4 * self.ally[pa, pb] + 0.2 * self.trd[pa, pb] + 0.3 * self.kin[pa, pb] - 0.8 * gr - 0.15 * (self.war[pa, pb] > 0)
        f = self.fr[pa, pb]
        f = f + 0.05 * (goal - f)
        self.fr[pa, pb] = self.fr[pb, pa] = f
        if y % 5 == 0:
            self.gr *= 0.918                                                  # 半減期 約40年
            self.kin *= 0.905
        t = self.trd[pa, pb]
        up = (self.war[pa, pb] == 0) & (g.random(len(pa)) < 0.02 * (1 + road) * (1 + 2 * ((self.stance[pa] == 4) | (self.stance[pb] == 4))) * (1 + f)) & (t == 0)
        t = np.where(up, 0.05, np.where(t > 0, np.minimum(t + 0.05, 1), 0)) * (self.war[pa, pb] == 0)
        self.trd[pa, pb] = self.trd[pb, pa] = t
        self.tradesum = np.minimum(np.bincount(pa, t, S) + np.bincount(pb, t, S), 4) / 4
        # 兵と国力
        gold, rev = W.eco.gold, np.maximum(W.eco.rev, 1)
        tr = np.clip(gold / rev, 0, 2)
        self.tr = tr
        arms = W.eco.arms()
        self.mil = arms
        afford = 0.60 * rev / 5.0
        want = 0.012 * W.pop_ * (0.4 + 1.2 * W.Ub) * np.where(W.atwar, 1.6, 1.0) * np.where(W.form == KHAN, 5.0, np.where(W.form == PAPAL, 0.5, 1.0)) * (0.7 + 0.3 * W.unions.force)      # 州の多い国は、中央に集まる兵が少ない
        want = np.minimum(want, afford * np.where(W.atwar, 1.5, 1.0) + 0.1 * gold / 5)
        self.men[a] += 0.2 * (want[a] - self.men[a])
        F = self.men / 1000
        F = np.where(F > 50, 50 * (np.maximum(F, 1) / 50) ** 0.6, F)
        q = np.clip(1 + 0.11 * eff[:, 1] + 0.12 * W.court.arm, 0.5, 1.6) * np.where(W.con, 1.1, 1.0) * W.eco.paid ** 0.5 * (0.6 + 0.8 * W.leg) * np.where(W.civ > 0, 0.55, 1.0)
        self.F = np.where(W.alive, F * (1 + 1.3 * arms), 0)
        self.q = q
        self.P = self.F * q
        self.D = (850 + 900 * y / W.start) * (1 + 0.6 * W.wri) * np.where(W.form == KHAN, 1.5, 1.0)
        self.outlook(y, a)
        self.bonds(y, a)
        if y % 5 == 0:
            self.leagues(y, a)
        self.declare(y)
        self.men[W.atwar & (self.armies.field <= 0)] *= 0.95                   # 軍を出している国の損害は、軍ごとに数える
        self.armies.start_year(y)
        W.atwar[:] = False
        for r in self.id.values():
            W.atwar[r["A"]] = W.atwar[r["B"]] = True
        # 賠償
        if self.pay:
            keep = []
            for p in self.pay:
                if W.uid[p[1]] == p[0] and W.uid[p[3]] == p[2] and y < p[5]:
                    v = min(p[4], 0.4 * rev[p[1]])
                    self.flow[p[1]] -= v
                    self.flow[p[3]] += v
                    keep.append(p)
            self.pay = keep
        self.mom *= 0.9
        if y % 30 == 0:
            self.grow = (W.n - self.old_n) / np.maximum(self.old_n, 1)
            self.old_n = W.n.astype(float).copy()

    def month(self, y, m):
        if self.plot:
            self.scheme(y)
        if self.armies.taken:
            self.armies.captives()
        if self.id:
            if m % 3 == 0:
                self.fight(y, m)
            self.armies.month(y, m)
            self.capture(m)
            self.peace(y, m)

    def reachto(self, s, c):
        """国 s の都から、マス c へ兵を送った時の、力の残り方。"""
        W = self.W
        d = np.arccos(np.clip((W.pos[W.cap[s]] * W.pos[c]).sum(-1), -1, 1)) * R_KM * W.roads.cut(s, c)
        return np.maximum(0.1, np.exp(-d / (self.D[s] * np.where(W.port_[c], 1.35, 1.0))))

    def outlook(self, y, a):
        """脅威と、外交の方針。"""
        W, g, S = self.W, self.rng, self.W.S
        A, B = np.r_[self.pa, self.pb], np.r_[self.pb, self.pa]
        self.A, self.B = A, B
        P = np.maximum(self.P, 0.05)
        if len(A):
            r = np.log(P[B] * self.reachto(B, W.cap[A]) / P[A])
            safe = self.ally[A, B] | (self.lord[A] == B) | (self.lord[B] == A) | (self.kin[A, B] > 0.4)
            self.thr[:] = -2
            np.maximum.at(self.thr, A[~safe], r[~safe])
            o = np.lexsort((r, A))
            k = o[~safe[o]]
            self.foe[:] = -1
            self.foe[A[k]] = B[k]                                             # 一番こわい隣（最後に書いたものが残る）
            opp = np.full(S, -1.0)
            np.maximum.at(opp, A[~safe], np.clip(np.log(P[A] * self.reachto(A, W.cap[B]) / P[B])[~safe], -1, 2))
        else:
            opp = np.full(S, -1.0)
            self.thr[:] = -2
        k = a[(W.hand[a] >= y - 1) | ((W.uid[a] + y) % 5 == 0)]
        if len(k):
            e = W.rulers.eff[k]
            adm, mil, dip, amb = e[:, 0], e[:, 1], e[:, 2], e[:, 3]
            t, u, th = self.tr[k], W.unrest[k], self.thr[k]
            sc = np.stack([0.8 * amb + 0.5 * mil + 0.4 * t + 0.35 * opp[k] + 0.4 * self.mom[k] - 0.8 * u - 0.35,
                           0.5 * dip + 1.0 * th - 0.3 * amb + 0.2,
                           1.5 * (th - 1.0) - 0.8 * amb + 0.4 * dip,
                           0.7 * adm + 1.5 * u - 0.4 * t - 0.3 * amb + 0.6,
                           0.5 * dip + 0.8 * W.port[k] + 0.6 * self.tradesum[k] - 0.3 * mil - 0.1], 1)
            self.stance[k] = (sc + g.gumbel(0, 0.3, sc.shape)).argmax(1)

    def bonds(self, y, a):
        """婚姻、朝貢と属国の移り変わり。"""
        W, g = self.W, self.rng
        A, B = self.pa, self.pb
        if len(A):
            mon = ~np.isin(W.form, ELECTED)
            f = self.fr[A, B]
            p = 0.012 * (1 + 2 * self.ally[A, B]) * (1 + 0.3 * np.clip(W.rulers.eff[A, 2] + W.rulers.eff[B, 2], -2, 2)) * (f > 0) * mon[A] * mon[B] * (self.war[A, B] == 0)
            for i in np.flatnonzero(g.random(len(A)) < p):
                s, t = A[i], B[i]
                self.kin[s, t] = self.kin[t, s] = min(1, self.kin[s, t] + 0.5)
                self.fr[s, t] = self.fr[t, s] = self.fr[s, t] + 0.15
        P = np.maximum(self.P, 0.05)
        v = np.flatnonzero(W.alive & (self.lord >= 0))
        lv = np.maximum(self.lord[v], 0)
        xs = np.log(P[lv] * self.reachto(lv, np.maximum(W.cap[v], 0)) / P[v])
        for s, x in zip(v.tolist(), xs.tolist()):
            l, k = int(self.lord[s]), int(self.lordk[s])
            if l < 0:
                continue
            if not W.alive[l] or not W.alive[s]:
                self.unbind(s, y)
                continue
            share = (0, 0.04, 0.10, 0.05, 0.10)[k]
            self.flow[s] -= share * W.eco.rev[s]
            self.flow[l] += share * W.eco.rev[s]
            r, act = g.random(), -1
            age = y - self.lsince[s]
            if k == 1 and r < 0.015 + 0.10 * (x < 0.4):
                act = LAPSE
            elif k == 2 and r < 0.006 + 0.10 * (x < 0.2) + 0.05 * (W.civ[l] > 0):
                act = BREAK
            elif k == 2 and age > 30 and g.random() < 0.012 * (1 + float(W.folk.near(W.rul[s], W.rul[l]))) and W.n[l] > W.n[s] and self.touch(l, s):
                act = ABSORB
            elif k == 3:
                if W.hand[s] >= y - 1 and g.random() < 0.08:
                    act = LOOSE
            elif k == 4:                                                       # 封土
                if r < 0.003 + 0.06 * (x < 0) + 0.05 * (W.civ[l] > 0) * (x < 1) + 0.03 * (W.leg[l] < 0.3):
                    act = BREAK if g.random() < 0.6 else LAPSE
                elif age > 25 and g.random() < 0.004 * (1 + 2 * W.bur[l]) * (W.leg[l] > 0.5) and self.touch(l, s):
                    act = ABSORB
            if act >= 0:
                W.later(s, "tie", s, l, k, x, act)
        # 恭順の国が、強い隣に使いを出す
        k = a[(self.stance[a] == 2) & (self.lord[a] < 0) & (self.foe[a] >= 0) & W.alive[a]]
        for s in k[g.random(len(k)) < 0.10]:
            W.later(s, "submit", s, self.foe[s])

    def tie(self, s, l, k, x, what, y):
        """主従の終わり。決まったときと同じ主従のままなら起きる。k: 主従の種類、x: 国力の比の対数。"""
        if self.lord[s] != l or self.lordk[s] != k or not self.W.alive[l]:
            return
        if what == LOOSE:
            self.unbind(s, y)
        else:
            (self.lapse, self.break_away, self.absorb)[what](s, l, y, x)

    def lapse(self, s, l, y, x):
        self.unbind(s, y)
        self.gr[l, s] = min(self.gr[l, s] + 0.3, 1)
        if self.W.n[l] >= 12:
            self.W.event(y, "離脱", s, l, cell=self.W.cap[s], val=1, hint="宗主国の力が弱まった" if x < 0.4 else "目立った条件はなく、偶然")

    def break_away(self, s, l, y, x):
        W = self.W
        self.unbind(s, y)
        W.event(y, "離脱", s, l, cell=W.cap[s], val=2, hint="宗主国の内乱の隙" if W.civ[l] > 0 else "宗主国の力が弱まった" if x < 0.2 else "目立った条件はなく、偶然")
        self.begin(l, s, y, "独立", W.cells_of(s))

    def absorb(self, s, l, y, x):
        W = self.W
        age, kind = W.now - self.lsince[s], int(self.lordk[s])
        self.unbind(s, y)
        W.event(y, "併合", l, s, cell=W.cap[s], hint=f"属国になって{age:.0f}年たち、宗主国に組みこまれた" if kind != 4 else f"領地を任されて{age:.0f}年たち、主君が直接治めるようにした")
        W.transfer(W.cells_of(s), l, y, war=False)

    def submit(self, s, l, y):
        W = self.W
        if W.alive[l] and not self.war[s, l] and self.lord[l] < 0 and self.lord[s] < 0:
            kind = 2 if W.folk.near(W.rul[s], W.rul[l]) > 0.5 and W.n[s] <= 12 and self.rng.random() < 0.5 else 1
            self.bind(s, l, kind, y)
            if self.lord[s] == l and max(W.n[l], W.n[s]) >= 12:
                W.event(y, "朝貢" if kind == 1 else "属国", s, l, cell=W.cap[s], hint="強い隣国をおそれ、みずから従った")

    def touch(self, a, b):
        return bool(((self.pa == min(a, b)) & (self.pb == max(a, b))).any())

    def leagues(self, y, a):
        """同じ相手をこわがる国どうしの同盟と、覇者に対する連合。"""
        W, g = self.W, self.rng
        i, j = np.nonzero(self.ally)
        i, j = i[i < j], j[i < j]
        if len(i):
            same = (self.foe[i] == self.foe[j]) & (self.foe[i] >= 0)
            p = np.where(self.fr[i, j] < -0.2, 0.25, np.where(same, 0.05, 0.07)) + 0.05 * ((W.hand[i] > y - 5) | (W.hand[j] > y - 5))
            for k in np.flatnonzero(g.random(len(i)) < 1 - (1 - p) ** 5):
                W.later(i[k], "part_ways", i[k], j[k])
        num = self.ally.sum(1)
        k = a[(self.thr[a] > 0.1) & (self.foe[a] >= 0) & (num[a] < 3) & (self.lord[a] < 0) & W.alive[a]]
        k = k[np.lexsort((g.random(len(k)), self.foe[k]))]
        s, t = k[:-1], k[1:]
        q = (self.foe[s] == self.foe[t]) & ~self.ally[s, t] & (self.war[s, t] == 0) & (np.linalg.norm(W.pos[W.cap[s]] - W.pos[W.cap[t]], axis=1) < 0.55)
        s, t = s[q], t[q]
        p = 5 * 0.10 * sig(1.5 * self.fr[s, t] + 0.25 * (W.rulers.eff[s, 2] + W.rulers.eff[t, 2]) + 0.5 * np.minimum(self.thr[s], self.thr[t])) * np.where((self.stance[s] == 1) | (self.stance[t] == 1), 2, 1)
        for u in np.flatnonzero(g.random(len(s)) < p):
            W.later(s[u], "befriend", s[u], t[u])
        # 連合
        if self.grow is None:
            return
        P = self.P
        tot = np.bincount(self.A, P[self.B], W.S)
        H = a[(P[a] > 0.3 * (P[a] + tot[a])) & (self.grow[a] > 0.15) & (W.n[a] >= 25) & W.alive[a]]      # まわりの国を全部合わせた力の3割を超え、30年で15%以上広がった国
        for h in H[g.random(len(H)) < 0.25]:
            W.later(h, "coalition", h)

    def part_ways(self, a, b, y):
        if self.ally[a, b]:
            self.ally[a, b] = self.ally[b, a] = False
            self.pact(0, a, b, y, False)

    def befriend(self, a, b, y, hint="", least=8):
        W = self.W
        if not W.alive[b] or self.war[a, b] or self.ally[a, b] or self.lord[a] >= 0 or self.lord[b] >= 0:
            return
        self.ally[a, b] = self.ally[b, a] = True
        self.fr[a, b] = self.fr[b, a] = max(self.fr[a, b], 0.2)
        self.pact(0, a, b, y, True)
        if min(W.n[a], W.n[b]) >= least:
            W.event(y, "同盟", a, b, cell=W.cap[a], hint=hint)

    def coalition(self, h, y):
        """覇者 h に対する連合。"""
        W, g, P = self.W, self.rng, self.P
        m = self.neighbors(h)
        m += [t for t in {int(t) for s in m for t in np.flatnonzero(self.ally[s])} if t not in m and t != h]      # 国境を接する国と、その同盟国
        m = [t for t in m if self.lord[t] < 0 and not self.ally[t, h] and not self.war[t, h] and self.truce[t, h] < W.now]
        m = [t for t in m if g.random() < sig(0.3 + 0.5 * W.rulers.eff[t, 2] + 0.8 * self.gr[t, h] - 0.8 * max(0, np.log(P[h] / max(P[t], 0.05)) - 1))]
        if len(m) < 2 or sum(P[t] for t in m) < 0.6 * P[h]:
            return
        m.sort(key=lambda t: -P[t])
        c = W.cells_of(h)
        c = c[(W.since[c] > y - 40) & (c != W.cap[h])]
        if not len(c):
            return
        w = self.begin(m[0], h, y, "連合", c, "", m[1:])
        if w:
            W.event(y, "連合", m[0], h, cell=W.cap[h], val=len(self.id[w]["A"]))

    # ---- 宣戦 ------------------------------------------------------------
    def declare(self, y):
        W, g, S = self.W, self.rng, self.W.S
        A, B = self.A, self.B
        if not len(A):
            return
        P = np.maximum(self.P, 0.05)
        if y % 5 == 0 or self.pairs is None:                        # 同盟の組は5年ごとに数え直す
            self.pairs = np.stack(np.nonzero(self.ally))
        i, j = self.pairs
        hs = np.bincount(i, P[j] * self.ally[i, j], S)
        lo = self.lord[B]
        hs2 = np.where(lo >= 0, P[np.maximum(lo, 0)] * 0.7, 0)
        r = P[A] * self.reachto(A, W.cap[B]) / (P[B] + 0.5 * hs[B] + hs2)
        self.odds = dict(zip(zip(A.tolist(), B.tolist()), r.tolist()))
        st = np.array([0.7, 0, -1.5, -1.0, -0.6])[self.stance[A]]
        amb = W.rulers.eff[A, 3]
        want = np.bincount(np.maximum(W.own[W.cs], 0), W.eco.res[W.cs][:, [0, 1, 3, 4]].sum(1), S)
        u = W.par.get("war", -5.0) + 1.1 * np.clip(np.log(r), -2, 2) + 0.6 * np.log(np.maximum(W.n[A], 1) / 10) + 0.8 * amb + st + 0.3 * self.mom[A] + 1.0 * self.gr[A, B] \
            - 1.5 * self.fr[A, B] - 1.5 * self.kin[A, B] - 0.8 * self.trd[A, B] + 0.5 * ((W.hand[B] >= y - 2) | (W.civ[B] > 0)) - 1.0 * (W.eco.fd[A] > 0.2) - 1.2 * W.atwar[A] \
            - 2.0 * (W.civ[A] > 0) + 0.15 * np.minimum(want[B], 3) + 0.4 * (W.form[A] == KHAN) \
            - 1.5 * (W.form[A] == PAPAL) - 2.5 * ((W.form[B] == PAPAL) & (W.faith.sf[A] == W.faith.sf[B])) + 1.0 * self.claimed(A, B) \
            + 0.4 * W.faith.clash(W.faith.sf[A], W.faith.sf[B]) * np.clip(1 - 0.4 * W.rulers.eff[A, 4], 0, 2)
        ban = (W.n[A] <= 3) | ((W.n[B] <= 3) & (lo < 0) & (hs[B] == 0)) | (self.war[A, B] > 0) | (self.truce[A, B] >= y) | self.ally[A, B] | (self.lord[A] == B) | (self.lord[B] == A) | ((self.lord[A] >= 0) & ((self.lord[A] == self.lord[B]) | (self.lordk[A] >= 2)))
        k = np.flatnonzero(~ban & (g.random(len(A)) < sig(u)))
        done = set()
        for i in k[np.argsort(-u[k], kind="stable")]:
            a, d = int(A[i]), int(B[i])
            if a in done or a in self.plot or not W.alive[a] or not W.alive[d] or self.war[a, d] or self.ally[a, d] or self.lord[d] == a or self.lord[a] == d:
                continue
            done.add(a)
            W.later(a, "aim", a, d, r[i])

    def claimed(self, A, B):
        """相手の国の位を継ぐ権利を言い立てているか。"""
        h = self.W.unions.heir
        if not h:
            return 0.0
        u = self.W.uid
        return np.fromiter(((x, z) in h for x, z in zip(u[A].tolist(), u[B].tolist())), bool, len(A))

    def aim(self, a, d, y, r):
        """戦争を決めた国が、すぐ宣戦するか、先に口実を整えるか。"""
        W, g = self.W, self.rng
        if a in self.plot or not W.alive[d] or self.war[a, d] or self.ally[a, d] or self.lord[d] == a or self.lord[a] == d or self.truce[a, d] >= W.now:
            return
        cb, goal = self.choose(a, d, y, r)
        amb, dip = float(W.rulers.eff[a, 3]), float(W.rulers.eff[a, 2])
        if cb in JUST:
            self.begin(a, d, y, cb, goal, "大義は、" + dict(奪回="奪われた土地を取り返すこと", 同胞="同じ民族の住む土地を取りもどすこと", 聖戦="教えを守ること", 継承="婚姻でつながる国の位を継ぐこと")[cb])
        elif self.claim.get((int(W.uid[a]), int(W.uid[d])), -1) >= W.now:
            self.begin(a, d, y, cb, goal, "前に整えた口実を使った")
        elif r > 1.2 and g.random() < np.clip(0.10 + 0.08 * amb - 0.04 * dip + 0.25 * (W.form[a] == KHAN), 0, 0.5):      # 大義のないまま攻める。正統性が下がり、まわりにうらまれる
            if self.begin(a, d, y, cb, goal, "大義のないまま攻めこんだ"):
                W.leg[a] = max(W.leg[a] - 0.06, 0.05)
                for t in self.neighbors(a):
                    if t != d:
                        self.gr[t, a] = min(self.gr[t, a] + 0.10, 1)
                        self.fr[t, a] = self.fr[a, t] = max(self.fr[a, t] - 0.15, -1)
        elif r >= 0.75:                                                         # 勝ち目がなければ、計画も始めない
            n = 1.6 + 0.6 * (cb == "征服") - 0.5 * (cb == "朝貢") - 0.4 * dip - 0.8 * float(self.gr[a, d]) + 0.5 * (W.n[d] > W.n[a]) + g.exponential(0.7)
            self.plot[a] = dict(d=d, ua=int(W.uid[a]), ud=int(W.uid[d]), cb=CBI[cb], y=W.now, due=W.now + round(12 * float(np.clip(n, 1, 5))) / 12, known=False, king=float(W.hand[a]))
            if max(W.n[a], W.n[d]) >= 5:
                W.event(y, "正当化", a, d, cell=int(goal[0]), val=CBI[cb])

    def scheme(self, y):
        """口実づくりの1か月。相手に知られると、仲が悪くなり、相手は味方を探すか、戦わずに従う。"""
        W, g = self.W, self.rng
        for a in sorted(self.plot):
            p = self.plot[a]
            d = p["d"]
            if W.uid[a] != p["ua"] or W.uid[d] != p["ud"] or not W.alive[a] or not W.alive[d]:
                del self.plot[a]
                continue
            r = self.odds.get((a, d), 0.0)
            new, p["king"] = W.hand[a] > p["king"], float(W.hand[a])          # この月に君主が代わったか
            self.flow[a] -= 0.03 / 12 * W.eco.rev[a]                               # 使者、証文、味方の買収
            free = self.lord[a] < 0 and self.lord[d] < 0
            drop = "相手と同盟を結んだ" if self.ally[a, d] else "主従の関係になった" if self.lord[a] == d or self.lord[d] == a or not free and self.lord[a] == self.lord[d] else "すでに相手と戦っている" if self.war[a, d] else \
                "国境が離れた" if r <= 0 else "国が乱れた" if W.civ[a] > 0 else "君主が代わり、計画を引きつがなかった" if new and W.rulers.eff[a, 3] < 0.3 and g.random() < 0.5 else ""
            if not drop and not p["known"] and g.random() < part(np.clip(0.40 + 0.12 * W.rulers.eff[d, 2], 0.1, 0.8), 12):
                p["known"] = True
                self.fr[a, d] = self.fr[d, a] = min(self.fr[a, d], -0.3)
                self.gr[d, a] = min(self.gr[d, a] + 0.1, 1)
                self.trd[a, d] = self.trd[d, a] = 0
                if free and r > 2.0 and g.random() < np.clip(0.12 + 0.20 * (self.stance[d] == 2) - 0.08 * W.rulers.eff[d, 3], 0, 0.5):
                    self.bind(d, a, 1, y)
                    if self.lord[d] == a:
                        if max(W.n[a], W.n[d]) >= 8:
                            W.event(y, "朝貢", d, a, cell=W.cap[d], hint=f"戦争の口実を突きつけられ、戦わずに従った。相手の国力は{r:.1f}倍")
                        del self.plot[a]
                        continue
                if self.lord[d] < 0 and self.ally[d].sum() < 3:
                    m = [t for t in self.neighbors(d) if t != a and self.foe[t] == a and self.lord[t] < 0 and not self.ally[t, d] and not self.war[t, d] and self.ally[t].sum() < 3]
                    if m and g.random() < 0.35:
                        t = max(m, key=lambda t: (self.fr[t, d], t))
                        self.ally[t, d] = self.ally[d, t] = True
                        self.fr[t, d] = self.fr[d, t] = max(self.fr[t, d], 0.2)
                        self.pact(0, t, d, y, True)
                        self.pairs = np.stack(np.nonzero(self.ally))
                        if min(W.n[t], W.n[d]) >= 8:
                            W.event(y, "同盟", d, t, cell=W.cap[d], hint="攻めこむ口実を作っている国に、ともに備えた")
            if not drop and W.now >= p["due"] - 1e-6:
                self.claim[p["ua"], p["ud"]] = W.now + CLAIM
                if r < 0.6:
                    drop = f"相手との力の差が縮んだ（国力は相手側の{r:.1f}倍）"
                elif (W.atwar[a] or self.truce[a, d] >= W.now) and W.now < p["due"] + 5:      # ほかの戦争が終わるのを待つ
                    continue
                elif self.truce[a, d] >= W.now:
                    drop = "休戦の約束が残っていた"
                else:
                    cb, goal = self.choose(a, d, y, r)
                    if cb not in JUST:
                        cb = CB[p["cb"]] if CB[p["cb"]] != "資源" or cb == "国境" else cb
                        goal = W.cells_of(d) if cb == "征服" else goal
                    self.begin(a, d, y, cb, goal, f"{long(W.now - p['y'])}かけて口実を整えた")
                    del self.plot[a]
                    continue
            if drop:
                if max(W.n[a], W.n[d]) >= 5:
                    W.event(y, "断念", a, d, cell=W.cap[a], hint=drop)
                del self.plot[a]
        if y % 25 == 0 and W.mon == 0:
            self.claim = {k: z for k, z in self.claim.items() if z >= y}

    def choose(self, a, d, y, r):
        """戦争の目的と、狙う土地。"""
        W, g = self.W, self.rng
        c = W.cells_of(d)
        nb = W.nb[c]
        edge = ((W.own[np.maximum(nb, 0)] == a) & (nb >= 0)).any(1)
        near = np.isin(c, nb[edge].ravel()) | edge
        if not near.any():                                                   # 海の向こう
            dd = np.linalg.norm(W.pos[c] - W.pos[W.cap[a]], axis=1)
            near = W.coast[c] & (dd < np.quantile(dd, 0.5) + 1e-9)
            if not near.any():
                near = dd <= np.quantile(dd, 0.3)
        sim = float(W.folk.near(W.rul[a], W.rul[d]))
        mine = near & (self.lost[c] == W.uid[a]) & (y - self.lost_y[c] < 120)
        kin = near & (W.folk.dom[c] == W.rul[a])
        g_ = float(self.reachto(np.array([a]), W.cap[[d]])[0])
        amb = W.rulers.eff[a, 3]
        k = 2 + int(0.18 * W.n[d]) + int(2 * max(amb, 0))
        res = W.eco.res[c][:, [0, 1, 3]].sum(1) * near
        if W.unions.claims(a, d) and g.random() < 0.7:
            cb, goal = "継承", c[np.argsort(np.linalg.norm(W.pos[c] - W.pos[W.cap[a]], axis=1), kind="stable")][:max(3, len(c) // 2)]
        elif mine.any() and self.gr[a, d] > 0.2:
            cb, goal = "奪回", c[mine]
        elif (W.n[d] <= 0.25 * W.n[a] and r > 1.5) or (self.stance[a] == 0 and r > 2.2 and g_ > 0.35):
            cb, goal = "征服", c
        elif g.random() < 0.45 * W.faith.clash(W.faith.sf[a], W.faith.sf[d]) * np.clip(1 - 0.4 * W.rulers.eff[a, 4], 0, 2):
            same = near & (W.faith.f[c] == W.faith.sf[a])                      # 同じ教えの民がいる土地を先に狙う
            s = self.value(c) * near * (1 + 1.5 * same)
            cb, goal = "聖戦", c[np.argsort(-s, kind="stable")[:min(k + 2, near.sum())]]
        elif kin.sum() >= 2:
            cb, goal = "同胞", c[kin]
        elif r > 2 and sim == 0 and g_ < 0.35:
            cb, goal = "朝貢", c[near]
        else:
            s = self.value(c) * near * (1 + 1.0 * res)
            goal = c[np.argsort(-s, kind="stable")[:min(k, near.sum())]]
            cb = "資源" if res[np.isin(c, goal)].sum() > 0.8 else "国境"
        return cb, goal

    # ---- 戦い ------------------------------------------------------------
    def fight(self, y, m):
        """小さな戦争の3か月。国境ごとに、進む側と守る側の力から、占領できるかと、その月を決める。"""
        W, g, S = self.W, self.rng, self.W.S
        own, occ = W.own, W.occ
        h = np.where(occ >= 0, occ, own)
        x, z = h[W.EI], h[W.EJ]
        k = np.flatnonzero((x != z) & (x >= 0) & (z >= 0) & (x < S) & (z < S))
        k = k[self.war[x[k], z[k]] > 0]
        i, j = np.r_[W.EI[k], W.EJ[k]], np.r_[W.EJ[k], W.EI[k]]
        sea = np.zeros(len(i), bool)
        if len(W.SI):                                                       # 上陸
            q = g.integers(0, len(W.SI), len(W.SI) // 32 + 1)
            q = q[W.SD[q] < 250 + 0.12 * y]
            x, z = h[W.SI[q]], h[W.SJ[q]]
            ok = (x != z) & (x >= 0) & (z >= 0) & (x < S) & (z < S)
            q, x, z = q[ok], x[ok], z[ok]
            q = q[self.war[x, z] > 0]
            i, j = np.r_[i, W.SI[q], W.SJ[q]], np.r_[j, W.SJ[q], W.SI[q]]
            sea = np.r_[sea, np.ones(2 * len(q), bool)]
        # 敵ごとに兵を割りふる
        P = np.maximum(self.P, 0.02)
        E = np.zeros(S)                                                     # 相手にしている敵の力の合計
        for r in self.id.values():
            E[r["A"]] += P[r["B"]].sum()
            E[r["B"]] += P[r["A"]].sum()
        if len(i):
            a, d = h[i], h[j]
            w = self.war[a, d]
            za, big = np.zeros(W_MAX), np.ones(W_MAX)
            for t, r in self.id.items():
                za[t] = r["za"] - r["zd"]
                big[t] = 0.2 if r["big"] else 1                               # 大きな戦争の土地は、おもに軍が取り合う。国境の小競り合いだけを、ここで計算する
            att = np.where(self.side[w, a] == 1, 1.0, -1.0)
            wa, wd = P[d] / np.maximum(E[a], P[d]), P[a] / np.maximum(E[d], P[a])
            home = (own[j] == d) * 1.0
            fa = P[a] * F_ATT[W.form[a]] * wa * self.reachto(a, j) * np.where(sea, 0.35, 1.0)
            fd = P[d] * wd * np.maximum(self.reachto(d, j), 0.25) * (1 + 0.25 * home) * F_DEF[W.form[d]] * (0.6 + 0.6 * self.armies.home[d])      # 遠征に兵を出している国は、国境が弱くなる
            guard = 1 + 0.5 * W.def_[j] * (1 - 0.3 * W.eco.T[i, 10]) + 0.4 * (W.cap[d] == j)
            r = fa * np.exp(att * za[w] + g.normal(0, 0.25, len(i))) / (fd * guard + 0.15)
            f = r ** 1.5 / (1 + r ** 1.5)
            t = m + g.integers(0, 3, len(i))                                 # 占領が終わる月。季節で進みやすさが変わる
            p = part(0.30 * np.maximum(0, 2 * f - 1) * np.where(sea, 0.5, 1.0) * big[w], 4) * W.ease[t, j]
            win = np.flatnonzero(g.random(len(i)) < p)
            if len(win):
                jj, u = np.unique(j[win], return_index=True)
                win = win[u]
                for q, c, x, z, v in zip(t[win].tolist(), jj.tolist(), a[win].tolist(), d[win].tolist(), w[win].tolist()):
                    self.soon[q].append((c, x, z, v))
            W.eco.dmg[j] = np.minimum(W.eco.dmg[j] + 0.005, 0.8)

    def capture(self, m):
        """この月の占領。(マス, 取る国, 相手, 戦争)。"""
        W, g, now = self.W, self.rng, self.soon[m]
        if not now:
            return
        self.soon[m] = []
        own, occ = W.own, W.occ
        c, a, d, w = np.array(now).T
        h = np.where(occ[c] >= 0, occ[c], own[c])
        k = (h == d) & (self.war[a, d] > 0) & (own[c] >= 0) & (own[c] < W.S)
        c, a = c[k], a[k]
        if not len(c):
            return
        o = own[c]
        back = (o == a) | self.ally[a, o] | (self.lord[a] == o) | (self.lord[o] == a) | (self.war[a, o] == 0)
        occ[c] = np.where(back, -1, a)
        W.occw[c] = np.where(back, 0, self.war[a, o])
        W.eco.dmg[c] = np.minimum(W.eco.dmg[c] + 0.20, 0.8)
        W.eco.N[c] *= 1 - np.minimum(0.03 * np.exp(g.normal(0, 0.6, len(c))), 0.2)
        W.eco.town[c] *= 0.85

    # ---- 講和 ------------------------------------------------------------
    def peace(self, y, m):
        """占領した土地の値打ちから勝ち点を出し、講和するかを決める。小さな戦争は、戦争ごとに月をずらして3か月に1度。"""
        W, g = self.W, self.rng
        co = np.flatnonzero(W.occ >= 0)
        lead = np.bincount(W.occw[co] * 3 + self.side[W.occw[co], W.occ[co]], self.value(co), 3 * W_MAX)
        for w in [w for w in self.id if (w + m) % 3 == 0]:
            if w not in self.id:
                continue
            r, n = self.id[w], 4
            a, d = r["A"][0], r["B"][0]
            if W.now - r["y"] < 0.5:
                continue
            score = lead[3 * w + 1] / max(r["V"], 1) - lead[3 * w + 2] / max(min(0.25 * r["VA"], 1.2 * r["V"]), 1)
            if W.occ[W.cap[d]] >= 0 and W.occw[W.cap[d]] == w:
                score += 0.4
            if W.occ[W.cap[a]] >= 0 and W.occw[W.cap[a]] == w:
                score -= 0.4
            score = min(max(float(score) + r["bs"], -1.0), 1.0)             # 大きな戦争では、会戦の勝ち負けも講和に効く
            r["ea"] = min(r["ea"] + (0.08 + 0.10 * (W.eco.fd[a] > 0.2) + 0.05 * (score < 0)) / n, 1)
            r["ed"] = min(r["ed"] + (0.08 + 0.10 * (W.eco.fd[d] > 0.2) + 0.05 * (score > 0)) / n, 1)
            if CB[r["cb"]] == "内戦" and abs(score) < 0.35:                     # 内戦は、勝負がつくまで続く。12年たてば、強いほうが治めるか、国が割れる
                if W.now - r["y"] < 12:
                    continue
                self.finish(w, y, 0.0 if g.random() < 0.4 else 0.5 if self.P[a] >= self.P[d] else -0.5)
                continue
            p = min(max(r["hw"] * (0.6 + 1.2 * abs(score) + 0.8 * max(r["ea"], r["ed"])), 0.05), 0.95)
            if abs(score) >= 1 or g.random() < part(p, n):
                self.finish(w, y, score)

    def ended(self, r, score):
        """講和の理由。"""
        t = "攻めた側が優勢" if score >= 0.2 else "守った側が優勢" if score <= -0.2 else "勝ち負けがつかなかった"
        tired = [n for n, k in (("攻めた側", "ea"), ("守った側", "ed")) if r[k] > 0.45]
        return f"{long(self.W.now - r['y'])}戦い、{t}" + ("。両国とも戦いに疲れた" if len(tired) == 2 else f"。{tired[0]}が戦いに疲れた" if tired else "")

    def finish(self, w, y, score, gone=None):
        """戦争を終える。score: 攻め手から見た勝ち（-1〜1）。"""
        W, g = self.W, self.rng
        if w not in self.id:
            return
        r = self.id.pop(w)
        A, B = [s for s in r["A"] if s != gone], [s for s in r["B"] if s != gone]
        a, d, cb = r["A"][0], r["B"][0], CB[r["cb"]]
        occ = np.flatnonzero(W.occw == w)
        who = W.occ[occ].copy()
        W.occ[occ], W.occw[occ] = -1, 0
        for s in r["A"] + r["B"]:
            self.war[s][self.war[s] == w] = 0
            self.war[:, s][self.war[:, s] == w] = 0
        self.side[w] = 0
        for s in r["A"] + r["B"]:
            W.atwar[s] = self.war[s].any()
        self.free.insert(0, w)
        ok = W.alive[who] & (who != (gone if gone is not None else -9)) & (W.own[occ] != who)
        occ, who = occ[ok], who[ok]
        self.wlog.append((r["ua"], r["ud"], r["y"], W.now, r["cb"], score, r["na"], r["nd"], len(r["A"]) + len(r["B"]), int(gone is not None), r["big"]))
        self.armies.drop(w, len(self.wlog) - 1)
        if gone is not None:
            return
        cut = 0
        win, lose, side = (a, d, r["A"]) if score > 0 else (d, a, r["B"])
        n0 = {s: int(W.n[s]) for s in (a, d)}
        ua, ud = W.uid[a], W.uid[d]
        got = occ[np.isin(who, side) & np.isin(W.own[occ], r["B"] if score > 0 else r["A"])] if len(occ) else occ
        gw = dict(zip(occ.tolist(), who.tolist()))
        hold = int(W.cap[lose]) in gw and gw[int(W.cap[lose])] in side
        until = W.now + int(g.integers(5, 16) + 15 * abs(score))
        for s in r["A"]:
            for t in r["B"]:
                self.truce[s, t] = self.truce[t, s] = until
        done = "講和"
        civil = cb in ("内戦", "独立")
        give = np.zeros(0, int)
        if civil:
            rebel_won = score < -0.25
            if score > 0.35 and W.alive[a]:                                      # 元の国が勝ち、反乱はおさまる
                give, win, lose = W.cells_of(d), a, d
                done = "鎮圧" if cb == "独立" else "内乱終結"
            elif cb == "内戦" and rebel_won:                                  # 反乱側が都を取り、国をまるごと受けつぐ
                q = W.rulers
                ab, age, son = q.ab[d].copy(), q.age[d], q.son[d]
                W.event(y, "内乱終結", a, d, cell=W.cap[a], val=-1, hint="反乱側が都を取った、または優勢のまま決着した")
                W.transfer(W.cells_of(d), a, y, war=False)
                if W.alive[a]:
                    if g.random() < 0.4:
                        if W.n[a] >= 3 and g.random() < q.fresh_start(a, y):
                            W.renew(a, y)
                        q.new_dynasty(a, y)
                    q.crown(a, y, ab, age, 9, son=son)
                    W.civ[a], W.leg[a] = 0, max(W.leg[a], 0.45)
                    W.eco.elite[a] *= 0.65
                    W.hand[a] = W.now
                return
            else:
                self.truce[a, d] = self.truce[d, a] = W.now + 25
                done = "独立承認"
                if W.alive[a] and W.alive[d]:
                    W.unions.freed.append((y, int(W.uid[d]), int(W.uid[a])))
        elif abs(score) >= 0.6:
            give = got
            if (cb == "征服" and score > 0 or W.n[lose] <= 4) and hold and len(got) >= 0.5 * W.n[lose]:
                give = W.cells_of(lose)
                if score > 0 and W.n[lose] >= 5 and self.reachto(np.array([win]), W.cap[[lose]])[0] < 0.40 and g.random() < 0.6:
                    give = got[W.own[got] == lose][:int(0.35 * W.n[lose])]
                    done = "属国"
                else:
                    done = "併合"
            elif cb == "朝貢" and score > 0:
                give, done = give[:0], "朝貢"
        elif abs(score) >= 0.2:
            v = self.value(got) * (1 + np.isin(got, r["goal"]))
            give = got[np.argsort(-v, kind="stable")][:max(1, int(round(0.55 * len(got))))] if len(got) else got
            if cb == "朝貢" and score > 0:
                give, done = give[:0], "朝貢"
        if cb == "継承" and score >= 0.3 and done != "併合" and W.alive[a] and W.alive[d] and self.lord[a] < 0 and (self.lord[d] < 0 or self.lordk[d] == 1):      # 攻めた側の君主が、相手の位も継ぐ
            give, done = give[:0], "合同"
        if len(give) and done not in ("併合", "鎮圧", "内乱終結"):               # 1回に失うのは4割まで
            for s in np.unique(W.own[give]):
                k = np.flatnonzero(W.own[give] == s)
                lim = max(1, int(0.40 * W.n[s]))
                if len(k) > lim:
                    give = np.delete(give, k[lim:])
            give = give[(give != W.cap[W.own[give]]) | (W.n[W.own[give]] <= 2)]
        if len(give):
            cut = len(give) / max(n0[lose], 1)
            self.lost[give], self.lost_y[give] = W.uid[W.own[give]], y
            loot = min(0.5 * W.eco.gold[lose] * min(1, cut * 2) + 0.1 * W.eco.N[give].sum(), 3 * W.eco.rev[lose] + 1)
            W.eco.gold[win] += loot
            W.eco.gold[lose] = max(W.eco.gold[lose] - loot, 0)
            W.eco.pay[win] += loot
            W.eco.pay[lose] -= loot
            if done in ("併合", "鎮圧", "内乱終結") and n0[lose] >= 5 and cb != "内戦":
                W.event(y, "併合" if done == "併合" else "鎮圧", win, lose, cell=W.cap[lose], val=W.now - r["y"], size=max(n0.values()),
                        hint="戦争に勝ち、都と領土の半分以上を占領した" if done == "併合" else "もとの国が反乱の土地を取り返した")
            to = np.array([gw.get(int(c), win) if done != "併合" else win for c in give])
            to = np.where(W.alive[to], to, win)
            for t in np.unique(to):
                if W.alive[t]:
                    W.transfer(give[to == t], int(t), y, war=not civil)
        if done in ("朝貢", "属国") and W.alive[win] and W.alive[lose] and W.uid[win] in (ua, ud) and W.uid[lose] in (ua, ud):
            self.bind(lose, win, 1 if done == "朝貢" else 2, y)
            if max(n0.values()) >= 8:
                W.event(y, done, lose, win, cell=W.cap[lose], hint="戦争に負けて従った")
        elif done == "合同" and W.uid[win] == ua and W.uid[lose] == ud:
            self.bind(lose, win, 3, y)
            if self.lord[lose] == win:
                W.event(y, "合同", win, lose, cell=W.cap[lose], hint="位を継ぐ権利を言い立てて戦争に勝ち、相手の君主を退けた")
                W.rulers.share(lose, y)
        elif done == "講和" and max(n0.values()) >= 5 and W.alive[a] and W.alive[d]:
            W.event(y, "講和", win if len(give) else a, lose if len(give) else d, cell=int(give[0]) if len(give) else W.cap[d], val=len(give) + (W.now - r["y"]) / 100, size=max(n0.values()), hint=self.ended(r, score))
        elif done == "独立承認" and max(n0.values()) >= 8 and W.alive[a] and W.alive[d]:
            W.event(y, "独立", d, a, cell=W.cap[d], val=-2, size=max(n0.values()), hint=f"{long(W.now - r['y'])}戦っても、もとの国が鎮圧できなかった")
        if W.alive[win] and W.alive[lose]:
            if abs(score) >= 0.6 and done == "講和" and not civil:
                self.pay.append((int(W.uid[lose]), lose, int(W.uid[win]), win, 0.12 * W.eco.rev[lose], y + 5))
            self.gr[lose, win] = min(self.gr[lose, win] + 3 * cut + 0.1, 1)
        if W.alive[win] and score != 0:
            self.mom[win] = min(self.mom[win] + abs(score), 1.5)
            W.leg[win] = min(W.leg[win] + 0.05 * abs(score), 0.95)
            W.court.praise(win, 0.3 * abs(score))
        if W.alive[lose]:
            W.leg[lose] = max(W.leg[lose] - 0.08 * abs(score), 0.05)
        if civil and W.alive[a]:
            W.eco.elite[a] *= 0.65
        for s in A + B:
            if W.alive[s]:
                W.atwar[s] = self.war[s].any()

    def close(self, y):
        for k, v in self.open.items():
            self.pacts.append((k[0], k[1], k[2], v, float(y)))
        self.open = {}
        for w, r in sorted(self.id.items()):                                  # いまも続いている戦争。終わりは計算の最後の月にしておく
            self.wlog.append((r["ua"], r["ud"], r["y"], self.W.now, r["cb"], r["bs"], r["na"], r["nd"], len(r["A"]) + len(r["B"]), 0, r["big"]))
            self.armies.drop(w, len(self.wlog) - 1)
