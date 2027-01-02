"""名前づけの別の方式: 日本語の一般名詞から、民族・国・町・地形・君主・宗教の名を作る（初期設定の naming = 1）。

表は data/nouns.txt（手書き）と data/japan.txt（日本の旧国名・都道府県名・市区町村名。大分類の1つ「日本の地名」になる）。語族に大分類（食べ物、日用品、…）、言語に小分類（和食、文房具、…）を割り当てる。
君主の名は、国の名とは別の大分類から選ぶ。歯ブラシ帝国で、コロッケが即位する。
名前は歴史の計算の後で付けるので、どちらの方式でも、同じ惑星の同じ歴史になる。
"""
from __future__ import annotations

from functools import lru_cache
from pathlib import Path

import numpy as np

from .names import AVOID as REAL, FAMOUS, Name, Namer
from .tongues import Style, Tongue

PLACE = "日本の地名"                                                           # この大分類は、君主の名には使わない
PEOPLE = "民族"                                                               # 民族の名の後ろに付ける語（ふつうの方式では「人」）
TOWN = {"港": "港:みなと 浜:はま 浦:うら 岬:みさき 津:つ", "川": "橋:ばし 川原:がわら 瀬:せ 渡し:わたし", "山": "峠:とうげ 坂:ざか 谷:だに 山:やま", "野": "原:はら 野:の 台:だい ヶ丘:がおか"}
ANY = "町:まち 村:むら 城:じょう 市場:いちば 本町:ほんまち 宿:じゅく".split()
GROWN = ("", "京:きょう", "城:じょう", "府:ふ")                                   # 都になった町は、「村」「町」などの代わりにこれを付ける（前のものほど優先）
SIDE = "北:きた 南:みなみ 東:ひがし 西:にし 上:かみ 下:しも 大:おお 小:こ".split()
LOOK = "赤い:あかい 青い:あおい 白い:しろい 黒い:くろい 黄色い:きいろい 丸い:まるい 踊る:おどる 歌う:うたう 笑う:わらう 眠れる:ねむれる 空飛ぶ:そらとぶ 光る:ひかる 幻の:まぼろしの 伝説の:でんせつの 七色の:なないろの".split()
REALM = "原:はら 野:の 台:だい ヶ丘:がおか 島:じま 山:やま 川:がわ 谷:だに 浜:はま 里:さと 森:もり 沢:さわ".split()                     # 国の名にする語が足りないとき
AGAIN = "新:しん 後:ご 帰ってきた:かえってきた 元祖:がんそ 本家:ほんけ 続:ぞく".split()      # 前にあった国の名を受けつぐとき。「第2」の次
COMPASS = "東:ひがし 西:にし 南:みなみ 北:きた 北東:ほくとう 南東:なんとう 南西:なんせい 北西:ほくせい 中央:ちゅうおう".split()  # 同じ名の国が同時にあるときは、番号ではなく、都の方角を付ける
LATER = range(5, 10)                                                         # 「第3」は「第3帝国」になるので使わない。続きは第5から第9まで。その先は飾りの語を付ける


@lru_cache(1)
def table():
    """{大分類: {小分類: [(語, よみ)]}}。漢字のない語のよみは空。"""
    out = {}
    for line in [x for f in ("nouns.txt", "japan.txt") for x in (Path(__file__).parent / "data" / f).read_text(encoding="utf8").splitlines()]:
        if line.startswith("["):
            big = out[line.strip("[]")] = {}
        elif line and line[0] != "#":
            k, v = line.split(": ", 1)
            big[k] = [cut(w) for w in v.split()]
    return out


def cut(w):
    a, _, b = w.partition(":")
    return a, b


def pick(g, xs):
    return xs[int(g.integers(len(xs)))]


AVOID = REAL - {a for v in table()[PLACE].values() for a, _ in v}              # 日本の地名は、この方式では使ってよい


def put(n, a="", b=""):
    """名の前と後ろに「語:よみ」を付ける。よみは、もとの語に漢字があるときだけ持つ。"""
    (x, p), (y, q) = cut(a), cut(b)
    return n._replace(text=x + n.text + y, yomi=(p or x) + n.yomi + (q or y) if n.yomi else "")


def assign(tree, tongues, folk_pop, seed):
    """言語ごとに、名のもとにする語を割り当てる。戻り値: 言語 → Tongue、語族 → 大分類の名。"""
    T, g = table(), np.random.default_rng([seed, 31])
    fams = {}
    for k in tongues:
        fams.setdefault(int(tree.root[k]), []).append(k)
    speak = lambda r: sum(folk_pop[k] for k in fams[r])
    order = sorted(fams, key=lambda r: (-speak(r), r))
    size = {b: sum(map(len, s.values())) for b, s in T.items()}
    left, big, family = dict(size), {}, {}
    head = [str(b) for b in g.permutation(list(T))]
    rich = [b for b in head if size[b] >= 90 and b != PLACE][:2]                # 国の多い、大きな3つの語族には、語の多い大分類を当てる。1つは必ず日本の地名
    rich.insert(int(g.integers(3)), PLACE)
    head = rich + [b for b in head if b not in rich]
    for i, r in enumerate(order):                                             # 話し手の多い語族から1つずつ。なくなったら、語の残りが多い大分類を分け合う
        big[r] = head[i] if i < len(head) else max(left, key=left.get)
        if i < len(head):
            family[r] = big[r]
        left[big[r]] -= len(fams[r])
    pool = {(b, s): [v[j] for j in g.permutation(len(v))] for b, S in T.items() for s, v in S.items()}
    free = {k: list(v) for k, v in pool.items()}
    kin = {}                                                                  # 言語 → 小分類。近い言語どうしは同じ小分類にする
    for r in order:
        def path(k):
            p = [k]
            while tree.par[p[-1]] >= 0:
                p.append(int(tree.par[p[-1]]))
            return p[::-1]
        ks, subs = sorted(fams[r], key=path), [str(s) for s in g.permutation(list(T[big[r]]))]
        ends = np.cumsum([len(T[big[r]][s]) for s in subs]) / size[big[r]]
        for i, k in enumerate(ks):
            kin[k] = subs[min(int(np.searchsorted(ends, (i + 0.5) / len(ks))), len(subs) - 1)]
    royal = {r: pick(g, [b for b in T if b not in (big[r], PLACE)]) for r in order}
    out, taken = {}, set()
    for k in sorted(tongues, key=lambda k: (-folk_pop[k], k)):                 # 飾りのない語は、話し手の多い言語から
        r = int(tree.root[k])
        b, s = big[r], kin[k]
        q = next((q for q in [(b, s)] + [(b, x) for x in T[b]] if free[q]), None)
        n = Name(*(free[q].pop() if q else pick(g, pool[b, s])), "", "", "", "", k)
        if not q:
            n = other(g, n, taken)
        taken.add(n.text)
        t = out[k] = Tongue(k, n.text + "語", b, {}, {}, (1, 1), Style(), "", "一般名詞")
        t.noun, t.sub = n, q[1] if q else s
        t.near, t.wide = pool[b, t.sub], [w for x in T[b] for w in pool[b, x] * (4 if x in ("旧国名", "都道府県名") else 1)]      # 旧国名と都道府県名は数が少ないので、選ばれやすくする
        c = royal[r]
        t.names, t.more = pool[c, pick(g, list(T[c]))], [w for x in T[c] for w in pool[c, x]]
    return out, family


def other(g, n, used, tries=60):
    """使われていない名になるまで、飾りの語を付けかえる。"""
    for i in range(tries):
        x = put(n, pick(g, SIDE if g.random() < 0.6 else LOOK))
        if i > tries // 2:
            x = put(x, pick(g, SIDE))
        if x.text not in used and x.text not in AVOID:
            break
    return x


class NounNamer(Namer):
    def __init__(self, *a):
        super().__init__(*a)
        self.yomi = {}                                                        # 人名に使った語の読み
        self.stem = {}                                                        # 「村」「町」などの付いた町の名 → 付ける前の名

    def noun(self, t, g, near=0.6):
        w, y = pick(g, t.near if g.random() < near else t.wide)
        return Name(w, y, "", "", "", "", t.id)

    def folk(self, t, g, used=()):
        n = t.noun
        for i in range(60):
            if n.text not in used:
                break
            n = self.noun(t, g, 0.8)
        else:
            n = other(g, n, used)
        return n._replace(mean=t.sub + "の民")

    def town(self, t, g, kind, used=()):
        for _ in range(20):
            n = self.noun(t, g)
            r = g.random()
            if r > (0.7 if t.family == PLACE else 0.2):                       # 日本の地名は、そのまま町の名にすることが多い
                w, b = n, pick(g, TOWN[kind].split() if g.random() < 0.55 else ANY)
                n = put(w, "", b)
                if b in ANY and b != "城:じょう":
                    self.stem[n.text] = w
            if n.text not in used and n.text not in AVOID:
                return n
        return other(g, n, used)

    def grown(self, n, used=()):
        """町の名 n から「村」「町」などを取った名。都になった町と、人の多い町に使う。"""
        w = self.stem.get(n.text)
        if w is None:
            return n
        x = next((x for x in (put(w, "", b) for b in GROWN) if x.text not in used and x.text not in AVOID), w)      # どれも使われていれば、同じ名の町ができてもよい
        return x._replace(lang=n.lang)

    def feature(self, t, g, head, used=()):
        for _ in range(20):
            n = self.noun(t, g)
            if n.text not in used:
                return n
        return other(g, n, used)

    def land(self, t, g, folk, town, used=(), living=(), kin=(), folks=(), side={}):
        """国の名。民族の名、都の名、ほかの名詞のどれか。kin は、名を受けつげる滅びた国の名（栄えた順）、folks は民族の名で、自分の民族の名しか使わない。

        side は、同じ名をいまほかの国が使っている（または同じ年に使う）ときの、その名 → 付ける方角の語。番号は、国が順に続いたときだけ付ける。
        """
        own = folk.text if folk is not None else ""
        busy = lambda n: n.text in used or n.text in living or n.text in AVOID or n.text in FAMOUS or n.text in folks and n.text != own
        if kin and g.random() < 0.5:                                          # 昔の国の権威を借りる
            for n in kin:
                if n.text in side:                                            # 方角の名は、前に使った国が滅びて100年たてば、また使える
                    x = next((x for x in (put(n, a) for a in side[n.text]) if x.text not in {*living, *folks, *AVOID, *FAMOUS}), None)
                    if x:
                        return x._replace(mean=f"昔の{n.text}を継ぐ国")
                    continue
                back = [put(n, "", "第2:だいに")] + [put(n, a) for a in AGAIN] + [put(n, "", f"第{i}") for i in LATER]
                x = next((x for x in back if not busy(x)), None)
                if x:
                    return x._replace(mean=f"昔の{n.text}を継ぐ国")
        for i in range(12):
            r = g.random()
            n = folk._replace(mean="") if r < 0.45 and folk is not None else town._replace(mean="都の名") if r < 0.65 and town is not None else self.noun(t, g)
            if i > 5 and n.text != own:                                       # 語が足りなければ、土地を表す語を付ける
                n = put(self.noun(t, g), "", pick(g, REALM))
            if not busy(n):
                return n
        return other(g, n, {*used, *living, *folks}, 400)

    def person(self, t, g, woman=False):
        w, y = pick(g, t.names if g.random() < 0.6 else t.more)
        self.yomi[w] = y
        return w, ""

    def keep(self, n, t, age=0.0):
        return n._replace(lang=t.id)                                          # 話す言葉が替わっても、残った名は音を変えない

    def translate(self, n, t, g):
        return None


def words(say):
    """出来事の文を、この方式の言い方にする。"""
    out = {k: v.replace("{C}人", "{C}" + PEOPLE) for k, v in say.items()}
    out.update(離反="{B}で{C}" + PEOPLE + "が反乱し、{A}が離反", 独立="{B}で{C}" + PEOPLE + "が反乱し、{A}が独立")
    return out
