"""惑星の言語に、地球の実在の言語を割り当てる。

  1. 惑星の語族に、地球の語族を割り当てる。日本・シナ・チベット・朝鮮・ドラヴィダは、必ず人の多い語族の中に入れる
  2. 語族の中では、分かれた古さが合うように、実在の言語の席を決める
  3. 席のない言語は、一番近い席の言語から、規則的な音の変化で作る（分かれて間もなければ「東タミル語」、古ければ自分たちの言葉で付けた名）
  4. 地球の語族が足りない小さな語族は、架空の言語にする

単語は native/data/words.json（公開の語彙データから作ったもの。出典は tools/make_words.py）と、native/data/hand.txt（手書き）。
都市や国の名の語尾と人名は native/data/names.txt（手書き。記憶で書いたもので、資料とは照らし合わせていない）。
"""
from __future__ import annotations

import json
import re
from functools import lru_cache
from pathlib import Path

import numpy as np
from scipy.optimize import linear_sum_assignment

from .language import RULES, Lang, apply_all, kana

DATA = Path(__file__).parents[1] / "native/data"
MUST = ("日本", "シナ・チベット", "朝鮮", "ドラヴィダ")                      # 必ず出す語族
KNOWN = MUST + ("印欧", "アフロ・アジア", "テュルク", "オーストロネシア", "ニジェール・コンゴ", "タイ・カダイ", "オーストロアジア", "モンゴル", "ウラル", "マヤ", "ケチュア", "ツングース")     # 話し手の多い語族は、ここでも大きくなりやすくする
AGE = {"日本": 2200, "朝鮮": 1500, "シナ・チベット": 7200, "ドラヴィダ": 4500, "印欧": 6500, "アフロ・アジア": 9000, "オーストロネシア": 5200, "ニジェール・コンゴ": 7500, "テュルク": 2100,
       "ウラル": 4500, "タイ・カダイ": 3500, "オーストロアジア": 6000, "モンゴル": 900, "ツングース": 2000, "マヤ": 4000, "ユト・アステカ": 5000, "北東コーカサス": 6000}
# 飾る語の順: (形容詞が前, 名詞が前)。書いていない言語は、どちらも前
AFTER = {k: v for v, ks in {
    (0, 0): "ラテン語 イタリア語 フランス語 スペイン語 ポルトガル語 カタルーニャ語 ルーマニア語 アイルランド語 ウェールズ語 ブルトン語 アルバニア語 アラビア語 ヘブライ語 ハウサ語 ベルベル語 スワヒリ語 ズールー語 ヨルバ語 "
            "タイ語 シャン語 チワン語 スイ語 ベトナム語 クメール語 ワ語 チュウォン語 インドネシア語 ジャワ語 マダガスカル語 ハワイ語 マオリ語 トンガ語 ラパヌイ語 ロトゥマ語 タキア語 グアラニー語 モン語 ペルシア語 クルド語 イラクゥ語 シュメール語 エラム語",
    (0, 1): "チベット語 ビルマ語 マナン語 バスク語 ナバホ語 ツォツィル語 ケクチ語 アヴァル語 ラク語 アブハズ語 アディゲ語 ヌビア語 カヌリ語"}.items() for k in ks.split()}
ISOLATING = {"中国語", "広東語", "ベトナム語", "タイ語", "シャン語", "ビルマ語", "モン語"}             # 1音節の語が多い言語
ADJ = dict(大="大きな", 新="新しい", 古="古い", 黒="黒い", 白="白い", 赤="赤い", 青="青い", 聖="聖なる", 高="高い", 低="低い", 長="長い", 深="深い", 平="平らな", 狭="狭い", 甘="甘い", 苦="苦い",
           遠="遠い", 静="静かな", 良="良い", 強="強い")
NOUN = dict(日="太陽", 民="人々", 天="空", 三="三つ", 七="七つ", 砂="砂地", 炎="炎", 都="町", 麦="麦")


def gloss(c):
    """概念の、日本語での言い方。"""
    return NOUN.get(c, c)


def of(c):
    """飾る語としての言い方。大 → 大きな、狼 → 狼の"""
    return ADJ.get(c) or gloss(c) + "の"


class Style:
    """都市や国の名の語尾と、人名。"""

    def __init__(self, city=(), land=(), men=(), women=(), pre=(), post=(), sur=(), given=()):
        self.city, self.land, self.men, self.women, self.pre, self.post, self.sur, self.given = city, land, men, women, pre, post, sur, given


@lru_cache(1)
def load():
    """実在の言語: 名前 → dict(family, branch, words, kanji)、名前 → Style"""
    langs = {k: dict(family=v["family"], branch=[b for b in v["branch"].split("/") if b], words=dict(v["words"]), kanji={}) for k, v in json.loads((DATA / "words.json").read_text(encoding="utf8")).items() if v["words"]}
    cur = None
    for line in (DATA / "hand.txt").read_text(encoding="utf8").splitlines():
        if line.startswith("["):
            n, fam, br, *how = line.strip("[]").split("|") + [""]
            cur = langs[n] = dict(family=fam, branch=[b for b in br.split("/") if b], words={}, kanji={})
            han = "漢字" in how[0]
        elif line and not line.startswith("#"):
            for t in line.split():
                c, w = t.split("=")
                k, _, r = w.rpartition(":")
                cur["words"][c] = r
                if han:
                    cur["kanji"][c] = k or c
    styles, k = {}, None
    for line in (DATA / "names.txt").read_text(encoding="utf8").splitlines():
        if line.startswith("["):
            k = line.strip("[]")
            styles[k] = Style()
        elif "=" in line and not line.startswith("#"):
            key, v = line.split("=", 1)
            s = styles[k]
            if key in ("都", "国"):
                out = []
                for t in v.split():
                    h, _, r = t.rpartition(":")
                    out.append((r.strip("-"), h, r.endswith("-") and r != "-"))
                setattr(s, "city" if key == "都" else "land", tuple(x for x in out if x[0]))
            elif key == "男":
                part, now = {"": []}, ""
                for t in v.split():
                    m = re.match(r"(前|後|姓|名):(.*)", t)
                    if m:
                        now, t = m.groups()
                        part[now] = []
                    part[now].append(t)
                s.men, s.pre, s.post, s.sur, s.given = (tuple(part.get(x, ())) for x in ("", "前", "後", "姓", "名"))
            elif key == "女":
                s.women = tuple(v.split())
    return langs, styles


class Tongue:
    """惑星の言語1つ。"""

    def __init__(self, id, name, family, words, kanji, order, style, seat="", kind="実在", rules=()):
        self.id, self.name, self.family, self.words, self.kanji, self.order, self.style = id, name, family, words, kanji, order, style
        self.seat, self.kind, self.rules = seat, kind, list(rules)                # もとにした実在の言語、実在・派生・架空
        self.sounds = None

    def pick(self, rng, cs):
        """概念の一覧から、単語のあるものを1つ選ぶ。"""
        cs = [c for c in cs if c in self.words]
        return cs[rng.integers(len(cs))] if cs else list(self.words)[rng.integers(len(self.words))]


def change(rng, words, dt, order, avoid=()):
    """音の変化を dt 年ぶん掛ける。戻り値: 新しい単語、使った規則。"""
    n = int(min(rng.poisson(1.0 * dt / 1000), 12))
    ks = rng.choice(len(RULES), n, replace=False) if n else []
    w = {c: v.replace("'", "") if n else v for c, v in words.items()}
    for k in ks:
        w = dict(zip(w, apply_all(RULES[k][1], w.values())))
    return w, [RULES[k][0] for k in ks]


class Tree:
    """言語の系統樹。par: 親、age: 分かれた年代（年前）。"""

    def __init__(self, par, age):
        self.par, self.age = np.asarray(par), np.asarray(age, float)
        self.root = np.arange(len(self.par))
        for _ in range(80):
            q = np.where(self.par[self.root] >= 0, self.par[self.root], self.root)
            if (q == self.root).all():
                break
            self.root = q

    def line(self, k):
        """k から根までの (節, そこへ入った年代)。"""
        out, t = [], 0.0
        while k >= 0:
            out.append((int(k), t))
            t = max(t, self.age[k])
            k = self.par[k]
        return out

    def split(self, a, b):
        """a と b が分かれた年代（年前）。別の語族なら無限大。親から子が分かれた後も、親は続く。"""
        A = dict(self.line(a))
        for k, t in self.line(b):
            if k in A:
                return max(t, A[k])
        return np.inf


def assign(par, age, folk_tongue, folk_pop, pos, seed):
    """言語の節 → Tongue。

    folk_tongue, folk_pop: 民族ごとの言語と、最後の人口（消えた民族は0）。pos: 節 → 話される場所の中心（単位ベクトル。方角の名に使う）。
    """
    T = Tree(par, age)
    langs, styles = load()
    n = len(T.par)
    pop = np.bincount(folk_tongue, folk_pop, n)
    used = np.unique(folk_tongue)
    rng = np.random.default_rng([seed, 11])
    fams = {}
    for k in used:
        fams.setdefault(int(T.root[k]), []).append(int(k))
    roots = sorted(fams, key=lambda r: (-pop[fams[r]].sum(), r))
    earth = {}
    for name, d in langs.items():
        earth.setdefault(d["family"], []).append(name)
    ef = sorted(earth, key=lambda f: (-len(earth[f]), f))
    # 語族どうしの組: 言語の数と古さが近いほど良い。必ず出す語族は、上位12の中
    cost = np.zeros((len(roots), len(ef)))
    for i, r in enumerate(roots):
        live = sum(pop[k] > 0 for k in fams[r])
        for j, f in enumerate(ef):
            cost[i, j] = abs(np.log2(1 + live / 4) - np.log2(1 + len(earth[f]))) + 0.5 * abs(np.log2(max(T.age[r], 500) / AGE.get(f, 5000)))
            if f in MUST and i >= 12:
                cost[i, j] += 100
            if f not in MUST and i >= len(ef):
                cost[i, j] += 5                                              # 小さい語族より、大きい語族を先に
            cost[i, j] -= 3 * (f in MUST) + (2.2 - 0.02 * KNOWN.index(f)) * max(1 - i / 24, 0) * (f in KNOWN) if f in KNOWN else 0
    cost += rng.gumbel(0, 0.35, cost.shape)
    a, b = linear_sum_assignment(cost)
    fam_of = {roots[i]: ef[j] for i, j in zip(a, b)}
    out = {}
    taken = set(langs)
    for i, r in enumerate(roots):
        g = np.random.default_rng([seed, 12, r])
        ks = sorted(fams[r], key=lambda k: (-pop[k], k))
        if r not in fam_of:
            fiction(T, r, ks, out, g, taken, pop)
            continue
        f = fam_of[r]
        names = earth[f]
        seat = seats(T, ks[:len(names)], names, langs, g, pop)
        st = {k: langs[v] for k, v in seat.items()}
        for k, v in seat.items():
            d = langs[v]
            out[k] = Tongue(k, v, f, d["words"], d["kanji"], AFTER.get(v, (1, 1)), style_of(v, d, langs, styles), v)
        for k in ks:
            if k in seat:
                continue
            near = min(seat, key=lambda q: (T.split(k, q), q))
            t = T.split(k, near)
            o = out[near]
            h = np.random.default_rng([seed, 13, k])
            w, rules = change(h, o.words, 2 * t if pop[k] > 0 else t, o.order)
            s = o.style
            tail = lambda v: tuple((x, kj, p) for x, (_, kj, p) in zip(re_apply(rules, [q[0] for q in v]), v))
            soft = Style(tail(s.city), tail(s.land), s.men, s.women, s.pre, s.post, s.sur, s.given)
            x = Tongue(k, "", f, w, o.kanji, o.order, soft, o.seat, "派生", rules)
            up = any(q == k for q, _ in T.line(near))
            if up or t < 1400:
                for p in (["古代"] if up and pop[k] <= 0 else []) + direct(pos, k, near):
                    if p + langs_base(o) not in taken:
                        x.name = p + langs_base(o)
                        break
            if not x.name:
                x.name = own_name(x, h, taken) + "語"
            taken.add(x.name)
            out[k] = x
    return T, out, fam_of


def re_apply(rules, ws):
    for name, sub in RULES:
        if name in rules and ws:
            ws = apply_all(sub, ws)
    return ws


def langs_base(o):
    return o.seat or o.name


def direct(pos, k, near):
    """もとの言語から見た方角。近い順に3つ。"""
    if k not in pos or near not in pos:
        return []
    p, q = pos[near], pos[k]
    e = np.array([-p[1], p[0], 0.0])
    e /= np.linalg.norm(e) + 1e-9
    d = q - p
    a = np.degrees(np.arctan2(d @ np.cross(p, e), d @ e))
    way = {"東": 0, "北東": 45, "北": 90, "北西": 135, "西": 180, "南西": -135, "南": -90, "南東": -45}
    return sorted(way, key=lambda w: abs((way[w] - a + 180) % 360 - 180) + 12 * (len(w) > 1))[:3]


def style_of(v, d, langs, styles):
    """名の付け方。書いていない言語は、同じ語族の一番近い言語から人名だけを借りる。"""
    if v in styles:
        return styles[v]
    best, s = 0, None
    for k, x in styles.items():
        if k in langs and langs[k]["family"] == d["family"]:
            n = 1 + sum(a == b for a, b in zip(langs[k]["branch"], d["branch"]))
            if n > best:
                best, s = n, x
    return Style(men=s.men, women=s.women) if s and best >= 2 else Style()


def seats(T, ks, names, langs, g, pop):
    """語族の中の席決め: 惑星の言語どうしの分かれた古さと、地球の枝分かれの深さが合うように入れ替える。"""
    n = len(ks)
    if n == 0:
        return {}
    D = np.array([[0 if a == b else T.split(a, b) for b in ks] for a in ks])
    D = D / max(D.max(), 1)
    br = [langs[v]["branch"] for v in names]

    def far(a, b):
        same = 0
        for x, y in zip(a, b):
            if x != y:
                break
            same += 1
        return (1.0, 0.55, 0.3)[min(same, 2)]
    E = np.array([[0 if i == j else far(a, b) for j, b in enumerate(br)] for i, a in enumerate(br)])
    # はじめの席: 手書きの主な言語を、人の多い所へ
    big = [i for i, v in enumerate(names) if v in ("日本語", "中国語", "韓国語", "タミル語", "チベット語", "テルグ語", "ヒンディー語", "英語", "ロシア語", "アラビア語", "スワヒリ語", "インドネシア語", "トルコ語")]
    rest = g.permutation([i for i in range(len(names)) if i not in big]).tolist()
    p = np.array(big + rest)
    if len(big) > 1:
        p[:len(big)] = g.permutation(big)
    m = len(names)
    cost = lambda q: np.abs(D - E[np.ix_(q[:n], q[:n])]).sum()
    c = cost(p)
    for _ in range(60 * m if m > 2 else 0):
        i, j = int(g.integers(n)), int(g.integers(m))
        if i == j or (j >= n and p[i] in big):                              # 主な言語は、席を失わない
            continue
        q = p.copy()
        q[i], q[j] = q[j], q[i]
        d = cost(q)
        if d <= c:
            p, c = q, d
    return {k: names[p[i]] for i, k in enumerate(ks)}


def own_name(x, g, taken):
    """自分たちの言葉で付けた、言語の名。"""
    for _ in range(40):
        a = x.pick(g, "民 日 山 川 海 狼 鷲 馬 星 石 風 森 神 熊 鹿 火 月 平 高 人 良".split())
        w = x.words[a].replace("'", "")
        if len(w) < 5 or g.random() < 0.3:
            w = w + x.words[x.pick(g, ("人", "民"))].replace("'", "")
        nm = kana(w[:9] if re.search(r"[aeiou]$", w[:9]) else w[:10])
        if 2 <= len(nm) <= 6 and nm[0] not in "ンッー" and nm + "語" not in taken:
            return nm
    return nm.lstrip("ンッー")[:6] or "ナ"


def fiction(T, r, ks, out, g, taken, pop):
    """地球の語族が足りない小さな語族: 音の体系から作る。"""
    obj = {}

    def build(k):
        if k not in obj:
            p = T.par[k]
            obj[k] = Lang.proto(g, max(T.age[k], 1)) if p < 0 else build(int(p)).daughter(g, T.age[k])
        return obj[k]
    fam = None
    for k in ks:
        L = build(k)
        L.age = max(T.age[k], 1)
        w = L.modern(g).words
        o = L.order
        x = Tongue(k, "", "", w, {}, (o, o), Style(), "", "架空")
        x.name = own_name(x, g, taken) + "語"
        taken.add(x.name)
        fam = fam or x.name[:-1]
        x.family = fam
        out[k] = x
