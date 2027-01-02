"""宗教: 起こり・布教・国教・分派・聖戦のもと。

マスごとに、一番多い宗教を1つだけ持つ（少数派は持たない）。0 は「土地の信仰」（祖先や土地の神々。まとまった教団がない）。
3000年前から、文字のある町で新しい教えが起こり、となりの土地・交易の相手・国教を通して広まる。
改宗にかかる年数は、国教になった土地でおよそ100〜300年になるように決めた。係数は、すべてここで決めた値（出典なし）。
"""
from __future__ import annotations

import numpy as np

from .exact import dot3

KIND = ["唯一の神をあがめる", "多くの神をまつる", "悟りを求める"]
EXCL = np.array([0.9, 0.35, 0.15])                                         # ほかの教えを認めない度合い
MAX = 60


class Faith:
    def __init__(self, W):
        self.W, S = W, W.S
        self.rng = np.random.default_rng([W.seed, 7])
        self.f = np.zeros(W.K, np.int16)
        self.sf = np.zeros(S, np.int16)                                      # 国教。0 = なし
        self.count = 1
        self.zeal, self.excl = np.zeros(MAX), np.zeros(MAX)
        self.up, self.root, self.kind = np.full(MAX, -1), np.arange(MAX), np.zeros(MAX, int)
        self.born, self.dead, self.home, self.folk = np.zeros(MAX, int), np.zeros(MAX, int), np.full(MAX, -1), np.full(MAX, -1)
        self.log, self.slog = [], []                                       # (年, マス, 宗教)、(国の番号, 年, 宗教)
        self.was = self.f.copy()
        self.odd = np.zeros(W.K, np.float32)                                 # マスごとの、国教との食い違い
        self.rift = np.zeros(S)                                             # 国ごとの、その平均

    def start(self, s, parent):
        W = self.W
        k = self.f[W.cap[s]]
        self.set(s, self.sf[parent] if parent >= 0 and (self.sf[parent] == k or self.rng.random() < 0.5) else k, W.y)
        self.rift[s] = 0

    def set(self, s, k, y):
        """国教を決める。"""
        self.sf[s] = k
        u = int(self.W.uid[s])
        if k or any(r[0] == u for r in self.slog[-400:]):
            self.slog.append((u, int(y), int(k)))

    def near(self, a, b):
        """宗教の近さ: 同じ1、同じ教えの分派どうし0.5、ほか0。土地の信仰どうしは0。"""
        a, b = np.asarray(a), np.asarray(b)
        return np.where((a == 0) | (b == 0), 0.0, np.where(a == b, 1.0, np.where(self.root[a] == self.root[b], 0.5, 0.0)))

    def clash(self, a, b):
        """宗教の対立: ちがう教えの国どうしで、排他的なほど強い。"""
        a, b = np.asarray(a), np.asarray(b)
        return np.where((a == b) | (a == 0) | (b == 0), 0.0, np.maximum(self.excl[a], self.excl[b]) * np.where(self.root[a] == self.root[b], 0.7, 1.0))

    # ---- 起こりと分派 ------------------------------------------------------
    def new(self, c, y, kind, zeal, up=-1):
        k = self.count
        self.count += 1
        self.kind[k], self.zeal[k], self.excl[k], self.up[k], self.root[k] = kind, zeal, EXCL[kind], up, self.root[up] if up > 0 else k
        self.born[k], self.home[k], self.folk[k] = y, c, self.W.folk.dom[c]
        return k

    def rise(self, y):
        """文字のある大きな町で、教えが起こる。乱れた国で起こりやすい。"""
        W, g = self.W, self.rng
        o = W.own
        st = (o >= 0) & (o < W.S)
        un = np.where(st, W.unrest[np.where(st, o, 0)], 0.3)
        w = W.eco.town ** 0.7 * (0.3 + un) * ((W.U & 0b111) > 0) * np.where(self.f > 0, 0.35, 1.0) * (o >= 0)
        if w.sum() <= 0:
            return
        c = int(g.choice(W.K, p=w / w.sum()))
        k = self.new(c, y, int(g.choice(3, p=[0.4, 0.25, 0.35])), g.uniform(0.5, 1.6))
        nb = W.nb[c][W.nb[c] >= 0]
        self.f[np.r_[c, nb]] = k
        W.event(y, "開教", int(o[c]) if st[c] else -1, cell=c, val=k, size=70)
        if st[c] and (W.cap[o[c]] == c or g.random() < 0.15) and W.n[o[c]] <= 25 and g.random() < 0.5:       # 教えのもとに、小国がまとまる
            s = int(o[c])
            self.set(s, k, y)
            W.leg[s] = min(W.leg[s] + 0.2, 0.95)
            W.wars.mom[s] = 1.5

    def split(self, y):
        """大きくなった教えが分かれる。"""
        W, g = self.W, self.rng
        n = np.bincount(self.f, minlength=MAX)
        for k in np.flatnonzero(n[1:self.count] >= 250) + 1:
            if self.count >= MAX - 1 or y - self.born[k] < 200 or g.random() > 1 - np.exp(-50 / 1500 * min(n[k] / 700, 3)):
                continue
            s = np.flatnonzero(W.alive & (self.sf == k) & (W.n >= 8))
            if len(s) < 2:
                continue
            h = W.pos[self.home[k]]
            d = np.arccos(np.clip(dot3(W.pos[W.cap[s]], h), -1, 1))
            t = int(g.choice(s, p=(d + 0.05) / (d + 0.05).sum()))
            c = np.flatnonzero(self.f == k)
            far = dot3(W.pos[c], W.pos[W.cap[t]]) > dot3(W.pos[c], h) + 0.01
            p = c[far & (g.random(len(c)) < 0.9)]
            if len(p) < 25 or len(p) > 0.75 * len(c):
                continue
            q = self.new(int(W.cap[t]), y, int(self.kind[k]), float(np.clip(self.zeal[k] * g.uniform(0.7, 1.4), 0.4, 1.8)), int(k))
            self.f[p] = q
            for u in s:
                if self.f[W.cap[u]] == q and (u == t or g.random() < 0.8):
                    self.set(u, q, y)
            W.event(y, "分派", t, cell=W.cap[t], val=q, size=int(40 + len(p) / 5))

    # ---- 1年 ------------------------------------------------------------
    def year(self, y):
        W, g, S = self.W, self.rng, self.W.S
        if W.start - y > 3000:
            return
        if self.count < MAX - 20 and g.random() < 1 / 330:
            self.rise(y)
        if self.count == 1:
            return
        if y % 50 == 0:
            self.split(y)
        if y % 5 == 0:
            self.spread(y)
        self.states(y)
        if y % 5 == 0:
            c = np.flatnonzero(self.f != self.was)
            if len(c):
                self.log.append((y, W.cell[c].astype(np.int32), self.f[c].copy()))
                self.was[c] = self.f[c]
            n = np.bincount(self.f, minlength=MAX)
            k = np.arange(1, self.count)
            gone = k[(n[k] == 0) & (self.dead[k] == 0)]
            self.dead[gone] = y

    def spread(self, y):
        """5年ぶんの布教。"""
        W, g, S = self.W, self.rng, self.W.S
        f, o = self.f, W.own
        st = (o >= 0) & (o < S)
        s = np.where(st, o, 0)
        sf = np.where(st, self.sf[s], 0)
        live = o >= 0
        hold = np.where(f == 0, 1.0, 0.30 - 0.24 * self.excl[f])              # いまの教えからの、離れやすさ
        own = np.where(sf > 0, np.where(sf == f, 0.35, 1.0), 1.0)              # 国教の信者は、よその教えに移りにくい
        nb = W.nb
        j = nb[np.arange(W.K)[:, None], np.stack([g.permutation(6)[:3]] * W.K)]       # となり3つ
        new = f.copy()
        for q in range(3):
            b = j[:, q]
            k = np.where(b >= 0, f[np.maximum(b, 0)], 0)
            same = np.where(b >= 0, o[np.maximum(b, 0)] == o, False)
            p = 0.07 * self.zeal[k] * hold * own * np.where(same, 1.0, 0.45) * np.where(st, 1.0, 0.4) * np.where(sf == k, 1.8, 1.0) / np.sqrt(np.minimum(W.walk, 4))
            hit = (k > 0) & (k != f) & (g.random(W.K) < p) & (live | W.steppe)
            new[hit] = k[hit]
        # 国教の布教
        tol = W.rulers.eff[s, 4]
        p = 0.028 * (0.4 + 1.2 * W.Ub[s]) * (1 - 0.25 * tol) * (0.5 + self.excl[sf]) * hold
        hit = (sf > 0) & (f != sf) & (g.random(W.K) < p)
        new[hit] = sf[hit]
        # 交易と船
        w = W.wars
        if len(w.pa):
            t = w.trd[w.pa, w.pb]
            for a, b in ((w.pa, w.pb), (w.pb, w.pa)):
                q = np.flatnonzero((t > 0.5) & W.alive[a] & W.alive[b] & (g.random(len(t)) < 0.012))
                a, b = W.cap[a[q]], W.cap[b[q]]
                k = f[a]
                q = (k > 0) & (k != f[b]) & (g.random(len(a)) < self.zeal[k] * hold[b] * own[b])
                new[b[q]] = k[q]
        if len(W.SI):
            q = g.integers(0, len(W.SI), len(W.SI) // 40 + 1)
            q = q[W.SD[q] < 250 + 0.12 * y]
            for a, b in ((W.SI[q], W.SJ[q]), (W.SJ[q], W.SI[q])):
                k = f[a]
                h = (k > 0) & (k != f[b]) & live[b] & (g.random(len(a)) < 0.12 * self.zeal[k] * hold[b] * own[b])
                new[b[h]] = k[h]
        self.f = new

    def states(self, y):
        """国教を立てる・替える。食い違いの大きさを数える。"""
        W, g, S = self.W, self.rng, self.W.S
        cs, os = W.cs, W.os
        k = W.own[cs] == os
        cs, os = cs[k], os[k]
        a = np.flatnonzero(W.alive & (W.n >= 2))
        due = a[(W.hand[a] > W.now - 1) | ((W.uid[a] + y) % 10 == 0)]
        if len(due):
            share = np.bincount(os * MAX + self.f[cs], W.eco.N[cs], S * MAX).reshape(S, MAX).astype(float)
            share /= np.maximum(share.sum(1, keepdims=True), 1)
            top = share[:, 1:].argmax(1) + 1
            for s in due[(top[due] != self.sf[due]) & (share[due, top[due]] > 0.25)]:
                t, x, now, new = int(top[s]), float(share[s, top[s]]), int(self.sf[s]), W.hand[s] > W.now - 1
                if now == 0:
                    pal = any(self.sf[q] == t for q in (np.flatnonzero(W.wars.ally[s]).tolist() + [int(W.wars.lord[s])]) if q >= 0)
                    p = 0.10 * (1 + 2 * new + pal) * min(x / 0.4, 2) * (1.5 if self.f[W.cap[s]] == t else 0.6)
                else:
                    p = 0.35 * (x > 0.5) * new * (1.3 - self.excl[now])
                if g.random() < p:
                    hint = f"国民の{x:.0%}が信じ" + ("、君主の代替わりを機に改めた" if now else "ていた" + ("。君主の代替わり" if new else "") + ("。同盟国や宗主国と同じ教え" if pal else ""))
                    self.set(s, t, y)
                    W.leg[s] = min(W.leg[s] + 0.05, 0.95)
                    if W.n[s] >= 8:
                        W.event(y, "国教", s, cell=W.cap[s], val=t, hint=hint)
        x = self.sf[os]
        c = np.maximum(self.excl[x], self.excl[self.f[cs]] * 0.7) * (self.f[cs] != x) * (x > 0) * np.where(self.f[cs] == 0, 0.35, 1.0)
        c = c * np.where(self.root[self.f[cs]] == self.root[x], 0.7, 1.0) * np.clip(1 - 0.25 * W.rulers.eff[os, 4], 0.4, 1.6)
        self.odd[:] = 0
        self.odd[cs] = c
        self.rift = np.bincount(os, W.eco.N[cs] * c, S) / np.maximum(W.pop_, 1)
