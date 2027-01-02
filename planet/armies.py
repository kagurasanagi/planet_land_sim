"""軍の位置と会戦。大きな戦争だけが、ここで1か月ずつ計算される。

国の兵は、都の守り、国境の守備、遠征軍に分かれる。遠征軍は大きな戦争のあいだだけ集められ、いるマスと率いる人を持つ。
  動く    1か月に約300km（1日10km。荷車を連れた軍の、休みを入れた平均）。地形、季節、海で遅くなり、街道で速くなる
  食べる  都からの荷と、その土地の蓄えで養う。足りない分だけ、病気と逃亡で減る
  通る    自分の国、同じ側で戦う国、同盟国、どの国のものでもない土地だけを通れる。敵の土地は、1マスずつ占領しながら進む。ほかの国の土地には入れない
  孤立    帰る道を断たれた軍は、敵の土地を占領しながら帰ろうとし、追撃を受ける。同盟国でない国の中では動けない。どちらも、やがて降伏して捕虜になる
  捕虜    交換か身代金で帰る。どちらもなければ奴隷にされる
  落とす  敵の土地を1マスずつ占領する。都は時間がかかる
  戦う    敵の軍と隣り合うと、両軍の見積もりから会戦になるかを決め、6つの段階に分けて計算する
会戦の種類（包囲、待ち伏せ、奇襲）は、地形、天気、軍の分かれ方、両軍の将軍の能力がそろったときに起きる。勝ち負けを先に決めることはない。

目安にした数字: 会戦の損害は、勝った側 約5%、負けた側 約14%（Krentz 1985、古代ギリシアの重装歩兵の会戦。論文は読めておらず、ほかの文献の引用で確かめただけ）。
行軍の速さは、全軍で1日 約13〜24km（休みの日を除く）。
そのほかの率と重みは、ここで決めた値（出典なし）。
"""
from __future__ import annotations

import heapq
from math import acos, exp, log

import numpy as np

from . import acts
from .court import ATT, CUN, DEF, LEAD
from .exact import dot3, total
from .forms import ELECTED, F_ATT, F_DEF, KHAN
from .mesh import R_KM

BIG = (10, 30)                                                           # 大きな戦争: 両国がこの広さ（マス）以上で、大きいほうがこの広さ以上
OWN = 20                                                                 # この広さの同盟国は、自分の軍を出す。小さい国の兵は、主な国の軍に加わる
TWO = 90                                                                 # この広さから、軍を2つに分ける
MODE = ["集結", "行軍", "占領", "包囲", "冬営", "休養", "退却", "守備", "解散", "孤立", "突破"]
GATHER, MARCH, TAKE, SIEGE, WINTER, REST, RETREAT, GUARD, GONE, STUCK, BREAK = range(11)      # BREAK は記録にだけ使う（帰る道を断たれた軍の MARCH）
TYPE = ["野戦", "包囲", "待ち伏せ", "奇襲", "城下の戦い"]
FIELD, ROUND, AMBUSH, RAID, RELIEF = range(5)
SKY = ["晴れ", "くもり", "雨", "霧", "雪"]
LAND = ["平地", "丘", "山", "湿地", "川岸"]
COST = {0: 3.0, 1: 1.0, 2: 2.5}                                           # 道を探すときの、国ごとの通りにくさ。敵の土地は、占領に時間がかかる
RANSOM = 10.0                                                            # 捕虜1人の身代金。兵1人の2年分の給料
NEAR = 190.0                                                             # 隣のマスまでの距離の上限 km


class Host:
    """遠征軍。"""
    __slots__ = ("id", "s", "w", "side", "c", "men", "full", "gen", "gid", "king", "mor", "tired", "sup", "mode", "path", "aim", "prog", "allies", "rest", "left", "seen", "last", "wary", "ring", "cut")

    def __init__(self, i, s, w, side, c, men):
        self.id, self.s, self.w, self.side, self.c, self.men, self.full = i, s, w, side, c, men, men
        self.gen, self.gid, self.king = -1, -1, -1                          # 将軍の席、人の番号、陣中の君主（rulers.reign の行）
        self.mor, self.tired, self.sup, self.mode = 1.0, 0.0, 1.0, GATHER
        self.path, self.aim, self.prog, self.allies, self.rest, self.left, self.seen, self.last = [], -1, 0.0, [], 1, 0.0, None, -99
        self.wary = 0.0                                                  # 用心。退くと1になり、少しずつ薄れる。高いほど、はっきり優勢でなければ打って出ない
        self.ring = 0.0                                                  # いまの都を囲んでいる月数。兵が少なく、囲みきれない月は、1より少なく数える
        self.cut = 0                                                     # 帰る道を断たれてからの月数。0 なら断たれていない


def clip(x, a, b):
    return a if x < a else b if x > b else x


class Armies:
    def __init__(self, W):
        self.W, S = W, W.S
        self.rng = np.random.default_rng([W.seed, 12])
        self.at = {}                                                     # 戦争の番号 → [攻めた側の軍, 守った側の軍]
        self.mine = {}                                                   # 戦争の番号 → (軍の番号, 会戦の番号)。戦争の記録の番号は、終わったときに決まる
        self.field = np.zeros(S)                                         # 遠征に出ている兵
        self.home = np.full(S, 0.66)                                     # 国に残っている兵の割合
        self.P3 = [tuple(p) for p in W.pos.tolist()]
        self.nb = [[j for j in r if j >= 0] for r in W.nb.tolist()]
        self.rough, self.speed = W.rough.tolist(), W.season.speed.tolist()
        self.sea = [[] for _ in range(W.K)]
        for i in np.argsort(W.SD, kind="stable")[: int((W.SD < 500).sum())].tolist():
            a, b, d = int(W.SI[i]), int(W.SJ[i]), float(W.SD[i])
            for x, z in ((a, b), (b, a)):
                if len(self.sea[x]) < 4:
                    self.sea[x].append((z, d))
        self.hosts, self.track, self.battles, self.guards = [], [], [], []      # 記録
        self.taken = []                                                  # 捕虜 [もとの国の番号, 席, 捕らえた国の番号, 席, 人数, 始まりの月]
        self.after = []                                                  # 会戦のあとに起こすこと（acts.py の番号と引数）
        self.fall_in = W.par.get("fall_in", 0.6)                            # 拠点が落ちたとき、まわりの土地が1つずつ従う割合
        self.store = W.par.get("store", 12.0)                                # 囲まれた都の蓄えがもつ月数
        self.pace = W.par.get("siege", 8.0)                                  # 1マスを落とすのにいる兵の、大きさ

    def km(self, a, b):
        p, q = self.P3[a], self.P3[b]
        return acos(clip(p[0] * q[0] + p[1] * q[1] + p[2] * q[2], -1.0, 1.0)) * R_KM

    # ---- 集める・解く ------------------------------------------------------
    def raise_(self, w):
        """戦争の始まり。大きな戦争なら、両方の国が軍を集める。"""
        W, r = self.W, self.W.wars.id[w]
        a, d = r["A"][0], r["B"][0]
        n = sorted((int(W.n[a]), int(W.n[d])))
        if n[0] < BIG[0] or n[1] < BIG[1]:
            return
        self.at[w], self.mine[w] = [[], []], ([], [])
        r["big"] = True
        for k, side in (("A", 1), ("B", 2)):
            self.muster(w, side, r[k][0], True)
            for t in r[k][1:]:
                self.muster(w, side, t, False)

    def muster(self, w, side, s, lead):
        """国 s が、戦争 w に兵を出す。"""
        W = self.W
        mine = self.at[w][side - 1]
        all_ = float(W.wars.men[s])
        men = max(0.55 * all_ - self.field[s], 0.15 * all_)
        if not lead and (W.n[s] < OWN or men < 300):
            if mine and men > 20:
                mine[0].allies.append([s, 0.6 * men])
                mine[0].men += 0.6 * men
                mine[0].full += 0.6 * men
            return
        if men < 150:
            return
        parts = [1.0]
        if W.n[s] >= TWO and (W.court.id[s, 1:5] >= 0).sum() >= 2:             # 大国は、2人の将軍に分けて進む
            parts = [0.6, 0.4]
        for k, p in enumerate(parts):
            self.mine[w][0].append(len(self.hosts))
            h = Host(len(self.hosts), s, w, side, int(W.cap[s]) if k == 0 else self.second(s), men * p)
            self.hosts.append([-1, int(W.uid[s]), side, int(W.y * 12 + W.mon), -1])
            self.command(h)
            if k == 0:
                self.with_king(h)
            mine.append(h)
            self.field[s] += h.men
            self.note(h)

    def second(self, s):
        """2つ目の軍が集まる町。都から300km以上はなれた、一番人の多いマス。"""
        W, cap = self.W, int(self.W.cap[s])
        c = [i for i in np.flatnonzero((W.own == s) & (W.occ < 0)).tolist() if self.km(cap, i) > 300]
        return max(c, key=lambda i: float(W.eco.N[i])) if c else cap

    def command(self, h):
        """手のあいている将軍のうち、一番すぐれた者が率いる。"""
        C, W = self.W.court, self.W
        busy = [x.gen for v in self.at.values() for x in v[h.side - 1] + v[2 - h.side] if x.s == h.s and x is not h]
        h.gen = C.best(h.s, [LEAD, ATT], 1, busy)
        h.gid = int(C.id[h.s, h.gen]) if h.gen >= 0 else -1

    def with_king(self, h):
        W, R, s = self.W, self.W.rulers, h.s
        if W.form[s] in ELECTED or not 16 <= R.age[s] <= 62 or R.row[s] < 0 or W.wars.lordk[s] == 3:
            return
        p = clip(0.22 + 0.12 * float(R.ab[s, 1]) + 0.08 * float(R.ab[s, 3]) + 0.25 * (W.form[s] == KHAN), 0.03, 0.75) * (0.15 if R.sex[s] else 1)
        if self.rng.random() < p:
            h.king = int(R.row[s])

    def drop(self, w, k=-1):
        """戦争が終わった。k: 戦争の記録の番号。"""
        if w not in self.at:
            return
        for side in self.at.pop(w):
            for h in side:
                self.disband(h)
        hosts, fights = self.mine.pop(w)
        for i in hosts:
            self.hosts[i][0] = k
        for i in fights:
            self.battles[i]["war"] = k

    def disband(self, h):
        h.mode = GONE
        self.note(h)
        r = self.hosts[h.id]
        r[4] = self.W.y * 12 + self.W.mon
        if self.W.alive[h.s]:
            self.field[h.s] = max(self.field[h.s] - h.men + total(m for _, m in h.allies), 0)

    def leave(self, w, s):
        """国 s が、戦争 w から抜けた。"""
        for side in self.at.get(w, ()):
            for h in [h for h in side if h.s == s]:
                side.remove(h)
                self.disband(h)
            for h in side:
                for a in [a for a in h.allies if a[0] == s]:
                    h.allies.remove(a)
                    h.men = max(h.men - a[1], 1.0)

    def note(self, h, t=None):
        """軍のいる所の記録。動いたとき、することが変わったとき、半年ごとに書く。"""
        t = self.W.y * 12 + self.W.mon if t is None else t
        now = h.c, self.doing(h)
        if now != h.seen or t - h.last >= 6:
            self.track.append((h.id, t, int(self.W.cell[h.c]), int(h.men / 10 + 0.5) if h.mode != GONE else 0, now[1], h.gid, h.king))
            h.seen, h.last = now, t

    @staticmethod
    def doing(h):
        """記録に書く、軍のしていること。"""
        return BREAK if h.cut > 0 and h.mode == MARCH else h.mode

    # ---- 人 ------------------------------------------------------------
    def skill(self, h):
        """率いる人の (統率, 攻め, 守り, 奇襲)。君主がいれば、よいほうの指図に従う。"""
        C, R = self.W.court, self.W.rulers
        a = C.ab[h.s, h.gen, :4].tolist() if h.gen >= 0 else [-0.4, -0.2, -0.2, -0.2]
        if h.king >= 0:
            m, amb = float(R.ab[h.s, 1]), float(R.ab[h.s, 3])
            k = [0.8 * m, 0.6 * m + 0.3 * amb, 0.6 * m - 0.2 * amb, 0.4 * m]
            if k[0] + 0.5 * (k[1] + k[2]) > a[0] + 0.5 * (a[1] + a[2]):
                a = k
        return a

    def quality(self, h):
        """兵1人の強さ（給料、正統性、軍事技術、政体）。将軍の分は含まない。"""
        W, s = self.W, h.s
        return float((0.6 + 0.8 * W.leg[s]) * W.eco.paid[s] ** 0.5 * (1.1 if W.con[s] else 1) * (0.6 if W.civ[s] > 0 else 1) * (1 + 1.3 * W.wars.mil[s])) * (0.55 + 0.45 * h.sup) * (1 - 0.35 * h.tired) * (0.5 + 0.5 * h.mor)

    def horse(self, s):
        """騎兵の割合。"""
        W = self.W
        if W.form[s] == KHAN:
            return 0.70
        t = W.eco.T[W.cap[s]]
        return float(0.04 + (0.05 * t[3] + 0.12 * t[5]) * W.eco.has[s, 2])

    # ---- 1か月 -----------------------------------------------------------
    def month(self, y, m):
        W = self.W
        wars = W.wars
        for w in list(self.at):
            r = wars.id.get(w)
            if r is None:
                continue
            A, B = self.at[w]
            r["bs"] *= 0.97
            for own, foe in ((A, B), (B, A)):
                for h in list(own):
                    self.check_people(h)
                    self.order(h, r, foe, m)
                    if h.mode != GONE:
                        self.march(h, foe, m)
            if A and B:
                self.contact(w, r, A, B, y, m)
            for own, foe in ((A, B), (B, A)):
                for h in list(own):
                    self.take(h, w, foe, m)
                    self.feed(h, m)
                    if h.men < 0.12 * h.full or h.men < 80:                       # 軍がなくなった
                        own.remove(h)
                        self.disband(h)
                    else:
                        self.note(h)
            for own, side, k in ((A, 1, "A"), (B, 2, "B")):                        # 軍を失った国は、都で集め直す
                s = r[k][0]
                if not own and W.alive[s] and self.rng.random() < 0.15:
                    self.muster(w, side, s, True)
        todo, self.after = self.after, []
        for act in todo:
            acts.run(W, y, act)

    def start_year(self, y):
        """兵の数は年ごとに決め直される。軍のほうが多くなっていたら、軍を小さくする。"""
        W, f = self.W, np.zeros(self.W.S)
        men = W.wars.men
        mine = [h for v in self.at.values() for side in v for h in side]
        for h in mine:
            f[h.s] += h.men - total(m for _, m in h.allies)
        for h in mine:
            k = 0.85 * men[h.s] / max(f[h.s], 1)
            if k < 1:
                h.men *= k
                h.allies = [[s, m * k] for s, m in h.allies]
        self.field = np.minimum(f, 0.85 * men)
        self.home = np.where(W.alive & (men > 0), 1 - self.field / np.maximum(men, 1), 0.66)
        if y % 10 == 0:
            self.guard(y)

    def check_people(self, h):
        """将軍が死んだり、君主が代わったりしていないか。"""
        C, R = self.W.court, self.W.rulers
        if h.gen >= 0 and C.id[h.s, h.gen] != h.gid:
            i = int(C.id[h.s, h.gen])
            if i >= 0 and C.people[i][19] == h.gid:                           # 国号が替わっただけで、同じ人
                h.gid = i
            else:
                self.command(h)
        elif h.gen < 0:
            self.command(h)
        if h.king >= 0 and R.row[h.s] != h.king:
            h.king = -1

    # ---- 動く ------------------------------------------------------------
    def holder(self, c):
        o = self.W.occ.item(c)
        return o if o >= 0 else self.W.own.item(c)

    def land(self, c):
        """マス c がどの国の土地か。だれも住めない荒れ地は、地図と同じく、近くの国の土地とみなす。"""
        o, h = self.holder(c), self.W.host.item(c)
        return o if o >= 0 or h < 0 else self.holder(h)

    def gate(self, h, back):
        """国の席ごとの、軍が入れるか。1 自分の側の国と同盟国、2 敵の国（占領しながら進む）、0 ほかの国、-1 敵の国（退くときは入れない）。"""
        V = self.W.wars
        side = V.side[h.w]
        return np.where(side == h.side, 1, np.where(side != 0, -1 if back else 2, V.ally[h.s])).astype(np.int8)

    def shut(self, gate, c):
        """マス c へ入れないか。"""
        o = self.land(c)
        return 0 <= o < self.W.S and gate[o] <= 0

    def way(self, h, goal, back=False, most=900):
        """今のマスから goal への道（A*）。goal が -1 なら、入れる国の一番近いマスへ。"""
        W, gate, S = self.W, self.gate(h, back).tolist(), self.W.S
        reach, fast, K = 250 + 0.12 * W.y, W.roads.fast, W.K
        q, came, cost = [(0.0, h.c)], {h.c: -1}, {h.c: 0.0}
        done = set()
        while q and len(done) < most:
            _, c = heapq.heappop(q)
            if c == goal or goal < 0 and c != h.c and 0 <= self.land(c) < S and gate[self.land(c)] == 1:
                p = []
                while c != h.c:
                    p.append(c)
                    c = came[c]
                return p[::-1]
            if c in done:
                continue
            done.add(c)
            g = cost[c]
            for j, d in [(j, 0.0) for j in self.nb[c]] + [x for x in self.sea[c] if x[1] < reach]:
                if self.shut(gate, j):
                    continue
                o = self.land(j)
                k = COST[gate[o]] if 0 <= o < S else 1.5
                v = g + (0.6 * d + 250 if d else 125 * self.rough[j] * k * fast.get(c * K + j, 1.0))
                if v < cost.get(j, 1e18):
                    cost[j], came[j] = v, c
                    heapq.heappush(q, (v + 0.8 * self.km(j, goal) if goal >= 0 else v, j))
        return []

    def go(self, h, goal, mode=MARCH):
        if goal != h.aim or not h.path:
            h.path = self.way(h, goal, mode == RETREAT) if goal != h.c else []
        h.aim, h.mode = goal, mode

    def force(self, h):
        return h.men * self.quality(h) * exp(0.16 * self.skill(h)[0]) * (0.5 if h.cut > 0 else 1)

    def cut_off(self, h, r):
        """帰る道を断たれた軍の、この月にすること。断たれていなければ False。"""
        W, S, g = self.W, self.W.S, self.rng
        o = self.land(h.c)
        k = int(self.gate(h, False)[o]) if 0 <= o < S else 1
        if k and h.cut <= 0:
            return False
        if k == 1 and (o >= 0 or self.way(h, int(W.cap[h.s]), True)):             # 味方の土地か、都へ帰れる所まで来た
            h.cut = 0
            return False
        if k == 0:                                                             # 足もとの土地が、独立や講和で他国のものになった。となりが味方か、だれのものでもない土地なら、そこへ下がる
            gate = self.gate(h, True)
            out = [j for j in self.nb[h.c] if not self.shut(gate, j)]
            if out:
                h.path, h.mode, h.aim, h.prog, h.ring, h.rest, h.cut = [next((j for j in out if self.holder(j) == h.s), out[0])], RETREAT, -1, 0.0, 0.0, 0, 0
                return True
            if W.parent[o] == W.uid[h.s] and W.y - W.born[o] <= 1:                 # 自国から分かれたばかりの国。兵は、その国に付く
                n = max(h.men - total(n for _, n in h.allies), 0.0)
                W.wars.men[h.s] = max(W.wars.men[h.s] - n, 0)
                W.wars.men[o] += n
                self.at[h.w][h.side - 1].remove(h)
                self.disband(h)
                return True
        h.cut += 1
        if k == 0:                                                             # 同盟国でない国の中。動けない
            h.mode, h.path, h.aim, h.prog, h.left, h.rest = STUCK, [], -1, 0.0, 0.0, 0
            if g.random() < 0.08 * h.cut:
                self.surrender(h, r, o)
            return True
        if k == 2 and g.random() < 0.06 * h.cut * (1 - h.sup):
            self.surrender(h, r, o)
            return True
        if h.rest > 0:
            h.rest -= 1
            h.mode, h.path = h.mode if h.mode in (TAKE, SIEGE) else REST, []
            return True
        at = self.holder(h.c)
        if 0 <= at < S and W.wars.side[h.w, at] == 3 - h.side:                    # 通り道の敵の土地を、落としてから進む
            h.mode, h.path = h.mode if h.mode in (TAKE, SIEGE) else MARCH, []
            return True
        h.path = self.way(h, -1)
        h.mode, h.aim = (MARCH, h.path[-1]) if h.path else (GUARD, -1)
        return True

    def surrender(self, h, r, o):
        """軍が国 o に降伏し、捕虜になる。"""
        W, men, now = self.W, self.W.wars.men, self.W.y * 12 + self.W.mon
        W.event(W.y, "降伏", h.s, o, cell=h.c, val=int(h.men), size=int(clip(h.men / 1000, 5, 120)), hint=f"味方の土地へ戻る道を断たれて{h.cut}か月。{h.men:,.0f}人が武器を捨て、捕虜になった")
        for s, n in [(h.s, max(h.men - total(n for _, n in h.allies), 0.0))] + [tuple(a) for a in h.allies]:
            if W.alive[s] and n >= 1:
                self.taken.append([int(W.uid[s]), s, int(W.uid[o]), o, float(n), now])
                men[s] = max(men[s] - n, 0)
        if h.gen >= 0:
            W.court.leave(h.s, h.gen, 11)
            h.gen = h.gid = -1
        h.king = -1
        r["bs"] = clip(r["bs"] + (-0.1 if h.side == 1 else 0.1), -0.6, 0.6)
        self.at[h.w][h.side - 1].remove(h)
        self.disband(h)

    def captives(self):
        """捕虜の行く末。1か月に1度。交換か身代金で帰り、2年たっても帰れなければ奴隷にされる。"""
        W, g, now = self.W, self.rng, self.W.y * 12 + self.W.mon
        N, gold = W.eco.N, W.eco.gold
        lives = lambda u, s: bool(W.alive[s]) and W.uid[s] == u

        def home(p, n, hint=""):
            p[4] -= n
            W.wars.men[p[1]] += 0.9 * n
            if hint and n >= 1000:
                W.event(W.y, "捕虜の帰国", p[1], p[3], cell=W.cap[p[1]], val=int(n), size=int(clip(n / 1000, 5, 120)), hint=f"{hint}、{n:,.0f}人が帰った")
        for p in self.taken:
            u0, a, u1, b, _, t = p
            if p[4] < 1:
                continue
            if not lives(u0, a):                                                # 帰る国がなくなった
                p[4] = 0.0
                continue
            if not lives(u1, b):                                                # 捕らえていた国がなくなった
                home(p, p[4])
                continue
            for q in self.taken:
                if q[0] == u1 and q[2] == u0 and q[4] >= 1 and p[4] >= 1 and g.random() < 0.2:
                    n = min(p[4], q[4])
                    home(p, n, "捕虜を交換し")
                    home(q, n)
            if p[4] >= 1 and now - t >= 3 and g.random() < 0.12:
                n = min(p[4], 0.5 * float(gold[a]) / RANSOM)
                if n >= 0.3 * p[4]:
                    gold[a] -= n * RANSOM
                    gold[b] += n * RANSOM
                    home(p, n, "身代金を払い")
            if p[4] >= 1 and now - t >= 24 and g.random() < 0.1:
                i, j, n = int(W.cap[a]), int(W.cap[b]), p[4]
                if n >= 1000:
                    W.event(W.y, "捕虜の奴隷化", a, b, cell=j, val=int(n), size=int(clip(n / 1000, 5, 120)), hint=f"交換も身代金もなく、{n:,.0f}人が奴隷にされた")
                n = min(n, 0.05 * float(N[i]))
                N[i] -= n
                N[j] += n
                W.folk.blend(np.array([j]), np.array([i]), np.array([n / max(float(N[j]), 1.0)]))
                W.wars.gr[a, b] = min(W.wars.gr[a, b] + 0.25, 1)
                p[4] = 0.0
        self.taken = [p for p in self.taken if p[4] >= 1]

    def order(self, h, r, foes, m):
        """この月に、どこへ向かって何をするか。"""
        W, g = self.W, self.rng
        h.wary *= 0.85
        if self.cut_off(h, r):
            return
        if h.mode == RETREAT and h.path:
            return
        if h.rest > 0:
            h.rest -= 1
            h.mode = h.mode if h.mode in (GATHER, TAKE, SIEGE) else REST            # 攻めている土地は、会戦のあとも囲みつづける
            h.path = []
            return
        if h.mode in (RETREAT, REST) and (h.mor < 0.6 or h.tired > 0.5):
            h.mode, h.path = REST, []
            return
        side = W.wars.side[h.w]
        near, foe = 1e9, None
        for f in foes:
            d = self.km(h.c, f.c) if f.mode != STUCK else 1e9
            if d < near:
                near, foe = d, f
        at = self.holder(h.c)
        at = int(side[at]) if 0 <= at < W.S else 0
        mine = at == h.side
        if self.speed[m][h.c] < 0.55 and h.mode not in (SIEGE, TAKE) and near > NEAR:      # 雪や長雨のあいだは動かない
            h.mode, h.path = WINTER, []
            return
        if foe is not None and near < 700:
            a = self.skill(h)
            x = self.force(h) / max(self.force(foe), 1)
            o = self.holder(foe.c)
            inside = 0 <= o < W.S and side[o] == h.side                       # 敵が自分の土地にいる
            busy = h.mode in (TAKE, SIEGE) and not mine                        # 攻めている土地は、敵が近くに来ても、落とすまで離れない
            if not busy and x > 0.75 * exp(-0.25 * a[1]) * (1 + h.wary) and (inside or near < 300):
                self.go(h, foe.c)
                if h.path or foe.c == h.c:                                     # 敵のいる所へ通れないときは、ほかのことをする
                    return
            if mine and h.c == foe.c == W.cap[h.s]:                            # 都を囲まれたら、城壁の中から出ない
                h.mode, h.path = GUARD, []
                return
            if x < (0.25 if mine else 0.45) and near < 300:
                return self.back(h, 3)
            if mine and near < (450 if x < 0.85 else 300) and (x < 0.85 or h.wary > 0.1):      # 敵より弱い軍と、退いてきた軍は、敵が去るか、兵がそろうまで自分の土地を守る
                h.mode, h.path = GUARD, []
                return
        if at == 3 - h.side:                                                   # 敵の土地にいるなら、落とすまで先へ進まない
            h.mode, h.path = h.mode if h.mode in (TAKE, SIEGE) else MARCH, []
            return
        if h.aim >= 0 and h.path and h.mode == MARCH and (W.mon + h.id) % 3:
            return
        c = self.target(h, r, foes)
        if c < 0:
            h.mode, h.path = GUARD, []
        else:
            self.go(h, c)
            if not h.path:
                h.mode = GUARD

    def target(self, h, r, foes):
        """つぎに落とす敵の土地、または取り返す自分の土地。なければ、守る所。"""
        W, S = self.W, self.W.S
        side = W.wars.side[h.w]
        foe = 3 - h.side
        lead, other = (r["A"][0], r["B"][0]) if h.side == 1 else (r["B"][0], r["A"][0])
        mates = [x for x in self.at[h.w][h.side - 1] if x.id < h.id]

        def far(c, to):
            return np.arccos(np.clip(dot3(W.pos[c], np.asarray(self.P3[to])), -1, 1)) * R_KM

        def pick(c, w=0.0):
            v = (1 + w * np.log1p(W.eco.N[c] / 3e4)) / (far(c, h.c) + 250)
            if w:                                                            # 味方の土地に囲まれた所から取り、前線をそろえて進む
                near = W.nb[c]
                o = np.where(W.occ[near] >= 0, W.occ[near], W.own[near])
                v = v * (1 + 0.3 * ((near >= 0) & (o >= 0) & (o < S) & (side[np.clip(o, 0, S - 1)] == h.side)).sum(1))
            for x in mates:                                                  # 味方の軍が受け持つ所は、まかせる
                v = np.where(far(c, x.aim if x.aim >= 0 else x.c) < 350, v * 0.3, v)
            return int(c[np.argmax(v)])
        lost = np.flatnonzero((W.occw == h.w) & (W.own == h.s))
        if len(lost):
            lost = lost[side[W.occ[lost]] == foe]
        mine = total(x.men for x in self.at[h.w][h.side - 1])
        his = total(x.men for x in foes) + 0.25 * W.wars.men[other]
        weak = mine < 0.9 * his
        if h.side == 2 and mine < 0.35 * his:                                  # 大きく劣る守り手は、都にこもる
            return int(W.cap[h.s]) if h.c != W.cap[h.s] else -1
        if h.side == 2 and weak:                                               # 劣る側は、敵の軍のそばの土地を取り返しに行かない
            for f in foes:
                lost = lost[far(lost, f.c) > 450]
        if h.side == 2 and len(lost):
            return pick(lost)
        if h.side == 1 and weak and h.wary > 0.3:                              # 負けた攻め手は、しばらく攻めに出ない
            return -1
        if h.side == 2 and weak:                                               # 守る側は、狙われた土地の近くで待つ
            c = r["goal"][(W.own[r["goal"]] == h.s) & (W.occ[r["goal"]] < 0)]
            c = pick(c) if len(c) else int(W.cap[h.s])
            return -1 if c == h.c else c
        c = r["goal"] if h.side == 1 else np.flatnonzero(W.own == other)
        o = np.where(W.occ[c] >= 0, W.occ[c], W.own[c])
        k = (o >= 0) & (o < S)
        c, o = c[k], o[k]
        c = c[side[o] == foe]
        if h.side == 1 and not len(c):
            if len(lost):
                return pick(lost)
            if mine > 1.3 * his and W.occ[W.cap[other]] < 0:                    # 狙った土地を取りおえ、なお優勢なら、都へ進む
                return int(W.cap[other])
        return pick(c, 0.5) if len(c) else -1

    def march(self, h, foes, m):
        if not h.path or h.rest > 0 or h.mode not in (MARCH, RETREAT):
            h.left = 0.0
            return
        v, W, side = self.speed[m], self.W, self.W.wars.side[h.w]
        fast, gate = W.roads.fast, self.gate(h, h.mode == RETREAT)
        h.left = min(h.left + 300 * (1 - 0.3 * h.tired), 700)
        start = h.c
        while h.path:
            j = h.path[0]
            if self.shut(gate, j):                                       # 道を決めたあとで、持ち主が変わった
                h.path = []
                break
            if h.mode == RETREAT and any(f.c == j for f in foes):               # 敵の軍のいる所は、通り抜けられない
                h.path = []
                break
            d = self.km(h.c, j)
            f = fast.get(h.c * W.K + j, 1.0)                                  # 街道では速く進み、ぬかるみや雪にも妨げられにくい
            need = d * self.rough[j] * f / max(v[j] + (1 - f) * (1 - v[j]), 0.2) if d < NEAR else 0.6 * d + 200
            if h.left < need:
                break
            h.left -= need
            if h.c != start:                                                 # 1か月に何マスも進むときは、途中のマスも残す
                self.track.append((h.id, self.W.y * 12 + self.W.mon, int(self.W.cell[h.c]), int(h.men / 10 + 0.5), self.doing(h), h.gid, h.king))
            h.c = h.path.pop(0)
            h.prog = h.ring = 0.0
            if h.mode == MARCH:
                o = self.holder(h.c)
                if 0 <= o < W.S and side[o] and side[o] != h.side or any(self.km(h.c, f.c) < 60 for f in foes):      # 敵の土地は、落としてから先へ進む
                    h.path = []
                    break
        if not h.path:
            h.left = 0.0
            if h.mode == RETREAT:
                h.mode, h.rest = REST, 2

    # ---- 占領と補給 --------------------------------------------------------
    def stock(self, c):
        """囲まれた都の蓄えが、何か月もつか。港のある都は、海からも運べる。荒れた土地では少ない。"""
        W = self.W
        return self.store * (2.0 if W.port_[c] else 1.0) * (1 - 0.5 * float(W.eco.dmg[c]))

    def take(self, h, w, foes, m):
        """いるマスが敵の土地なら、攻め落とす。"""
        if h.mode in (RETREAT, REST, WINTER, GATHER, STUCK) or h.rest > 0:
            return
        W, c, side = self.W, h.c, self.W.wars.side[w]
        o = self.holder(c)
        if not (0 <= o < W.S and side[o] == 3 - h.side):
            return
        cap = W.cap[o] == c
        inside = [f for f in foes if f.c == c and f.mode != RETREAT]
        if inside and not cap:
            return
        h.mode, h.path = SIEGE if cap or W.eco.town[c] > 6e4 else TAKE, []
        free = W.own[c] == h.s                                               # もとの自分の土地は、取り返しやすい
        mil = W.wars.mil
        need = self.pace * (0.25 * W.eco.N[c] + 2500) * (1 + 0.5 * float(W.def_[c]) * (1 - 0.3 * W.eco.T[c, 10])) * (4.0 if cap else 1.0) * (0.6 + 0.6 * self.home[o]) * (0.5 if free else 1) * (1 + 1.3 * mil[o]) / (1 + 1.3 * mil[h.s]) * F_DEF[W.form[o]] / F_ATT[W.form[h.s]]
        need *= 0.5 if h.cut > 0 else 1                                       # 帰る道をあけるだけで、先へ進む
        need *= 1 + 2 * total(f.men for f in inside) / max(h.men, 1)              # こもった軍が守る
        h.prog += h.men * (0.4 + 0.6 * h.sup) * (1 + 0.12 * self.skill(h)[1]) * max(self.speed[m][c], 0.35) / max(float(need), 1.0)
        hungry = False
        if cap:                                                              # 兵糧攻め。蓄えが尽きると、都は数か月のうちに開く
            h.ring += min(h.men / (0.02 * float(W.eco.N[c]) + 1500), 1.0)
            hungry = h.ring > self.stock(c)
            if hungry:
                h.prog += 0.2
        if h.prog >= 1:
            W.wars.soon[m].append((c, h.s, o, w))
            p = self.fall_in * min(h.men / (0.10 * W.eco.N[c] + 1000), 1)     # 拠点が落ちると、守る軍のいないまわりの土地も従う
            for q in W.nb[c].tolist():
                if q >= 0 and q != W.cap[o] and self.holder(q) == o and W.eco.town[q] < 6e4 and not any(f.c == q and f.mode != RETREAT for f in foes) and self.rng.random() < p * (1 - 0.15 * min(float(W.def_[q]), 3)):
                    W.wars.soon[m].append((q, h.s, o, w))
            h.prog, h.ring, h.aim, h.mode = 0.0, 0.0, -1, MARCH
            for f in inside:                                                # 落ちた都から逃げる
                self.lose(f, 0.5 * f.men)
                f.mor, f.mode, f.rest = 0.2, REST, 3
            h.men *= 0.97                                                    # 守備に残す
            if cap and W.n[o] >= 5:
                W.event(W.y, "占領", h.s, o, cell=c, hint=f"{h.men:,.0f}人の軍が囲み、蓄えが尽きて開いた" if hungry else f"{h.men:,.0f}人の軍が囲んだ")
                W.wars.id[w]["bs"] += 0.15 if h.side == 1 else -0.15

    def feed(self, h, m):
        """補給と、病気や逃亡による減り方。"""
        W, c, s = self.W, h.c, h.s
        side = W.wars.side[h.w]
        o = self.holder(c)
        mine = 0 <= o < W.S and side[o] == h.side
        line = exp(-self.km(int(W.cap[s]), c) * float(W.roads.cut(s, c)) / float(W.wars.D[s])) * (1.25 if W.port_[c] else 1)
        if mine:
            line = max(line, 0.65)
        if h.cut > 0:                                                         # 国からの荷は届かない
            line = 0.0
        near = [f for f in self.at[h.w][2 - h.side] if f.c == c and f.mode not in (RETREAT, GATHER)] if mine and W.cap[o] == c else []      # 都にこもる軍を囲む敵
        hungry = any(f.ring > self.stock(c) for f in near)
        food = W.season.food
        N = max(float(W.eco.N[c]), 1.0)
        h.sup = 0.1 if hungry or h.mode == STUCK else clip(line + 0.12 * N * float(food[c]) / max(h.men, 1), 0.05, 1)
        food[c] = max(float(food[c]) - (1.15 - min(line, 1)) * 2 * h.men / 12 / N, 0)
        if not mine:
            W.eco.dmg[c] = min(W.eco.dmg[c] + 0.02, 0.8)
        lost = h.men * (0.008 + 0.06 * (1 - h.sup) + 0.012 * (1 - self.speed[m][c]) * (not mine))
        self.lose(h, lost)
        if h.cut > 0 and 0 <= self.land(c) < W.S and side[self.land(c)] == 3 - h.side:      # 敵の国に残った兵が、追い討ちをかける
            o = self.land(c)
            self.lose(h, h.men * clip(0.06 * W.wars.men[o] * self.home[o] / max(h.men, 1), 0, 0.2))
        spare = W.wars.men[s] - self.field[s]
        if not near and h.cut <= 0 and h.men < h.full and h.sup > 0.55 and spare > 0.3 * W.wars.men[s]:           # 国から兵を足す
            add = min(0.06 * h.full, 0.2 * spare)
            h.men += add
            self.field[s] += add
        if h.mode in (REST, WINTER, GUARD, GATHER):
            h.tired, h.mor = max(h.tired - 0.22, 0), min(h.mor + 0.15, 1)
        else:
            h.tired = min(h.tired + 0.035 + 0.05 * (1 - h.sup), 1)
            h.mor = clip(h.mor + 0.05 * (1 - h.mor) - 0.08 * max(0.6 - h.sup, 0), 0, 1)
            if h.tired > 0.75 and h.mode == MARCH:
                h.rest = 2

    def lose(self, h, x):
        """軍から x 人が減る。国の兵も、そのぶん減る。"""
        men = self.W.wars.men
        k = min(x / max(h.men, 1), 1)
        h.men -= k * h.men
        for a in h.allies:
            men[a[0]] = max(men[a[0]] - k * a[1], 0)
            x -= k * a[1]
            a[1] *= 1 - k
        men[h.s] = max(men[h.s] - max(x, 0), 0)
        self.field[h.s] = max(self.field[h.s] - max(x, 0), 0)

    # ---- 会戦 ------------------------------------------------------------
    def contact(self, w, r, A, B, y, m):
        """隣り合った両軍が、会戦になるか。"""
        d, a, b = min(((self.km(a.c, b.c), i, j) for i, a in enumerate(A) for j, b in enumerate(B) if a.mode != STUCK and b.mode != STUCK), default=(1e9, 0, 0))
        if d > NEAR:
            return
        a, b, g = A[a], B[b], self.rng
        if a.mode == GATHER and b.mode == GATHER:
            return
        x = log(max(self.force(a), 1) / max(self.force(b), 1))
        sa, sb = self.skill(a), self.skill(b)
        # 両軍とも、相手の力をまちがえて見積もる。奇襲の上手な将軍ほど、正しく見る
        ea, eb = x + g.normal(0, 0.4 * exp(-0.25 * sa[3])), -x + g.normal(0, 0.4 * exp(-0.25 * sb[3]))
        sky = self.sky(a.c, m)
        side = self.W.wars.side[w]
        # 奇襲と待ち伏せ: 弱い側が、天気や地形を使ってしかける
        for p, q, sp, sq, e in ((a, b, sa, sb, ea), (b, a, sb, sa, eb)):
            if p.mode in (RETREAT, REST) or p.cut > 0 or p.men < 100:
                continue
            o = self.holder(q.c)
            home = 0 <= o < self.W.S and side[o] == p.side                      # しかける側の土地
            split = len(B if p is a else A) > 1 or q.men < 0.75 * q.full or bool(q.allies)
            raid = 0.0032 * exp(0.9 * (sp[3] - 0.6 * sq[3] - 0.3 * sq[0])) * (2.5 if sky in (2, 3) else 1.0) * (1.6 if split else 1.0) * (1.7 if e < -0.35 else 0.8) * (1.5 if q.mode in (SIEGE, TAKE, REST) else 1)
            rough = float(self.W.def_[q.c])
            trap = 0.014 * exp(0.8 * (sp[3] - 0.7 * sq[3])) * (2.2 if rough > 0.8 else 0.25) * (2.0 if home else 0.2) * (1.5 if q.mode == MARCH else 0.7) * (1.4 if q.allies else 1.0)
            u = g.random()
            if u < min(raid, 0.35):
                return self.battle(w, r, p, q, RAID, sky, y, m)
            if u < min(raid, 0.35) + min(trap, 0.4):
                return self.battle(w, r, p, q, AMBUSH, sky, y, m)
        if sky == 4 and g.random() < 0.6:
            return
        wa = ea + 0.25 * sa[1] + (0.5 if b.mode == SIEGE else 0) > -0.10 and a.mode not in (RETREAT, REST) and a.cut <= 0
        wb = eb + 0.25 * sb[1] + (0.5 if a.mode == SIEGE else 0) > -0.10 and b.mode not in (RETREAT, REST) and b.cut <= 0
        if not (wa or wb):
            return
        p, q = (a, b) if wa and (not wb or ea > eb) else (b, a)
        if not (wa and wb):
            if q.c == self.W.cap[q.s]:                                       # 都の壁の中にこもる。戦わずに囲まれる
                q.mode, q.path = GUARD, []
                return
            stuck = q.rest > 0 or q.mode == SIEGE
            if q.cut <= 0 and g.random() > (0.35 if stuck else 0.12):                          # 弱いほうは戦いを避ける
                o, e = self.holder(q.c), eb if q is b else ea
                if stuck or q.mode == RETREAT:
                    pass
                elif e < -0.8 or not (0 <= o < self.W.S and side[o] == q.side):
                    self.back(q, 3)
                else:                                                        # 自分の土地では、大きく劣るときだけ退く。それ以外は、その場で守りを固めてにらみ合う
                    q.mode, q.path, q.wary = GUARD, [], max(q.wary, 0.5)
                return
        self.battle(w, r, p, q, RELIEF if q.mode == SIEGE or p.c == self.W.cap[p.s] or q.c == self.W.cap[q.s] else FIELD, sky, y, m)

    def sky(self, c, m):
        P, T, u = float(self.W.season.P[m, c]), float(self.W.season.T[m, c]), self.rng.random()
        wet = clip(P / 10, 0.03, 0.7)
        return (4 if T < 0 else 2) if u < wet else 3 if u < wet + 0.07 else 1 if u < wet + 0.35 else 0

    def back(self, h, far):
        """都のほうへ退く。都で負けた軍は、城壁の中に残る。"""
        if h.c == self.W.cap[h.s] and self.W.occ[h.c] < 0:
            h.path, h.mode, h.aim, h.prog, h.left, h.wary, h.ring = [], GUARD, -1, 0.0, 0.0, 1.0, 0.0
            return
        p = self.way(h, int(self.W.cap[h.s]), True) or self.way(h, -1, True)
        h.path, h.mode, h.aim, h.prog, h.left = p[:far], RETREAT if p else REST, -1, 0.0, 300.0
        h.wary, h.ring = 1.0, 0.0
        if not p:
            h.rest = 2
        o = self.land(h.c)
        h.cut = 0 if p or 0 <= o < self.W.S and self.gate(h, True)[o] == 1 else max(h.cut, 1)

    def battle(self, w, r, p, q, kind, sky, y, m):
        """会戦。p がしかけ、q が受ける。両軍の残りの兵を、6つの段階ごとに記録する。"""
        W, g = self.W, self.rng
        wars, C = W.wars, W.court
        c = q.c
        X = [[p], [q]]
        for i, h in enumerate((p, q)):                                         # 近くの味方も加わる
            X[i] += [o for o in self.at[w][h.side - 1] if o is not h and o.mode not in (RETREAT, REST, GATHER, STUCK) and self.km(o.c, c) < NEAR]
        sk = [self.skill(p), self.skill(q)]
        men0 = [total(h.men for h in v) for v in X]
        ally = [[[*a, h] for h in v for a in h.allies] + [[h.s, h.men, h] for h in v[1:] if h.s != v[0].s] for v in X]
        cav = [total(h.men * self.horse(h.s) for h in v) / max(n, 1) for v, n in zip(X, men0)]
        rough, wet = float(W.def_[c]), float(W.wet[c])
        land = 3 if wet > 0.3 else 2 if rough > 1.5 else 1 if rough > 0.5 else 4 if W.river[c] else 0
        plain = land in (0, 4)
        o = self.holder(c)
        home = 1 if 0 <= o < W.S and wars.side[w, o] == q.side else 0
        N = [float(n) for n in men0]
        Q = [total(h.men * self.quality(h) for h in v) / max(n, 1) * exp(0.16 * s[0] + 0.10 * s[1 if i == 0 else 2]) * (1 + (0.25 if plain else -0.1) * (x - 0.1)) for i, (v, n, s, x) in enumerate(zip(X, men0, sk, cav))]
        Q[1] *= 1 + 0.16 * min(rough, 3) + 0.08 * home + 0.12 * (land == 4)
        Q = [v * exp(g.normal(0, 0.30)) for v in Q]                          # 陣形、合図、兵の勢いなど、数えていないもの
        mor = [0.75 + 0.25 * min(h.mor for h in v) + 0.08 * (v[0].king >= 0) for v in X]
        dead = [0, 0]                                                          # 1 将軍の戦死、2 将軍が捕らわれる、4 君主の戦死
        turn, flip, routed = -1, -1, -1                                           # 寝返った国、包囲した側、崩れた側
        hit = [1.0, 1.0]                                                       # 相手に与える損害の倍率
        if kind == RAID:
            Q[1] *= 0.30 + 0.05 * sk[1][0]
            mor[1] -= 0.25
            if g.random() < 0.22 * exp(0.4 * sk[0][3]):                           # 本陣に届いた
                dead[1] |= self.fall(X[1][0], 0.75)
                mor[1] -= 0.55
        elif kind == AMBUSH:
            Q[1] *= 0.42 + 0.05 * sk[1][0]
            hit[0] *= 2.2
            mor[1] -= 0.2
        for i in (0, 1):                                                       # 帰る道を断たれた軍は、追い討ちで崩れやすい
            if X[i][0].cut > 0:
                Q[i] *= 0.6
                hit[1 - i] *= 2
                mor[i] -= 0.2
        steps = [(100, 100)]
        for t in range(6):
            f = [max(n, 1) * v for n, v in zip(N, Q)]
            for i in (0, 1):
                e = 1 - i
                x = min(0.015 * (f[e] / f[i]) ** 0.5 * hit[e] * exp(g.normal(0, 0.3)), 0.35)
                N[i] *= 1 - x
                mor[i] -= 5.0 * x + 0.06 * clip(log(f[e] / f[i]), -0.5, 1.5) + g.normal(0.02, 0.09)
            if t == 2 and flip < 0 and kind in (FIELD, RELIEF):                   # 包囲: 平地で、騎兵に勝り、相手が強引に攻める
                for i in (0, 1):
                    e = 1 - i
                    rash = sk[e][1] - sk[e][2]
                    pr = 0.30 * exp(0.8 * sk[i][0] + 0.3 * sk[i][3]) * max(rash, 0) * plain * clip((cav[i] - cav[e]) * 6, 0, 1.5)
                    if g.random() < min(pr, 0.5):
                        flip, kind = i, ROUND
                        hit[i] *= 6
                        mor[e] -= 0.3
                        break
            if t in (2, 3) and turn < 0:                                         # 寝返り
                for i in (0, 1):
                    for a in ally[i]:
                        s, n = a[0], a[1]
                        L = X[i][0].s
                        pr = 0.012 * (3 if wars.fr[s, L] < -0.1 else 1) * (2 if f[1 - i] > 1.3 * f[i] else 0.6) * (1.6 if wars.lord[s] == L else 1) * (0.2 if wars.kin[s, L] > 0.3 else 1) * exp(0.5 * sk[1 - i][3]) * (2 if kind == AMBUSH and i == 1 else 1)
                        if turn < 0 and s != L and g.random() < pr:
                            turn = s
                            N[i], N[1 - i] = max(N[i] - n, 1), N[1 - i] + n
                            men0[i], men0[1 - i] = max(men0[i] - n, 1), men0[1 - i] + n
                            mor[i] -= 0.35
                            self.after.append(acts.pack("turned", (s, L, w, len(self.battles))))
            steps.append(tuple(int(round(100 * n / max(z, 1))) for n, z in zip(N, men0)))
            low = [i for i in (0, 1) if mor[i] <= 0]
            if low:
                routed = min(low, key=lambda i: mor[i])
                break
        if routed < 0 and abs(mor[0] - mor[1]) > 0.18:                             # 崩れはしないが、先に退いた側の負け
            routed, calm = int(mor[1] < mor[0]), True
        else:
            calm = False
        if routed >= 0:                                                        # 追い討ち
            e = 1 - routed
            x = (0.02 if calm else 0.05 + 0.25 * max(cav[e] - 0.4 * cav[routed], 0) * (1 if plain else 0.4)) * exp(g.normal(0, 0.4))
            if flip == e:
                x += g.uniform(0.2, 0.5)
            if kind == AMBUSH and routed == 1:
                x += g.uniform(0.05, 0.45)
            N[routed] *= 1 - min(x, 0.85)
        steps.append(tuple(int(round(100 * n / max(z, 1))) for n, z in zip(N, men0)))
        loss = [clip(1 - n / max(z, 1), 0, 0.95) for n, z in zip(N, men0)]
        for i in (0, 1):
            if not dead[i]:
                dead[i] |= self.fall(X[i][0], min((0.5 if flip == 1 - i else 0.02 if routed != i else 0.05) + 0.5 * max(loss[i] - 0.1, 0), 0.6))
        k = len(self.battles)
        L = [v[0] for v in X]
        who = [h.gid if h.king < 0 or self.leads(h) else -2 - h.king for h in L]         # 家臣の番号。君主が率いたら -2-行
        self.mine[w][1].append(k)
        self.battles.append(dict(war=-1, t=y * 12 + m, cell=int(W.cell[c]), kind=kind, sky=sky, land=land, a=int(W.uid[L[0].s]), b=int(W.uid[L[1].s]), na=int(men0[0]), nb=int(men0[1]), la=int(men0[0] * loss[0]), lb=int(men0[1] * loss[1]),
                                 ga=who[0], gb=who[1], ka=L[0].king, kb=L[1].king, win=-1 if routed < 0 else 1 - routed, da=dead[0], db=dead[1], turn=int(W.uid[turn]) if turn >= 0 else -1, ca=int(100 * cav[0]), cb=int(100 * cav[1]),
                                 oa=int(100 * total(a[1] for a in ally[0]) / max(men0[0], 1)), ob=int(100 * total(a[1] for a in ally[1]) / max(men0[1], 1)), steps=steps, calm=calm))
        for i in (0, 1):
            for h in X[i]:
                self.lose(h, loss[i] * h.men)
                h.tired = min(h.tired + 0.25, 1)
                h.mor = clip(h.mor - 1.2 * loss[i] + (0.15 if routed == 1 - i else -0.25 if routed == i else 0), 0.05, 1)
                if routed == i:
                    self.back(h, 2 if calm else 3)
                else:
                    h.rest = max(h.rest, 1)
                    if routed >= 0 and h.mode in (TAKE, SIEGE):                 # 勝った軍が攻めている土地は、早く落ちる
                        h.prog += (0.1 if calm else 0.3) * (0.5 if h.mode == SIEGE else 1)
        self.result(w, r, k, L, loss, men0, routed, y)

    def leads(self, h):
        """将軍が指図しているか（君主より統率がよいか）。"""
        return h.gen >= 0 and float(self.W.court.ab[h.s, h.gen, LEAD]) > 0.8 * float(self.W.rulers.ab[h.s, 1])

    def fall(self, h, p):
        """負けた軍の、率いる人の運命。"""
        g, W, out = self.rng, self.W, 0
        if h.gen >= 0 and g.random() < p:
            out = 1 if g.random() < 0.6 else 2
            W.court.leave(h.s, h.gen, 4 if out == 1 else 11)
            h.gen = h.gid = -1
        if h.king >= 0 and g.random() < 0.55 * p:
            out |= 4
            self.after.append(acts.pack("slain", (h.s, W.uid[h.s], h.king, len(self.battles))))
        return out

    def slain(self, s, u, row, k):
        W = self.W
        if W.alive[s] and W.uid[s] == u and W.rulers.row[s] == row:
            W.cause.at = k
            W.rulers.end(s, W.y, 2)
            W.cause.at = -1

    def turned(self, s, lead, w, k):
        """会戦のさなかに寝返った国は、戦争から抜け、盟約や主従の関係も終わる。"""
        W = self.W
        wars = W.wars
        if not W.alive[s] or not W.alive[lead] or w not in wars.id or s in (wars.id[w]["A"][0], wars.id[w]["B"][0]):
            return
        W.event(W.y, "寝返り", s, lead, cell=W.cap[s], hint=f"会戦#{k}で、相手の側についた", size=int(W.n[lead]))
        wars.leave(w, s)
        if wars.lord[s] == lead:
            wars.unbind(s, W.y)
        wars.part_ways(s, lead, W.y)
        wars.fr[s, lead] = wars.fr[lead, s] = -0.6
        wars.gr[lead, s] = min(wars.gr[lead, s] + 0.4, 1)

    def result(self, w, r, k, L, loss, men0, routed, y):
        """会戦の結果を、戦争と国につなげる。"""
        W, wars, g = self.W, self.W.wars, self.rng
        b = self.battles[k]
        for i, h in enumerate(L):
            z = "ea" if h.side == 1 else "ed"
            r[z] = min(r[z] + 0.5 * loss[i] * men0[i] / max(wars.men[h.s], men0[i], 1), 1)
        n = b["na"] + b["nb"]
        size = int(clip(n / 1000, 5, 120))
        if routed < 0:
            if size >= 10:
                W.event(y, "引き分け", L[0].s, L[1].s, cell=int(W.back[b["cell"]]), val=k, size=size)
            return
        win, lose = L[1 - routed], L[routed]
        e = 1 - routed
        hurt = loss[routed] * men0[routed] / max(wars.men[lose.s] + loss[routed] * men0[routed], 1)        # 負けた国が失った、兵の割合
        v = clip(0.9 * hurt + 0.03 + 0.2 * bool(b["da" if routed == 0 else "db"] & 4), 0, 0.5)
        r["bs"] = clip(r["bs"] + (v if win.side == 1 else -v), -0.6, 0.6)
        less = men0[e] < 0.8 * men0[routed]
        W.court.praise(win.s, 0.10 + 1.2 * v + 0.15 * less, win.gen) if win.gen >= 0 else None
        if lose.gen >= 0:
            W.court.praise(lose.s, -0.15, lose.gen)
        W.leg[win.s], W.leg[lose.s] = min(W.leg[win.s] + 0.06 * v, 0.95), max(W.leg[lose.s] - 0.10 * v, 0.05)
        wars.mom[win.s] = min(wars.mom[win.s] + 0.5 * v, 1.5)
        W.event(y, "会戦", win.s, lose.s, cell=int(W.back[b["cell"]]), val=k, size=size)
        if hurt > 0.15:                                                       # 大敗すると、従っていた国が離れる
            for t in np.flatnonzero((wars.lord == lose.s) & W.alive & np.isin(wars.lordk, (1, 2))):
                if g.random() < 0.9 * hurt * (1.4 if wars.lordk[t] == 1 else 0.7):
                    self.after.append(acts.pack("desert", (t, lose.s, k)))

    def desert(self, t, l, k):
        W, wars = self.W, self.W.wars
        if W.alive[t] and W.alive[l] and wars.lord[t] == l:
            wars.unbind(t, W.y)
            wars.gr[l, t] = min(wars.gr[l, t] + 0.3, 1)
            if max(W.n[t], W.n[l]) >= 12:
                W.event(W.y, "離脱", t, l, cell=W.cap[t], val=1, hint=f"宗主国が会戦#{k}で大敗した")

    # ---- 国境の守備 --------------------------------------------------------
    def guard(self, y):
        """国に残った兵のうち、国境に置く分を、隣の国の脅威に応じてマスに割りふる。都には3割を置く。"""
        W, S = self.W, self.W.S
        wars, own = W.wars, W.own
        i, j = np.r_[W.EI, W.EJ], np.r_[W.EJ, W.EI]
        a, b = own[i], own[j]
        k = (a >= 0) & (a < S) & (a != b)
        i, a, b = i[k], a[k], b[k]
        st = (b >= 0) & (b < S)
        t = np.where(st, b, 0)
        P = np.sqrt(np.maximum(wars.P, 0.05))
        v = np.where(st, P[t] * np.where(wars.war[a, t] > 0, 4.0, np.where(wars.ally[a, t] | (wars.lord[a] == t) | (wars.lord[t] == a), 0.15, 1 + wars.gr[a, t] - wars.fr[a, t])), 0.1)
        x = np.bincount(i, v, W.K)
        al = np.flatnonzero((own >= 0) & (own < S))
        tot = np.bincount(own[al], x[al], S)
        men = wars.men * self.home
        o = own[al]
        g = 0.7 * men[o] * x[al] / np.maximum(tot[o], 1e-9)
        g = g + np.where(W.cap[o] == al, np.where(tot[o] > 0, 0.3, 1.0) * men[o], 0)
        k = g >= 20
        self.guards.append((y, W.cell[al[k]].astype(np.int32), np.minimum(g[k] / 10, 65535).astype(np.uint16)))

    # ---- まとめ -----------------------------------------------------------
    def report(self):
        """較正のための数字。"""
        B, W = self.battles, self.W
        if not B:
            return {}
        d = [b for b in B if b["win"] >= 0]
        w = np.array([b["win"] for b in d])
        n, l = np.array([[b["na"], b["nb"]] for b in d], float), np.array([[b["la"], b["lb"]] for b in d], float)
        i = np.arange(len(d))
        f = l / np.maximum(n, 1)
        ratio = n[i, w] / np.maximum(n[i, 1 - w], 1)
        big = [x for x in W.wars.wlog if len(x) > 10 and x[10]]
        s = np.array([x[5] for x in big])
        per = np.bincount([b["war"] for b in B if b["war"] >= 0], minlength=1)
        return dict(大きな戦争=len(big), 大きな戦争の長さ=float(np.mean([x[3] - x[2] for x in big])), 大きな戦争で始めた側の勝ち=float((s >= 0.2).mean()), 大きな戦争で守った側の勝ち=float((s <= -0.2).mean()), 会戦=len(B), 会戦のある戦争ごとの数=float(per[per > 0].mean()),
                    引き分け=1 - len(d) / len(B), 勝った側の損害=float(f[i, w].mean()), 負けた側の損害=float(f[i, 1 - w].mean()), 少ない側の勝ち=float((ratio < 1).mean()), 半分以下の側の勝ち=float((ratio < 0.5).sum() / max(((ratio < 0.5) | (ratio > 2)).sum(), 1)),
                    会戦の種類={t: int(c) for t, c in zip(TYPE, np.bincount([b["kind"] for b in B], minlength=len(TYPE)))}, 会戦で死んだ君主=sum(bool(b[k] & 4) for b in B for k in ("da", "db")), 会戦で失った将軍=sum(bool(b[k] & 3) for b in B for k in ("da", "db")),
                    寝返り=sum(b["turn"] >= 0 for b in B), 会戦の人数=float(np.median([b["na"] + b["nb"] for b in B])), 軍の記録の行=len(self.track))

    def check(self):
        W = self.W
        for w, v in self.at.items():
            assert w in W.wars.id
            for k, side in enumerate(v):
                for h in side:
                    assert W.alive[h.s] and W.wars.side[w, h.s] == k + 1 and h.men > 0 and h.mode != GONE
        assert (self.field >= 0).all() and (self.home >= 0).all() and (self.home <= 1).all()

    def tell(self, k):
        """会戦の勝ち負けを分けたもの。効いた順に3つまで。"""
        b = self.battles[k]
        if b["win"] < 0:
            return "どちらも崩れず、日が暮れて両軍が退いた"
        w = b["win"]
        n, me, he = (b["na"], b["nb"]), "ab"[w], "ab"[1 - w]
        r = n[w] / max(n[1 - w], 1)
        t = []
        if b["kind"] == RAID and w == 0:
            t.append({2: "雨にまぎれて本陣を襲った", 3: "霧にまぎれて本陣を襲った"}.get(b["sky"], "本陣を不意に襲った"))
        elif b["kind"] == AMBUSH and w == 0:
            t.append(f"{LAND[b['land']]}で、行軍中の長い列を待ち伏せた")
        elif b["kind"] in (RAID, AMBUSH):
            t.append("不意の攻めを受けたが、立て直した")
        elif b["kind"] == ROUND:
            t.append("攻めこんだ相手を、騎兵で後ろから囲んだ")
        if b["turn"] >= 0:
            t.append("戦いのさなかに寝返りが出た")
        if r > 1.25:
            t.append(f"兵が相手の{r:.1f}倍いた")
        elif r < 0.8:
            t.append(f"兵は相手の{r:.1f}倍しかなかったが、将軍と兵の質でまさった")
        if b["d" + he] & 4:
            t.append("相手の君主を討ち取った")
        elif b["d" + he] & 3:
            t.append("相手の将軍を討ち取った" if b["d" + he] & 1 else "相手の将軍を捕らえた")
        if w == 1 and b["land"] in (1, 2, 4):
            t.append(f"{LAND[b['land']]}に陣を構えて守った")
        return "、".join(t[:3]) or "兵の数は近く、将軍の指図と兵の士気でまさった"
