"""民族: マスごとの割合、同化、移住、大移動、分岐、民族意識。

マスごとに「民族の番号と人口の割合」を4枠で持つ。征服の入植・難民・大移動は、どれも add() 1つで書く。
民族は言語を1つ持つ（言葉だけ替わることもある）。言語は系統樹の節 tongue で表す。

言語の交替にかかる年数は、ガリア（征服から約500年）とエジプト（約300〜400年）を目安にした。
近い所への移住 0.3%/年 は、Pinhasi et al. 2005 の移動度（1世代 900〜2200 km²）から。ほかの係数は、ここで決めた値。
"""
from __future__ import annotations

import numpy as np
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components, dijkstra

from .forms import KHAN

MAX = 12000


class Folk:
    def __init__(self, W, E, X, tree):
        """E, X: マス（国の格子の点）×4 の、民族の番号と割合。tree = (親, 年代[年前], 民族ごとの言語)。"""
        self.W, K = W, W.K
        self.rng = np.random.default_rng([W.seed, 3])
        self.E, self.X = E[W.cell].astype(np.int32).copy(), X[W.cell].astype(np.float32).copy()
        self.X /= np.maximum(self.X.sum(1, keepdims=True), 1e-9)
        self.par_, self.age_ = list(tree[0]), list(tree[1])                  # 言語の系統樹
        t = np.asarray(tree[2])
        self.count = len(t)
        z = lambda v, d: np.full(MAX, v, d)
        self.tongue = z(-1, np.int32)
        self.tongue[:len(t)] = t
        self.up, self.born = z(-1, np.int32), z(0, np.int32)                  # 分かれる前の民族、生まれた年
        self.ident, self.prest = z(0.35, np.float32), z(0.4, np.float32)
        self.dead = z(0, np.int32)                                           # 消えた年
        self.rider = np.zeros(MAX, bool)
        self.root = z(-1, np.int32)
        self._roots()
        self.dom = np.take_along_axis(self.E, self.X.argmax(1)[:, None], 1)[:, 0]
        self.was, self.wast = self.dom.copy(), self.tongue[self.dom]
        c = W.cell.astype(np.int32)
        self.log = [(0, c, self.dom.copy(), self.wast.copy(), np.zeros(K, np.float32), np.zeros(K, np.float32))]     # 年, マス, 民族, 言語, 移住で入れ替わった割合, 文字の度合い
        self.rep = np.zeros(K, np.float32)                                    # 最後に多数派が替わってから、移住で入れ替わった割合
        self.group = np.arange(K) % 5
        self.grass()

    def grass(self):
        """草原のつながりと、そこから農耕地への道のり。歴史のあいだ変わらない。"""
        W = self.W
        c = np.flatnonzero(W.steppe)
        i, k = np.nonzero(W.nb[c] >= 0)
        a, b = c[i], W.nb[c][i, k]
        q = W.steppe[b]
        _, comp = connected_components(coo_matrix((np.ones(q.sum()), (a[q], b[q])), shape=(W.K, W.K)), directed=False)
        u, n = np.unique(comp[c], return_counts=True)
        self.belts = []
        for l in u[n >= 60]:
            p = c[comp[c] == l]
            for _ in range(max(1, round(len(p) / 350))):
                self.belts.append(p)
        i, k = np.nonzero(W.nb >= 0)
        j = W.nb[i, k]
        self.rim = np.unique(j[W.steppe[i] & W.ok[j]])                     # 草原に接する農耕地
        self.gmap = coo_matrix((0.5 * (W.walk[i] + W.walk[j]) * 120, (i, j)), shape=(W.K, W.K)).tocsr()

    def _roots(self):
        p = np.asarray(self.par_)
        r = np.arange(len(p))
        for _ in range(60):
            q = np.where(p[r] >= 0, p[r], r)
            if (q == r).all():
                break
            r = q
        self.node_root = r
        n = self.count
        self.root[:n] = r[self.tongue[:n]]

    def near(self, a, b):
        """2つの民族の近さ: 同じ1、分かれて間もない0.85、同じ語族0.6、ほか0。"""
        a, b = np.asarray(a), np.asarray(b)
        kin = (self.up[a] == b) | (self.up[b] == a) | ((self.up[a] == self.up[b]) & (self.up[a] >= 0)) | (self.tongue[a] == self.tongue[b])
        return np.where(a == b, 1.0, np.where(kin, 0.85, np.where(self.root[a] == self.root[b], 0.6, 0.0)))

    def new(self, up, y, tongue=None):
        """新しい民族。tongue がなければ、親の言葉から枝分かれする。"""
        k = self.count
        if k >= MAX - 1:
            return int(up)
        self.count += 1
        if tongue is None:
            self.par_.append(int(self.tongue[up]))
            self.age_.append(float(self.W.start - y))
            tongue = len(self.par_) - 1
        self.tongue[k], self.up[k], self.born[k], self.root[k] = tongue, up, y, self.root[up]
        self.ident[k], self.prest[k], self.rider[k] = self.ident[up], self.prest[up], self.rider[up]
        return k

    def add(self, c, e, m):
        """マス c（重複なし）に、民族 e を割合 m だけ加える。"""
        E, X = self.E, self.X
        e, m = np.broadcast_to(e, len(c)), np.broadcast_to(m, len(c)).astype(np.float32)
        hit = E[c] == e[:, None]
        has = hit.any(1)
        X[c] *= (1 - m)[:, None]
        k = np.where(has, hit.argmax(1), X[c].argmin(1))
        no = np.flatnonzero(~has)
        if len(no):
            q = c[no]
            big = X[q].argmax(1)
            big = np.where(big == k[no], (big + 1) % 4, big)
            X[q, big] += X[q, k[no]]
            X[q, k[no]] = 0
            E[q, k[no]] = e[no]
        X[c, k] += m

    # ---- 征服 ------------------------------------------------------------
    def conquered(self, c, to, old, y, war):
        W, g = self.W, self.rng
        r = int(W.rul[to])
        if r < 0 or not len(c):
            return
        self.add(c, r, 0.02 if war else 0.01)
        self.rep[c] += 0.02
        if not war:
            return
        # 難民: 負けた側の一部が、となりの自分たちの土地へ
        k = c[(self.dom[c] != r) & (g.random(len(c)) < 0.5)]
        if len(k):
            j = W.nb[k, g.integers(0, 6, len(k))]
            q = (j >= 0) & (W.own[np.maximum(j, 0)] != to)
            k, j = k[q], j[q]
            j, u = np.unique(j, return_index=True)
            k = k[u]
            if len(j):
                f = np.where(W.rulers.eff[to, 4] < -1, 0.10, 0.03) * self.W.eco.N[k]
                self.add(j, self.dom[k], np.minimum(f / np.maximum(self.W.eco.N[j] + f, 1), 0.2))

    # ---- 1年 ------------------------------------------------------------
    def year(self, y):
        W, g, S = self.W, self.rng, self.W.S
        E, X = self.E, self.X
        # 農耕が届いた土地: 農耕民が移り住む
        bp = W.start - y
        if y and W.qat > 0:
            c = np.flatnonzero(W.ok & (W.farm < bp + 1) & (W.farm >= bp))
            if len(c):
                nb = W.nb[c]
                f = np.where(nb >= 0, W.farm[np.maximum(nb, 0)], -1)
                j = nb[np.arange(len(c)), f.argmax(1)]
                q = (j >= 0) & (f.max(1) > W.farm[c])
                m = np.clip(W.crop[c] / (W.crop[c] + 0.12) * g.uniform(0.5, 1.0, len(c)), 0, 0.95)
                self.blend(c[q], j[q], m[q])
                self.rep[c[q]] += m[q]
        # ふだんの移住
        c = np.flatnonzero(g.random(W.K) < 0.10)
        j = W.nb[c, g.integers(0, 6, len(c))]
        q = j >= 0
        c, j = c[q], j[q]
        m = 0.03 * np.where(self.dom[c] != self.dom[j], 0.3, 1) * np.where(W.own[c] != W.own[j], 0.5, 1) / np.minimum(W.walk[c], 4) * np.minimum(W.eco.N[j] / np.maximum(W.eco.N[c], 1), 2)
        self.blend(c, j, m)
        # 同化: 5組に分けて、1年に1組
        c = np.flatnonzero(self.group == y % 5)
        o = W.own[c]
        st = (o >= 0) & (o < S)
        s = np.where(st, o, 0)
        rul = np.where(st, W.rul[s], -2)
        I = np.where(st, np.clip(2.0 * W.Ub[s] * (1 - 0.25 * W.rulers.eff[s, 4]) * np.minimum((y - W.born[s]) / 60 + 0.3, 1), 0, 1), 0)
        x, e = X[c], E[c]
        safe = np.maximum(e, 0)
        w = 0.6 * x + 0.6 * (self.prest[safe] - 0.5) + 2.4 * (I[:, None]) * (e == rul[:, None])
        kin = np.where(st[:, None], self.near(safe, np.maximum(rul, 0)[:, None]), 0)
        near = np.where(kin >= 0.8, 1.8, np.where(kin >= 0.5, 1.2, 0.8))
        keep = (1 - 0.5 * self.ident[safe]) * (1 - 0.35 * W.faith.odd[c])[:, None]        # 教えが違う民は、同化しにくい
        w = np.where(e >= 0, w, 0)
        d = 0.010 * 5 * np.where(st, 1, 0.4)[:, None] * near * (w - (w * x).sum(1, keepdims=True))
        x = x * np.exp(np.where(d < 0, d * keep, d))
        x = np.where(x < 0.004, 0, x)
        X[c] = x / x.sum(1, keepdims=True)
        # 多数派
        if y % 5 == 0:
            self.dom = np.take_along_axis(E, X.argmax(1)[:, None], 1)[:, 0]
            self.majority(y)
        if y % 10 == 0:
            self.feel(y)
        if y % 50 == 0 and y:
            self.branch(y)
        self.court(y)
        if y % 5 == 0 and "nomads" in W.on:
            self.riders(y)

    def blend(self, c, j, m):
        """となり j の民族の構成を、割合 m だけ c に混ぜる。"""
        c, u = np.unique(c, return_index=True)
        j, m = j[u], m[u]
        k = (self.dom[c] != self.dom[j]) | (self.X[c].max(1) < 0.97) | (self.X[j].max(1) < 0.97)
        c, j, m = c[k], j[k], m[k]
        if not len(c):
            return
        Ej, Xj = self.E[j].copy(), self.X[j].copy()
        for q in range(4):
            k = (Xj[:, q] > 0.03) & (Ej[:, q] >= 0)
            if k.any():
                r = m[k] * Xj[k, q] / np.maximum(1 - m[k] * Xj[k, :q].sum(1), 0.05)
                self.add(c[k], Ej[k, q], np.clip(r, 0, 1))

    def majority(self, y):
        """多数派か、その言葉が替わったマスを記録する。"""
        W = self.W
        t = self.tongue[self.dom]
        k = np.flatnonzero((self.dom != self.was) | (t != self.wast))
        if len(k):
            self.log.append((y, W.cell[k].astype(np.int32), self.dom[k].copy(), t[k].copy(), np.clip(self.rep[k], 0, 1).copy(), np.where((W.own[k] >= 0) & (W.own[k] < W.S), W.wri[np.minimum(np.maximum(W.own[k], 0), W.S - 1)], 0.05).astype(np.float32)))
            self.was[k], self.wast[k], self.rep[k] = self.dom[k], t[k], 0

    def feel(self, y):
        """民族意識と威信。"""
        W, n = self.W, self.count
        N = W.eco.N
        cs, os = W.cs, W.os
        own = np.zeros(n, bool)
        a = np.flatnonzero(W.alive & (W.n >= 3))
        r = W.rul[a]
        own[r[r >= 0]] = True
        under = np.bincount(self.dom[cs], (N[cs] * (self.near(self.dom[cs], W.rul[os]) < 0.5)), n)
        tot = np.bincount(self.dom, N, n)
        self.size = tot
        f = under / np.maximum(tot, 1)
        i = self.ident[:n]
        self.ident[:n] = np.clip(i + 10 * (0.004 * (1 - i) * own + 0.006 * (1 - i) * f - 0.003 * i), 0.05, 1)
        ub = np.zeros(n)
        np.maximum.at(ub, r[r >= 0], (W.Ub[a] * np.minimum(W.n[a] / 20, 1))[r >= 0])
        self.prest[:n] = 0.9 * self.prest[:n] + 0.1 * (0.4 + 0.5 * ub + 0.1 * self.rider[:n])
        gone = (tot[:n] <= 0) & (self.dead[:n] == 0)
        self.dead[:n][gone] = max(y, 1)
        self.dead[:n][tot[:n] > 0] = 0

    def branch(self, y):
        """離れて暮らすうちに、民族が分かれる。1つの国にまとまっている所は分かれにくい。"""
        W, g = self.W, self.rng
        A = np.bincount(self.dom, minlength=self.count)
        o = np.where((W.own >= 0) & (W.own < W.S), W.own, -1)
        for e in np.flatnonzero(A >= 12):
            c = np.flatnonzero(self.dom == e)
            ow = o[c]
            H = np.bincount(ow[ow >= 0]).max(initial=0) / len(c)
            if g.random() > 1 - np.exp(-50 / 1500 * min(A[e] / 30, 4) * (1 - 0.7 * H)):
                continue
            k = int(np.clip(round(A[e] / 25), 2, 5))
            s = [c[g.integers(len(c))]]
            d = np.linalg.norm(W.pos[c] - W.pos[s[0]], axis=1) + 0.06 * (ow != o[s[0]])
            for _ in range(k - 1):
                s.append(c[d.argmax()])
                d = np.minimum(d, np.linalg.norm(W.pos[c] - W.pos[s[-1]], axis=1) + 0.06 * (ow != o[s[-1]]))
            dd = np.stack([np.linalg.norm(W.pos[c] - W.pos[q], axis=1) + 0.06 * (ow != o[q]) for q in s], 1) + g.normal(0, 0.006, (len(c), k))
            lab = dd.argmin(1)
            big = np.bincount(lab, W.eco.N[c], k).argmax()
            made = 0
            for q in range(k):
                p = c[lab == q]
                if q == big or len(p) < 4:
                    continue
                f = self.new(e, y)
                made += 1
                k2, r = np.nonzero(self.E[p] == e)
                self.E[p[k2], r] = f
                for t in np.unique(ow[(lab == q) & (ow >= 0)]):                 # その国の主な民族も、新しい名で呼ばれる
                    if W.rul[t] == e and self.near(e, f) > 0 and np.isin(W.cap[t], p):
                        W.rul[t] = f
            if made:
                W.event(y, "民族分岐", cell=int(c[0]), val=int(e), size=int(A[e]))
        self.dom = np.take_along_axis(self.E, self.X.argmax(1)[:, None], 1)[:, 0]
        self.majority(y)
        self._roots()

    def court(self, y):
        """少数の支配者が、土地の言葉に替わる（満洲人やフランク人のように）。"""
        W, g = self.W, self.rng
        a = np.flatnonzero(W.alive & (W.n >= 3) & (y - W.born > 100))
        if not len(a):
            return
        m = self.dom[W.cap[a]]
        k = (m != W.rul[a]) & (W.foreign[a] > 0.88)
        a, m = a[k], m[k]
        k = g.random(len(a)) < 0.005 * (1.5 - np.clip(W.Ub[a], 0, 1))
        for s, e in zip(a[k], m[k]):
            old = int(W.rul[s])
            W.rul[s] = e
            c = W.cells_of(s)
            i, r = np.nonzero(self.E[c] == old)
            x = self.X[c[i], r]
            self.X[c[i], r] = 0
            self.add(c[i], int(e), 0.0)
            hit = (self.E[c[i]] == e).argmax(1)
            self.X[c[i], hit] += x
            if W.n[s] >= 8:
                W.event(y, "宮廷語", int(s), cell=W.cap[s], val=int(e))

    # ---- 遊牧民 ----------------------------------------------------------
    def riders(self, y):
        """草原の民の大移動。乾いた時期に、まとまって農耕地へ攻め込む。"""
        W, g = self.W, self.rng
        if W.start - y > 4000 or not self.belts:
            return
        o = np.unique(W.own[self.rim])
        o = o[(o >= 0) & (o < W.S)]
        weak = float((W.unrest[o] > 0.6).mean()) if len(o) else 0.0              # 農耕の国が乱れた時に、攻め込む（Su et al. 2016 では、乾きとの関係ははっきりしない）
        for b in np.flatnonzero(g.random(len(self.belts)) < 5 / 500 * (1 + 3 * weak)):
            p = self.belts[b]
            top = int(p[g.integers(len(p))])
            e = int(self.dom[top])
            N = W.eco.N
            H = N[p].sum() * g.uniform(0.2, 0.5) * (1 + (W.M[top] > 0))
            H = float(np.clip(H, 4e4, 3e5))
            d = dijkstra(self.gmap, indices=top, limit=6500)
            st = (W.own >= 0) & (W.own < W.S)
            guard = np.zeros(W.K)
            guard[st] = W.wars.P[W.own[st]]
            sc = np.where(np.isfinite(d) & W.ok & (W.own >= 0), N * np.exp(-d / 1500) / (1 + guard / 15) * np.exp(-0.8 * W.def_), 0)
            if sc.max() <= 0:
                continue
            k = np.argsort(-sc, kind="stable")[:40]
            t = int(g.choice(k, p=sc[k] / sc[k].sum()))
            n = int(np.clip(H / (0.25 * np.median(N[k])), 4, 24))
            near = np.flatnonzero((np.linalg.norm(W.pos - W.pos[t], axis=1) < 0.16) & W.ok & (W.own >= 0))
            dd = np.linalg.norm(W.pos[near] - W.pos[t], axis=1) * W.rough[near]
            c = near[np.argsort(dd, kind="stable")][:n]
            self.rider[e] = True
            self.ident[e] = max(self.ident[e], 0.7)
            hit = np.unique(W.own[c][(W.own[c] >= 0) & (W.own[c] < W.S)])
            win = []
            for s in hit:                                                    # 守る国が勝てば、追い返される
                r = H / 1000 * 0.12 * 2.0 / max(W.wars.P[s] * 1.0 + 0.5, 0.5) * np.exp(g.normal(0, 0.5))
                if g.random() < r / (1 + r):
                    win.append(int(s))
            c = c[(W.own[c] >= W.S) | np.isin(W.own[c], win)]
            hint = "草原の民がまとまって攻め込んだ" + (f"。農耕の国々が乱れていた（不穏な国 {weak:.0%}）" if weak > 0.1 else "") + "。時期は乱数"
            W.event(y, "侵入", b=int(hit[0]) if len(hit) else -1, cell=t, val=e, size=int(20 + n * 3), hint=hint)
            if len(c) < 4:
                continue
            m = np.clip(H / len(c) / np.maximum(N[c], 1), 0.05, 0.25)
            self.add(c, e, m)
            self.rep[c] += m
            W.M[c] |= g.integers(0, 1024, len(c)).astype(np.uint16)
            W.eco.dmg[c] = np.minimum(W.eco.dmg[c] + 0.3, 0.8)
            N[c] *= 0.92
            size = max([int(W.n[s]) for s in win] + [0])
            before = {s: W.uid[s] for s in win}
            whole = [s for s in win if np.isin(W.cap[s], c) and g.random() < 0.5 and W.n[s] >= 8]
            s = W.create(c, y, form=KHAN, how=0, rul=e, leg=0.6)
            if s < 0:
                continue
            for q in win:
                if W.alive[q] and W.uid[q] == before[q] and W.n[q] <= 0:
                    W.kill(q, y, s)
                elif W.alive[q] and W.own[W.cap[q]] != q:
                    if q in whole:                                            # 都を奪い、国ごと受けつぐ（征服王朝）
                        r = W.cells_of(q)
                        W.transfer(r, s, y)
                    else:
                        W.leg[q] = max(W.leg[q] - 0.2, 0.05)
                        W.move_capital(q, y, None)
            if W.alive[s]:
                if W.faith.sf[s] != W.faith.f[top]:                               # もとの土地の教えを持ちこむ
                    W.faith.set(s, W.faith.f[top], y)
                W.wars.men[s] = H * 0.2
                W.event(y, "大移動", s, cell=t, val=e, size=int(40 + n * 4 + size), hint=hint)
        W.n = np.bincount(W.own[(W.own >= 0) & (W.own < W.S)], minlength=W.S)

    def tongues(self):
        return np.asarray(self.par_), np.asarray(self.age_)
