"""家臣: 宰相・将軍・地方の長官。名のもとになる番号、年齢、出身の民族、家、能力、忠誠、野心、手がら。

国ごとに席を9つまで持つ（0 宰相、1〜4 将軍、5〜8 長官）。席の数は、国の広さで決まる。5マス（約6万km²）より小さい国は持たない。
位を奪う者、反乱を率いる者、独立する国の初代の君主は、ここにいる家臣から選ぶ。
強い将軍は戦争を有利にするが、手がらが大きく、野心があり、忠誠が低いと、君主が倒されやすくなる。
能力は平均0、標準偏差1の値で持つ（記録するときに 50+15×値 にする）。率や重みは、ここで決めた値（出典なし）。
"""
from __future__ import annotations

import numpy as np

ROLE = ["宰相", "将軍", "長官"]
ABLE = ["統率", "攻め", "守り", "奇襲", "統治", "外交", "野心"]
LEAD, ATT, DEF, CUN, ADM, DIP, AMB = range(7)
OUT = ["", "病没", "老衰", "引退", "戦死", "処刑", "君主になる", "国が滅びる", "離反に加わる", "席がなくなる", "国号が替わる", "捕らえられる", "領地をもらう"]
LEAST = 5                                                                # この広さ（マス）から家臣を持つ
Q = 9
SEAT = np.array([0, 1, 1, 1, 1, 2, 2, 2, 2])
R = np.array([0.3, 0.3, 0.3, 0.3, 0.3, 0.3, 0.2])                         # 親子の相関（rulers.py と同じ）


class Court:
    def __init__(self, W):
        self.W, S = W, W.S
        self.rng = np.random.default_rng([W.seed, 8])
        self.id = np.full((S, Q), -1)                                    # 人の番号。-1 = 空席
        self.ab = np.zeros((S, Q, 7), np.float32)
        self.age, self.loy, self.fame = (np.zeros((S, Q), np.float32) for _ in range(3))
        self.house, self.folk, self.seat = (np.full((S, Q), -1) for _ in range(3))
        self.kin = np.zeros((S, Q), bool)                                # 君主の家と婚姻で結ばれているか
        self.risk = np.ones(S)                                           # 家臣に位を奪われやすさ（平均して1）
        self.danger = np.full(S, -1)                                     # 一番あぶない家臣の席
        self.arm = np.zeros(S)                                           # 将軍による、戦いの強さ（平均0）
        self.people, self.houses = [], []                                # 記録
        self.base, self.even = 0.9, 1.1                                  # あぶなさの中央と、率の平均。ゆっくり追いかける

    # ---- 人 ------------------------------------------------------------
    def seats(self, n):
        """広さ n の国の、席の数（宰相、将軍、長官）。"""
        n = np.asarray(n)
        return np.where(n >= LEAST, 1, 0), np.where(n >= LEAST, np.minimum(1 + n // 15, 4), 0), np.minimum(n // 12, 4)

    def put(self, s, q, folk, cell, old=None):
        """席に人を入れる。old: 先代の (能力, 家, 世代, 番号)。同じ家の者が継ぐとき。"""
        W, g = self.W, self.rng
        a = g.normal(size=7)
        if old is not None:
            a = R * old[0] + np.sqrt(1 - R ** 2) * a
            house, gen, up = old[1], old[2] + 1, old[3]
        else:
            house, gen, up = len(self.houses), 1, -1
            self.houses.append((int(W.uid[s]), W.y, int(W.cell[cell]), int(folk)))
        k = SEAT[q]
        a[(ADM, LEAD, ADM)[k]] += 0.4                                     # 役目に向いた者が選ばれる
        a = np.clip(a, -2.5, 2.5)
        age = float(np.clip(g.normal(38, 8), 20, 62))
        i = self.id[s, q] = len(self.people)
        self.ab[s, q], self.age[s, q], self.house[s, q], self.folk[s, q], self.seat[s, q] = a, age, house, folk, cell
        self.loy[s, q], self.fame[s, q], self.kin[s, q] = np.clip(0.62 + g.normal(0, 0.12) - 0.05 * a[AMB], 0.05, 1), 0, False
        #                    国                  役目  始まり（月） 終わり 生まれ                家     世代  親  民族        能力                                                     忠誠 終わり方 なった君主の行
        self.people.append([int(W.uid[s]), int(k), W.y * 12 + W.mon, -1, W.y - int(age), int(house), gen, up, int(folk), *(np.clip(50.5 + 15 * a, 1, 99).astype(int).tolist()), int(self.loy[s, q] * 100), 0, -1, -1])
        return i

    def rename(self, s):
        """国号が替わった。仕えている人の記録を、新しい国の分に分ける。"""
        for q in np.flatnonzero(self.id[s] >= 0):
            i, new = int(self.id[s, q]), len(self.people)
            p = list(self.people[i])
            self.leave(s, int(q), 10)
            p[0], p[2], p[19] = int(self.W.uid[s]), self.W.y * 12 + self.W.mon, i       # 最後の列: 同じ人の、前の行
            self.people.append(p)
            self.id[s, q] = new

    def leave(self, s, q, why, row=-1):
        """席を空ける。row: 君主になったときの、君主の記録の行。"""
        i = self.id[s, q]
        if i >= 0:
            p = self.people[i]
            p[3], p[16], p[17], p[18] = self.W.y * 12 + self.W.mon, int(self.loy[s, q] * 100), why, row
        self.id[s, q] = -1

    def close(self, s, why=7):
        for q in np.flatnonzero(self.id[s] >= 0):
            self.leave(s, int(q), why)
        self.risk[s], self.danger[s] = 1, -1

    # ---- 1年 -----------------------------------------------------------
    def year(self, y):
        W, g = self.W, self.rng
        a = np.flatnonzero(W.alive & ((W.n >= LEAST) | (self.id >= 0).any(1)))
        if not len(a):
            return
        want = np.zeros((len(a), Q), bool)
        for (lo, hi), n in zip(((0, 1), (1, 5), (5, 9)), self.seats(W.n[a])):
            want[:, lo:hi] = np.arange(hi - lo) < n[:, None]
        on = self.id[a] >= 0
        self.age[a] += on
        self.fame[a] *= 0.96
        age, ab, loy = self.age[a], self.ab[a], self.loy[a]
        e = W.rulers.eff[a]
        alien = self.folk[a] != W.rul[a][:, None]
        goal = 0.60 + 0.55 * (W.leg[a] - 0.5)[:, None] - 0.10 * ab[:, :, AMB] + 0.15 * self.kin[a] - 0.12 * alien * (1 - 0.3 * e[:, 4:5]) - 0.25 * (W.eco.paid[a] < 0.7)[:, None] - 0.10 * (W.civ[a] > 0)[:, None]
        self.loy[a] = np.clip(loy + 0.15 * (goal - loy) + g.normal(0, 0.03, loy.shape), 0.02, 1)
        self.kin[a] |= on & (g.random(on.shape) < 0.012)                  # 君主の家と婚姻する
        nat = 0.015 + 0.0007 * np.exp(0.072 * age)
        u = g.random(on.shape)
        gone = on & (~want | (u < nat) | (age > 72))
        for i, q in zip(*np.nonzero(gone)):
            s, q = int(a[i]), int(q)
            old = self.ab[s, q].copy(), int(self.house[s, q]), self.people[self.id[s, q]][6], int(self.id[s, q])
            why = 9 if not want[i, q] else 3 if u[i, q] >= nat[i, q] else 2 if age[i, q] > 68 else 1
            self.leave(s, q, why)
            if want[i, q] and g.random() < 0.55:                          # 同じ家の者が、役目を継ぐ
                self.put(s, q, int(self.folk[s, q]), int(self.seat[s, q]) if SEAT[q] == 2 and W.own[self.seat[s, q]] == s else int(W.cap[s]), old)
        for i, q in zip(*np.nonzero(want & (self.id[a] < 0))):
            s, q = int(a[i]), int(q)
            c = int(W.cap[s])
            if SEAT[q] == 2:                                              # 長官は、都とほかの長官から離れた、人の多い土地に置く
                k = W.cells_of(s)
                if not len(k):
                    continue
                o = self.seat[s, 5:9][self.id[s, 5:9] >= 0]
                d = np.min([np.linalg.norm(W.pos[k] - W.pos[x], axis=1) for x in (c, *o)], 0)
                c = int(k[np.argmax(d * np.sqrt(W.eco.N[k]))])
            folk = int(W.folk.dom[c]) if g.random() < 0.35 else int(W.rul[s])
            self.put(s, q, folk if folk >= 0 else int(W.folk.dom[c]), c)
        self.weigh(a)

    def weigh(self, a):
        """家臣のあぶなさ。手がらと野心と統率が大きく、忠誠が低いほど大きい。"""
        on = self.id[a] >= 0
        ab = self.ab[a]
        W = self.W                                                       # 正統性や給料は、廃位の率（rulers.py）に直接入っている。2度数えないように、忠誠からその分を引いて見る
        loy = self.loy[a] - (0.55 * (W.leg[a] - 0.5) - 0.25 * (W.eco.paid[a] < 0.7) - 0.10 * (W.civ[a] > 0))[:, None]
        t = np.where(on, np.exp(0.45 * ab[:, :, AMB] + 0.25 * ab[:, :, LEAD] + 0.6 * self.fame[a]) * np.clip(1.25 - loy, 0.1, 1.2), 0)
        top = t.max(1)
        k = on.any(1)
        if k.any():
            self.base += 0.05 * (np.median(top[k]) - self.base)
        x = np.clip((np.maximum(top, 1e-3) / self.base) ** 0.5, 0.5, 2.0)
        if k.any():
            self.even += 0.05 * (np.average(x[k], weights=np.exp(-2.2 * (W.leg[a][k] - 0.5)) * np.where(W.rulers.fell[a][k], 1.6, 1)) - self.even)
        self.risk[a] = np.where(k, x / self.even, 1)
        self.danger[a] = np.where(k, t.argmax(1), -1)
        v = np.where(on[:, 1:5], 0.45 * ab[:, 1:5, LEAD] + 0.35 * ab[:, 1:5, ATT] + 0.35 * ab[:, 1:5, DEF], -9).max(1)
        m = np.array([0, 0.27, 0.65, 0.86, 1.0])[on[:, 1:5].sum(1)]          # 人数が多いほど、一番強い人の平均は上がる。その分を引いて、大国に有利にならないようにする
        self.arm[a] = np.where(on[:, 1:5].any(1), v - m, 0)

    def praise(self, s, v, q=None):
        """戦争の手がら。q がなければ、一番の将軍。"""
        q = self.best(s, [LEAD, ATT]) if q is None else q
        if q >= 0:
            self.fame[s, q] = np.clip(self.fame[s, q] + np.float32(v), 0, 3)      # v は、呼ぶ所で float か np.float64 かが変わる。丸め方をそろえる

    def purge(self, s):
        """君主が倒され、一族の別の者が立った。くわだてた家臣は、処刑されることがある。"""
        q = int(self.danger[s])
        if q >= 0 and self.id[s, q] >= 0 and self.rng.random() < 0.6:
            self.leave(s, q, 5)
            self.danger[s], self.risk[s] = -1, 1 / self.even

    # ---- 使う側 ----------------------------------------------------------
    def best(self, s, what, role=1, but=()):
        """役目の中で、能力 what の合計が一番高い人の席。いなければ -1。"""
        q = [q for q in range(Q) if SEAT[q] == role and self.id[s, q] >= 0 and q not in but]
        return max(q, key=lambda q: float(self.ab[s, q, what].sum())) if q else -1

    def usurper(self, s):
        """位を奪う者。戻り値: 席（いなければ -1）。"""
        on = np.flatnonzero(self.id[s] >= 0)
        if not len(on):
            return -1
        ab = self.ab[s, on]
        w = np.exp(0.9 * ab[:, AMB] + 0.4 * ab[:, LEAD] + 0.8 * self.fame[s, on]) * np.clip(1.15 - self.loy[s, on], 0.05, 1.2) * np.where(SEAT[on] == 1, 1.6, 1.0)
        return int(on[self.rng.choice(len(on), p=w / w.sum())])

    def rebel(self, s, c):
        """土地 c が離れるとき、率いる者。その土地の長官か、忠誠の低い将軍。いなければ -1。"""
        for q in np.flatnonzero(self.id[s] >= 0):
            if SEAT[q] == 2 and (c == self.seat[s, q]).any():
                return int(q)
        k = [q for q in range(1, 9) if self.id[s, q] >= 0 and self.loy[s, q] < 0.55]
        return min(k, key=lambda q: float(self.loy[s, q])) if k and self.rng.random() < 0.6 else -1

    def as_ruler(self, s, q):
        """家臣の能力を、君主の能力と性格（統治・軍事・外交・野心・寛容・奢侈）に直す。戻り値: (能力, 年齢, 番号, 家)。"""
        x = self.ab[s, q]
        mil = 0.45 * x[LEAD] + 0.35 * x[ATT] + 0.35 * x[DEF] + 0.25 * x[CUN]
        return np.clip(np.r_[x[ADM], mil, x[DIP], x[AMB], self.rng.normal(size=2)], -2.5, 2.5), float(self.age[s, q]), int(self.id[s, q]), int(self.house[s, q])
