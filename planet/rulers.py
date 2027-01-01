"""君主: 年齢・能力・性格・死と廃位・跡継ぎ・王朝。

在位と廃位の率は Kokkonen & Sundell 2014 の表1（欧州の君主961人）をもとにした:
    長子相続 21.6年・廃位16%、選挙 12.4年・49%、年長者相続 9.1年・57%
その後、国の寿命が短くなりすぎないように、廃位の率をどれも約2割下げた。
能力の親子の相関 0.3、継承戦争の率などは、ここで決めた値（出典なし）。
家系図は持たない。跡継ぎは、代替わりの年に初めて作る。位を奪う者と、王家が絶えたあとに選ばれる者は、家臣（court.py）の中から出る。
"""
from __future__ import annotations

import numpy as np

from .forms import DUCHY, ELECTED, EMPIRE, KHAN, KING, MARCH, REPUBLIC

SUCC = ["長子相続", "指名", "選挙", "年長者相続", "実力", "選挙"]            # 最後は共和国などの、終身の元首
H0 = np.array([0.0060, 0.020, 0.032, 0.050, 0.040, 0.010])                 # 廃位の率（1年）
CIVIL = np.array([0.04, 0.10, 0.12, 0.16, 0.30, 0.01])                    # 代替わりが争いになる率
HOW = ["建国", "子", "兄弟", "一族", "選出", "簒奪", "合同", "娘", "独立", "内乱", "封土"]
EXIT = ["", "病没", "戦死", "暗殺", "廃位", "滅亡", "老衰"]
CAME = {1: "子が継いだ", 2: "兄弟が継いだ", 3: "一族の者が継いだ", 4: "選ばれて位についた", 5: "力ずくで位についた", 7: "男子がなく、娘が継いだ"}
AB = ("adm", "mil", "dip", "amb", "tol", "lux")                            # 統治・軍事・外交、野心・寛容・ぜいたく
R_AB = np.array([0.3, 0.3, 0.3, 0.2, 0.2, 0.2])                            # 親子の相関
R_RE = np.sqrt(1 - R_AB ** 2)


class Rulers:
    def __init__(self, W):
        self.W, S = W, W.S
        self.rng = np.random.default_rng([W.seed, 5])
        self.age, self.acc = np.zeros(S, np.float32), np.zeros(S, int)
        self.ab = np.zeros((S, 6), np.float32)                             # 本人の能力と性格
        self.eff = np.zeros((S, 6), np.float32)                            # 摂政・老い・議会を入れた、実際に効く値
        self.sex, self.son = np.zeros(S, bool), np.zeros(S, bool)
        self.regent = np.zeros(S, bool)
        self.fell = np.zeros(S, bool)                                       # 先代が廃位された
        self.succ, self.dyn, self.gen, self.from_ = (np.zeros(S, int) for _ in range(4))
        self.fem, self.poly = np.zeros(S, bool), np.zeros(S, bool)
        self.row, self.how, self.who = np.full(S, -1), np.zeros(S, int), np.full(S, -1)
        self.reign, self.dynasty = [], []                                  # 記録

    # ---- 人 ------------------------------------------------------------
    def fresh(self, founder=False):
        g = self.rng
        a = g.normal(size=6)
        if founder:
            a[1], a[3] = max(a[1], *g.normal(size=2)), max(a[3], *g.normal(size=2))
        return np.clip(a, -2.5, 2.5)

    def child(self, s):
        return np.minimum(np.maximum(R_AB * self.ab[s] + R_RE * self.rng.normal(size=6), -2.5), 2.5)

    def new_dynasty(self, s, y, house=-1):
        self.dyn[s], self.gen[s], self.from_[s] = len(self.dynasty), 1, y
        self.dynasty.append((int(self.W.uid[s]), y, int(self.W.rul[s]), int(self.W.cap[s]), house))      # house: 家臣だった家（court.houses）。なければ -1

    def crown(self, s, y, ab, age, how, sex=False, son=False, who=-1):
        """新しい君主。who: 家臣だったときの、人の番号。"""
        self.close(s, y)
        self.ab[s], self.age[s], self.acc[s], self.sex[s], self.son[s] = ab, age, y, sex, son
        self.regent[s] = age < 16
        self.how[s], self.who[s] = how, who
        self.refresh(np.array([s]))
        if self.W.n[s] >= 3:
            self.write(s, y)

    def write(self, s, y):
        W = self.W
        self.row[s] = len(self.reign)
        self.reign.append([int(W.uid[s]), int(self.dyn[s]), y, -1, int(self.age[s]), int(self.sex[s]), *[min(max(int(50.5 + 15 * v), 1), 99) for v in self.ab[s].tolist()],
                           int(self.how[s]), 0, int(self.gen[s]), int(W.rul[s]), int(W.form[s]), W.mon, -1, int(self.who[s])])        # 最後の3つは、即位と退位の月、家臣だったときの番号

    def enroll(self, y):
        """マス2つの小国は、君主の記録を残さない。3つになった時から残す。"""
        for s in np.flatnonzero(self.W.alive & (self.row < 0) & (self.W.n >= 3)):
            self.write(s, y)

    def refresh(self, a):
        """実際に効く能力: 摂政、老い、議会を入れる。"""
        ab, age = self.ab[a].copy(), self.age[a]
        reg = self.regent[a]
        ab[reg] = np.where(np.arange(6) < 3, -0.4, 0)                         # 幼君のあいだは、凡庸な摂政
        ab[:, 1] -= 0.03 * np.maximum(age - 60, 0)
        ab[self.W.con[a]] *= np.array([0.1, 0.1, 0.4, 0.3, 1, 0.5])           # 議会のある国では、君主の能力は効きにくい
        C = self.W.court
        c = np.where((C.id[a, 0] >= 0)[:, None], C.ab[a, 0], 0)              # 宰相が、統治と外交を助ける
        ab[:, 0] += 0.30 * c[:, 4]
        ab[:, 2] += 0.30 * c[:, 5]
        self.eff[a] = ab

    def close(self, s, y, why=0):
        k = self.row[s]
        if k >= 0 and self.reign[k][3] < 0:
            self.reign[k][3], self.reign[k][13], self.reign[k][18] = y, why, self.W.mon
        self.row[s] = -1

    def found(self, s, y, how=0, like=None, who=None):
        """建国の祖。who: もとの国の家臣だった人 (能力, 年齢, 番号, 家)。"""
        g = self.rng
        self.fem[s], self.poly[s] = (g.random() < 0.35, g.random() < 0.40) if like is None else (self.fem[like], self.poly[like])
        if like is None:
            self.succ[s] = g.choice([3, 2, 0], p=[0.45, 0.3, 0.25])
        else:
            self.succ[s] = self.succ[like]
        f = self.W.form[s]
        if f in ELECTED:
            self.succ[s] = 5
        elif f == KHAN:
            self.succ[s] = 4
        elif self.succ[s] >= 4:
            self.succ[s] = 3
        self.fell[s] = False
        ab, age, i, house = who or (self.fresh(True), g.normal(36, 7), -1, -1)
        self.new_dynasty(s, y, house)
        self.crown(s, y, ab, age, how, son=g.random() < 0.6, who=i)

    # ---- 1年 -----------------------------------------------------------
    def year(self, y):
        """死と代替わり。1年ぶんの率でまとめて引き、起きる月を割りあてる。"""
        W, g = self.W, self.rng
        a = np.flatnonzero(W.alive)
        self.age[a] += 1
        self.regent[a] &= self.age[a] < 16
        self.son[a] |= (self.age[a] > 35) & (g.random(len(a)) < 0.06)
        self.refresh(a)
        w = W.wars
        a = a[w.lordk[a] != 3]                                               # 同じ君主をいただく国は、もとの国の代替わりに従う
        k = a[(W.n[a] < 3) & (self.row[a] < 0)]                               # 小国の代替わりは、まとめて引く
        k = k[g.random(len(k)) < 1 / 14]
        if len(k):
            self.ab[k] = np.clip(g.normal(size=(len(k), 6)), -2.5, 2.5)
            self.age[k], self.acc[k], self.how[k], W.hand[k] = g.normal(32, 8, len(k)), y, np.where(np.isin(W.form[k], ELECTED), 4, 3), W.now
            self.regent[k] = False
            self.refresh(k)
        a = a[(W.n[a] >= 3) | (self.row[a] >= 0)]
        age, leg = self.age[a], W.leg[a]
        nat = np.where(age < 15, 0.02, 0.015 + 0.0007 * np.exp(0.072 * age))
        war = np.where(W.atwar[a], np.where(W.form[a] == KHAN, 0.02, 0.012), 0) * np.where(W.armies.field[a] > 0, 0.25, 1) * (age >= 16) * ~self.sex[a]
        dep = H0[self.succ[a]] * np.exp(-2.2 * (leg - 0.5)) * np.where(self.fell[a], 1.6, 1) * np.where(self.son[a], 0.65, 1.25) \
            * np.where(W.con[a], 0.5, 1) * np.exp(0.25 * (W.eco.elite[a] - 1)) * np.where(W.civ[a] > 0, 1.5, 1) * W.court.risk[a] * 0.85           # 倒された国ほどまた倒されやすく、家臣のあぶなさの差が率を押し上げるので、その分を引く
        tot = nat + war + dep
        k = np.flatnonzero(g.random(len(a)) < 1 - np.exp(-tot))
        u = g.random(len(k)) * tot[k]
        for q, x in zip(k, u):
            s = int(a[q])
            if x < nat[q]:
                why = 6 if age[q] > 72 else 1
            elif x < nat[q] + war[q]:
                why = 2
            else:
                why = 3 if g.random() < 0.4 else 4
            W.later(s, lambda s=s, why=why: self.end(s, y, why))
        # 継承のしきたりが変わる
        k = a[W.alive[a] & (y > 2500) & (W.wri[a] > 0.3) & (g.random(len(a)) < 0.0001 + 0.0008 * W.law[a])]
        for s in k:
            if self.succ[s] in (2, 3) and W.form[s] not in (*ELECTED, KHAN):
                self.succ[s] = 1 if W.form[s] == EMPIRE or self.poly[s] else 0
                W.later(s, lambda s=int(s): W.event(y, "継承法", s, val=int(self.succ[s])))

    def end(self, s, y, why):
        """君主が位を去る。上の国の君主が兼ねている国は、そちらの代替わりに従う。"""
        if self.W.wars.lordk[s] == 3:
            return
        fight = self.succeed(s, y, why)
        if fight:
            self.W.quarrels([(s, fight)], y)

    def succeed(self, s, y, why):
        W, g = self.W, self.rng
        how, sc, age, n, again, who, house = None, self.succ[s], float(self.age[s]), W.n[s], False, -1, -1
        C = W.court
        self.close(s, y, why)
        forced = why in (3, 4)
        W.hand[s] = W.now
        if why == 3:
            W.event(y, "暗殺", s, cell=W.cap[s])
        elif why == 2:
            W.event(y, "戦死", s, cell=W.cap[s])
        fight = 0
        if forced and sc != 5:
            r = g.random()
            inner = 0.7 if sc in (0, 1, 2) else 0.85
            if r < 0.80 and g.random() < inner:                               # 一族の別の者を立てる
                ab, a2, how, sex = self.child(s), g.normal(30, 8), 3, False
                self.gen[s] += 1
                C.purge(s)
            else:                                                            # 臣下が奪う
                renew = False
                if W.form[s] in (0, KING, DUCHY, MARCH) and n <= 8 and g.random() < (0.25 if W.port[s] else 0.04):
                    W.set_form(s, REPUBLIC, y)
                    self.succ[s] = sc = 5
                    ab, a2, how, sex = self.fresh(), g.normal(56, 8), 4, False
                else:
                    q = C.usurper(s)
                    ab, a2, who, house = C.as_ruler(s, q) if q >= 0 else (self.fresh(True), g.normal(40, 7), -1, -1)
                    how, sex = 5, False
                    if q >= 0:
                        C.leave(s, q, 6, len(self.reign))
                        C.loy[s] = np.maximum(C.loy[s] - 0.10, 0.05)
                    W.leg[s] = min(W.leg[s], 0.35)
                    W.eco.elite[s] *= 0.65
                    if sc in (0, 1) and g.random() < 0.15:
                        self.succ[s] = sc = int(g.choice([2, 3]))
                    renew = n >= 3 and g.random() < self.fresh_start(s, y)
                    if renew:
                        W.renew(s, y)
                self.new_dynasty(s, y, house)
                if not renew:
                    W.event(y, "王朝交代" if how == 5 else "共和制", s, cell=W.cap[s], hint="" if how == 5 else "君主を倒した後、町の有力者が選んだ元首が治めた")
                if how == 5 and r > 0.86:
                    fight = 2
                if how == 5 and g.random() < 0.25:
                    W.move_capital(s, y, 0.0)
            self.fell[s] = True
        else:
            self.fell[s] = forced
            kids = max(int(self.son[s]) if sc != 5 else 0, 0) + g.poisson((2.3 if self.poly[s] else 0.8) * np.clip((age - 18) / 25, 0, 1.2)) if sc != 5 else 0
            first = max(age - (17 + g.gamma(2, 5)), 1.0 if self.son[s] else -9)
            sex = False
            r = g.random()
            if sc == 5:
                ab, a2, how = self.best(2), np.clip(g.normal(59, 8), 35, 82), 4
            elif sc in (0, 1) and (kids and first > 0):
                ab, a2, how = self.child(s), first, 1
                if sc == 1 and kids > 1 and g.random() < 0.7:
                    b = self.child(s)
                    if b[0] + b[2] > ab[0] + ab[2]:
                        ab, a2 = b, max(first - g.gamma(2, 2), 1)
                if self.fem[s] and g.random() < 0.10:                          # 息子がなく、娘が継ぐ
                    how, sex = 7, True
            elif sc in (0, 1) and self.fem[s] and r < 0.40 and first > 0:
                ab, a2, how, sex = self.child(s), first, 7, True
            elif sc in (0, 1) and r < 0.70:
                ab, a2, how = self.child(s), np.clip(age + g.normal(-6, 9), 3, 70), 2 if r < 0.42 else 3
            elif sc == 2:
                ab, a2, how = self.best(2, s if r < 0.35 else None), np.clip(g.normal(33 if r > .25 else 24, 8), 8, 70), 1 if r < 0.25 else 2 if r < 0.35 else 4
                if r > 0.80:
                    self.new_dynasty(s, y)
                    how, again = 4, True
            elif sc == 3:
                ab, a2, how = self.child(s), np.clip(g.normal(37, 9), 10, 72), 1 if r < 0.22 else 2 if r < 0.46 else 3
            elif sc == 4:
                c = [self.child(s) for _ in range(3)]
                ab, a2, how = max(c, key=lambda v: v[1]), np.clip(g.normal(33, 8), 16, 65), 1 if r < 0.5 else 3
            if how is None:                                                   # 家が絶えた
                heir = W.union(s, y)
                if heir == "併合":
                    return 0
                if heir == "合同":
                    self.share(s, y)
                    return 0
                q = C.usurper(s)                                              # 有力な家臣が、位に選ばれる
                ab, a2, who, house = C.as_ruler(s, q) if q >= 0 else (self.fresh(), g.normal(36, 8), -1, -1)
                how, sex = 4, False
                self.new_dynasty(s, y, house)
                if q >= 0:
                    C.leave(s, q, 6, len(self.reign))
                again = True
                W.event(y, "断絶", s, cell=W.cap[s])
                W.leg[s] = min(W.leg[s], 0.40)
            else:
                self.gen[s] += not again
            a2 = float(max(a2, 0))
            grown = a2 >= 16
            p = CIVIL[sc] * (1 if grown else 1.6) * (1 if how == 1 else 1.4) * np.exp(-1.5 * (W.leg[s] - 0.5)) * (0.4 + 0.6 * min(n / 30, 1))
            if g.random() < min(p, 0.8):
                fight = 1
            if a2 < 16:
                W.leg[s] -= 0.08
        if how in (3, 7) and not forced and W.unions.inherit(s, y, how):          # 婚姻でつながる国の君主が、位を兼ねる
            return 0
        self.crown(s, y, ab, float(max(a2, 0)), how, sex, son=g.random() < np.clip((a2 - 18) / 22, 0, 0.75), who=who)
        for t in np.flatnonzero((W.wars.lord == s) & (W.wars.lordk == 3) & W.alive):
            self.share(int(t), y)
        if n >= 12 or how == 7 or a2 < 10:
            W.event(y, "幼君" if a2 < 10 else "女王" if sex else "即位", s, cell=W.cap[s], val=int(self.row[s]), hint=f"先代が{EXIT[why]}。{CAME.get(how, '一族の者が継いだ')}")
        return fight

    def fresh_start(self, s, y):
        """王朝が力ずくで替わったとき、国号ごと替わる率。滅びやすさは建国から約2世紀のあいだ増える（Scheffer et al. 2023）。
        その先も400年まで増やすのは、王朝が何度替わっても同じ国のまま2000年続く例を減らすため、ここで決めたこと。"""
        return self.W.par["renew"] * min((y - self.W.born[s]) / 200, 2)

    def share(self, s, y):
        """同君連合: 上の国の君主が、この国の君主を兼ねる。"""
        l = int(self.W.wars.lord[s])
        self.dyn[s], self.gen[s] = self.dyn[l], self.gen[l]
        self.crown(s, y, self.ab[l].copy(), float(self.age[l]), 6, bool(self.sex[l]), bool(self.son[l]))
        self.W.hand[s] = self.W.now

    def best(self, k, like=None):
        c = [self.fresh() if like is None else self.child(like) for _ in range(k)]
        return max(c, key=lambda v: v[0] + v[2])
