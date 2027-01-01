"""国どうしの結びつき: 公国と侯国、同君連合と連合王国、連邦と合衆国。

公国・侯国  5マス（約6万km²）より小さい国は侯国、14マス（約17万km²）より小さい国は公国を名のる。広がったり、主君に認められたりすると格が上がる。
            王や皇帝が、遠い地方を長官に任せてできる国（封土）もある。封土は税と兵を主君に出し、主君が弱ると離れる。
同君連合    同じ君主をいただく、別々の国。君主の家が絶えたとき、女王が結婚したとき、遠い親族が位を求めたときに起きる。
連合王国    同君連合が続き、民族や宗教が近いと、一つの国になる。もとの国は「州」として残り、法・議会・軍を別に持つことがある。
連邦        同じ敵をおそれる同盟が続いた国々、一緒に独立した国々、割れる代わりに地方へ力を分けた国。外交と軍を共同で持つ。
合衆国      連邦のうち、君主を持たない国だけが集まり、印刷が広まったあとにできたもの。

州（units）は、国の中の区切り。税・兵の取り分は、中央の力（0〜1）で決まる。率や重みは、すべてここで決めた値（出典なし）。
"""
from __future__ import annotations

import numpy as np

from .forms import CHIEF, DUCHY, ELECTED, EMPIRE, FED, KHAN, KING, LEAGUE, MARCH, REPUBLIC, ROYAL, TITLES, UNITED, USA, crown_of
from .mesh import R_KM

PRINT = 8                                                                # 紙と印刷（economy.TECH の番号）


class Unions:
    def __init__(self, W):
        self.W, S = W, W.S
        self.rng = np.random.default_rng([W.seed, 13])
        self.unit = np.full(W.K, -1, np.int32)                              # マスごとの州の番号。-1 = 州に分かれていない
        #  [いまの国 uid, もとの国 uid, 始まり, 終わり, 中心のマス, 法, 議会, 軍]
        self.units, self.log = [], []
        self.was = self.unit.copy()
        self.force = np.ones(S)                                          # 中央の力。州に分かれていない国は1
        self.since = np.zeros(S)                                         # 連合王国・連邦になった年
        self.heir = {}                                                   # (位を求める国, 相手) → 請求が通用する年
        self.freed = []                                                  # 独立を認められた国 (年, uid, もとの国の uid)

    # ---- 州 --------------------------------------------------------------
    def mine(self, s):
        u = int(self.W.uid[s])
        return [i for i, r in enumerate(self.units) if r[3] < 0 and r[0] == u] if self.W.form[s] in (*LEAGUE, UNITED, EMPIRE) else []

    def add(self, s, c, was=-1, law=1, parl=0, army=0, cap=None):
        W = self.W
        i = len(self.units)
        self.units.append([int(W.uid[s]), int(was), W.y, -1, int(W.cell[c[np.argmax(W.eco.N[c])] if cap is None else cap]), int(law), int(parl), int(army)])
        self.unit[c] = i
        return i

    def drop(self, i):
        self.units[i][3] = self.W.y
        self.unit[self.unit == i] = -1

    def rename(self, old, new):
        """国号が替わり、国の番号も替わる。州の記録は、いったん終えて、新しい番号で続ける。"""
        for i, r in enumerate(self.units[:]):
            if r[3] < 0 and r[0] == old:
                r[3] = self.W.y
                self.unit[self.unit == i] = len(self.units)
                self.units.append([new, r[1], self.W.y, -1, *r[4:]])

    def tidy(self, y):
        """土地の出入りに合わせて、州の区切りを直す。"""
        W = self.W
        live = {i: r for i, r in enumerate(self.units) if r[3] < 0}
        if live:
            at = {int(W.uid[s]): int(s) for s in np.flatnonzero(W.alive)}
            k = np.flatnonzero(self.unit >= 0)
            seat = np.full(len(self.units), -9)
            for i, r in live.items():
                seat[i] = at.get(r[0], -9)
            self.unit[k[W.own[k] != seat[self.unit[k]]]] = -1
            n = np.bincount(self.unit[self.unit >= 0], minlength=len(self.units))
            for i in live:
                if n[i] == 0 or seat[i] < 0:
                    self.drop(i)
            for s in {int(v) for v in seat if v >= 0}:
                c = np.flatnonzero((W.own == s) & (self.unit < 0))           # 新しく得た土地は、近い州に入る
                u = [i for i in live if seat[i] == s and self.units[i][3] < 0]
                if len(u) < 2 and W.form[s] != EMPIRE:
                    self.one(s, y, "州がひとつだけになった")
                elif len(c) and u:
                    d = W.pos[c] @ W.pos[[W.back[self.units[i][4]] for i in u]].T
                    self.unit[c] = np.array(u)[d.argmax(1)]
        if y % 10 == 0:
            k = np.flatnonzero(self.unit != self.was)
            if len(k):
                self.log.append((y, W.cell[k].astype(np.int32), self.unit[k].copy()))
                self.was[k] = self.unit[k]

    def one(self, s, y, hint):
        """州の区切りがなくなり、一つの国になる。"""
        W = self.W
        for i in self.mine(s):
            self.drop(i)
        f = W.form[s]
        self.force[s] = 1
        if f == EMPIRE:
            return
        new = (REPUBLIC if W.n[s] <= 15 or f == USA else KING) if f in LEAGUE else crown_of(W.n[s])
        W.set_form(s, new, y)
        if f in LEAGUE and new == KING:
            W.rulers.succ[s] = 0
            W.rulers.new_dynasty(s, y)
            W.rulers.crown(s, y, W.rulers.fresh(True), 42, 5, son=True)
        if W.n[s] >= 5:
            W.event(y, "政体", s, cell=W.cap[s], val=new, hint=hint)

    # ---- 1年 -------------------------------------------------------------
    def year(self, y):
        W, g = self.W, self.rng
        a = np.flatnonzero(W.alive)
        n, f = W.n[a], W.form[a]
        u = g.random(len(a))
        lord, kind = W.wars.lord[a], W.wars.lordk[a]
        for s in a[(f == MARCH) & (n > TITLES[0]) & (W.hold[a] > 10) & (u < 0.05)]:
            W.later(s, lambda s=int(s): self.rise(s, DUCHY, y, "治める土地が広がった"))
        for s in a[(f == DUCHY) & (lord < 0) & (n > TITLES[1]) & (W.leg[a] > 0.45) & (u < 0.05)]:
            W.later(s, lambda s=int(s): self.rise(s, KING, y, "治める土地が広がり、まわりの国に王と認められた"))
        for s in a[(f == DUCHY) & (kind == 4) & (n >= 7) & (W.leg[a] > 0.6) & (u < 0.0015)]:
            W.later(s, lambda s=int(s): self.rise(s, KING, y, "主君が、王を名のることを許した") if W.wars.lordk[s] == 4 else None)
        # 封土: 遠い地方を、長官に任せる
        k = a[np.isin(f, (KING, EMPIRE)) & (n >= 30) & (W.civ[a] == 0)]
        have = np.bincount(np.maximum(W.wars.lord, 0), (W.wars.lordk == 4) & (W.wars.lord >= 0), W.S)
        for s in k[(have[k] < W.n[k] / np.where(W.form[k] == EMPIRE, 14, 30)) & (g.random(len(k)) < np.where(W.form[k] == EMPIRE, 0.020, 0.005) * np.maximum(1.2 - W.bur[k], 0.2))]:
            W.later(s, lambda s=int(s): self.grant(s, y))
        # 同君連合
        for s in a[kind == 3]:
            l = int(W.wars.lord[s])
            age = y - W.wars.lsince[s]
            if age < 35 or g.random() > 0.03:
                continue
            v = float(W.folk.near(W.rul[s], W.rul[l])) + 0.6 * float(W.faith.near(W.faith.sf[s], W.faith.sf[l])) - 0.8 * float(W.faith.clash(W.faith.sf[s], W.faith.sf[l])) + 0.4 * (W.n[l] > 2 * W.n[s]) + 0.5 * (W.leg[l] - 0.5)
            if v > 0.75 and W.wars.touch(l, s) or v > 1.3:
                W.later(s, lambda s=int(s), l=l: self.unite(s, l, y))
            elif v < 0.35:
                W.later(s, lambda s=int(s), l=l: self.part(s, l, y))
        self.unions(y)
        if y % 5 == 0:
            self.allies(y)
        self.independent(y)
        self.heir = {k: v for k, v in self.heir.items() if v >= y} if y % 20 == 0 else self.heir
        self.tidy(y)

    def rise(self, s, form, y, hint):
        W = self.W
        if W.form[s] not in (MARCH, DUCHY) or W.n[s] < TITLES[0]:
            return
        W.set_form(s, form, y)
        W.leg[s] = min(W.leg[s] + 0.04, 0.95)
        W.event(y, "政体", s, cell=W.cap[s], val=form, hint=hint)

    def grant(self, s, y):
        """王や皇帝が、忠誠の高い長官に、その任地を領地として与える。"""
        W, C, g = self.W, self.W.court, self.rng
        q = [q for q in range(5, 9) if C.id[s, q] >= 0 and C.loy[s, q] > 0.5 and W.own[C.seat[s, q]] == s and C.seat[s, q] != W.cap[s] and W.dist[C.seat[s, q]] > 350]
        if not q or W.atwar[s] and g.random() < 0.5:
            return
        q = max(q, key=lambda q: float(W.dist[C.seat[s, q]]))
        top = int(C.seat[s, q])
        c = W.cells_of(s)
        c = c[(c != W.cap[s]) & (W.occ[c] < 0)]
        d = np.arccos(np.clip(W.pos[c] @ W.pos[top], -1, 1)) * R_KM
        c = c[np.argsort(d)][:int(np.clip(g.normal(6, 2), 3, max(4, 0.07 * W.n[s])))]
        d = np.sort(d)[:len(c)]
        c = c[d < 700]
        if len(c) < 3 or not W.free:
            return
        who = C.as_ruler(s, q)
        C.leave(s, q, 12, len(W.rulers.reign))
        t = W.create(c, y, parent=s, form=crown_of(min(len(c), TITLES[1] - 1)), how=10, leg=0.6, rul=int(W.folk.dom[top]) if g.random() < 0.3 else int(W.rul[s]), who=who)
        if t < 0:
            return
        if W.rulers.row[t] < 0:
            C.people[who[2]][18] = -1
        w = W.wars
        w.fr[s, t] = w.fr[t, s] = 0.4
        w.gr[s, t] = w.gr[t, s] = 0
        w.bind(t, s, 4, y)
        if W.n[t] >= 3:
            W.event(y, "封土", t, s, cell=W.cap[t], hint=f"都から約{max(round(float(np.arccos(np.clip(W.pos[top] @ W.pos[W.cap[s]], -1, 1))) * R_KM, -2), 100):.0f}km離れた地方を、{'忠誠のあつい' if C.loy[s, q] > 0.65 else '力のある'}長官に任せた。税と兵を主君に出す", size=int(W.n[s]))

    # ---- 同君連合と連合王国 ---------------------------------------------------
    def inherit(self, s, y, how):
        """代替わりのとき、婚姻でつながる国の君主が位を兼ねるか。how: 3 遠い親族が継ぐ、7 女王が立つ。戻り値: 結びついたか。"""
        W, w, g = self.W, self.W.wars, self.rng
        if W.form[s] in ELECTED or w.lord[s] >= 0:
            return False
        k = w.kin[s] * W.alive * (w.lord < 0) * (w.war[s] == 0) * ~np.isin(W.form, ELECTED)
        t = int(k.argmax())
        if k[t] < 0.2 or t == s:
            return False
        if g.random() < (0.45 if how == 7 else 0.12) * k[t]:
            up, lo = (t, s) if W.n[t] >= W.n[s] else (s, t)
            if (w.lord == lo).any() and g.random() < 0.5:
                return False
            w.bind(lo, up, 3, y)
            if w.lord[lo] != up:
                return False
            W.event(y, "合同", up, lo, cell=W.cap[lo], hint="女王が、婚姻でつながる国の君主と結婚した" if how == 7 else "直系の跡継ぎがなく、婚姻でつながる国の君主が、親族として継いだ")
            W.rulers.share(lo, y)
            return True
        self.heir[int(W.uid[t]), int(W.uid[s])] = y + 12                      # 位を継ぐ権利を言い立てる
        return False

    def claims(self, a, d):
        return self.heir.get((int(self.W.uid[a]), int(self.W.uid[d])), -1) >= self.W.y

    def unite(self, s, l, y):
        """同君連合の2国が、一つの国になる。"""
        W, w = self.W, self.W.wars
        if w.lord[s] != l or w.lordk[s] != 3 or not W.alive[l] or w.war[s].any():
            return
        if W.form[l] not in (KING, DUCHY, MARCH, UNITED, EMPIRE):
            return
        empire = W.form[l] == EMPIRE
        if not self.mine(l):
            self.add(l, W.cells_of(l), int(W.uid[l]), 1, int(W.con[l]), 1, W.cap[l])
            self.since[l], self.force[l] = y, 0.75
        c, g = W.cells_of(s), self.rng
        was, cap, flags = int(W.uid[s]), int(W.cap[s]), (int(g.random() < 0.7), int(W.con[s] or g.random() < 0.25), int(W.n[s] > 0.5 * W.n[l] and g.random() < 0.6))
        w.unbind(s, y)
        W.event(y, "連合王国", l, s, cell=cap, hint=f"{y - w.lsince[s]:.0f}年のあいだ同じ君主をいただき、民族か宗教が近い。" + ("もとの国の法は残した" if flags[0] else "法も一つにした"), size=int(W.n[l] + W.n[s]))
        W.transfer(c, l, y, war=False)
        self.add(l, c, was, *flags, cap)
        if not empire:
            W.set_form(l, UNITED, y)

    def part(self, s, l, y):
        W, w = self.W, self.W.wars
        if w.lord[s] == l and w.lordk[s] == 3:
            w.unbind(s, y)
            W.rulers.new_dynasty(s, y)
            W.rulers.crown(s, y, W.rulers.fresh(True), 35, 4)
            W.hand[s] = W.now
            W.event(y, "離脱", s, l, cell=W.cap[s], val=3, hint="民族や宗教が違い、別の君主を立てた")

    # ---- 連合王国と連邦の、その後 ----------------------------------------------
    def unions(self, y):
        """州が抜ける、中央の力が強まる、新しい国が加わる。"""
        W, g, w = self.W, self.rng, self.W.wars
        by = {}
        for i, r in enumerate(self.units):
            if r[3] < 0:
                by.setdefault(r[0], []).append(i)
        if not by:
            return
        size = np.bincount(self.unit[self.unit >= 0], minlength=len(self.units))
        for s in np.flatnonzero(W.alive & np.isin(W.form, (*LEAGUE, UNITED, EMPIRE))):
            s = int(s)
            u = by.get(int(W.uid[s]))
            if not u:
                continue
            fed = W.form[s] in LEAGUE
            self.force[s] = min(self.force[s] + (0.0016 if fed else 0.002) * (2 if W.atwar[s] else 1), 1)
            age = y - self.since[s]
            weak = np.exp(-2.2 * (W.leg[s] - 0.5)) * (2.2 if W.civ[s] > 0 else 1) * (0.5 + W.unrest[s])
            cap = self.unit[W.cap[s]]
            out = [i for i in u if i != cap and size[i] >= 2]
            if out and g.random() < 0.0022 * len(out) ** 0.5 * weak * (1.5 - self.force[s]) * 2:
                i = max(out, key=lambda i: g.random() * (1 + (W.folk.dom[W.back[self.units[i][4]]] != W.rul[s]) + self.units[i][5]))
                W.later(s, lambda s=s, i=i: self.secede(s, i, y))
            elif age > (80 if fed else 100) and self.force[s] > 0.9 and g.random() < 0.012:
                W.later(s, lambda s=s: self.one(s, y, "中央の力が強まり、州ごとの法と軍がなくなった"))
            elif fed and W.n[s] < 90 and g.random() < 0.05:                       # 新しい国が加わる
                q = [t for t in w.neighbors(s) if W.n[t] <= 14 and w.lord[t] < 0 and not w.war[t].any() and W.form[t] not in (EMPIRE, KHAN, CHIEF) and w.fr[s, t] > 0 and w.thr[t] > 0 and w.foe[t] != s and W.folk.near(W.rul[s], W.rul[t]) > 0]
                if W.form[s] == USA:
                    q = [t for t in q if W.form[t] in ELECTED]
                if q:
                    W.later(s, lambda s=s, t=max(q, key=lambda t: float(w.thr[t])): self.join(s, t, y))

    def secede(self, s, i, y):
        W = self.W
        if self.units[i][3] >= 0 or self.units[i][0] != W.uid[s] or not W.alive[s]:
            return
        c = np.flatnonzero((self.unit == i) & (W.own == s) & (W.occ < 0))
        c = c[c != W.cap[s]]
        if len(c) < 2:
            return
        fed, n = W.form[s] in LEAGUE, int(W.n[s])
        t = W.split_off(s, c, y, "州の離脱", how=8, war=0.6, leg=0.55, form=REPUBLIC if W.form[s] == USA else crown_of(len(c)))
        if t >= 0:
            self.drop(i)
            if n >= 5:
                W.event(y, "脱退", t, s, cell=W.cap[t], size=n, hint="連邦の中央の力が弱く、州が自分の軍と議会を持っていた" if fed else "連合王国の中に残っていた、もとの国の土地が離れた")

    def join(self, s, t, y):
        W, w = self.W, self.W.wars
        if not (W.alive[s] and W.alive[t]) or W.form[s] not in LEAGUE or w.war[s, t] or w.war[t].any() or w.lord[t] >= 0:
            return
        c, was, cap, parl = W.cells_of(t), int(W.uid[t]), int(W.cap[t]), int(W.con[t])
        W.event(y, "加盟", s, t, cell=cap, hint="強い隣国にそなえ、州として加わった", size=int(W.n[s]))
        W.transfer(c, s, y, war=False)
        self.add(s, c, was, 1, parl, int(len(c) > 6), cap)

    # ---- 連邦のでき方 -------------------------------------------------------
    def modern(self, s):
        W = self.W
        return bool(W.eco.T[W.cap[s], PRINT]) and W.y > W.start - 1200

    def form_league(self, m, y, hint):
        """国の集まり m が、一つの連邦になる。"""
        W, w = self.W, self.W.wars
        m = [t for t in m if W.alive[t] and w.lord[t] < 0 and not (w.lord == t).any()]
        m = [t for t in m if not any(w.war[t, e] for e in m)]
        if len(m) < 2:
            return
        m.sort(key=lambda t: -float(w.P[t]))
        s, n = m[0], sum(int(W.n[t]) for t in m)
        usa = all(W.form[t] in ELECTED for t in m) and self.modern(s)
        self.add(s, W.cells_of(s), int(W.uid[s]), 1, int(W.con[s]), 1, W.cap[s])
        for t in m[1:]:
            c, was, cap, parl = W.cells_of(t), int(W.uid[t]), int(W.cap[t]), int(W.con[t])
            W.event(y, "加盟", s, t, cell=cap, hint="連邦を作る国の一つになった", size=n // 2)
            W.transfer(c, s, y, war=False)
            self.add(s, c, was, 1, parl, 1, cap)
        W.set_form(s, USA if usa else FED, y)
        self.head(s, y)
        W.event(y, "連邦", s, cell=W.cap[s], val=len(m), hint=hint, size=2 * n)

    def head(self, s, y):
        """連邦の代表。加わった国の中から選ぶ。"""
        W = self.W
        self.since[s], self.force[s] = y, 0.45
        W.rulers.succ[s], W.con[s] = 5, True
        W.leg[s] = max(W.leg[s], 0.55)
        W.rulers.new_dynasty(s, y)
        W.rulers.crown(s, y, W.rulers.best(2), float(np.clip(self.rng.normal(54, 8), 35, 75)), 4)
        W.hand[s] = W.now

    def fits(self, s, t):
        W = self.W
        return float(W.folk.near(W.rul[s], W.rul[t])) + 0.5 * float(W.faith.near(W.faith.sf[s], W.faith.sf[t])) - float(W.faith.clash(W.faith.sf[s], W.faith.sf[t]))

    def allies(self, y):
        """同じ敵にそなえた同盟が長く続くと、連邦になる。"""
        W, g, w = self.W, self.rng, self.W.wars
        ok = W.alive & (W.n >= 2) & (W.n <= 30) & (w.lord < 0) & ~np.isin(W.form, (EMPIRE, KHAN, *LEAGUE)) & (w.thr > 0.2)
        at = {int(W.uid[s]): int(s) for s in np.flatnonzero(ok)}
        long = [(at[b], at[c]) for (k, b, c), z in w.open.items() if k == "同盟" and y - z >= 15 and b in at and c in at]
        for s, t in sorted(long):
            if g.random() > 0.035 * (1 + self.modern(s)) or not w.touch(s, t) or w.foe[s] != w.foe[t] or self.fits(s, t) < 0.5:
                continue
            m = [s, t]
            for x in {int(v) for q in (s, t) for v in np.r_[np.flatnonzero(w.ally[q]), w.neighbors(q)]}:
                if x not in m and len(m) < 7 and ok[x] and W.n[x] <= 20 and (w.ally[x, s] or w.ally[x, t] or w.foe[x] == w.foe[s]) and w.fr[x, s] > -0.1 and (w.touch(x, s) or w.touch(x, t)) and self.fits(x, s) >= 0.5:
                    m.append(x)
            e = int(w.foe[s])
            W.later(s, lambda m=m: self.form_league(m, y, "同じ強国にそなえた同盟が長く続き、外交と軍を一つにした") if all(W.alive[x] for x in m[:2]) else None)

    def independent(self, y):
        """一緒に独立を勝ちとった国々が、一つの国を作る。"""
        W, w = self.W, self.W.wars
        self.freed = [r for r in self.freed if y - r[0] < 30]
        at = {int(W.uid[s]): int(s) for s in np.flatnonzero(W.alive)}
        for y0, u, up in self.freed:
            if y - y0 != 2 or u not in at:
                continue
            m = [at[v] for z, v, p in self.freed if p == up and v in at and W.form[at[v]] not in (*LEAGUE, EMPIRE)]
            m = [s for s in m if s == at[u] or w.touch(s, at[u])]
            if len(m) >= 2 and self.rng.random() < (0.5 if self.modern(at[u]) else 0.2):
                late = self.modern(at[u])
                if late:
                    for s in m:                                             # 王のいない国として始める
                        W.set_form(s, REPUBLIC, y)
                W.later(at[u], lambda m=m: self.form_league(m, y, "同じ国からの独立を一緒に勝ちとった"))

    def devolve(self, s, y, lab):
        """割れる代わりに、地方へ力を分けて連邦に変わる。lab: {中心のマス: マスの集まり}。"""
        W = self.W
        for i in self.mine(s):
            self.drop(i)
        for c in lab.values():
            self.add(s, c, -1, 1, 1, 1)
        W.set_form(s, USA if self.modern(s) and W.con[s] else FED, y)
        self.head(s, y)
        W.leg[s] = max(W.leg[s], 0.55)
        W.eco.elite[s] *= 0.7
        W.event(y, "連邦", s, cell=W.cap[s], val=-len(lab), hint="国が割れかけ、地方ごとの法と議会を認めてまとまりを保った", size=int(2 * W.n[s]))
