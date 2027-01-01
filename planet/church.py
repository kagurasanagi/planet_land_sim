"""教皇と教皇領。

大きな宗教の一部は、いちばん上の聖職者（教皇）と、その座のある聖地を持つ。教皇は聖職者の中から選ばれ、子へは継がれない。
王や皇帝が聖地のまわりの土地を寄進すると、教皇領という小さな国ができる。兵は少ないが、同じ宗教の国へ働きかける:
  即位を認める、君主を破門する、戦争の仲裁をする、聖戦を呼びかける
教皇領を失っても、教皇は町に残り、のちに土地を取り戻すことがある。教皇が2人立つこともある。率や重みは、すべてここで決めた値（出典なし）。
"""
from __future__ import annotations

import numpy as np

from .faith import MAX
from .forms import ELECTED, EMPIRE, PAPAL, THEO
from .mesh import R_KM

HAS = (0.75, 0.15, 0.45)                                                 # 宗教の種類（唯一の神、多くの神、悟り）ごとの、教皇を持つ割合


class Church:
    def __init__(self, W):
        self.W = W
        self.rng = np.random.default_rng([W.seed, 14])
        self.seat = np.full(MAX, -1)                                      # 教皇の座のあるマス。-1 = 教皇がいない
        self.land = np.full(MAX, -1)                                      # 教皇領の uid。-1 = 領土がない
        self.asked = np.zeros(MAX, bool)
        self.rival = np.full(MAX, -1)                                      # もう1人の教皇がいる国の uid
        self.until = np.zeros(MAX)
        self.ban = {}                                                    # 破門された君主 (uid, reign の行) → 年
        self.log = []                                                    # (宗教, 始まり, 終わり, マス, 種類)。種類: 0 教皇の座、1 もう1人の教皇

    def slot(self, u):
        s = np.flatnonzero(self.W.alive & (self.W.uid == u)) if u >= 0 else []
        return int(s[0]) if len(s) else -1

    def rename(self, old, new):
        self.land[self.land == old] = new
        self.rival[self.rival == old] = new

    def year(self, y):
        W, g, R = self.W, self.rng, self.W.faith
        if R.count == 1:
            return
        n = np.bincount(R.f, minlength=MAX)
        for k in range(1, R.count):
            if self.seat[k] < 0:
                if not self.asked[k] and n[k] >= 90 and y - R.born[k] > 120:
                    self.asked[k] = True
                    if g.random() < HAS[R.kind[k]] * (0.6 if R.up[k] > 0 else 1):
                        self.settle(k, y)
                continue
            if n[k] < 12:                                                 # 信者がいなくなった
                self.close(k, y)
                continue
            self.work(k, y)

    def settle(self, k, y):
        """教皇の座を、教えの起こった地の近くの、同じ教えの大きな町に置く。"""
        W, R = self.W, self.W.faith
        d = np.arccos(np.clip(W.pos @ W.pos[R.home[k]], -1, 1)) * R_KM
        own = W.own
        cap = np.zeros(W.K, bool)
        cap[W.cap[W.alive]] = True
        w = W.eco.town * (R.f == k) * np.exp(-d / 500) * np.where(cap, 0.3, 1) * (own >= 0)
        if w.max() <= 0:
            return
        c = self.seat[k] = int(w.argmax())
        self.log.append([k, y, -1, int(W.cell[c]), 0])
        o = int(own[c])
        W.event(y, "教皇", o if o < W.S else -1, cell=c, val=k, size=40, hint="信者が増え、各地の聖職者をまとめる長が選ばれた")

    def close(self, k, y):
        for r in self.log:
            if r[0] == k and r[2] < 0:
                r[2] = y
        self.seat[k] = self.land[k] = self.rival[k] = -1

    def work(self, k, y):
        """教皇の1年。"""
        W, g, R, w = self.W, self.rng, self.W.faith, self.W.wars
        c = int(self.seat[k])
        p = self.slot(int(self.land[k]))
        if self.land[k] >= 0 and (p < 0 or W.own[c] != p):                       # 教皇領を失い、町だけが残った
            if p >= 0:
                W.set_form(p, THEO, y)
            self.land[k], p = -1, -1
        o = int(W.own[c])
        flock = np.flatnonzero(W.alive & (R.sf == k) & (W.n >= 5) & (W.form != PAPAL))
        if p < 0 and 0 <= o < W.S and R.sf[o] == k and W.n[o] >= 8 and W.civ[o] == 0 and W.occ[c] < 0 and g.random() < 0.012 * (1 + (W.leg[o] > 0.6)):
            W.later(o, lambda: self.give(k, o, y))
        if p >= 0 and W.n[p] < 9 and g.random() < 0.010:                          # 寄進で広がる
            q = [t for t in w.neighbors(p) if R.sf[t] == k and W.n[t] >= 15 and not w.war[t, p]]
            if q:
                W.later(p, lambda p=p, t=int(g.choice(q)): self.widen(k, p, t, y))
        if not len(flock):
            return
        weight = 1.0 if self.rival[k] < 0 else 0.5                              # 教皇が2人いるあいだは、力が弱い
        lord = o if p < 0 and o < W.S else -1                                    # 教皇の座が、ほかの国の中にあるときの、その国
        # 即位を認める
        for s in flock[(W.hand[flock] > y - 1) & (W.hand[flock] <= y) & (W.rulers.row[flock] >= 0) & ~np.isin(W.form[flock], ELECTED)]:
            like = float(w.fr[s, p]) if p >= 0 else 0.0
            good = g.random() < np.clip(0.8 + 0.4 * like - 0.25 * (W.rulers.how[s] == 5), 0.1, 0.97)
            W.leg[s] = np.clip(W.leg[s] + (0.05 if good else -0.05) * weight, 0.05, 0.95)
            if W.form[s] == EMPIRE or not good and W.n[s] >= 20:
                W.later(s, lambda s=int(s), good=good: W.event(y, "戴冠" if good else "不承認", s, p, cell=W.cap[s], val=k, hint="皇帝の即位を、教皇が認めた" if good else ("位を力ずくで奪った" if W.rulers.how[s] == 5 else "教皇領との仲が悪い" if like < -0.1 else "教皇と意見が合わなかった")))
        # 破門
        for s in flock[W.n[flock] >= 12]:
            row = int(W.rulers.row[s])
            if row < 0 or (int(W.uid[s]), row) in self.ban or s == lord:
                continue
            hit = p >= 0 and w.war[s, p] > 0
            r = 0.0015 * np.exp(0.5 * float(W.rulers.ab[s, 3]) - 0.3 * float(W.rulers.ab[s, 2])) * (2 if W.form[s] == EMPIRE else 1) * (2 if p >= 0 and w.touch(s, p) else 1)
            if g.random() < (0.5 if hit else r) * weight:
                self.ban[int(W.uid[s]), row] = y
                W.later(s, lambda s=int(s), row=row, hit=hit: self.expel(k, s, row, p, hit, y))
        # 仲裁
        for i, r in list(w.id.items()):
            a, d = r["A"][0], r["B"][0]
            if R.sf[a] == k and R.sf[d] == k and W.form[a] != PAPAL and W.form[d] != PAPAL and W.now - r["y"] > 2 and max(W.n[a], W.n[d]) >= 12 and g.random() < 0.05 * weight:
                W.later(a, lambda i=i, r=r, a=a, d=d: self.settle_war(i, r, a, d, p, y))
        # 聖戦の呼びかけ
        if g.random() < 0.010 * weight * (0.3 + R.excl[k]) and y - R.born[k] > 250:
            self.call(k, p, flock, y)
        # 2人の教皇
        if self.rival[k] < 0:
            if len(flock) >= 6 and g.random() < 0.0022:
                t = flock[np.argsort(-w.P[flock])][:3]
                t = [int(s) for s in t if s not in (p, lord)]
                if t:
                    s = t[int(g.integers(len(t)))]
                    self.rival[k], self.until[k] = W.uid[s], y + 15 + g.exponential(30)
                    self.log.append([k, y, -1, int(W.cell[W.cap[s]]), 1])
                    W.later(s, lambda s=s: W.event(y, "対立教皇", s, cell=W.cap[s], val=k, size=90, hint="教皇の選挙で意見が割れ、強い国が別の教皇を立てた"))
                    for s in flock:
                        W.leg[s] = max(W.leg[s] - 0.03, 0.05)
        elif y >= self.until[k] or self.slot(int(self.rival[k])) < 0:
            s, self.rival[k] = self.slot(int(self.rival[k])), -1
            for r in self.log:
                if r[0] == k and r[4] == 1 and r[2] < 0:
                    r[2] = y
            W.later(-1, lambda s=s: W.event(y, "教皇の合一", s if s >= 0 and W.alive[s] else -1, cell=c, val=k, size=80, hint="各地の聖職者が集まり、教皇を1人に決め直した"))

    def give(self, k, o, y):
        """国 o が、聖地のまわりを教皇に寄進する。"""
        W, R, w = self.W, self.W.faith, self.W.wars
        c = int(self.seat[k])
        if W.own[c] != o or self.land[k] >= 0 or W.n[o] < 8 or W.occ[c] >= 0:
            return
        if W.cap[o] == c:                                                   # 都が聖地なら、国のほうが都を移す
            W.move_capital(o, y, -3.0)
            if W.cap[o] == c:
                return
        nb = [int(j) for j in W.nb[c] if j >= 0 and W.own[j] == o and j != W.cap[o] and W.occ[j] < 0]
        nb.sort(key=lambda j: -float(W.eco.N[j]))
        part = np.array([c] + nb[:1 + int(self.rng.integers(0, 3))])
        if len(part) < 2 or not W.free:
            return
        t = W.create(part, y, parent=o, form=PAPAL, how=4, leg=0.8, cap=c)
        if t < 0:
            return
        R.set(t, k, y)
        self.land[k] = W.uid[t]
        w.fr[o, t] = w.fr[t, o] = 0.6
        w.gr[t, o] = w.gr[o, t] = 0
        w.truce[o, t] = w.truce[t, o] = y + 60
        W.leg[o] = min(W.leg[o] + 0.08, 0.95)
        W.event(y, "寄進", o, t, cell=c, val=k, size=max(int(W.n[o]), 60), hint="君主が、信仰と、教皇に即位を認めてもらう見返りのために、聖地のまわりの土地を贈った")

    def widen(self, k, p, t, y):
        W = self.W
        if not W.alive[t] or W.uid[p] != self.land[k] or W.n[t] < 12:
            return
        c = W.cells_of(t)
        c = [int(i) for i in c if i != W.cap[t] and W.occ[i] < 0 and any(j >= 0 and W.own[j] == p for j in W.nb[i])]
        if c:
            W.transfer(np.array([max(c, key=lambda i: float(W.eco.N[i]))]), p, y, war=False)
            W.leg[t] = min(W.leg[t] + 0.04, 0.95)
            if W.n[t] >= 20:
                W.event(y, "寄進", t, p, cell=c[0], val=k, size=int(W.n[t]), hint="国境の土地を、教皇領に加えた")

    def expel(self, k, s, row, p, hit, y):
        """破門。正統性が下がり、家臣と従う国が離れやすくなる。"""
        W, w = self.W, self.W.wars
        if W.rulers.row[s] != row:
            return
        W.leg[s] = max(W.leg[s] - 0.15, 0.05)
        W.unrest[s] += 0.15
        on = W.court.id[s] >= 0
        W.court.loy[s][on] = np.maximum(W.court.loy[s][on] - 0.12, 0.05)
        for t in w.neighbors(s):
            if W.faith.sf[t] == k:
                w.fr[s, t] = w.fr[t, s] = max(w.fr[s, t] - 0.15, -1)
        W.event(y, "破門", s, p, cell=W.cap[s], val=row, size=max(int(W.n[s]), 40), hint="教皇領に攻めこんだ" if hit else "聖職者を選ぶ権利をめぐって、教皇と争った" if W.form[s] == EMPIRE else "教会の土地と税をめぐって、教皇と争った")

    def settle_war(self, i, r, a, d, p, y):
        W, w = self.W, self.W.wars
        if w.id.get(i) is not r or not W.alive[a] or not W.alive[d]:
            return
        W.event(y, "仲裁", a, d, cell=W.cap[d], val=int(W.faith.sf[a]), size=int(max(W.n[a], W.n[d])), hint="どちらも教皇と同じ教えの国だった")
        w.finish(i, y, float(np.clip(0.5 * r.get("bs", 0.0), -0.3, 0.3)))

    def call(self, k, p, flock, y):
        """聖戦の呼びかけ。聖地を持つ、または国境を接する、ちがう教えの国を、いくつかの国が一緒に攻める。"""
        W, w, R = self.W, self.W.wars, self.W.faith
        home = int(W.own[R.home[k]])
        foe = [home] if 0 <= home < W.S and R.sf[home] not in (0, k) else []
        foe += [t for s in flock for t in w.neighbors(s) if R.sf[t] not in (0, k) and W.n[t] >= 15]
        foe = [t for t in foe if R.clash(k, R.sf[t]) > 0.3 and W.n[t] >= 8]
        if not foe:
            return
        t = foe[0] if foe[0] == home else max(foe, key=lambda t: float(W.n[t]))
        d = np.arccos(np.clip(W.pos[W.cap[flock]] @ W.pos[W.cap[t]], -1, 1)) * R_KM
        m = [int(s) for s in flock[np.argsort(d - 15 * W.n[flock])] if w.lord[s] < 0 and not w.war[s].any() and not w.ally[s, t] and w.truce[s, t] < y and W.civ[s] == 0 and w.lord[t] != s]
        m = [s for s in m[:6] if self.rng.random() < 0.7 and d[flock == s][0] < 3500][:4]
        if len(m) >= 2:
            W.later(m[0], lambda: self.march(k, m, int(t), y))

    def march(self, k, m, t, y):
        W, w, R = self.W, self.W.wars, self.W.faith
        m = [s for s in m if W.alive[s] and R.sf[s] == k and not w.war[s, t]]
        if len(m) < 2 or not W.alive[t] or any(w.war[a, b] for a in m for b in m):
            return
        m.sort(key=lambda s: -float(w.P[s]))
        c = W.cells_of(t)
        hc = R.home[k]
        d = W.pos[c] @ W.pos[hc if W.own[hc] == t else W.cap[m[0]]]
        goal = c[np.argsort(-d)][:max(4, len(c) // 3)]
        W.event(y, "聖戦の呼びかけ", m[0], t, cell=int(goal[0]), val=1000 * len(m) + k, size=int(W.n[m[0]] + W.n[t]), hint="教えの聖地が、ちがう教えの国の手にあった" if W.own[hc] == t else "教皇が、ちがう教えの国から信者を守るよう呼びかけた")
        w.begin(m[0], t, y, "聖戦", goal, "教皇の呼びかけに応えた", m[1:])
