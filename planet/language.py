"""言語の音と単語。祖語の音の体系を作り、規則的な音の変化で娘の言語に枝分かれさせる。

  ・語族ごとに、子音・母音・音節の形を決めて、基礎の単語を作る
  ・枝分かれのたびに、規則的な音変化（全単語にいっせいにかかる）と、単語の入れ替わりが起こる
    入れ替わりは1000年で14%（Swadesh の値）
  ・地名と国名は、その土地の言語の単語を組み合わせて作る。だから近い言語どうしの地名は似る
"""
from __future__ import annotations

import re

import numpy as np

CONCEPTS = ("山 川 海 国 都 砦 野 森 砂 氷 湖 島 岸 谷 大 新 古 黒 白 赤 青 日 月 星 神 王 民 水 石 風 北 南 東 西 金 塩 馬 狼 鷲 熊 魚 木 麦 橋 門 "
            "聖 高 低 長 深 火 雪 沼 平 母 父 狭 甘 苦 遠 静 炎 鉄 銀 花 草 鹿 蛇 霧 雷").split()
VOWELS = "aeiou"
CONS_COMMON = ["p", "t", "k", "m", "n", "s", "r", "l", "h", "y", "w", "b", "d", "g"]
CONS_RARE = ["f", "v", "z", "sh", "ch", "j", "ts", "ny", "kh", "th", "zh"]
_C = "(?:sh|ch|zh|ts|ny|kh|th|[ptkmnsrlhywbdgfvzj])"
_V = "[aeiou]"

# 規則的な音変化（名前, 置き換えの組）
RULES = [
    ("語頭と母音間の p が f に", [(rf"(^|{_V})p(?={_V})", r"\1f")]),
    ("母音間の無声音が有声に", [(rf"(?<={_V})p(?={_V})", "b"), (rf"(?<={_V})t(?={_V})", "d"), (rf"(?<={_V})k(?={_V})", "g")]),
    ("k が前舌母音の前で ch に", [(r"k(?=[ie])", "ch")]),
    ("t が i の前で ts に", [(r"t(?=i)", "ts")]),
    ("s が i の前で sh に", [(r"s(?=i)", "sh")]),
    ("母音間の b が v に", [(rf"(?<={_V})b(?={_V})", "v")]),
    ("語頭の s が h に", [(rf"^s(?={_V})", "h")]),
    ("h が消える", [(r"(?<![skctz])h", "")]),
    ("k が母音間で h に", [(rf"(?<={_V})k(?={_V})", "h")]),
    ("g が母音間で消える", [(rf"(?<={_V})g(?={_V})", "")]),
    ("語末の母音が落ちる", [(rf"(?<={_V})([nrlskmt]){_V}$", r"\1")]),
    ("語末に a がつく", [(r"([ptkbdgszfvj]|sh|ch|th|kh|ts)$", r"\1a")]),
    ("e が i に、o が u に上がる", [("e", "i"), ("o", "u")]),
    ("a が o に", [(r"a(?=[mnlr])", "o")]),
    ("a が e に", [(rf"a(?={_C}i)", "e")]),
    ("ai が e に、au が o に", [("ai", "e"), ("au", "o")]),
    ("i が割れて ai に", [(rf"^({_C}?)i(?={_C})", r"\1ai")]),
    ("u が割れて au に", [(rf"^({_C}?)u(?={_C})", r"\1au")]),
    ("l が r に", [("l", "r")]),
    ("r が l に", [("r", "l")]),
    ("w が v に", [("w", "v")]),
    ("y が j に", [(r"(?<!n)y", "j")]),
    ("d が z に", [(rf"(?<={_V})d(?={_V})", "z")]),
    ("d が r に", [(rf"(?<={_V})d(?={_V})", "r")]),
    ("語末の t が消える", [(r"t$", "")]),
    ("語末の無声化", [(r"b$", "p"), (r"d$", "t"), (r"g$", "k"), (r"z$", "s")]),
    ("kh が h に", [("kh", "h")]),
    ("k が kh に", [(r"^k(?!h)", "kh")]),
    ("th が s に", [("th", "s")]),
    ("ch が sh に", [("ch", "sh")]),
    ("n が子音の前で同化", [(r"n(?=[pb])", "m")]),
    ("m が語末で n に", [(r"m$", "n")]),
    ("第2母音が落ちる", [(rf"^({_C}?{_V}[rlns]){_V}(?={_C}{_V})", r"\1")]),
]

_ROW = {"": "アエイオウ", "k": "カケキコク", "g": "ガゲギゴグ", "s": "サセシソス", "z": "ザゼジゾズ", "t": "タテ*ト*", "d": "ダデ*ド*",
        "n": "ナネニノヌ", "h": "ハヘヒホフ", "b": "バベビボブ", "p": "パペピポプ", "m": "マメミモム", "r": "ラレリロル", "l": "ラレリロル"}
_SP = {"ti": "ティ", "tu": "トゥ", "di": "ディ", "du": "ドゥ", "ya": "ヤ", "ye": "イェ", "yi": "イ", "yo": "ヨ", "yu": "ユ",
       "wa": "ワ", "we": "ウェ", "wi": "ウィ", "wo": "ウォ", "wu": "ウ"}
_SMALL = dict(zip("aeiou", "ァェィォゥ"))
_YOON = {"sh": "シ", "ch": "チ", "j": "ジ", "zh": "ジ", "ny": "ニ", "ky": "キ", "gy": "ギ", "hy": "ヒ", "by": "ビ", "py": "ピ", "my": "ミ", "ry": "リ", "ly": "リ",
         "ty": "チ", "dy": "ジ", "sy": "シ", "zy": "ジ", "vy": "ヴィ", "fy": "フィ"}
_K = rf"(?:'|ng(?![aeiou])|[kghbpmrltdszvf]y(?=[aeiou])|{_C}|{_V})"              # カタカナにする時の、音の切り方。' は、同じ母音をのばさない印
_LONE = {"n": "ン", "t": "ト", "d": "ド", "m": "ム", "sh": "シュ", "ch": "チ", "j": "ジ", "zh": "ジュ", "ny": "ニ", "ts": "ツ", "th": "ス",
         "kh": "フ", "y": "イ", "w": "ウ", "f": "フ", "v": "ヴ", "h": "フ"}


def kana(w: str) -> str:
    """ローマ字の単語をカタカナにする。"""
    out, i = "", 0
    t = re.findall(_K, w.lower())
    while i < len(t):
        c = t[i]
        v = t[i + 1] if i + 1 < len(t) else ""
        if c in ("'", "ng"):
            out += "ン" * (c == "ng")
            i += 1
            continue
        if c in VOWELS:
            out += "ー" if out and i and t[i - 1] == c else _ROW[""][VOWELS.index(c)]
            i += 1
            continue
        if v and v in VOWELS:
            k = VOWELS.index(v)
            if c + v in _SP:
                out += _SP[c + v]
            elif c in _YOON:
                out += _YOON[c] + {"a": "ャ", "e": "エ" if c in ("by", "py", "my", "vy", "fy") else "ェ", "i": "", "o": "ョ", "u": "ュ"}[v]
            elif c in ("f", "kh"):
                out += "フ" + ("" if v == "u" else _SMALL[v]) if c == "f" else _ROW["h"][k]
            elif c == "v":
                out += "ヴ" + ("" if v == "u" else _SMALL[v])
            elif c == "ts":
                out += "ツ" + ("" if v == "u" else _SMALL[v])
            elif c == "th":
                out += _ROW["s"][k]
            else:
                out += _ROW[c][k]
            i += 2
            continue
        if c == "m" and v in ("p", "b", "m"):
            out += "ン"
        elif v == c and c not in "nmywh" or c + v in ("tch", "tts", "ssh"):
            out += "ッ"
        else:
            out += _LONE.get(c) or _ROW[c][4]
        i += 1
    return out.replace("ンン", "ン").replace("ーー", "ー")


class Lang:
    def __init__(self, words, order, age, parent=None, rules=()):
        self.words, self.order, self.age, self.parent, self.rules = words, order, age, parent, list(rules)
        self.name = ""

    # ---- 祖語 -----------------------------------------------------------
    @staticmethod
    def proto(rng, age: float) -> "Lang":
        com = [c for c in CONS_COMMON if rng.random() < 0.85]
        rare = list(rng.choice(CONS_RARE, rng.integers(1, 5), replace=False))
        cons = com + rare
        p = np.array([rng.gamma(2.0) for _ in com] + [rng.gamma(1.0) * 0.6 for _ in rare])
        vs = "aiu" + "".join(v for v in "eo" if rng.random() < 0.75)
        pv = rng.dirichlet(np.ones(len(vs)) * 3)
        coda = [c for c in ("n", "r", "s", "l", "k", "m", "t") if rng.random() < 0.45] or ["n"]
        pc = rng.uniform(0.1, 0.45)
        long2 = rng.uniform(0.5, 0.85)
        dip = rng.uniform(0, 0.12)

        def syl(first):
            s = "" if first and rng.random() < 0.15 else str(rng.choice(cons, p=p / p.sum()))
            s += str(rng.choice(list(vs), p=pv))
            if rng.random() < dip and s[-1] == "a":
                s += str(rng.choice(["i", "u"]))
            elif rng.random() < pc:
                s += str(rng.choice(coda))
            return s

        def root():
            while True:
                n = 2 if rng.random() < long2 else 1 if rng.random() < 0.4 else 3
                w = "".join(syl(i == 0) for i in range(n))
                if 2 < len(w) < 8:
                    return w
        words = {}
        for c in CONCEPTS:
            while (w := root()) in words.values():
                pass
            words[c] = w
        g = Lang(words, order=int(rng.random() < 0.6), age=age)
        g.new_root = root
        g.suffix = {k: v for k, v in zip(("国", "都", "民"), (root()[:3], root()[:4], root()[:2]))}
        return g

    # ---- 枝分かれ -------------------------------------------------------
    def daughter(self, rng, age: float) -> "Lang":
        """age: 枝分かれした年代（何年前か）。親の年代との差だけ変化が積もる。"""
        dt = max(self.age - age, 0.0)
        return self._drift(rng, dt, age)

    def _drift(self, rng, dt, age):
        n = rng.poisson(1.6 * dt / 1000)
        rules = [RULES[i] for i in rng.choice(len(RULES), min(n, 12), replace=False)] if n else []
        words = dict(self.words)
        lost = 1 - 0.86 ** (dt / 1000)
        for c in words:
            if rng.random() < lost:
                words[c] = self.new_root()
        suf = dict(self.suffix)
        for _, sub in rules:
            words = dict(zip(words, apply_all(sub, words.values())))
            suf = dict(zip(suf, apply_all(sub, suf.values())))
        d = Lang(words, self.order if rng.random() > 0.04 * dt / 1000 else 1 - self.order, age, self, [r[0] for r in rules])
        d.new_root, d.suffix = self.new_root, suf
        return d

    def modern(self, rng) -> "Lang":
        g = self._drift(rng, self.age, 0.0)
        g.age = self.age
        g.parent = self.parent
        return g

    # ---- 名前 -----------------------------------------------------------
    def compound(self, mod: str, head: str) -> str:
        a, b = (self.words[mod], self.words[head]) if self.order else (self.words[head], self.words[mod])
        return _join(a, b)

    def endonym(self, rng):
        """言語（民族）の名前。"""
        c = str(rng.choice(["民", "日", "山", "川", "海", "母", "狼", "鷲", "馬", "星", "石", "風", "森", "神", "熊", "鹿", "火", "月"]))
        w = self.words[c]
        return _cap(_join(w, self.suffix["民"]) if len(w) < 5 else w)

    def city(self, rng, kind: str):
        mod = str(rng.choice(["大", "新", "古", "黒", "白", "赤", "青", "日", "月", "星", "神", "王", "石", "風", "北", "南", "東", "西", "金", "塩",
                              "馬", "狼", "鷲", "熊", "聖", "高", "深", "鉄", "銀", "花", "鹿", "静", "雷", "麦"]))
        head = {"港": ["岸", "海", "門"], "川": ["川", "橋", "水"], "山": ["山", "谷", "砦"], "湖": ["湖", "水"]}.get(kind, ["野", "都", "砦"])
        r = rng.random()
        if r < 0.62:
            return _cap(self.compound(mod, str(rng.choice(head))))
        if r < 0.85:
            return _cap(_join(self.words[mod], self.suffix["都"]))
        return _cap(_join(self.new_modern(rng), "" if rng.random() < .5 else self.suffix["都"]))

    def new_modern(self, rng):
        return self.words[str(rng.choice(CONCEPTS))]

    def feature(self, rng, head: str):
        """山脈や海などの名前（固有の部分だけ）。"""
        mods = {"山": "白 黒 高 雪 神 赤 鷲 雷 銀 聖 炎 大", "砂": "赤 金 火 塩 静 苦 長 大 風", "海": "青 深 大 風 静 霧 塩 甘 北 南",
                "川": "大 長 母 青 黒 甘 聖 深 金", "湖": "青 静 深 月 塩 聖 魚", "氷": "白 雪 静 北 遠 風", "森": "深 黒 古 青 霧 大 熊",
                "沼": "黒 霧 深 魚 蛇 静", "国": "大 東 西 南 北 古 日 高 遠", "島": "遠 火 鷲 花 青 静", "野": "大 風 馬 草 平 金"}
        m = str(rng.choice(mods.get(head, "大 高").split()))
        return _cap(self.words[m] if rng.random() < 0.35 and len(self.words[m]) > 3 else self.compound(m, head))

    def country(self, rng, ethnonym: str):
        r = rng.random()
        if r < 0.5:
            return _cap(_join(ethnonym.lower(), self.suffix["国"]))
        if r < 0.75:
            return _cap(self.compound(str(rng.choice("大 日 東 西 南 北 王 神 高 金 鷲 狼 星".split())), "国"))
        return ethnonym


def _apply(sub, w):
    x = w
    for a, b in sub:
        x = re.sub(a, b, x)
    x = re.sub(r"([aeiou])\1+", r"\1", x)
    x = re.sub(r"([aeiou]{2})[aeiou]+", r"\1", x)
    x = re.sub(r"yi", "i", x)
    x = re.sub(r"wu", "u", x)
    return x if len(re.findall(_V, x)) >= 1 and len(x) > 1 else w


def apply_all(sub, words):
    """_apply を、たくさんの単語にまとめて掛ける（1語ずつより十数倍速い）。"""
    x = "\n".join(words)
    for a, b in sub:
        x = re.sub(a, b, x, flags=re.M)
    x = re.sub(r"([aeiou])\1+", r"\1", x)
    x = re.sub(r"([aeiou]{2})[aeiou]+", r"\1", x)
    x = re.sub(r"yi", "i", x)
    x = re.sub(r"wu", "u", x)
    return [q if len(q) > 1 and re.search(_V, q) else w for q, w in zip(x.split("\n"), words)]


def _join(a, b):
    if len(a) + len(b) > 9:                      # 長い複合語は縮む
        a = re.match(rf"{_C}?{_V}+{_C}?(?:{_C}?{_V})?", a).group(0) if re.match(rf"{_C}?{_V}", a) else a[:5]
    w = a + b
    if a and b and a[-1] in VOWELS and b[0] in VOWELS:
        w = a[:-1] + b if len(a) > 3 else a + b[1:] if len(b) > 2 else a + "n" + b
    w = re.sub(r"(.)\1\1", r"\1\1", w)
    w = re.sub(rf"([bdgptkfvzjsh])(?=[bdgptkfvzj]{_C})", "", w)          # 子音の重なりをへらす
    return w if len(w) <= 10 else re.match(rf"(?:{_C}*{_V}+)+", w[:10]).group(0) if re.match(rf"{_C}*{_V}", w) else w[:10]


def _cap(w):
    return w[:1].upper() + w[1:]
