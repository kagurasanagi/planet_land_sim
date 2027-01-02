"""年表: 国の計算が終わった後で、言語・民族・国・君主・町に名を付け、アプリと地図で使う形にまとめる。

乱数は (種, 種類, 番号) から作る。だから、名前の付け方を変えても、歴史の計算は変わらない。
年は、すべて「国の計算の始まり（5000年前）からの年数」。
"""
from __future__ import annotations

import re

import numpy as np

from . import nouns
from .samurai import Samurai
from .armies import LAND, MODE, SKY, TYPE
from .court import OUT, ROLE
from .economy import RES, TECH
from .faith import KIND as CREED
from .forms import CHIEF, DUCHY, ELECTED, EMPIRE, FED, FORMS, KHAN, KING, MARCH, PAPAL, REPUBLIC, THEO, UNITED, USA
from .mesh import R_KM
from .names import STAY, TEMPLE, Namer, number
from .nations import KINDS
from .setting import HERE
from .rulers import EXIT, HOW, SUCC
from .tongues import assign
from .wars import CB, PACT, STANCE
from .why import CHANCE, DICE

SUFFIX = {CHIEF: "首長国", KING: "王国", EMPIRE: "帝国", REPUBLIC: "共和国", THEO: "教国", KHAN: "汗国", DUCHY: "公国", MARCH: "侯国", PAPAL: "教皇領", FED: "連邦", USA: "合衆国", UNITED: "連合王国"}
TITLE = {CHIEF: "首長", KING: "国王", EMPIRE: "皇帝", REPUBLIC: "元首", THEO: "教主", KHAN: "汗", DUCHY: "公", MARCH: "侯", PAPAL: "教皇", FED: "代表", USA: "大統領", UNITED: "国王"}
QUEEN = {KING: "女王", EMPIRE: "女帝", DUCHY: "女公", MARCH: "女侯", UNITED: "女王"}
POPE = ("法王", "大導師", "大祭司", "聖座", "大司教", "座主", "大教長", "聖父")      # 一般名詞から名を付けるときの、教皇の呼び名
# 出来事の文。{A}{B}=国、{C}=そえる語、{N}=数
SAY = dict(建国="{A}が建国される。都は{C}", 滅亡="{A}が滅びる（{N}年続いた）", 滅ぼす="{B}が{A}を滅ぼす（{N}年続いた）", 即位="{A}で{C}が即位", 幼君="{A}で幼い{C}が即位", 女王="{A}で{C}が女王になる", 王朝交代="{A}で{C}が位を奪う",
           共和制="{A}が共和国になる", 断絶="{A}の王家が絶える", 暗殺="{A}の{C}が暗殺される", 戦死="{A}の{C}が戦死", 継承法="{A}の継承が{C}に変わる", 継承戦争="{A}で継承戦争", 称帝="{A}の{C}が皇帝を名のる", 政体="{A}が{C}になる",
           遷都="{A}が{C}に都を移す", 離反="{A}が{B}から離反", 独立="{A}が{B}から独立", 独立戦="{A}が{B}との戦いに勝ち、独立を守る", 崩壊="{A}が{N}つに割れる", 分割相続="{A}が{N}人に分けて継がれる", 宣戦="{A}が{B}に宣戦（{C}）",
           参戦="{A}が{B}の側で参戦", 講和="{A}と{B}が講和。{A}が{N}地方を得る", 白紙="{A}と{B}が講和。境は変わらず", 首都陥落="{A}が{B}の都を落とす", 同盟="{A}と{B}が同盟", 朝貢="{A}が{B}に朝貢する", 属国="{A}が{B}の属国になる",
           併合="{A}が{B}を併合", 革命="{C}が{B}を倒し、{A}をおこす（{B}は{N}年続いた）", 合同="{A}の君主が{B}の位も継ぐ", 連合="{A}など{N}か国が{B}に対して連合", 破綻="{A}の財政が破綻", 飢饉="{A}で飢饉（人口の{N}%が死ぬ）", 疫病="疫病で{N}万人が死ぬ", 冷害="冷害で各地が不作", 技術="{C}が生まれる",
           大移動="{C}人が攻め込み、{A}を建てる", 侵入="{C}人が{B}に攻め込む", 民族分岐="{C}人がいくつかに分かれる", 言語消滅="{C}の話し手がいなくなる", 宮廷語="{A}の宮廷で{C}が話されるようになる", 改名="{C}が{A}と名を改める",
           会戦="{A}が{C}で{B}を破る", 引き分け="{A}と{B}が{C}で戦い、引き分ける", 寝返り="{A}が{B}を裏切り、敵につく", 占領="{A}が{B}の都の{C}を占領する", 地名="{C}と呼ばれるようになる", 議会="{A}に議会ができる", 鎮圧="{A}が{B}の反乱を鎮める", 離脱="{A}が{B}の支配から離れる", 内乱終結="{A}の内乱が終わる",
           開教="{C}が起こる", 国教="{A}が{C}を国教とする", 分派="{C}が分かれる", 正当化="{A}が{B}を攻める口実を作り始める（{C}）", 断念="{A}が{B}を攻める計画をやめる", 磁気嵐="低緯度の空が、夜どおし赤く光る（オーロラ）", 客星="昼も見える明るい星が現れる（超新星）",
           封土="{B}が、家臣に{A}を領地として任せる", 連合王国="{A}と{B}が、一つの国になる", 連邦="{N}{C}が集まり、{A}になる", 加盟="{B}が{A}に州として加わる", 脱退="{A}が{B}から抜ける",
           教皇="{C}が初めて選ばれ、座を定める", 寄進="{A}が{C}に土地を贈り、{B}に加える", 戴冠="{C}が、{A}の皇帝の即位を認める", 不承認="{C}が、{A}の君主の即位を認めない", 破門="{A}の{C}が、教皇に破門される",
           仲裁="{C}が、{A}と{B}の戦争を仲裁する", 聖戦の呼びかけ="{C}が{B}への聖戦を呼びかけ、{A}など{N}か国が応じる", 対立教皇="{A}が、もう1人の{C}を立てる", 教皇の合一="2人いた{C}が、1人に戻る",
           街道="{A}が、都と{C}を結ぶ街道を開く（約{N}km）", 降伏="{A}の軍{N}人が、{B}に降伏する", 捕虜の帰国="{A}の捕虜{N}人が、{B}から帰る", 捕虜の奴隷化="{A}の捕虜{N}人が、{B}で奴隷にされる", 地震="{A}の{C}で大地震（約{N}人が死ぬ）")
SAYS = list(SAY)
WEIGHT = dict(同盟=0.25, 参戦=0.25, 講和=0.6, 白紙=0.3, 宣戦=0.5, 即位=0.8, 暗殺=0.7, 離脱=0.4, 朝貢=0.6, 幼君=0.8, 首都陥落=1.5, 滅亡=1.5, 滅ぼす=2.0, 称帝=2.5, 崩壊=2.0, 建国=1.5, 革命=2.5, 大移動=3, 疫病=2, 技術=3, 王朝交代=1.2, 改名=2, 地名=1, 開教=5, 分派=3, 国教=1.2, 正当化=0.35, 断念=0.2, 引き分け=0.5, 封土=0.5, 連合王国=3, 連邦=2, 加盟=0.6, 教皇=4, 寄進=1.5, 戴冠=0.7, 仲裁=0.8, 聖戦の呼びかけ=2, 対立教皇=2, 教皇の合一=1.5, 街道=1.2, 降伏=5, 捕虜の帰国=3, 捕虜の奴隷化=3, 地震=6)

JOIN = ("併合", "連合王国", "加盟")                                          # B の国が、A の一部になる出来事


class Strings:
    """同じ文字列を1つにまとめる表。"""

    def __init__(self):
        self.at, self.all = {"": 0}, [""]

    def __call__(self, s):
        if s not in self.at:
            self.at[s] = len(self.all)
            self.all.append(s)
        return self.at[s]


class Chronicle:
    def __init__(self, st, seed, say=print):
        self.st, self.seed, F = st, int(seed), st.folk
        self.end = st.y + 1
        n = self.nf = F.count
        self.F = F
        E, X = F.E, F.X * st.eco.N[:, None]
        k = E >= 0
        self.size = np.bincount(E[k], X[k], n)                                 # 民族ごとの、最後の人口
        self.tongue = F.tongue[:n]
        self._lines()
        # 言語ごとの、話される場所の中心（最後に話されていた時）
        pos, now = {}, self.tongue[F.dom]
        y, c, d, t = self.ly, self.lc, self.ld, self.lt
        for cells, tt in ((c, t), (np.arange(st.K), now)):
            s = np.stack([np.bincount(tt, st.pos[cells, i], len(F.par_)) for i in range(3)], 1)
            r = np.linalg.norm(s, axis=1)
            for q in np.flatnonzero(r > 1e-6):
                pos[int(q)] = s[q] / r[q]
        self.tree, self.tongues, self.family = assign(F.par_, F.age_, self.tongue, self.size, pos, self.seed)
        self.speak = np.bincount(self.tongue, self.size, len(F.par_))
        self.say, self.plain = SAY, bool(HERE.naming)
        if self.plain:                                                         # 日本語の一般名詞から名を付ける
            self.tongues, self.family = nouns.assign(self.tree, self.tongues, self.speak, self.seed)
            self.say = nouns.words(SAY)
        self.N = (nouns.NounNamer if self.plain else Namer)(self.tongues, self.seed)
        self.town_used, self._town = set(), {}
        self.seat = {}                                                         # マス → はじめて国の都になった年
        for _, y, c in st.caps_log:
            k = int(st.back[c])
            self.seat[k] = min(int(y), self.seat.get(k, int(y)))
        self.kind = np.where(st.coast, "港", np.where(st.river, "川", np.where((st.L.relief[st.cell] > 260) | (st.L.elev[st.cell] > 1500), "山", "野")))
        self.folk_names()
        self.faith_names()
        self.state_names()
        self.ryomi = self.oyomi = None                                         # 君主と家臣の名の読み（分からないものは空）
        if HERE.people:                                                        # 人名だけを、戦国武将風にする
            self.N.people = Samurai(self)
            self.rows = {}
            for i, r in enumerate(st.rulers.reign):
                self.rows.setdefault(r[0], []).append(i)
            self.rname, self.ryomi, self.oname, self.oyomi = self.N.people.run()
        else:
            self.court_names()
            self.ruler_names()
        self.battle_names()
        say(f"名づけ: 言語 {sum(self.speak > 0)}（語族 {len(set(self.tree.root[self.speak > 0]))}）、民族 {int((self.size > 0).sum())}、国 {len(self.sname)}、君主 {len(self.rname)}")

    # ---- マスごとの言葉の移り変わり ----------------------------------------
    def _lines(self):
        st, g = self.st, self.F.log
        y = np.concatenate([np.full(len(r[1]), r[0]) for r in g])
        c = st.back[np.concatenate([r[1] for r in g])]
        o = np.lexsort((y, c))
        self.ly, self.lc = y[o], c[o]
        self.ld, self.lt, self.lr, self.lw = (np.concatenate([r[i] for r in g])[o] for i in (2, 3, 4, 5))
        self.lp = np.searchsorted(self.lc, np.arange(st.K + 1))

    def line(self, k):
        a, b = self.lp[k], self.lp[k + 1]
        out = []
        for i in range(a, b):
            if not out or self.lt[i] != out[-1][1]:
                out.append((int(self.ly[i]), int(self.lt[i]), float(self.lr[i]), float(self.lw[i])))
        return out

    def folk_at(self, k, y):
        a, b = self.lp[k], self.lp[k + 1]
        return int(self.ld[a + max(np.searchsorted(self.ly[a:b], y, "right") - 1, 0)])

    # ---- 町 --------------------------------------------------------------
    def town(self, k):
        """マス k の町の、名の履歴 [(年, 名, 起こり)]。"""
        k = int(k)
        if k not in self._town:
            big = self.st.eco.town[k] > 1e5
            g = self.N.rng(2, k)

            def make(t, g):
                n = self.N.town(t, g, str(self.kind[k]), self.town_used)
                self.town_used.add(n.text)
                return n
            h = self.N.history(self.line(k), make, STAY["大都市" if big else "町"], g)
            since = self.seat.get(k, h[0][0] if big else None)                 # 「あわび村」は、都になると「あわび」になる。最後に10万人をこえる町は、はじめから「村」を付けない
            self._town[k] = h if since is None else self.grow(h, since)
        return self._town[k]

    def grow(self, h, since):
        """名の履歴 h を、since 年から、大きな町の名にする。"""
        out = []
        for i, (y, n, how) in enumerate(h):
            if (h[i + 1][0] if i + 1 < len(h) else 1 << 30) <= since:
                out.append((y, n, how))
                continue
            x = self.N.grown(n, self.town_used)
            self.town_used.add(x.text)
            if y < since and x.text != n.text:
                out += [(y, n, how), (since, x, 4)]
            elif not out or out[-1][1].text != x.text:
                out.append((y, x, how))
        return out

    def town_at(self, k, y):
        h = self.town(k)
        r = h[0][1]
        for a, n, _ in h:
            if a <= y:
                r = n
        return r

    # ---- 民族 ------------------------------------------------------------
    def folk_names(self):
        self.fname, used = [], set()
        for e in range(self.nf):
            n = self.N.folk(self.tongues[int(self.tongue[e])], self.N.rng(3, e), used)
            used.add(n.text)
            self.fname.append(n)

    # ---- 宗教 ------------------------------------------------------------
    def faith_names(self):
        R = self.st.faith
        self.creed = [("土地の信仰", "")]
        for k in range(1, R.count):
            self.creed.append(self.N.faith(self.tongues[int(self.tongue[R.folk[k]])], self.N.rng(9, k), R.up[k] > 0))
        self.pope = [""]                                                      # 教皇の呼び名。その教えが起こった土地の言葉で「日の人」「天の人」などと言う
        for k in range(1, R.count):
            t, g = self.tongues[int(self.tongue[R.folk[k]])], self.N.rng(12, k)
            if self.plain:
                self.pope.append(POPE[int(g.integers(len(POPE)))])
                continue
            a, b = ([c for c in q if c in t.words] for q in ("日天光火星山", "人父長"))
            self.pope.append(kana_of(t, str(g.choice(a))) + kana_of(t, b[0]) if a and b else "教皇")

    # ---- 国 --------------------------------------------------------------
    def compass(self, k, others):
        """都 k が others の都（の真ん中）から見てどの方角か。合う順に、nouns.COMPASS の語を並べる。"""
        P = self.st.L.m.pos_np
        c = P[others].mean(0)
        c = c / np.linalg.norm(c)
        e = np.cross((0.0, 0.0, 1.0), c)
        e = e / max(np.linalg.norm(e), 1e-9)
        n = np.cross(c, e)
        x, y = (P[k] - c) @ e, (P[k] - c) @ n
        r, s = np.hypot(x, y), 0.5**0.5
        far = max(np.linalg.norm(P[q] - c) for q in others)
        mid = nouns.COMPASS[-1:] if len(others) > 2 and r < 0.4 * far or r < 1e-6 else []     # 3つ以上に分かれたときの、真ん中の国
        fit = [(x * a + y * b, w) for (a, b), w in zip(((1, 0), (-1, 0), (0, -1), (0, 1), (s, s), (s, -s), (-s, -s), (-s, s)), nouns.COMPASS)]
        return mid + [w for q in (fit[:4], fit[4:]) for v, w in sorted(q, reverse=True) if v > 0.5 * r]

    def state_names(self):
        st = self.st
        self.sname, used, until = {}, set(), {}                               # 番号 → [(年, 名)]、使った名、名 → 使われなくなる年
        caps, forms, dyn = {}, {}, {}
        for u, y, c in st.caps_log:
            caps.setdefault(u, []).append((y, int(st.back[c])))
        for u, y, f in st.forms_log:
            forms.setdefault(u, []).append((y, f))
        for u, y, e, c, _ in st.rulers.dynasty:
            dyn.setdefault(u, []).append((y, e, c))
        self.caps, self.forms = caps, forms
        self.renamed = []
        folks = {n.text for n in self.fname}
        born, lived = {}, {}                                                  # 年 → その年にできた国、もとの名 → {国: (使わなくなる年, 広さ, 都, 使いはじめた年)}
        for u, q in st.states.items():
            born.setdefault(q[0], []).append(u)
        past, place = {}, {}                                                  # 民族 → 国の [(最大の広さ, 滅びた年, もとの名)]、都のマス → 同

        def heir(e, k, y):
            kin = {}
            for t, z, n in past.get(e, []) + place.get(k, []):                 # 同じ民族か同じ都の国で、栄えて、滅びてから1000年たっていないもの
                if t >= 12 and y - 1000 < z <= y:
                    kin[n.text] = max(kin.get(n.text, (0,))[0], t), n
            return [n for _, n in sorted(kin.values(), key=lambda q: -q[0])[:3]]

        def crowd(kin, u, k, y):
            """同じ名を使う国が同時にあるとき、その名 → 都の方角の語（合う順）。"""
            out, twin = {}, {}
            if not (self.plain and kin):
                return out
            if y == st.states[u][0]:                                           # 同じ年にできて、同じ名を継ぐ国。継ぐかどうかは、land の最初の乱数と同じ値で先に見る
                for v in born[y]:
                    h = plan[v]
                    if v != u and h and self.N.rng(4, v).random() < 0.5:
                        twin.setdefault(h[0].text, []).append(caps[v][0][1])
            for n in kin:
                now = [(t, c) for v, (z, t, c, _) in lived.get(n.text, {}).items() if v != u and z > y]
                if now or n.text in twin:
                    out[n.text] = self.compass(k, [max(now)[1]] if now else [k] + twin[n.text])
            return out
        # 名づけは、起きた年の順に行う。同じ年の中では、国ができるほうを、名を改めるほうより先にする
        turns = [(st.states[u][0], 0, u, st.states[u][3], caps[u][0][1]) for u in st.states] + [(y, 1, u, e, c) for u, v in dyn.items() if u in st.states for y, e, c in v[1:]]
        dice, last, using, plan, when = {}, {}, {}, {}, -1                      # plan: その年にできる国の、受けつげる名。年の初めにまとめて調べる
        for y, late, u, e, k in sorted(turns):
            _, d, _, _, _, top = st.states[u]
            g = dice.setdefault(u, self.N.rng(4, u))
            e = e if e >= 0 or late else self.folk_at(k, y)
            if y != when:
                when = y
                for v in born.get(y, ()):
                    q, c = st.states[v][3], caps[v][0][1]
                    plan[v] = heir(q if q >= 0 else self.folk_at(c, y), c, y)

            def make(e, k, y):
                living = {x for x, z in until.items() if z > y - 100}
                kin = heir(e, k, y) if late else plan[u]                        # 同じ年に、ほかの国が使いはじめた名は継がない。一番に継ぎたい名が同じときだけ、方角で分ける
                kin = [n for i, n in enumerate(kin) if not (late or i) or not any(a == y for v, (*_, a) in lived.get(n.text, {}).items() if v != u)]
                n = self.N.land(self.tongues[int(self.tongue[e])], g, self.fname[e], self.town_at(k, y), used if top >= 3 or self.plain else living, living, kin, folks, crowd(kin, u, k, y))
                base = next((q for q in kin if n.mean == f"昔の{q.text}を継ぐ国"), n)
                for q in (past.setdefault(e, []), place.setdefault(k, [])):
                    q.append((top, d if d >= 0 else 1 << 30, base))
                if late:                                                       # 名を改めたら、前の名は使わない
                    v = lived[using[u]]
                    v[u] = (y, *v[u][1:])
                using[u] = base.text
                lived.setdefault(base.text, {})[u] = d if d >= 0 else 1 << 30, top, k, y
                if top >= 3:
                    used.add(n.text)
                until[n.text] = max(until.get(n.text, 0), d if d >= 0 else 1 << 30)
                return n
            if not late:
                self.sname[u], last[u] = [(y, make(e, k, y))], e
            elif e >= 0 and e != last[u] and y > self.sname[u][-1][0] + 20:
                if g.random() < 0.25 and self.F.near(e, last[u]) < 0.8:
                    out = self.sname[u]
                    out.append((y, make(e, k, y)))
                    if top >= 12:
                        self.renamed.append((y, u, out[-2][1].text))
                last[u] = e

    def form_at(self, u, y):
        r = CHIEF
        for a, f in self.forms.get(u, ()):
            if a <= y:
                r = f
        return r

    def name_at(self, u, y):
        h = self.sname.get(u)
        if not h:
            return None
        r = h[0][1]
        for a, n in h:
            if a <= y:
                r = n
        return r

    def full(self, u, y):
        n = self.name_at(u, y)
        return n.text + SUFFIX[self.form_at(u, y)]

    # ---- 家臣 -----------------------------------------------------------
    def court_names(self):
        """oname: 家臣の行ごとの (名, 家名)。家名は家ごとに1つで、代々使う。同じ人の行は、同じ名になる。"""
        C, self.oname, self.hname, near = self.st.court, [], {}, {}
        for i, p in enumerate(C.people):
            if p[19] >= 0:                                                     # 国号が替わっても、同じ人
                self.oname.append(self.oname[p[19]])
                continue
            g, t = self.N.rng(10, i), self.tongues[int(self.tongue[p[8]])]
            h = self.house(p[5])
            for _ in range(20):
                x, s = self.N.person(t, g)
                x = x[len(s):]
                if x != h and (h + x) not in near.get(p[0], ()):               # 同じ国の、ほぼ同じころの家臣と、同じ名にしない
                    break
            near.setdefault(p[0], []).append(h + x)
            del near[p[0]][:-12]
            self.oname.append((x, h))

    def house(self, h):
        """家臣の家の名。姓のない言葉では、空。"""
        if h not in self.hname:
            t = self.tongues[int(self.tongue[self.st.court.houses[h][3]])]
            x, s = self.N.person(t, self.N.rng(11, h))
            self.hname[h] = x if self.plain else s
        return self.hname[h]

    def officer(self, i):
        """家臣の行 i の、画面に出す名。"""
        x, h = self.oname[i]
        return f"{x}・{h}" if self.plain and self.oyomi is None else h + x

    def read(self, i, man=False):
        """君主の行 i（man なら家臣の行 i）の名の読み。漢字のない名は、そのまま読めるので空にする。"""
        if self.ryomi is not None:
            return (self.oyomi if man else self.ryomi)[i]
        if not self.plain:
            return ""
        x = self.officer(i) if man else self.rname[i][0]
        k = re.search("[二三四五六七八九十]+世$", x)
        w = [self.N.yomi.get(a, a) for a in (x[:k.start()] if k else x).split("・")]
        return "・".join(w) + (k.group() if k else "")

    # ---- 君主 -----------------------------------------------------------
    def ruler_names(self):
        """rname: 行ごとの (名, 王朝の名)。同じ国で同じ名が2度目からは「〇世」。中国語・韓国語などでは廟号を付ける。
        一般名詞の名では「名・家名」とし、家名は王朝の間ずっと同じで、王朝の名にもなる。選ばれた元首や教主は、人ごとに違う家名を持つ。"""
        R = self.st.rulers
        self.rname, self.rows = [], {}
        count, first, sur, temple, line, houses, clan, many, self.given = {}, {}, {}, {}, {}, set(), {}, {}, {}
        for i, r in enumerate(R.reign):
            u, dyn, y, y2, age, sex = r[:6]
            how, gen, e, form = r[12], r[14], r[15], r[16]
            self.rows.setdefault(u, []).append(i)
            if how == 6 and dyn in first:                                       # 同君連合: 上の国の君主
                self.rname.append((line[dyn], self.rname[first[dyn]][1]))
                continue
            t = self.tongues[int(self.tongue[e])] if e >= 0 else next(iter(self.tongues.values()))
            g = self.N.rng(5, i)
            was = self.oname[r[19]] if r[19] >= 0 else None                     # 家臣だった人は、そのときの名と家名のまま
            if was:
                x, s = (was[1] + was[0], was[1]) if t.style.sur and was[1] else (was[0], "")
                if self.plain and dyn not in clan:
                    clan[dyn] = was[1]
            elif g.random() < 0.2 and line.get((u, "names")):
                x = str(g.choice(line[(u, "names")]))
                s = ""
            else:
                x, s = self.N.person(t, g, bool(sex))
            for _ in range(8):                                                  # 新しい王朝は、その国で前にあった王朝と違う名にする
                if was or dyn in first or (u, s or x) not in houses:
                    break
                x, s = self.N.person(t, g, bool(sex))
            if t.style.sur and not (was and not s):
                s0 = sur.setdefault(dyn, s)
                x = (s0 + x[len(s):]) if form not in ELECTED else x
            if not was and not (t.style.sur and not self.plain):                # 同じ国で、前の2人と同じ名と、3度目になる名は避ける
                near = [self.given[q] for q in self.rows[u][-3:-1] if q in self.given]
                for _ in range(12):
                    if x not in near and many.get((u, x), 0) < 2:
                        break
                    x = self.N.person(t, g, bool(sex))[0]
            many[(u, x)] = many.get((u, x), 0) + 1
            self.given[i] = x
            given, crown = x, form not in ELECTED
            if self.plain:
                c = clan.get(dyn) if crown else None
                for _ in range(20):
                    if c and c != x:
                        break
                    if c:
                        given = x = self.N.person(t, g, bool(sex))[0]
                    elif (q := self.N.person(t, g)[0]) != x and (u, q) not in houses:
                        c = q
                c = c or self.N.person(t, g)[0]
                if crown:
                    clan[dyn] = c
                x = f"{x}・{c}"
            new = dyn not in first
            han = t.seat in ("中国語", "広東語", "韓国語", "ベトナム語") and form in (KING, EMPIRE, UNITED) and not sex
            if han:
                if new or dyn not in temple:
                    q = list(g.permutation(TEMPLE[1:]))
                    temple[dyn] = [TEMPLE[0]] + q if new else q
                    nm = ("太祖" if new else temple[dyn].pop(0)) + " " + x
                else:
                    nm = (temple[dyn].pop(0) if temple[dyn] else "末主") + " " + x
            else:
                k = count[(u, x)] = count.get((u, x), 0) + 1
                if not t.style.sur:
                    line.setdefault((u, "names"), []).append(given)
                nm = x + (number(k) + "世" if k > 1 and form not in ELECTED and not t.style.sur else "")
            if new:
                first[dyn] = i
                houses.add((u, sur.get(dyn) or clan.get(dyn, x)))
                if form in ELECTED:
                    house = ""
                elif dyn in sur:
                    house = x[:len(sur[dyn])] + "氏"
                elif t.family == "日本":
                    house = self.town_at(R.dynasty[dyn][3], y).text + "家"
                else:
                    house = x + "朝"
            else:
                house = self.rname[first[dyn]][1]
            if self.plain:                                                      # 政体が替わると、同じ王朝の番号のまま選ばれた元首になることがある
                house = clan[dyn] + "朝" if crown else ""
            line[dyn] = nm
            self.rname.append((nm, house))

    def ruler_at(self, u, y, end=False):
        """国 u の、年 y の君主の行。end なら、その年に終わった君主。"""
        best = -1
        for i in self.rows.get(u, ()):
            a, b = self.st.rulers.reign[i][2:4]
            if end and b == y:
                return i
            if a <= y and (b < 0 or y <= b):
                best = i
        return best

    def title(self, i):
        r = self.st.rulers.reign[i]
        return (QUEEN.get(r[16]) if r[5] else None) or TITLE[r[16]]

    # ---- 会戦 ------------------------------------------------------------
    def battle_names(self):
        """近くの町の名から「○○の戦い」。同じ名の土地での2度目からは「第2次」を付ける。"""
        self.bname, n = [], {}
        for b in self.st.armies.battles:
            t = self.town_at(self.st.back[b["cell"]], b["t"] // 12).text
            k = n[t] = n.get(t, 0) + 1
            self.bname.append((f"第{k}次" if k > 1 else "") + t + "の戦い")

    def told(self, why):
        """理由の文の中の「会戦#番号」を、会戦の名に替える。"""
        return re.sub(r"会戦#(\d+)", lambda m: self.bname[int(m[1])], why) if "会戦#" in why else why

    # ---- 出来事 ----------------------------------------------------------
    def events(self, most=60000):
        """(年, 文の番号, A, B, 全球のマス, そえる語, 数, 理由, 乱数の関わり方, 月, 大きさ) の一覧。A, B は国の番号（一生変わらないもの）、なければ -1。"""
        st, out = self.st, []
        known = self.sname
        ruler = lambda i: self.rname[i][0] if i >= 0 else "君主"
        same = {(e[0], KINDS[e[1]], e[2 + (KINDS[e[1]] in JOIN)]) for e in st.events if KINDS[e[1]] in ("王朝交代", "革命", *JOIN)}
        for (y, k, a, b, cell, val, size), why, mon in zip(st.events, st.whys, st.evm):
            k = KINDS[k]
            if (k in ("即位", "幼君", "女王") and ((y, "王朝交代", a) in same or (y, "革命", a) in same)) or (k == "滅亡" and any((y, q, a) in same for q in JOIN)):      # 同じことを2度書かない
                continue
            if (a >= 0 and a not in known) or (b >= 0 and b not in known):       # 都市国家が関わるものは、のせない
                continue
            c, n = "", 0
            if k == "建国":
                c = self.town_at(st.back[cell], y).text
            elif k == "滅亡":
                k, n = "滅ぼす" if b >= 0 else k, val
            elif k in ("即位", "幼君", "女王"):
                i = int(val) if val >= 0 else self.ruler_at(a, y)
                c = ruler(i)
            elif k in ("王朝交代", "称帝"):
                c = ruler(self.ruler_at(a, y))
            elif k == "革命":
                c, n = ruler(self.ruler_at(a, y)), val
            elif k in ("暗殺", "戦死"):
                c = ruler(self.ruler_at(a, y, True))
            elif k == "継承法":
                c = SUCC[int(val)]
            elif k == "政体":
                c = SUFFIX[int(val)]
            elif k in ("会戦", "引き分け"):
                c, n = self.bname[int(val)], val
            elif k in ("遷都", "占領", "街道"):
                c, n = self.town_at(st.back[cell], y).text, round(val, -1) if k == "街道" else 0
            elif k in ("崩壊", "分割相続", "連合", "降伏", "捕虜の帰国", "捕虜の奴隷化"):
                n = val
            elif k == "独立" and val == -2:
                k = "独立戦"
            elif k in ("宣戦", "正当化"):
                c = CB[int(val)]
            elif k == "講和":
                n = int(val)
                k = "講和" if n else "白紙"
            elif k == "飢饉":
                n = round(val * 100)
            elif k == "地震":
                c, n = self.town_at(st.back[cell], y).text, int(round(val, -4)) if val >= 1e4 else int(float(f"{val:.1e}"))
            elif k == "疫病":
                n = round(val / 1e4)
            elif k == "連邦":
                c, n = "か国" if val > 0 else "地方", abs(val)
            elif k == "破門":
                c = ruler(int(val))
            elif k in ("教皇", "寄進", "戴冠", "不承認", "仲裁", "聖戦の呼びかけ", "対立教皇", "教皇の合一"):
                n, q = divmod(int(val), 1000)
                c = f"{self.creed[q][0]}の{self.pope[q]}"
            elif k == "技術":
                c = TECH[int(val)][0]
            elif k in ("大移動", "侵入", "民族分岐"):
                c = self.fname[int(val)].text
            elif k in ("開教", "国教", "分派"):
                c = self.creed[int(val)][0]
                if k == "分派":
                    c = f"{self.creed[st.faith.up[int(val)]][0]}から{c}"
            elif k == "宮廷語":
                c = self.tongues[int(self.tongue[int(val)])].name
            if self.plain and k in ("離反", "独立"):                            # 反乱した民族
                e = st.states[a][3]
                c = self.fname[e if e >= 0 else self.folk_at(self.caps[a][0][1], y)].text
            if k not in SAY or (k == "侵入" and b < 0):
                continue
            out.append((y, SAYS.index(k), a, b, cell, c, int(n), self.told(why[0]), why[1], mon, size))
        for y, u, old in self.renamed:
            out.append((y, SAYS.index("改名"), u, -1, -1, old, 0, "国を治める民族が替わり、その言葉で名を付け直した", CHANCE, 11, 40))
        t, y, c = self.lt, self.ly, self.lc                                      # 話し手のいなくなった、大きな言語
        many = np.bincount(t, minlength=len(self.speak))
        for q in np.flatnonzero((many >= 25) & (self.speak <= 0)):
            i = np.flatnonzero(t == q)
            nx = np.where((i + 1 < len(t)) & (c[np.minimum(i + 1, len(t) - 1)] == c[i]), y[np.minimum(i + 1, len(t) - 1)], self.end)
            if nx.max() < self.end:
                out.append((int(nx.max()), SAYS.index("言語消滅"), -1, -1, int(st.cell[c[i[nx.argmax()]]]), self.tongues[int(q)].name, 0, "話し手が、まわりの大きな言語に乗り換えた", CHANCE, 11, int(many[q])))
        # 文字ができてからの、空の記録。歴史には影響しないので、専用の乱数で後から足す
        g, read = np.random.default_rng([self.seed, 9]), [e[0] for e in st.events if KINDS[e[1]] == "技術" and TECH[int(e[5])][0] == "文字"]
        for k, p, why in (("磁気嵐", 1 / 151, "恒星の表面の大爆発で、惑星の磁場が大きく乱れた（平均150年に1度の強さ）。電気を使わない時代なので、暮らしへの影響はほとんどない。時期は乱数"),
                          ("客星", 1 / 200, "銀河の中の、遠い恒星の爆発。平均200年に1度で、数か月から3年ほど見える。暮らしへの影響はない。時期は乱数")):
            u = g.random(self.end)
            out += [(int(y), SAYS.index(k), -1, -1, -1, "", 0, why, DICE, int(u[y] / p * 12), 50) for y in np.flatnonzero(u < p) if read and y > min(read)]
        w = np.array([WEIGHT.get(SAYS[e[1]], 1.0) for e in out])
        s = np.array([e[-1] for e in out]) * w
        keep = np.sort(np.argsort(-s, kind="stable")[:most])
        return sorted(((*out[i][:10], int(round(s[i] * 10))) for i in keep), key=lambda e: (e[0], e[9]))

    # ---- アプリに渡す形 ----------------------------------------------------
    def pack(self, order):
        """国の番号は order（realms.history の並び）の順に 1〜。戻り値: (説明の辞書, 配列の辞書)。"""
        for k in range(self.st.K):                                             # どのマスにも、地名の履歴を持たせる
            self.town(k)
        st, F, S = self.st, self.F, Strings()
        at = {int(u): i + 1 for i, u in enumerate(order)}
        i4 = lambda rows, w: np.array(rows, np.int64).reshape(-1, w).astype(np.int32)
        A = {}

        def table(name, cols, rows):
            """列ごとに分けて書く（差分をとると、よく縮む）。"""
            r = i4(rows, len(cols))
            for i, c in enumerate(cols):
                A[f"{name}_{c}"] = r[:, i]
        table("st", ("born", "died", "parent", "killer", "folk", "top"),
              [(r[0], r[1], at.get(r[2], 0), at.get(r[4], 0), r[3], r[5]) for r in (st.states[int(u)] for u in order)])
        table("nm", ("state", "y", "text", "yomi", "mean"), [(at[int(u)], y, S(n.text), S(n.yomi), S(n.mean)) for u in order for y, n in self.sname[int(u)]])
        table("fm", ("state", "y", "form"), [(at[int(u)], y, f) for u in order for y, f in self.forms.get(int(u), ())])
        table("cp", ("state", "y", "cell"), [(at[int(u)], y, st.cell[k]) for u in order for y, k in self.caps[int(u)]])
        table("tw", ("cell", "y", "text", "yomi", "mean", "how"), [(st.cell[k], y, S(n.text), S(n.yomi), S(n.mean), h) for k in sorted(self._town) for y, n, h in self._town[k]])
        R = st.rulers.reign
        rows = [i for u in map(int, order) for i in self.rows.get(u, ())]
        rgi = {i: q for q, i in enumerate(rows)}                              # 君主の記録の行 → 表の行
        table("rg", ("state", "from", "to", "name", "house", "age", "sex", "adm", "mil", "dip", "amb", "tol", "lux", "how", "exit", "gen", "form", "folk", "fm", "tm", "yomi"),
              [(at[u], R[i][2], R[i][3], S(self.rname[i][0]), S(self.rname[i][1]), R[i][4], R[i][5], *R[i][6:12], R[i][12], R[i][13], R[i][14], R[i][16], R[i][15], R[i][17], R[i][18], S(self.read(i))) for i, u in ((i, R[i][0]) for i in rows)])
        ser = st.series
        ser = ser[ser[:, 0] % 10 == 0]
        k = np.array([at.get(int(u), 0) for u in ser[:, 1]])
        o = np.lexsort((ser[:, 0], k))
        o = o[k[o] > 0]
        ser, k = ser[o], k[o]
        A["sr_state"], A["sr_y"] = k.astype(np.int32), ser[:, 0].astype(np.int32)
        for i, (c, m) in enumerate(zip(("n", "pop", "gold", "rev", "men", "leg", "unrest", "stance", "rul", "foreign", "out", "land", "trade", "mine", "pay", "army", "area", "road"),
                                       (1, 1e-3, 1e-2, 1e-2, 1e-1, 1, 1, 1, 1, 1, 1e-2, 1e-2, 1e-2, 1e-2, 1e-2, 1e-2, 1, 1)), 2):        # 人口は千人、お金は百石、兵は十人、面積はkm2、街道はkmの単位
            A[f"sr_{c}"] = np.round(ser[:, i] * m).astype(np.int32)
        wri = {k: q for q, k in enumerate(k for k, w in enumerate(st.wars.wlog) if w[0] in at and w[1] in at)}
        self.pack_armies(table, A, S, at, rgi, wri)
        self.pack_unions(table, A, S, at)
        self.pack_places(A)
        self.pack_past(A)
        fights = [SAYS.index(k) for k in ("会戦", "引き分け")]                       # この2つの「数」は、会戦の表の行
        ev = [(*e[:6], self.bti.get(e[6], -1), *e[7:]) if e[1] in fights else e for e in self.events()]
        table("ev", ("y", "kind", "a", "b", "cell", "c", "n", "why", "luck", "mon", "size"), [(y, q, at.get(a, 0), at.get(b, 0), c, S(t), n, S(h), l, m, z) for y, q, a, b, c, t, n, h, l, m, z in ev])
        ym = lambda t: divmod(int(round(t * 12)), 12)                             # 年の小数 → (年, 月)
        table("wr", ("a", "d", "from", "fm", "to", "tm", "goal", "score", "na", "nd", "parts"),
              [(at.get(w[0], 0), at.get(w[1], 0), *ym(w[2]), *ym(w[3]), w[4], round(float(w[5]) * 100), w[6], w[7], w[8]) for w in st.wars.wlog if w[0] in at and w[1] in at])
        table("pc", ("kind", "a", "b", "from", "fm", "to", "tm"), [(p[0], at[p[1]], at[p[2]], *ym(p[3]), *ym(p[4])) for p in st.wars.pacts if p[1] in at and p[2] in at])
        # 宗教
        R = st.faith
        n = np.bincount(R.f, minlength=R.count)
        pop = np.bincount(R.f, st.eco.N, R.count)
        table("ft", ("name", "by", "up", "kind", "y", "dead", "cell", "folk", "cells", "pop"), [(S(self.creed[q][0]), S(self.creed[q][1]), max(R.up[q], 0), R.kind[q], R.born[q], R.dead[q], st.cell[R.home[q]] if q else -1, R.folk[q], n[q], pop[q] / 1e3)
                                                                                      for q in range(R.count)])
        table("sf", ("state", "y", "faith"), sorted((at[r[0]], r[1], r[2]) for r in R.slog if r[0] in at))
        z = [np.zeros(0, np.int64)]
        y1, c1, f1 = (np.concatenate(z + list(v)) for v in (zip(*((np.full(len(r[1]), r[0]), r[1], r[2]) for r in R.log)) if R.log else ((), (), ())))
        A["fh_at"] = np.searchsorted(y1, np.arange(self.end // 5 + 2) * 5).astype(np.uint32)
        A["fh_cell"], A["fh_faith"] = c1.astype(np.uint16), f1.astype(np.uint16)
        A["ft_rgb"] = self.creed_colors()
        # 民族と言語
        ids = sorted(self.tongues)
        ti = {t: i for i, t in enumerate(ids)}
        fams = {}
        for t in ids:
            fams.setdefault(int(self.tree.root[t]), []).append(t)
        fo = sorted(fams, key=lambda r: -self.speak[fams[r]].sum())
        fi = {r: i for i, r in enumerate(fo)}
        fam = np.array([fi[int(self.tree.root[t])] for t in ids])
        table("fk", ("name", "mean", "tongue", "born", "dead", "pop"), [(S(self.fname[e].text), S(self.fname[e].mean), ti[int(self.tongue[e])], F.born[e], F.dead[e], self.size[e] / 1e3) for e in range(self.nf)])
        y0, c0, d0 = (np.concatenate(v) for v in zip(*((np.full(len(r[1]), r[0]), r[1], r[2]) for r in F.log)))
        steps = self.end // 5 + 1
        A["fc_at"] = np.searchsorted(y0, np.arange(steps + 1) * 5).astype(np.uint32)
        A["fc_cell"], A["fc_folk"] = c0.astype(np.uint16), d0.astype(np.uint16)
        A["fk_rgb"], A["fm_rgb"] = self.colors(y0, c0, d0, fam[[ti[int(t)] for t in self.tongue]], len(fo))
        tongues = [dict(name=x.name, family=int(f), kind=x.kind, seat=x.seat, up=ti.get(int(self.tree.par[t]), -1), age=round(float(self.tree.age[t])), speakers=round(float(self.speak[t])),
                        words=" ".join(f"{c}={kana_of(x, c)}" for c in "山川海水日人" if c in x.words)) for t, x, f in ((t, self.tongues[t], f) for t, f in zip(ids, fam))]
        meta = dict(start=st.start, end=self.end, tongues=tongues, families=[(self.family.get(r) or self.tongues[max(fams[r], key=lambda t: self.speak[t])].name[:-1]) + "語族" for r in fo],
                    says=list(self.say.values()), seats=1, people=nouns.PEOPLE if self.plain else "人", kinds=SAYS, forms=[SUFFIX[i] for i in range(len(FORMS))], titles=[TITLE[i] for i in range(len(FORMS))], queens=[QUEEN.get(i, TITLE[i]) for i in range(len(FORMS))],
                    roles=ROLE, leaves=OUT, modes=MODE, battles=TYPE, skies=SKY, lands=LAND, goods=RES, stance=STANCE, goals=CB, pacts=PACT, creeds=CREED, hows=HOW, exits=EXIT, strings=len(S.all))
        A["text"] = np.frombuffer("\n".join(S.all).encode("utf8"), np.uint8)
        return meta, A

    def pack_armies(self, table, A, S, at, rgi, wri):
        """家臣、軍の動き、会戦、国境の守備。"""
        st = self.st
        P, M = st.court.people, st.armies
        rows = sorted((i for i, p in enumerate(P) if p[0] in at), key=lambda i: (at[P[i][0]], P[i][2], i))
        rti = {i: q for q, i in enumerate(rows)}
        who = lambda i: rti.get(i, -1)
        table("rt", ("state", "role", "from", "to", "birth", "name", "house", "gen", "folk", "lead", "att", "def", "cun", "adm", "dip", "amb", "loy", "exit", "king", "prev", "yomi"),
              [(at[p[0]], p[1], p[2], p[3], p[4], S(self.officer(i)), S(self.oname[i][1]), p[6], p[8], *p[9:17], p[17], rgi.get(p[18], -1), who(p[19]), S(self.read(i, True))) for i, p in ((i, P[i]) for i in rows)])
        keep = [i for i, h in enumerate(M.hosts) if h[0] in wri and h[1] in at]
        hsi = {i: q for q, i in enumerate(keep)}
        table("hs", ("war", "state", "side", "from", "to"), [(wri[h[0]], at[h[1]], *h[2:5]) for h in (M.hosts[i] for i in keep)])
        tr = [r for r in M.track if r[0] in hsi]
        table("ar", ("t", "host", "cell", "men", "mode", "gen", "king"), [(t, hsi[h], c, n, k, who(g), rgi.get(q, -1)) for h, t, c, n, k, g, q in tr])      # men は10人の単位
        y, c, u = (np.concatenate([np.zeros(0, np.int64), *v]) for v in (zip(*((np.full(len(r[1]), r[0]), r[1], r[2]) for r in st.held_log)) if st.held_log else ((), (), ())))
        A["oc_at"] = np.searchsorted(y, np.arange(self.end + 1) * 12).astype(np.uint32)                                     # 占領: 1年ごとの始まりの行。oc_t は始まりからの月
        A["oc_t"], A["oc_cell"], A["oc_state"] = y.astype(np.int32), c.astype(np.uint16), np.array([at.get(int(v), 0) for v in u], np.uint16)
        boss = lambda g: who(g) if g >= 0 else -2 - rgi[-2 - g] if g <= -2 and -2 - g in rgi else -1
        self.bti, rows = {}, []
        for i, b in enumerate(M.battles):
            if b["war"] in wri and b["a"] in at and b["b"] in at:
                self.bti[i] = len(rows)
                s = [v for q in (b["steps"] + [(-1, -1)] * 8)[:8] for v in q]
                rows.append((wri[b["war"]], b["t"], b["cell"], S(self.bname[i]), b["kind"], b["sky"], b["land"], at[b["a"]], at[b["b"]], b["na"], b["nb"], b["la"], b["lb"], boss(b["ga"]), boss(b["gb"]), rgi.get(b["ka"], -1), rgi.get(b["kb"], -1), b["win"], b["da"], b["db"],
                             at.get(b["turn"], 0), b["ca"], b["cb"], b["oa"], b["ob"], int(b["calm"]), *s))
        table("bt", ("war", "t", "cell", "name", "kind", "sky", "land", "a", "b", "na", "nb", "la", "lb", "ga", "gb", "ka", "kb", "win", "da", "db", "turn", "ca", "cb", "oa", "ob", "calm", *(f"{x}{i}" for i in range(8) for x in "pq")), rows)
        A["gd_at"] = np.cumsum([0] + [len(c) for _, c, _ in M.guards]).astype(np.uint32)                                 # 10年ごと
        A["gd_cell"], A["gd_men"] = (np.concatenate([np.zeros(0, np.uint16)] + [g[k] for g in M.guards]).astype(np.uint16) for k in (1, 2))

    def pack_unions(self, table, A, S, at):
        """国の中の州と、教皇の座。"""
        st, U = self.st, self.st.unions
        keep = [i for i, r in enumerate(U.units) if r[0] in at]
        uni = np.zeros(len(U.units) + 1, np.int64)                               # 州の番号 → 表の行 + 1。最後は「州でない」
        uni[keep] = np.arange(len(keep)) + 1
        name = lambda r: self.name_at(r[1], r[2]).text if r[1] in self.sname else self.town_at(st.back[r[4]], r[2]).text
        table("un", ("state", "was", "from", "to", "cell", "law", "parl", "army", "name"), [(at[r[0]], at.get(r[1], 0), *r[2:8], S(name(r))) for r in (U.units[i] for i in keep)])
        z = np.zeros(0, np.int64)
        y, c, u = (np.concatenate([z, *v]) for v in (zip(*((np.full(len(r[1]), r[0]), r[1], r[2]) for r in U.log)) if U.log else ((), (), ())))
        A["ul_at"] = np.searchsorted(y, np.arange(self.end // 10 + 2) * 10).astype(np.uint32)                                # 10年ごと
        A["ul_cell"], A["ul_unit"] = c.astype(np.uint16), uni[u.astype(np.int64)].astype(np.uint16)
        A["ft_pope"] = np.array([S(x) for x in self.pope], np.int32)
        table("ps", ("faith", "from", "to", "cell", "kind"), st.church.log)

    def pack_past(self, A):
        """50年ごとの、マスの人口。最後の年との比を、16段で2倍になる数（128が同じ、0は人がいない）にする。"""
        st = self.st
        N = np.array(st.pop_log)
        r = N / np.maximum(st.eco.N, 1e-3)
        A["pn_cell"] = st.cell.astype(np.uint16)
        A["pn_rate"] = np.where(N < 1, 0, np.clip(np.round(128 + 16 * np.log2(np.maximum(r, 1e-6))), 1, 255)).astype(np.uint8).ravel()

    def pack_places(self, A):
        """マスごとの、月の気温（0.1℃）と雨（mm）、海岸までの距離（km）、近くで採れるもの、おもな収穫の月。海のマスは0。"""
        from scipy.spatial import cKDTree
        st = self.st
        m, c, se = st.L.m, st.cell, st.season
        n = m.n
        t, p = np.zeros((n, 12), np.int16), np.zeros((n, 12), np.uint16)
        t[c], p[c] = np.round(se.T.T * 10), np.round(np.clip(se.P.T, 0, None) * 30.4)
        far, sea = np.zeros(n, np.uint16), np.flatnonzero(~np.asarray(st.L.land, bool))
        if len(sea):
            d = cKDTree(m.pos_np[sea]).query(m.pos_np[c])[0]
            far[c] = np.round(np.maximum(2 * np.arcsin(np.clip(d / 2, 0, 1)) * R_KM - 0.5 * np.sqrt(st.area.mean()), 0))
        res, reap = np.zeros(n, np.uint8), np.zeros(n, np.uint8)
        res[c] = (st.eco.res > 0).astype(np.uint8) @ (1 << np.arange(st.eco.res.shape[1])).astype(np.uint8)
        reap[c] = se.reap + 1
        A.update(pl_temp=t.ravel(), pl_rain=p.ravel(), pl_sea=far, pl_res=res, pl_reap=reap)

    def creed_colors(self):
        """宗教の色。起こった順に色あいを離し、分派はもとの教えに近い色にする。"""
        from .realms import oklab
        R = self.st.faith
        out, kids, roots = np.zeros((R.count, 3), np.uint8), {}, 0
        out[0] = (150, 146, 138)
        for k in range(1, R.count):
            r = int(R.root[k])
            if r == k:
                h, L = 0.5 + 2.39996 * roots, 0.66
                roots += 1
                kids[k] = [h, 0]
            else:
                kids[r][1] += 1
                i = kids[r][1]
                h, L = kids[r][0] + 0.22 * (i + 1) // 2 * (-1) ** i, (0.52, 0.78, 0.60, 0.72)[i % 4]
            out[k] = np.round(oklab(L, 0.125, h)[0] * 255)
        return out

    def colors(self, y, c, d, fam, nf):
        """民族の色。語族ごとに色あいを決め、となり合う民族は明るさを変える。戻り値: 民族の色、語族の色。"""
        from .realms import colors, oklab
        st = self.st
        now, touch, ftouch = np.full(st.K, -1), {}, {}
        area = np.zeros(self.nf)
        i, j = np.nonzero(st.nb >= 0)
        q = st.nb[i, j]
        k = st.back[c]
        p = 0
        for t in range(0, self.end + 200, 200):
            e = np.searchsorted(y, t, "right")
            now[k[p:e]] = d[p:e]                                              # y の順に並んでいるので、後の値が残る
            p = e
            area += np.bincount(now, minlength=self.nf)
            a, b = now[i], now[q]
            for s, tt, same in ((np.unique(a[a != b] * 65536 + b[a != b]), touch, None), (None, ftouch, 1)):
                if same:
                    fa, fb = fam[a], fam[b]
                    s = np.unique(fa[fa != fb] * 65536 + fb[fa != fb])
                for v in s.tolist():
                    tt.setdefault(v // 65536, set()).add(v % 65536)
        fa = np.bincount(fam, area, nf)
        base = colors({a: list(b) for a, b in ftouch.items()}, fa)
        # 語族の色あいから、民族ごとの色をずらす
        v = base / 255.0
        v = np.where(v < 0.04045, v / 12.92, ((v + 0.055) / 1.055) ** 2.4)
        m = np.cbrt(v @ np.array([[0.4122214708, 0.5363325363, 0.0514459929], [0.2119034982, 0.6806995451, 0.1073969566], [0.0883024619, 0.2817188376, 0.6299787005]]).T)
        hue = np.arctan2(m @ [0.0259040371, 0.4505937099, -0.4766845491], m @ [1.9779984951, -2.4285922050, 0.4505937099])
        dh, L = (v.ravel() for v in np.meshgrid(np.radians([-14, 0, 14]), [0.52, 0.62, 0.72, 0.82], indexing="ij"))
        out, pick = np.zeros((self.nf, 3), np.uint8), np.full(self.nf, -1)
        d2 = np.hypot((L[:, None] - L[None]) * 1.0, 0.13 * (dh[:, None] - dh[None]))
        for e in np.argsort(-area, kind="stable"):
            near = [pick[o] for o in touch.get(int(e), ()) if pick[o] >= 0 and fam[o] == fam[e]]
            s = d2[near].min(0) if near else np.full(len(L), 0.3)
            pick[e] = b = int((s - 0.02 * ((np.arange(len(L)) * 7 + e) % 12) / 12).argmax())
            out[e] = np.round(oklab(L[b], 0.115, hue[fam[e]] + dh[b])[0] * 255)
        return out, base


def kana_of(x, c):
    from .language import kana
    return kana(x.words[c])
