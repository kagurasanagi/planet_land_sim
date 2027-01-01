"""国家の出来事が、なぜ起きたか。起きた年の、国の状態の値から短い文にする。

多くの出来事は「起きる率」を国の状態から計算し、起きるかどうかを乱数で決めている。その率を大きく押し上げた条件を、効いた順に2つまで書く。
率を押し上げた条件がなければ、偶然と書く。luck は why.py と同じ（RULE 条件がそろえば必ず、CHANCE 条件と乱数、DICE 乱数）。
"""
from __future__ import annotations

import numpy as np

from .exact import dot3
from .forms import KHAN
from .mesh import R_KM
from .why import CHANCE, DICE, RULE

LAW = ["長子が継ぐ", "先代が指名する", "選挙で選ぶ", "年長の一族が継ぐ", "実力で争う", "選挙で選ぶ"]
NONE = "目立った条件はなく、偶然"
KEEP = ("leg", "unrest", "civ", "n", "foreign", "atwar", "form", "reach", "cap", "gain")


def pick(rows, least=1.15, most=2):
    """(率を何倍にしたか, 文) から、大きいものを選んでつなぐ。"""
    s = sorted((r for r in rows if r[0] >= least), key=lambda r: -r[0])[:most]
    return "、".join(t for _, t in s)


def part(x):
    return f"{x:.0%}" if x < 2 else f"{x:.0f}倍"


class Cause:
    def __init__(self, W):
        self.W, self.b, self.at = W, {}, -1                                   # at: いま数えている会戦の番号（君主の戦死の理由に使う）

    def snap(self):
        """年の初めの状態を覚える。出来事そのもので値が変わる前の、率を決めた値を使うため。"""
        W, b = self.W, self.b
        for k in KEEP:
            b[k] = getattr(W, k).copy()
        e, r = W.eco, W.rulers
        for k in ("elite", "coin", "tau", "gold", "rev", "out", "army", "x"):
            if hasattr(e, k):
                b[k] = getattr(e, k).copy()
        for k in ("son", "fell", "succ", "age", "how"):
            b[k] = getattr(r, k).copy()
        b["rift"] = W.faith.rift.copy() if np.ndim(W.faith.rift) else np.zeros(W.S)

    def legit(self, s, k=2.2, least=0.5):
        v = float(self.b["leg"][s])
        return float(np.exp(-k * (v - least))), f"正統性が低い（{v * 100:.0f}）"

    def fall(self, s):
        """君主が力ずくで倒される率（rulers.year の dep）を上げたもの。"""
        b = self.b
        return pick([self.legit(s), (1.6 * b["fell"][s], "先代も力ずくで替わっていた"), (1.25 * (not b["son"][s]), "成人した跡継ぎがいない"),
                     (float(np.exp(0.25 * (b["elite"][s] - 1))) * 1.1, "貴族が増えすぎ、地位を争う"), (1.5 * (b["civ"][s] > 0), "内乱の最中"),
                     ((0.006, 0.020, 0.032, 0.050, 0.040, 0.010)[int(b["succ"][s])] / 0.02, f"{LAW[int(b['succ'][s])]}しきたりで、争いになりやすい")])

    def why(self, kind, y, a=-1, b=-1, cell=-1, val=0, hint=""):
        """戻り値: (文, luck)。"""
        f = getattr(self, "_" + kind, None)
        if f is None or not self.b:
            return hint, CHANCE
        r = f(y, a, b, cell, val, hint)
        return r if isinstance(r, tuple) else (r, DICE if r == NONE else CHANCE)

    # ---- 君主 -----------------------------------------------------------
    def _暗殺(self, y, a, b, c, v, h):
        t = self.fall(a)
        return (t, CHANCE) if t else (NONE, DICE)

    def _王朝交代(self, y, a, b, c, v, h):
        t = self.fall(a)
        return ("臣下が位を奪った。" + t if t else "臣下が位を奪った。" + NONE), CHANCE if t else DICE

    def _革命(self, y, a, b, c, v, h):
        return f"建国から{v:.0f}年たち、古い国ほど国号ごと替わりやすい" + ("。" + t if (t := self.fall(a)) else "")

    def _戦死(self, y, a, b, c, v, h):
        return f"会戦#{self.at}で討たれた" if self.at >= 0 else "戦争中で、君主が陣中にいた"

    def _会戦(self, y, a, b, c, v, h):
        return self.W.armies.tell(int(v))

    _引き分け = _会戦

    def _断絶(self, y, a, b, c, v, h):
        return "君主に子がなく、継げる一族もいなかった"

    def _即位(self, y, a, b, c, v, h):
        return h, RULE

    _幼君 = _女王 = _即位

    def _継承法(self, y, a, b, c, v, h):
        return f"文字と法の制度が広まった（法の制度 {self.W.law[a]:.0%}）"

    def _継承戦争(self, y, a, b, c, v, h):
        r, s = self.W.rulers, self.b
        t = pick([(1.6 * (r.age[a] < 16), "跡継ぎが幼い"), (1.4 * (r.how[a] not in (1, 0)), "子以外が継いだ"), self.legit(a, 1.5),
                  ((0.04, 0.10, 0.12, 0.16, 0.30, 0.01)[int(s["succ"][a])] / 0.10, f"{LAW[int(s['succ'][a])]}しきたりで、争いになりやすい")])
        return (t, CHANCE) if t else (NONE, DICE)

    # ---- 国のかたち -------------------------------------------------------
    def _建国(self, y, a, b, c, v, h):
        return "草原の民が、攻め取った土地に建てた" if self.W.form[a] == KHAN else "町どうしの争いで勝った側が、まわりをまとめた"

    def _称帝(self, y, a, b, c, v, h):
        return f"領土が約{self.W.area[self.W.own == a].sum() / 1e4:.0f}万km²に広がり、異民族が人口の{self.W.foreign[a]:.0%}になった。3000km以内に、肩を並べる皇帝はいなかった"

    def _議会(self, y, a, b, c, v, h):
        return "貴族の力が王を上回り、法の制度が広まっていた"

    def _政体(self, y, a, b, c, v, h):
        return h

    def _共和制(self, y, a, b, c, v, h):
        return h or "港をもつ小さな国で、商人の力が強かった"

    def _遷都(self, y, a, b, c, v, h):
        return "人口の中心に近く、栄えている町を選んだ"

    def _首都陥落(self, y, a, b, c, v, h):
        return "戦争で都のまわりの軍が敗れた", RULE

    def _breakaway(self, a, b, alien):
        """離反・独立の率（nations.breakup の rate）を上げたもの。a: 新しい国、b: もとの国。"""
        W, s = self.W, self.b
        d = float(np.arccos(np.clip(dot3(W.pos[W.cap[a]], W.pos[s["cap"][b]]), -1, 1)) * R_KM * W.rough[W.cap[a]] * W.roads.cut(b, W.cap[a]))
        far = d / max(float(s["reach"][b]), 1)
        u = float(s["unrest"][b])
        return pick([(far, f"都から遠い（険しさと街道をふまえて約{round(d, -2):.0f}km。目の届くのは約{round(float(s['reach'][b]), -2):.0f}km）"), (1.5 * alien, "支配層とは別の民族の土地"), ((0.35 + 1.3 * u) / 0.7, f"国が不穏（{u * 100:.0f}）"),
                     self.legit(b, 2.0), (1.6 * (s["civ"][b] > 0), "内乱の最中"), (1.4 * (W.faith.odd[W.cap[a]] > 0.3), "国教と違う教えの土地")], most=3)

    def _離反(self, y, a, b, c, v, h):
        return h or self._breakaway(a, b, False) or (NONE, DICE)

    def _独立(self, y, a, b, c, v, h):
        if v == -2 or h:
            return h or "鎮圧の戦争がつかないまま終わり、もとの国が認めた"
        return self._breakaway(a, b, True) or (NONE, DICE)

    def _崩壊(self, y, a, b, c, v, h):
        s = self.b
        leg, u = float(s["leg"][a]), float(s["unrest"][a])
        p = [(self.W.par["collapse"] * max(0.32 - leg, 0) / 0.32, f"正統性が失われた（{leg * 100:.0f}）"), (0.010 * max(u - 0.75, 0), f"不穏が極まった（{u * 100:.0f}）"), (0.004 * (s["civ"][a] > 0), "内乱が続いた")]
        t = pick([(x / 0.0004, w) for x, w in p], 0.5, 3)
        why = self.trouble(a)
        return (t + (f"。背景は{why}" if why else ""), CHANCE) if t else (NONE, DICE)

    def _滅亡(self, y, a, b, c, v, h):
        W = self.W
        if b < 0:
            return "領土が都だけに縮み、都市国家に戻った" if W.n[a] == 1 else "町が次々に離れ、領土がなくなった"
        if W.form[b] == KHAN and W.born[b] == y:
            return "草原の民に、領土をすべて攻め取られた"
        r = max(float(W.wars.P[b]), 0.05) / max(float(W.wars.P[a]), 0.05)
        return ("戦争に負け" if self.b["atwar"][a] else "まわりの国の勢力に押され") + "、領土をすべて失った" + (f"。相手の国力は{r:.1f}倍" if r > 1.2 else "")

    def _分割相続(self, y, a, b, c, v, h):
        return "遊牧の国の、一族で領土を分けるならわし"

    def trouble(self, s):
        """不穏のもと（economy.year の goal）。"""
        b, W = self.b, self.W
        if "rev" not in b:
            return ""
        return pick([(0.35 * max(float(b["elite"][s]) - 1, 0), "貴族の増えすぎ"), (0.5 * float(W.eco.fd[s]), "兵への給料の遅れ"), (0.15 * (float(b["tau"][s]) / 0.25 - 1), "重税"),
                     (0.15 * (0.95 - float(b["coin"][s])), "貨幣の質の低下"), (0.15 * float(b["rift"][s]), "国教と民の信仰の食い違い")], 0.03)

    # ---- 戦争と外交 -------------------------------------------------------
    def _宣戦(self, y, a, b, c, v, h):
        W = self.W
        w, r = W.wars, W.rulers.eff
        ratio = max(float(w.P[a]), 0.05) / max(float(w.P[b]), 0.05)
        t = pick([(np.exp(1.1 * np.clip(np.log(ratio), -2, 2)), f"国力が相手の{ratio:.1f}倍"), (np.exp(0.8 * float(r[a, 3])), "君主の野心が強い"), (np.exp(w.gr0), "過去に領土を奪われた恨み"),
                  (np.exp(-1.5 * min(w.fr0, 0)), "もともと仲が悪い"), (1.65 * (W.hand[b] >= y - 1 or self.b["civ"][b] > 0), "相手の代替わりや内乱の隙"),
                  (np.exp(0.4 * float(W.faith.clash(W.faith.sf[a], W.faith.sf[b]))), "宗教の対立"), (2.0 * (w.stance[a] == 0), "拡張の方針")], 1.2, 3)
        return ("。".join(x for x in (h, t) if x), CHANCE) if t or h else (NONE, DICE)

    def _正当化(self, y, a, b, c, v, h):
        W = self.W
        w = W.wars
        w.gr0, w.fr0 = float(w.gr[a, b]), float(w.fr[a, b])
        return self._宣戦(y, a, b, c, v, "")

    def _断念(self, y, a, b, c, v, h):
        return h

    def _参戦(self, y, a, b, c, v, h):
        return h

    def _講和(self, y, a, b, c, v, h):
        return h

    def _併合(self, y, a, b, c, v, h):
        return h

    _鎮圧 = _内乱終結 = _朝貢 = _属国 = _離脱 = _併合

    def _合同(self, y, a, b, c, v, h):
        return h or "君主の家が絶え、婚姻でつながる国の君主が継いだ"

    _封土 = _連合王国 = _連邦 = _加盟 = _脱退 = _教皇 = _寄進 = _戴冠 = _不承認 = _破門 = _仲裁 = _聖戦の呼びかけ = _対立教皇 = _教皇の合一 = _街道 = _併合

    def _同盟(self, y, a, b, c, v, h):
        return h or "同じ国をおそれていた"

    def _連合(self, y, a, b, c, v, h):
        g = float(self.W.wars.grow[b]) if self.W.wars.grow is not None else 0
        return f"相手が急に領土を広げ（{g:+.0%}）、まわりの国の半分を超える力をもった"

    # ---- 社会 -----------------------------------------------------------
    def _飢饉(self, y, a, b, c, v, h):
        W, e = self.W, self.W.eco
        k = W.own == a
        n = np.maximum(e.N[k].sum(), 1)
        x, hv, dmg = (float((e.N[k] * v_[k]).sum() / n) for v_ in (e.x, e.harvest, e.dmg))
        s = pick([((1 - hv) / 0.06, f"凶作（収穫が平年の{hv:.0%}）"), ((x - 0.80) / 0.10, f"人口が土地の養える数の{x:.0%}に達していた"), (e.cold / 0.04, "寒い夏"), (dmg / 0.25, "戦乱で田畑が荒れていた")], 1.0, 3)
        return s or "地方ごとの不作が重なった"

    def _冷害(self, y, a, b, c, v, h):
        return f"大噴火などによる寒い夏（収穫が最大{v * 0.84:.0%}減）。平均160年に1度で、時期も強さも乱数", DICE

    def _疫病(self, y, a, b, c, v, h):
        p = self.W.eco.plague
        return f"交易の盛んな港町から広がった。{'大流行になる病で、' if p and p['big'] else ''}起きる時期と強さは乱数。人口が密で、免疫のない世代が多いほど広がる", DICE

    def _破綻(self, y, a, b, c, v, h):
        s, e = self.b, self.W.eco
        rev, r = max(float(e.rev[a]), 1), self.W.rulers.eff[a]
        t = pick([(float(e.army[a]) / rev / 0.45, f"軍事費が歳入の{part(float(e.army[a]) / rev)}"), (1 + 0.35 * float(r[5]), "宮廷のぜいたく"), (1.3 * (s["civ"][a] > 0), "内乱で税が集まらない"), (1.2 * (s["atwar"][a]), "戦争の最中"),
                  (float(e.out[a]) / rev, f"歳出が歳入の{part(float(e.out[a]) / rev)}")], 1.1, 3)
        return "赤字が4年続いた" + ("。" + t if t else ""), RULE

    def _技術(self, y, a, b, c, v, h):
        return "もとになる技術と材料がそろい、人の多い土地で生まれた。場所は乱数"

    # ---- 民族と宗教 -------------------------------------------------------
    def _侵入(self, y, a, b, c, v, h):
        return h

    _大移動 = _侵入

    def _民族分岐(self, y, a, b, c, v, h):
        return "広く散らばり、別々の国に長く分かれて住んだ"

    def _宮廷語(self, y, a, b, c, v, h):
        return f"支配層が少数で（国民の{self.W.foreign[a]:.0%}が別の民族）、土地の言葉に替わった"

    def _開教(self, y, a, b, c, v, h):
        u = float(self.W.unrest[a]) if a >= 0 else 0.3
        return "文字のある大きな町で" + (f"、世が乱れていた（不穏 {u * 100:.0f}）" if u > 0.5 else "") + "。時期と教えの中身は乱数", CHANCE

    def _分派(self, y, a, b, c, v, h):
        return "教えが広がりすぎ、発祥の地から遠い国で考えが分かれた"

    def _国教(self, y, a, b, c, v, h):
        return h
