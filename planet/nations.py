"""国の歴史: 5000年前から現在まで、1か月ずつ。

暦は、地球と同じ1年12か月（初期設定に自転と公転の長さがなく、気候も12か月で計算しているため）。
  1か月ごと   君主の死と即位、反乱、宣戦と講和、口実づくり、軍の移動、補給、会戦、包囲
  季節ごと    収穫と食べ物の蓄え、行軍のしやすさ
  1年ごと     人口、税の決算、制度と技術、民族と言語、宗教、外交の方針
1年に1度だけ起きるかどうかを決めるものは、年の初めに1年ぶんの率でまとめて引き、起きる月を割りあてて、その月に起こす（agenda）。
だから1年ぶんの率は、1年ずつ計算していたときと変わらない。毎月計算するのは、戦争か口実づくりをしている国だけで、静かな国に手間はかからない。

マス（約120km）ごとに、人口・民族・制度・技術・荒れ具合を持ち、国ごとに、政体・君主・国庫・兵・正統性・外交の方針を持つ。
土台は Turchin et al. 2013（制度の形質 U が征服で広まり、軍事技術 M が草原から広がる）。その上に次を足した。

  rulers.py   君主の能力と性格、死と廃位、継承、王朝
  court.py    家臣（宰相・将軍・長官）の能力、家、忠誠
  season.py   月ごとの行軍のしやすさ、収穫と蓄え
  economy.py  人口と収容力、作柄と飢饉、疫病、税と国庫、技術、資源、都市
  armies.py   大きな戦争の、軍の位置、補給、会戦
  wars.py     国どうしの関係、外交の方針、宣戦、占領、講和と割譲、同盟、朝貢と属国
  roads.py    街道の造営、手入れ、荒廃
  unions.py   公国と侯国、同君連合と連合王国、連邦と合衆国
  church.py   教皇と教皇領
  folk.py     民族の割合、同化、移住、大移動、分岐、民族意識
  faith.py    宗教の起こりと広まり、国教、分派

都市国家（マス1つ）は、君主も国庫も持たない軽い扱いにする。マスが2つになった時に「国」になる。
own の値: -1 = 国がない、0〜S-1 = 国の席、S+マス = 都市国家。
"""
from __future__ import annotations

import numpy as np
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components

from . import acts
from .cause import Cause
from .exact import dot3
from .forms import CHIEF, DUCHY, ELECTED, EMPIRE, F_ATT, F_REACH, FED, KHAN, KING, LEAGUE, MARCH, PAPAL, REPUBLIC, ROYAL, THEO, UNITED, USA, crown_of
from .mesh import R_KM

KINDS = ["建国", "滅亡", "即位", "幼君", "女王", "王朝交代", "共和制", "断絶", "暗殺", "戦死", "継承法", "継承戦争", "称帝", "政体", "遷都", "離反", "独立", "崩壊", "分割相続",
         "宣戦", "参戦", "講和", "首都陥落", "同盟", "朝貢", "属国", "併合", "合同", "連合", "破綻", "飢饉", "疫病", "冷害", "技術", "大移動", "民族分岐", "言語交替",
         "言語消滅", "宮廷語", "改名", "議会", "侵入", "鎮圧", "離脱", "内乱終結", "革命", "開教", "国教", "分派", "正当化", "断念", "会戦", "引き分け", "寝返り", "占領",
         "封土", "連合王国", "連邦", "加盟", "脱退", "教皇", "寄進", "戴冠", "不承認", "破門", "仲裁", "聖戦の呼びかけ", "対立教皇", "教皇の合一", "街道", "降伏", "捕虜の帰国", "捕虜の奴隷化", "地震"]
KIND = {k: i for i, k in enumerate(KINDS)}

CROWN = 120                                              # 皇帝を名のれる広さ（マス。約150万km2）。3分の1より小さくなると、王国に戻ることがある
SPHERE = np.cos(3000 / 6371)                             # 都どうしがこの距離（3000km）より近いと、同じ世界とみなす。どちらも自分で決めた値

# 政体の移り変わり（Nations.turn）。TURN: それぞれ、前の政体がこのどれかのときだけ起きる
CROWNED, EMPEROR, SETTLED, SHRUNK, LORDED, PRIEST, LAYMAN, MERCHANT = range(8)
TURN = ((CHIEF,), (KING,), (KHAN,), (EMPIRE,), (REPUBLIC,), (CHIEF, KING, DUCHY, MARCH), (THEO,), (CHIEF, KING, DUCHY, MARCH))


def by_sea(L, a, b, d):
    """岸の組 a、b（距離 d km）のうち、あいだがずっと海のもの。両端から70kmまでは、自分の岸とみなす。"""
    from scipy.spatial import cKDTree
    near, land, ok = cKDTree(L.m.pos_np), np.asarray(L.land, bool), np.ones(len(d), bool)
    for f in np.arange(1, 25) / 25:
        p = a * (1 - f) + b * f
        ok &= ~((d * min(f, 1 - f) > 70) & land[near.query(p / np.linalg.norm(p, axis=1)[:, None])[1]])
    return ok


class Nations:
    S = 768                                                                  # 同時にある国の上限（マス2つ以上）

    def __init__(self, L, farm, E, X, tree, seed, res=None, start=5000, risk=None, on=("nomads",), **par):
        from .armies import Armies
        from .church import Church
        from .court import Court
        from .economy import Economy
        from .faith import Faith
        from .folk import Folk
        from .quake import Quake
        from .roads import Roads
        from .rulers import Rulers
        from .season import Season
        from .unions import Unions
        from .wars import Wars
        self.L, self.seed, self.start, self.on = L, int(seed), start, set(on)
        self.par = dict(attack=0.25, secede=0.080, collapse=0.023, renew=0.19, spread=0.02, war=-5.0) | par
        S, m = self.S, L.m
        self.rng = np.random.default_rng([self.seed, 1])
        # ---- マス ----
        self.cell = cell = np.flatnonzero(L.land & (E[:, 0] >= 0))
        K = self.K = len(cell)
        back = np.full(m.n + 1, -1)
        back[cell] = np.arange(K)
        self.back = back
        self.nb = np.where(m.nb_np[cell] >= 0, back[m.nb_np[cell]], -1)
        self.pos = m.pos_np[cell].astype(np.float64)
        g = lambda a: np.asarray(a)[cell]
        self.farm = np.where((g(L.crop) > 0.06), g(farm), -1.0)
        self.crop = g(L.crop).astype(np.float32)
        self.ok = self.farm > 0
        self.steppe = np.isin(g(L.biome), (11, 12, 13, 16)) & (g(L.crop) < 0.25)
        self.walk = np.maximum(g(L.walk), 1.0)
        self.rough = np.sqrt(self.walk / 1.5)
        self.def_ = (1.1 * np.clip(g(L.relief) / 300, 0, 3) + 0.5 * np.clip(g(L.elev) / 1500, 0, 2) + 1.0 * g(L.wet)).astype(np.float32)
        self.wet = np.asarray(g(L.wet), np.float64)                              # 湿地の割合
        self.coast, self.river = g(L.sea_near), g(L.q) > 400
        self.bigriver = g(L.q) > 1500
        self.port_ = self.coast | self.bigriver
        self.cap0 = np.maximum(g(L.dens) * g(L.area) * g(L.landf), 30.0)          # 工業化より前の、いっぱいまで増えた人口
        self.area = g(L.area)
        self.own = np.full(K, -1, np.int32)
        self.occ, self.occw = np.full(K, -1, np.int32), np.zeros(K, np.int32)       # 占領している国と、その戦争
        self.since = np.zeros(K, np.int32)
        self.U = np.zeros(K, np.uint16)
        self.M = np.zeros(K, np.uint16)
        from scipy.spatial import cKDTree
        can = self.ok | self.steppe
        self.host = np.arange(K, dtype=np.int32)                                 # どのマスの持ち主の土地とみなすか。だれも住めない荒れ地は、420km以内で一番近い、人の住める所。なければ -1
        a, b = np.flatnonzero(~can), np.flatnonzero(can)
        if len(a) and len(b):
            d, k = cKDTree(self.pos[b]).query(self.pos[a])
            self.host[a] = np.where(d * R_KM < 420, b[k], -1)
        i, k = np.nonzero((self.nb >= 0) & can[:, None])
        j = self.nb[i, k]
        q = (i < j) & can[j]
        self.EI, self.EJ = i[q].astype(np.int32), j[q].astype(np.int32)
        # 海ごしの近い岸どうし
        co = np.flatnonzero(self.coast & self.ok)
        self.SI = self.SJ = np.zeros(0, np.int32)
        self.SD = np.zeros(0)
        if len(co) > 1:
            pr = cKDTree(self.pos[co]).query_pairs(800 / R_KM, output_type="ndarray")
            d = np.linalg.norm(self.pos[co[pr[:, 0]]] - self.pos[co[pr[:, 1]]], axis=1) * R_KM
            q = d > 200
            q &= by_sea(L, self.pos[co[pr[:, 0]]], self.pos[co[pr[:, 1]]], d)
            self.SI, self.SJ, self.SD = co[pr[q, 0]].astype(np.int32), co[pr[q, 1]].astype(np.int32), d[q]
        self.season = Season(self)
        self.ease = self.season.ease
        # ---- 国 ----
        z = lambda t=float: np.zeros(S, t)
        self.alive, self.uid, self.n = z(bool), np.full(S, -1), z(int)
        self.next = m.n
        self.cap, self.form, self.rul = np.full(S, -1), z(int), np.full(S, -1)
        self.born, self.hold, self.last_n, self.top_n = z(int), z(int), z(int), z(int)
        self.leg, self.unrest = np.full(S, 0.5), z()                         # 君主と王朝の正統性、国の不穏
        self.con, self.atwar, self.port = z(bool), z(bool), z(bool)
        self.civ, self.hand = z(int), z()                                  # hand: 最後に君主が代わった時刻（年）
        self.gain, self.loss = z(int), z(int)
        self.Ub, self.wri, self.bur, self.rel, self.law = z(), z(), z(), z(), z()
        self.pop_, self.reach = z(), np.full(S, 400.0)
        self.parent = np.full(S, -1)
        self.free = list(range(S - 1, -1, -1))
        self.full = 0
        self.dist, self.way = np.zeros(K), np.zeros(K)                         # 都からの距離と、街道で近くなる分を入れた道のり km
        self.events, self.log, self.series, self.states = [], [], [], {}
        self.whys, self.cause = [], Cause(self)                                # 出来事の理由（events と同じ並び）
        self.ev_at, self.quiet = 0, 6
        self.mon, self.evm, self.agenda = 0, [], [[] for _ in range(12)]       # いまの月（0〜11）、出来事の月（events と同じ並び）、月ごとの予定
        self.made = z(int)                                                    # 席が何度目に使われているか（予定の相手が、まだ同じ国かを見る）
        self.chg, self.prev = np.zeros(K, np.uint8), self.own.copy()           # マスの持ち主が最後に変わった月
        self.forms_log, self.caps_log = [], []
        self.held, self.held_log = np.full(K, -1, np.int64), []                 # 占領している国の uid、その変化 (始まりからの月, マス, uid)
        self.pop_log = []                                                     # 50年ごとの、マスの人口
        self.was = np.full(K, -1)
        self.y = 0
        order = np.flatnonzero(self.ok)
        self.queue = order[np.argsort(-self.farm[order], kind="stable")]
        self.qat = 0
        self.eco, self.folk = Economy(self, res), Folk(self, E, X, tree)
        self.quake = Quake(self, risk)
        self.court = Court(self)
        self.rulers, self.wars, self.faith = Rulers(self), Wars(self), Faith(self)
        self.roads = Roads(self)
        self.armies = self.wars.armies = Armies(self)
        self.unions, self.church = Unions(self), Church(self)
        self.causes = {}
        self.strain = np.zeros(0)                                             # cs の並びのマスごとの、都から離れようとする力（breakup で決まり、その年の離反で使う）

    # ==================================================================
    @property
    def now(self):
        """いまの時刻（年。月は12分の1年）。"""
        return self.y + self.mon / 12

    def later(self, s, act, *args, mon=None):
        """この年のうちの、ある月に起こす。国 s がそれまでに滅びていたら、起きない。act, args: 出来事の名前と引数（acts.py の表）。"""
        m = int(self.rng.integers(12)) if mon is None else mon
        self.agenda[m].append((int(s), int(self.made[s]) if s >= 0 else 0, *acts.pack(act, args)))

    def event(self, y, kind, a=-1, b=-1, cell=-1, val=0, size=None, hint="", mon=None):
        """年表に書く。a, b は国の席。hint: 起きた理由のうち、国の状態からはわからない分（cause.py）。mon: いまの月と違うときの月。"""
        ua, ub = (int(self.uid[a]) if a >= 0 else -1), (int(self.uid[b]) if b >= 0 else -1)
        w = size if size is not None else max(int(self.n[a]) if a >= 0 else 0, int(self.n[b]) if b >= 0 else 0)
        self.events.append((int(y), KIND[kind], ua, ub, int(self.cell[cell]) if cell >= 0 else -1, float(val), int(w)))
        self.evm.append(self.mon if mon is None else int(mon))
        self.whys.append(self.cause.why(kind, y, a, b, cell, val, hint))

    def cells_of(self, s):
        return np.flatnonzero(self.own == s)

    def main_folk(self, c):
        """マスの集まりで、一番多い民族。"""
        F = self.folk
        e, x = F.E[c].ravel(), (F.X[c] * self.eco.N[c][:, None]).ravel()
        k = e >= 0
        u, i = np.unique(e[k], return_inverse=True)
        return int(u[np.bincount(i, x[k]).argmax()]) if len(u) else -1

    def create(self, c, y, parent=-1, form=None, how=0, rul=None, cap=None, leg=0.45, who=None):
        """マスの集まり c を、新しい国にする。who: 率いる家臣 (能力, 年齢, 番号, 家)。戻り値: 席（空きがなければ -1）。"""
        if not self.free:
            self.full += 1
            return -1
        s = self.free.pop()
        N = self.eco.N
        self.uid[s], self.next = self.next, self.next + 1
        self.alive[s] = True
        self.made[s] += 1
        if parent >= 0 or (self.own[c] < self.S).any():
            old = self.own[c]
            k = (old >= 0) & (old < self.S)
            np.subtract.at(self.n, old[k], 1)
            np.add.at(self.loss, old[k], 1)
        self.own[c], self.since[c], self.occ[c], self.occw[c] = s, y, -1, 0
        self.n[s] = self.last_n[s] = self.top_n[s] = len(c)
        self.cap[s] = c[np.argmax(N[c])] if cap is None else cap
        self.rul[s] = self.main_folk(np.array([self.cap[s]])) if rul is None or rul < 0 else rul
        self.born[s], self.hold[s], self.leg[s] = y, 0, leg
        self.con[s] = self.atwar[s] = False
        self.civ[s] = self.gain[s] = self.loss[s] = 0
        self.hand[s] = self.now
        self.unrest[s] = 0.2
        self.parent[s] = self.uid[parent] if parent >= 0 else -1
        self.port[s] = self.port_[self.cap[s]]
        up = self.form[parent] if parent >= 0 else CHIEF
        self.form[s] = form if form is not None else up if up in (CHIEF, REPUBLIC, THEO) or up == KHAN and self.steppe[self.cap[s]] else crown_of(len(c))
        v = N[c].sum()
        self.pop_[s] = v if len(self.cs) else np.floor(v)                        # 世界に国がまだない年は、端数を切り捨てる（0.3.0 までと同じ歴史にするため）
        self.eco.start(s, parent, c)
        self.wars.start(s, parent, y)
        self.rulers.found(s, y, how, parent if parent >= 0 else None, who)
        self.faith.start(s, parent)
        self.states[int(self.uid[s])] = [y, -1, int(self.parent[s]), int(self.rul[s]), -1, 0]
        self.forms_log.append((int(self.uid[s]), y, int(self.form[s])))
        self.caps_log.append((int(self.uid[s]), y, int(self.cell[self.cap[s]])))
        if parent < 0 and len(c) >= 3:
            self.event(y, "建国", s, cell=self.cap[s])
        return s

    def kill(self, s, y, by=-1):
        """国が滅びる。席を空ける（後始末はここだけで行う）。"""
        if not self.alive[s]:
            return
        c = self.cells_of(s)
        if len(c):
            self.own[c] = self.S + c
            self.occ[c], self.occw[c] = -1, 0
        if self.top_n[s] >= 5:
            self.event(y, "滅亡", s, by, cell=self.cap[s], val=y - self.born[s], size=int(self.top_n[s]))
        self.rulers.close(s, y, 5)
        self.court.close(s)
        self.wars.end_state(s, y)
        r = self.states[int(self.uid[s])]
        r[1], r[4], r[5] = y, int(self.uid[by]) if by >= 0 else -1, int(self.top_n[s])
        self.alive[s], self.uid[s], self.n[s], self.cap[s] = False, -1, 0, -1
        self.atwar[s], self.roads.km[s] = False, 0
        self.free.append(s)

    def renew(self, s, y):
        """国号が替わる。領土・制度・家臣はそのまま引き継ぐが、歴史の上では別の国として扱う（易姓革命）。"""
        old, new = int(self.uid[s]), self.next
        self.next += 1
        r = self.states[old]
        r[1], r[4], r[5] = y, new, int(self.top_n[s])
        self.uid[s], self.parent[s] = new, old
        self.states[new] = [y, -1, old, int(self.rul[s]), -1, 0]
        self.forms_log.append((new, y, int(self.form[s])))
        self.caps_log.append((new, y, int(self.cell[self.cap[s]])))
        self.wars.rename(old, new, y)
        self.court.rename(s)
        self.unions.rename(old, new)
        self.church.rename(old, new)
        if self.faith.sf[s]:
            self.faith.slog.append((new, y, int(self.faith.sf[s])))
        self.chg[self.own == s] = self.mon
        self.evm.append(self.mon)
        self.events.append((int(y), KIND["革命"], new, old, int(self.cell[self.cap[s]]), float(y - self.born[s]), int(self.n[s])))
        self.whys.append(self.cause.why("革命", y, s, val=y - self.born[s]))
        self.born[s], self.top_n[s] = y, self.n[s]

    def transfer(self, c, to, y, war=True):
        """マスの持ち主が変わる。征服なら、制度や民族にも跡が残る。"""
        c = c[self.own[c] != to]
        if not len(c):
            return
        old = self.own[c]
        st = old < self.S
        for s, k in zip(*np.unique(old[st & (old >= 0)], return_counts=True)):
            self.n[s] -= k
            self.loss[s] += k
        self.own[c], self.since[c], self.occ[c], self.occw[c] = to, y, -1, 0
        self.n[to] += len(c)
        self.gain[to] += len(c)
        g = self.rng
        if war:
            mil = np.bitwise_count(self.M[c]) / 10
            eth = np.clip(0.10 + 0.9 * mil - 0.25 * self.def_[c], 0.02, 0.9)          # 征服した側の制度に替わる
            k = c[g.random(len(c)) < eth]
            self.U[k] = self.U[self.cap[to]]
        self.folk.conquered(c, to, old, y, war)
        for s in np.unique(old[st & (old >= 0)]):
            if self.n[s] <= 0:
                self.kill(int(s), y, to)
            elif self.own[self.cap[s]] != s:
                self.leg[s] = max(self.leg[s] - 0.20, 0.05)
                if self.n[s] >= 5:
                    self.event(y, "首都陥落", to, int(s), cell=self.cap[s])
                self.move_capital(int(s), y, None)

    def set_form(self, s, f, y):
        if self.form[s] == f:
            return
        self.form[s] = f
        self.forms_log.append((int(self.uid[s]), y, int(f)))

    def move_capital(self, s, y, bias=0.7):
        """都を移す。bias=None なら必ず移す（都を失った時）。"""
        c = self.cells_of(s)
        if not len(c):
            return
        N = self.eco.N
        ctr = (self.pos[c] * N[c][:, None]).sum(0)
        ctr /= np.linalg.norm(ctr) + 1e-12
        d = np.arccos(np.clip(dot3(self.pos[c], ctr), -1, 1)) * R_KM
        sc = np.log(N[c] + 1) - 1.2 * d / self.reach[s] + 0.5 * self.port_[c] + 0.3 * np.bitwise_count(self.U[c]) / 10
        old = self.cap[s]
        if bias is not None:
            sc[c == old] += bias
        new = int(c[sc.argmax()])
        if new != old:
            self.cap[s] = new
            self.port[s] = self.port_[new]
            self.caps_log.append((int(self.uid[s]), y, int(self.cell[new])))
            if self.n[s] >= 12 and bias is not None:
                self.event(y, "遷都", s, cell=new)
                self.eco.gold[s] *= 0.6

    def union(self, s, y):
        """家が絶えた国の行方。戻り値: 合同（よその君主が兼ねる）、併合（となりの大国に入る）、None。"""
        w = self.wars
        k = w.kin[s] * self.alive * ~np.isin(self.form, ELECTED) * (w.lord < 0)
        t = int(k.argmax())
        if k[t] > 0.3 and t != s and not w.war[s, t] and self.rng.random() < 0.8 * k[t]:
            if w.lord[s] < 0 or w.lordk[s] == 1:
                w.bind(s, t, 3, y)
                if w.lord[s] == t:
                    self.event(y, "合同", t, s, cell=self.cap[s])
                    return "合同"
        if self.rng.random() < 0.10 and self.n[s] < 40:
            q = w.neighbors(s)
            q = [t for t in q if self.n[t] > 1.5 * self.n[s] and self.form[t] in (*ROYAL, EMPIRE) and self.folk.near(self.rul[t], self.rul[s]) > 0.5 and not w.war[s, t]]
            if q:
                t = int(self.rng.choice(q))
                self.event(y, "併合", t, s, cell=self.cap[s], hint="君主の家が絶え、近い民族の大きな隣国に加わった")
                self.transfer(self.cells_of(s), t, y, war=False)
                return "併合"
        return None

    # ==================================================================
    def tally(self, y):
        """マスから、国ごとの値を集める。"""
        S = self.S
        cs = np.flatnonzero((self.own >= 0) & (self.own < S))
        os = self.own[cs]
        self.cs, self.os = cs, os
        n = np.bincount(os, minlength=S)
        self.n = n
        N = self.eco.N
        p = N[cs]
        inv = 1 / np.maximum(n, 1)
        U = self.U[cs]
        pc = lambda mask, k: np.bincount(os, np.bitwise_count(U & mask), S) * inv / k
        self.wri, self.bur, self.rel, self.law = pc(0b111, 3), pc(0b111000, 3), pc(0b11000000, 2), pc(0b1100000000, 2)
        self.Ub = (self.wri * 3 + self.bur * 3 + self.rel * 2 + self.law * 2) / 10
        self.pop_ = np.bincount(os, p, S) + 0.0                                  # 国が1つもない年も、小数で持つ
        self.reach = 330 * (1 + 2.6 * self.bur + 0.6 * self.wri) * F_REACH[self.form] * (1 + 0.5 * y / self.start)
        self.dist[cs] = np.arccos(np.clip((self.pos[cs] * self.pos[self.cap[os]]).sum(1), -1, 1)) * R_KM
        self.way[cs] = self.dist[cs] * self.roads.cut(os, cs)
        self.far = self.way[cs] * self.rough[cs]
        dom = self.folk.dom[cs]
        self.alien = dom != self.rul[os]
        self.foreign = np.bincount(os, p * self.alien, S) / np.maximum(self.pop_, 1)
        self.top_n = np.maximum(self.top_n, n)

    def activate(self, y):
        bp = self.start - y
        a = self.qat
        while self.qat < len(self.queue) and self.farm[self.queue[self.qat]] >= bp:
            self.qat += 1
        c = self.queue[a:self.qat]
        c = c[self.own[c] < 0]
        self.own[c] = self.S + c

    def traits(self, y):
        """制度の形質が現れ、失われ、国の中で広まる。軍事技術は草原から広がる。"""
        g, K = self.rng, self.K
        act = np.flatnonzero(self.own >= 0)
        k = g.binomial(10 * len(act), 6e-4)
        c = act[g.integers(len(act), size=k)]
        capital = np.zeros(K, bool)
        capital[self.cap[self.alive]] = True
        c = c[~capital[c] | (g.random(k) < 0.5)]                             # 都では失われにくい
        np.bitwise_and.at(self.U, c, ~(np.uint16(1) << g.integers(10, size=len(c)).astype(np.uint16)))
        k = g.binomial(10 * len(act), 5e-5 * (0.5 + 1.5 * y / self.start))
        np.bitwise_or.at(self.U, act[g.integers(len(act), size=k)], np.uint16(1) << g.integers(10, size=k).astype(np.uint16))
        # 都の制度を、地方へ広める
        a = np.flatnonzero(self.alive & (self.civ == 0))
        r = self.rulers.eff[a, 0]
        a = a[g.random(len(a)) < self.par["spread"] * np.exp(0.4 * r) * (0.5 + self.leg[a])]
        if len(a):
            bit = np.zeros(self.S, np.uint16)
            for s in a:
                h = int(self.U[self.cap[s]])
                if h:
                    b = [i for i in range(10) if h >> i & 1]
                    bit[s] = 1 << b[g.integers(len(b))]
            c, o = self.cs, self.os
            k = (bit[o] > 0) & (g.random(len(c)) < 0.25)
            self.U[c[k]] |= bit[o[k]]
        if y % 10 == 0:
            cs, os = self.cs, self.os                                        # 国の過半が持つ制度は、都にも入る
            for b in range(10):
                f = np.bincount(os, (self.U[cs] >> b) & 1, self.S) > 0.5 * np.maximum(self.n, 1)
                s = np.flatnonzero(f & self.alive & (g.random(self.S) < 0.2))
                self.U[self.cap[s]] |= np.uint16(1 << b)
            bp = self.start - y
            if bp < 4000:
                src = np.flatnonzero(self.steppe & (g.random(K) < 0.02))
                self.M[src] = 1023
            i = np.flatnonzero((self.own >= 0) | self.steppe)
            for _ in range(2):
                j = self.nb[i, g.integers(0, 6, len(i))]
                b = np.uint16(1) << g.integers(0, 10, len(i)).astype(np.uint16)
                hit = (j >= 0) & ((self.M[i] & b) > 0) & (g.random(len(i)) < 0.25)
                np.bitwise_or.at(self.M, j[hit], b[hit])

    def govern(self, y):
        """政体・貴族・議会・正統性・都。"""
        g, a = self.rng, np.flatnonzero(self.alive)
        n, f, leg = self.n[a], self.form[a], self.leg[a]
        eff = self.rulers.eff[a]
        self.hold[a] = np.where(n >= 3, self.hold[a] + 1, 0)
        self.con[a] = np.isin(f, (REPUBLIC, *LEAGUE)) | (self.con[a] & (self.law[a] > 0.25))
        money = self.eco.T[self.cap[a], 6]
        k = a[np.isin(f, ROYAL) & ~self.con[a] & (self.eco.elite[a] > 1.3) & (self.law[a] > 0.5) & (self.wri[a] > 0.3) & money & (n <= 60) & (g.random(len(a)) < 0.003)]
        for s in k:
            self.later(s, "parliament", s)
        # 正統性
        gen = np.minimum(self.rulers.gen[a], 4)
        gen = np.where(self.con[a], np.minimum((y - self.born[a]) / 50, 4), gen)
        goal = 0.42 + 0.05 * gen + 0.10 * self.law[a] + 0.07 * eff[:, 0] + 0.10 * (f == THEO) + (self.faith.sf[a] > 0) * (0.01 - 0.12 * self.faith.rift[a]) \
            - 0.12 * np.maximum(self.eco.tau[a] / 0.25 - 1.1, 0) - 0.10 * np.maximum(self.unrest[a] - 0.4, 0)
        leg = leg + 0.06 * (goal - leg) + 0.012 * np.minimum(self.gain[a], 4) - np.minimum(0.5 * self.loss[a] / np.maximum(self.last_n[a], 1), 0.15)
        self.leg[a] = np.clip(leg, 0.05, 0.95)
        self.civ[a] = np.maximum(self.civ[a] - 1, 0)
        self.last_n[a] = np.maximum(n, 1)
        self.gain[:] = self.loss[:] = 0
        # 政体の移り変わり
        u = g.random(len(a))

        for what, k in ((CROWNED, (f == CHIEF) & (self.hold[a] > 20) & (u < 0.05)),
                        (EMPEROR, (f == KING) & (n >= CROWN) & (self.leg[a] > 0.5) & (self.foreign[a] > 0.25) & (u < 0.03)),
                        (SETTLED, (f == KHAN) & ~self.steppe[self.cap[a]] & (self.hold[a] > 40) & (u < 0.02)),       # 農耕地に落ちついた遊牧民
                        (SHRUNK, (f == EMPIRE) & (n < CROWN / 3) & (u < 0.02)),
                        (LORDED, (f == REPUBLIC) & (n > 15) & (u < 0.01 * n / 15)),
                        (PRIEST, np.isin(f, (CHIEF, KING, DUCHY, MARCH)) & (self.rel[a] >= 0.5) & (n <= 25) & (u > np.where(self.faith.sf[a] > 0, 0.9982, 0.9992))),
                        (LAYMAN, (f == THEO) & (n > 25) & (u < 0.01)),
                        (MERCHANT, np.isin(f, (CHIEF, KING, DUCHY, MARCH)) & (n <= 6) & self.port[a] & (u > 1 - 2.5e-4 * (1 + 2 * y / self.start)))):
            for s in a[k]:
                self.later(s, "turn", s, what)
        for s in a[(n >= 8) & (g.random(len(a)) < 0.0015)]:
            self.later(s, "move", s)

    def parliament(self, s, y):
        self.con[s] = True
        self.event(y, "議会", s, cell=self.cap[s])

    def turn(self, s, what, y):
        """政体が替わる。決まってから起きるまでのあいだに、別の政体になっていたら、何もしない。"""
        g, R = self.rng, self.rulers
        if self.form[s] not in TURN[what]:
            return
        if what == CROWNED:
            f = crown_of(self.n[s])
            self.set_form(s, f, y)
            if self.n[s] >= 5:
                self.event(y, "政体", s, cell=self.cap[s], val=f, hint=f"{self.hold[s]:.0f}年まとまりが続き、{'王' if f == KING else '公'}をいただく国になった")
        elif what == EMPEROR:
            e = np.flatnonzero(self.alive & (self.form == EMPIRE) & (self.n > 0.5 * self.n[s]))
            if len(e) and dot3(self.pos[self.cap[e]], self.pos[self.cap[s]]).max() > SPHERE:      # 近くに、見劣りしない皇帝がいる間は名のれない
                return
            self.set_form(s, EMPIRE, y)
            if R.succ[s] in (2, 3) and g.random() < 0.6:
                R.succ[s] = 1
            self.leg[s] = min(self.leg[s] + 0.05, 0.95)
            self.event(y, "称帝", s, cell=self.cap[s])
            if g.random() < 0.3:
                self.move_capital(s, y, 0.3)
        elif what == SETTLED:
            self.set_form(s, KING, y)
            R.succ[s] = 1 if g.random() < 0.5 else 3
            if self.n[s] >= 12:
                self.event(y, "政体", s, cell=self.cap[s], val=KING, hint="都が農耕地にあり、40年以上たって定住の国になった")
        elif what == SHRUNK:
            self.set_form(s, KING, y)
        elif what == LORDED:
            self.set_form(s, KING, y)
            R.succ[s] = 0
            R.new_dynasty(s, y)
            R.crown(s, y, R.fresh(True), 40, 5, son=True)
            self.event(y, "政体", s, cell=self.cap[s], val=KING, hint="領土が広がり、合議では治めきれなくなった")
        elif what == PRIEST:
            self.set_form(s, THEO, y)
            R.succ[s] = 5
            self.event(y, "政体", s, cell=self.cap[s], val=THEO, hint="祭りと神殿の制度が強い小国で、祭司が国を治めた")
        elif what == LAYMAN:
            self.set_form(s, KING, y)
            R.succ[s] = 0
        elif what == MERCHANT:
            self.set_form(s, REPUBLIC, y)
            R.succ[s] = 5
            self.event(y, "共和制", s, cell=self.cap[s])

    # ---- 争いと分裂 ------------------------------------------------------
    def split_off(self, s, c, y, cause, how=8, war=0.6, leg=0.40, form=None, rul=None):
        """国 s から、マスの集まり c が離れて新しい国になる。"""
        c = c[c != self.cap[s]]
        if len(c) == 0 or len(c) >= self.n[s]:
            return -1
        q = self.court.rebel(s, c)
        who = self.court.as_ruler(s, q) if q >= 0 and self.free else None
        if who:
            self.court.leave(s, q, 8, len(self.rulers.reign))
        t = self.create(c, y, parent=s, how=how, leg=leg, form=form, rul=rul, who=who)
        if t < 0:
            return -1
        if who and self.rulers.row[t] < 0:
            self.court.people[who[2]][18] = -1
        self.causes[cause] = self.causes.get(cause, 0) + 1
        if war and self.rng.random() < war:
            self.wars.begin(s, t, y, "独立", self.cells_of(t))
        else:
            self.wars.truce[s, t] = self.wars.truce[t, s] = self.now + 10
        return t

    def quarrels(self, fights, y):
        """代替わりの争い。fights: [(国, 起き方)]。"""
        g = self.rng
        for s, kind in fights:
            if not self.alive[s]:
                continue
            n = self.n[s]
            self.leg[s] = max(self.leg[s] - 0.15, 0.05)
            self.civ[s] = 1 + min(g.geometric(0.25), 14)
            if n >= 5:
                self.event(y, "継承戦争", s, cell=self.cap[s])
            if self.form[s] == KHAN and n >= 12 and g.random() < 0.35:
                self.shatter(s, y, int(g.integers(2, 5)), "分割相続", same=True)
            elif n >= 6 and g.random() < 0.25:                              # 国が二つに割れて戦う
                c = self.cells_of(s)
                far = self.dist[c] + 300 * (self.folk.dom[c] != self.rul[s]) * g.random(len(c))
                top = c[np.argmax(far * np.sqrt(self.eco.N[c]))]
                d = np.arccos(np.clip(dot3(self.pos[c], self.pos[top]), -1, 1)) * R_KM
                part = c[d < self.dist[c] * g.uniform(0.7, 1.1)]
                t = self.split_off(s, part, y, "内戦", how=9, war=0, form={EMPIRE: KING, UNITED: KING, PAPAL: THEO}.get(int(self.form[s]), self.form[s]))      # どちらも、国の全部を治めると言う
                if t >= 0:
                    self.civ[t] = self.civ[s]
                    self.rulers.dyn[t] = self.rulers.dyn[s]
                    if self.rulers.row[t] >= 0:                                       # マス2つまでの小国には、君主の記録がない
                        self.rulers.reign[self.rulers.row[t]][1] = int(self.rulers.dyn[s])
                    self.wars.truce[s, t] = self.wars.truce[t, s] = 0
                    self.wars.begin(s, t, y, "内戦", self.cells_of(t))

    def shatter(self, s, y, k, cause, same=False):
        """国が、いくつもの地方に割れる。首都のある所が元の国として続く。"""
        g, c = self.rng, self.cells_of(s)
        k = min(k, len(c) // 2)
        if k < 2:
            return
        p = self.eco.N[c] ** 0.7
        seeds = np.r_[self.cap[s], g.choice(c, k - 1, replace=False, p=p / p.sum())]
        seeds = np.unique(seeds)
        d = np.linalg.norm(self.pos[c][:, None] - self.pos[seeds][None], axis=2) * R_KM
        d += 300 * (self.folk.dom[c][:, None] != self.folk.dom[seeds][None]) + g.normal(0, 40, d.shape)
        lab = seeds[d.argmin(1)]
        late = self.unions.modern(s)
        if cause == "崩壊" and self.form[s] != KHAN and len(c) >= 15 and len(seeds) >= 3 and self.law[s] > 0.4 and g.random() < 0.06 + 0.22 * late:      # 割れる代わりに、連邦に変わる
            return self.unions.devolve(s, y, {int(q): c[lab == q] for q in seeds if (lab == q).any()})
        self.event(y, cause, s, cell=self.cap[s], val=len(seeds))
        self.causes[cause] = self.causes.get(cause, 0) + 1
        dyn = self.rulers.dyn[s]
        self.eco.N[c] *= 0.93
        self.eco.dmg[c] = np.minimum(self.eco.dmg[c] + 0.25, 0.8)
        self.eco.elite[s] *= 0.65
        self.civ[s] = max(self.civ[s], 5)
        for q in seeds:
            if q == self.cap[s]:
                continue
            part = c[lab == q]
            if len(part):
                t = self.split_off(s, part, y, cause + "の片", how=1 if same else 8, war=0.15)
                if t >= 0 and (same or g.random() < 0.3):
                    self.rulers.dyn[t] = dyn
                    if self.rulers.row[t] >= 0:                                       # マス2つまでの小国には、君主の記録がない
                        self.rulers.reign[self.rulers.row[t]][1] = int(dyn)
        self.leg[s] = max(self.leg[s] - 0.10, 0.05)

    def breakup(self, y):
        """遠い地方・異民族の地方の離反と、国の崩壊。"""
        g, cs, os, S = self.rng, self.cs, self.os, self.S
        own = self.own[cs] == os                                            # この年のうちに動いた所は除く
        F = self.folk
        ident = F.ident[np.maximum(F.dom[cs], 0)]
        tol = self.rulers.eff[:, 4]
        x = np.maximum(self.far / self.reach[os] - 1.0, 0) * (1 + self.alien * (0.5 + 1.3 * ident) * (1 - 0.3 * tol[os])) * (1 + 0.25 * np.minimum(self.def_[cs], 3))
        x += 0.10 * self.alien * ident * (self.since[cs] < y - 5)
        x = x * (1 + 0.5 * self.faith.odd[cs]) + 0.03 * self.faith.odd[cs]        # 国教と違う教えの土地
        self.strain = x = np.where(own & (self.occ[cs] < 0), x, 0)
        a = np.flatnonzero(self.alive)
        mx = np.bincount(os, x, S)[a] / np.maximum(self.n[a], 1)
        ps = self.unrest[a]
        rate = self.par["secede"] * mx * np.exp(-2.0 * (self.leg[a] - 0.5)) * (0.35 + 1.3 * ps) * np.where(self.civ[a] > 0, 1.6, 1) * (self.n[a] >= 4)

        for s in a[g.random(len(a)) < 1 - np.exp(-rate)]:
            self.later(s, "revolt", s)
        # 崩壊
        a = np.flatnonzero(self.alive & (self.n >= 8))
        h = 0.0004 + self.par["collapse"] * np.maximum(0.32 - self.leg[a], 0) / 0.32 + 0.010 * np.maximum(self.unrest[a] - 0.75, 0) + 0.004 * (self.civ[a] > 0)
        for s in a[g.random(len(a)) < h]:
            self.later(s, "collapse", s)

    def revolt(self, s, y):
        """国 s の、都から離れようとする力の強い地方が独立する。"""
        g, cs, os, x, F = self.rng, self.cs, self.os, self.strain, self.folk
        k = np.flatnonzero((os == s) & (self.own[cs] == s) & (self.occ[cs] < 0))
        w = x[k]
        if not len(k) or w.sum() <= 0 or self.n[s] < 4:
            return
        top = cs[g.choice(k, p=w / w.sum())]
        c = cs[k]
        d = np.arccos(np.clip(dot3(self.pos[c], self.pos[top]), -1, 1)) * R_KM
        d *= np.where(F.dom[c] == F.dom[top], 0.75, 1.3)
        part = c[d < self.dist[c] * 0.8]
        most = max(1, int(0.3 * self.n[s]))
        if len(part) > most:
            part = part[np.argsort(d[np.isin(c, part)], kind="stable")][:most]
        if not len(part):
            return
        e = int(F.dom[top])
        alien = e != self.rul[s]
        size = self.n[s]
        t = self.split_off(s, part, y, "民族の独立" if alien else "地方の離反", how=8, rul=e if alien else None)
        if t >= 0 and size >= 5:
            self.event(y, "独立" if alien else "離反", t, s, cell=self.cap[t], val=e if alien else -1, size=size)

    def collapse(self, s, y):
        if self.n[s] >= 8:
            self.shatter(s, y, int(max(2, round(self.n[s] ** 0.5 * self.rng.uniform(0.5, 1.1)))), "崩壊")

    def skirmish(self, y):
        """都市国家と、マス3つまでの小国をめぐる小競り合い（宣戦も占領もない）。"""
        g, S, own = self.rng, self.S, self.own
        act = np.flatnonzero(own >= 0)
        o = own[act]
        st = o < S
        sp = np.where(st, o, 0)
        amb = self.rulers.eff[:, 3]
        p = np.where(st, self.par["attack"] * np.exp(0.3 * amb[sp]) * (self.civ[sp] == 0) * F_ATT[self.form[sp]] * np.where(self.eco.paid[sp] < 0.7, 0.5, 1), self.par["attack"] * 0.8)
        k = g.random(len(act)) < p
        i = act[k]
        j = self.nb[i, g.integers(0, 6, len(i))]
        q = j >= 0
        i, j = i[q], j[q]
        reach = 100 + 0.12 * y
        if len(self.SI):                                                    # 船で
            m = g.integers(0, len(self.SI), max(1, len(self.SI) // 60))
            m = m[self.SD[m] <= max(reach, 200)]
            f = g.random(len(m)) < 0.5
            i, j = np.r_[i, np.where(f, self.SI[m], self.SJ[m])], np.r_[j, np.where(f, self.SJ[m], self.SI[m])]
        a, b = own[i], own[j]
        sa, sb = np.where(a < S, a, 0), np.where(b < S, b, 0)
        w = self.wars
        both = (a >= 0) & (b >= 0) & (a < S) & (b < S)
        free = ~both | (((self.n[sa] <= 3) | (self.n[sb] <= 3)) & (w.lord[sb] < 0) & ~w.ally[sa, sb] & (w.lord[sa] != sb) & (w.truce[sa, sb] < self.now) & (w.war[sa, sb] == 0) & ~self.atwar[sb]
                        & (g.random(len(a)) < 0.35))
        q = (a >= 0) & (b >= 0) & (a != b) & free & (self.occ[j] < 0)
        i, j, a, b = i[q], j[q], a[q], b[q]
        Ui, Uj = np.bitwise_count(self.U[i]) / 10, np.bitwise_count(self.U[j]) / 10
        sa, sb = np.where(a < S, a, 0), np.where(b < S, b, 0)
        pa = np.where(a < S, 1 + self.n[sa] * self.Ub[sa] * np.exp(0.13 * self.rulers.eff[sa, 1]), 1 + Ui)
        pd = np.where(b < S, 1 + self.n[sb] * self.Ub[sb], 1 + Uj) + self.def_[j]
        win = g.random(len(i)) < (pa - pd) / pa
        i, j = i[win], j[win]
        _, u = np.unique(j, return_index=True)
        moved, when = {}, g.integers(0, 12, len(u))
        for i_, j_, t in zip(i[u].tolist(), j[u].tolist(), when.tolist()):
            if i_ in moved or j_ in moved:
                continue
            a, b = int(own[i_]), int(own[j_])
            if a >= S and b >= S:
                moved[i_] = 1
            moved[j_] = 1
            self.later(-1, "seize", i_, j_, a, b, mon=t)

    def seize(self, i, j, a, b):
        """マス i の持ち主 a が、となりの j を b から取る。年の初めに決めたとおりか、持ち主を確かめてから行う。"""
        g, S, own, y = self.rng, self.S, self.own, self.y
        if own[i] != a or own[j] != b or a == b or self.occ[j] >= 0:
            return
        if a < S and b < S:
            if not self.wars.war[a, b] and not self.atwar[b]:
                self.transfer(np.array([j]), a, y)
        elif a < S:
            self.own[j], self.since[j] = a, y
            self.n[a] += 1
            self.gain[a] += 1
            if g.random() < np.clip(0.05 + 0.9 * np.bitwise_count(self.M[j]) / 10 - 0.25 * self.def_[j], 0.02, 0.9):
                self.U[j] = self.U[self.cap[a]]
            self.folk.conquered(np.array([j]), a, np.array([b]), y, True)
        elif b < S:                                                          # 小国から、町が離れる
            self.own[j], self.since[j] = S + j, y
            self.n[b] -= 1
            self.loss[b] += 1
            if self.n[b] <= 0:
                self.kill(b, y)
            elif self.cap[b] == j:
                self.move_capital(b, y, None)
        else:
            self.create(np.array([i, j]), y, cap=i)

    def tidy(self, y):
        """飛び地の整理、滅んだ国の片づけ。"""
        S = self.S
        if y % 10 == 5:
            own = self.own
            a, b = own[self.EI], own[self.EJ]
            k = (a == b) & (a >= 0) & (a < S)
            nc, comp = connected_components(coo_matrix((np.ones(k.sum(), np.int8), (self.EI[k], self.EJ[k])), shape=(self.K, self.K)), directed=False)
            main = np.full(S, -1)
            al = np.flatnonzero(self.alive)
            main[al] = comp[self.cap[al]]
            cs = np.flatnonzero((own >= 0) & (own < S))
            off = cs[(comp[cs] != main[own[cs]]) & (self.occ[cs] < 0)]
            if len(off):
                size = np.bincount(comp[off], minlength=nc)
                for q in np.unique(comp[off]):
                    c = off[comp[off] == q]
                    s = int(own[c[0]])
                    if not self.alive[s] or self.n[s] <= len(c):
                        continue
                    t = own[self.nb[c].ravel()]
                    t = t[(self.nb[c].ravel() >= 0) & (t >= 0) & (t < S) & (t != s)]
                    sea = self.coast[c].any()
                    if len(t) and len(c) <= 3 and not self.wars.war[s, np.bincount(t).argmax()] and (not sea or self.rng.random() < 0.3):
                        self.transfer(c, int(np.bincount(t).argmax()), y, war=False)
                    elif not sea or self.rng.random() < 0.04:
                        if len(c) >= 2:
                            self.split_off(s, c, y, "飛び地", war=0)
                        else:
                            self.own[c] = S + c
        self.n = np.bincount(self.own[(self.own >= 0) & (self.own < S)], minlength=S)
        for s in np.flatnonzero(self.alive & (self.n == 0)):
            self.kill(int(s), y)
        self.rulers.enroll(y)
        # 1マスに縮んだ国は、30年で都市国家に戻る
        a = np.flatnonzero(self.alive & (self.n == 1) & (y - self.hand > 0))
        for s in a[self.rng.random(len(a)) < 0.04]:
            if not self.atwar[s]:
                self.kill(int(s), y)

    # ==================================================================
    def record(self, y):
        if y % 50 == 0:
            self.pop_log.append(self.eco.N.astype(np.float32))                # 過去の年の景色（畑と町の明かり）のため
        now = np.where(self.own >= self.S, self.cell[np.maximum(self.own - self.S, 0)], np.where(self.own >= 0, self.uid[np.minimum(self.own, self.S - 1)], -1))
        c = np.flatnonzero(now != self.was)
        self.log.append((self.cell[c].astype(np.int32), now[c].astype(np.int32), self.chg[c].copy()))
        self.was = now
        self.chg[:] = 0
        k = self.ev_at                                                        # この年の出来事を、月の順に並べる
        o = sorted(range(k, len(self.events)), key=self.evm.__getitem__)
        for v in (self.events, self.whys, self.evm):
            v[k:] = [v[i] for i in o]
        self.ev_at = len(self.events)
        if y % 5 == 0:
            a = np.flatnonzero(self.alive & (self.n >= 3))
            e, c = self.eco, np.flatnonzero((self.own >= 0) & (self.own < self.S))
            self.series.append(np.stack([np.full(len(a), y), self.uid[a], self.n[a], self.pop_[a], e.gold[a], e.rev[a], self.wars.men[a], self.leg[a] * 100, self.unrest[a] * 100,
                                         self.wars.stance[a], self.rul[a], self.foreign[a] * 100, e.out[a], e.land[a], e.trade[a], e.mine[a], e.pay[a] / 5, e.army[a],
                                         np.bincount(self.own[c], self.area[c], self.S)[a], self.roads.km[a]], 1).astype(np.float32))
            e.pay[:] = 0

    def moved(self):
        """この月に持ち主が変わったマスに、月を書く。敵に占領されている土地も、変わった分だけ残す。"""
        h = np.where(self.occ >= 0, self.uid[np.maximum(self.occ, 0)], -1)
        k = np.flatnonzero(h != self.held)
        if len(k):
            self.held_log.append((self.y * 12 + self.mon, self.cell[k].astype(np.uint16), h[k].astype(np.int32)))
            self.held = h
        k = np.flatnonzero(self.own != self.prev)
        if len(k):
            self.chg[k], self.prev[k] = self.mon, self.own[k]

    def step(self, y):
        self.y, self.mon = y, 0
        self.agenda = [[] for _ in range(12)]
        self.activate(y)
        self.tally(y)
        self.cause.snap()
        self.eco.year(y)
        self.quake.year(y)
        self.roads.year(y)
        self.court.year(y)
        self.rulers.year(y)
        self.govern(y)
        self.traits(y)
        self.wars.year(y)
        self.skirmish(y)
        self.breakup(y)
        self.unions.year(y)
        self.church.year(y)
        for m in range(12):
            self.mon = m
            if m % 3 == 0:
                self.season.quarter(m, self.eco.ratio)
            for s, k, *act in self.agenda[m]:
                if s < 0 or (self.alive[s] and self.made[s] == k):
                    acts.run(self, y, act)
            self.wars.month(y, m)
            if m == self.quiet:                                               # 民族と宗教は年に1度。月は年ごとに変える
                self.folk.year(y)
                self.faith.year(y)
            self.moved()
        self.tidy(y)
        self.moved()
        self.quiet = (self.quiet * 5 + 4) % 12
        self.record(y)

    def run(self, say=None, years=None, tick=None):
        """始めから終わりまで計算する。core.dll があれば C++ で、なければ Python で（答えは同じ）。tick(y): 25年ごとの呼び出し（進み具合の表示と、中止の確認）。"""
        import time

        from . import native, state
        self.time, self.clocks, t0 = {}, [], time.time()
        h = native.History(self) if native.ready() else None
        if h is None:
            for name in ("activate", "tally", "quarrels", "govern", "traits", "skirmish", "breakup", "tidy", "record"):
                self._clock(self, name)
            self._clock(self.eco, "year", "eco"), self._clock(self.roads, "year", "roads"), self._clock(self.rulers, "year", "rulers"), self._clock(self.court, "year", "court"), self._clock(self.wars, "year", "wars"), self._clock(self.wars, "month", "wars.month"), self._clock(self.armies, "month", "armies"), self._clock(self.unions, "year", "unions"), self._clock(self.church, "year", "church"), self._clock(self.folk, "year", "folk"), self._clock(self.faith, "year", "faith")
        for y in range(years or self.start + 1):
            (h or self).step(y)
            if tick and y % 25 == 0:
                tick(y)
            if say and y % 500 == 0 and y:
                d = h.state() if h else {"alive": self.alive, "n": self.n, "eco.N": self.eco.N}
                say(f"  {self.start - y}年前: 国 {(d['alive'] & (d['n'] >= 5)).sum()}、最大 {d['n'].max()}マス、人口 {d['eco.N'].sum() / 1e6:.0f} 百万人（{time.time() - t0:.0f}秒）")
        for o, name in self.clocks:
            delattr(o, name)
        self.clocks = []
        (h or self).finish(self.start)
        if h:
            state.unpack(self, h.state())
        self.close()
        return self

    def _clock(self, o, name, label=None):
        import time
        f, label = getattr(o, name), label or name

        def g(*a, **k):
            t = time.perf_counter()
            r = f(*a, **k)
            self.time[label] = self.time.get(label, 0) + time.perf_counter() - t
            return r
        setattr(o, name, g)
        self.clocks.append((o, name))

    def finish(self, y):
        """最後の年のあとに、続いている戦争や国の記録を締める。"""
        self.wars.close(y)
        for s in np.flatnonzero(self.alive):
            self.states[int(self.uid[s])][5] = int(self.top_n[s])

    def close(self):
        """計算のあとで、記録をまとめる。"""
        self.log_at = np.cumsum([0] + [len(x[0]) for x in self.log])
        self.log_cell, self.log_own, self.log_mon = (np.concatenate([x[k] for x in self.log]) for k in (0, 1, 2))
        self.series = np.concatenate(self.series) if self.series else np.zeros((0, 20), np.float32)
        self.dt = 1
        self.pol = np.full(self.L.m.n, -1)
        self.pol[self.cell] = self.own

    def report(self):
        return self.armies.report() | self.roads.report()

    def check(self):
        """こわれていないかの検査（試験と調整のとき）。"""
        S, a = self.S, self.alive
        st = self.own[(self.own >= 0) & (self.own < S)]
        assert a[st].all(), "滅んだ国の領土"
        assert (np.bincount(st, minlength=S)[a] == self.n[a]).all()
        assert (self.own[self.cap[a]] == np.flatnonzero(a)).all(), "都が領土の外"
        assert (self.rulers.row[a & (self.n >= 3)] >= 0).all() and (self.rulers.row[~a] < 0).all(), "君主"
        assert np.isfinite(self.eco.N).all() and (self.eco.N >= 0).all() and (self.eco.gold[a] >= 0).all()
        w = self.wars
        assert (w.war == w.war.T).all() and (w.war[~a] == 0).all() and not ((w.war > 0) & w.ally).any()
        l = w.lord[a]
        assert (w.lord[l[l >= 0]] < 0).all() and a[l[l >= 0]].all(), "宗主の入れ子"
        assert np.allclose(self.folk.X.sum(1), 1, atol=1e-3)
        self.armies.check()
        self.roads.check()
        k = self.occ >= 0
        assert a[self.occ[k]].all() and (w.war[self.occ[k], self.own[k]] > 0).all(), "終わった戦争の占領"
