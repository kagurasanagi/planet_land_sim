"""名前づけ: 町・国・民族・君主・地形。その土地で話されている言語の単語を組み合わせて作る。

名前は、意味（大きな川、など）と部品（飾る語と主な語）を持つ。だから、言葉が替わった時に訳すことができる。
住む人の言葉が替わると、地名は、残って音だけ変わるか、訳されるか、新しく付けられる。
残りやすさは、大きな川 > 海と湖 > 大きな町 > 小さな川 > 山 > 平原 > 小さな町。文字のある国では残りやすく、大勢が移り住むと残りにくい。
（川の名が一番古くまで残ることは、地名の研究でよく知られている。率そのものは、ここで決めた値）
"""
from __future__ import annotations

import re
from collections import namedtuple

import numpy as np

from .language import kana
from .tongues import ADJ, gloss, of

Name = namedtuple("Name", "text yomi mean roman mod head lang")               # 表示名、よみ（表示がカタカナなら空）、意味、つづり、部品、言語の番号

# 地球の有名な国・都・君主の名は、偶然できても使わない
AVOID = set("""長江 黄河 漢江 淮河 黒海 紅海 黄海 青海 北海 東海 南海 死海 白海 大江 珠江 渭河 洛河 黒竜江 太湖 青湖 泰山 黄山 天山 長白山 白頭山 富士山 台湾 海南 ニホン ニッポン ヤマト エド キョウト ナラ オオサカ ナガサキ トウキョウ ナゴヤ フクオカ ヒロシマ カマクラ アヅチ チョソン ハングク シッラ シラ ペクチェ コグリョ コリョ パレ カヤ ソウル ピョンヤン プサン ケソン キョンジュ
チョングオ ペキン ベイジン ナンキン ナンジン トンキン シーアン チャンアン ルオヤン シャンハイ テンシン ホンコン タイペイ チベット ラサ タミルナードゥ チェンナイ マドゥライ タンジャーヴール ケーララ マイスール バーラト インド デリー ムンバイ コルカタ マガダ
ベトナム ハノイ フエ サイゴン タイ アユタヤ スコータイ バンコク カンボジア アンコール ビルマ パガン ラオス シャム スマトラ ジャワ マジャパヒト ジャカルタ マラッカ ペルシア イラン テヘラン バグダード バビロン ウル ウルク ニネヴェ アッシュール アッカド
エジプト テーベ メンフィス カイロ メッカ メディナ ダマスカス エルサレム イスラエル ユダ アテナイ スパルタ トロイ コリントス マケドニア ローマ カルタゴ コンスタンティノポリス イスタンブル アンカラ フランス パリ イギリス イングランド ロンドン ブリテン スコットランド アイルランド ドイツ ベルリン
プロイセン オーストリア ウィーン スペイン マドリード ポルトガル リスボン イタリア ヴェネツィア ジェノヴァ ナポリ シチリア ロシア モスクワ モスクヴァ キエフ キーウ ノヴゴロド ポーランド ワルシャワ プラハ ハンガリー ブダペスト マジャル デンマーク スウェーデン ノルウェー フィンランド スオミ
モンゴル カラコルム サマルカンド ブハラ ガーナ マリ ソンガイ トンブクトゥ エチオピア アクスム ズールー ジンバブエ ハワイ ホノルル アオテアロア トンガ メキシコ テノチティトラン アステカ マヤ インカ クスコ タワンティンスーヨ
北京 南京 東京 西京 中京 西安 長安 洛陽 広州 香港 上海 天津 大連 瀋陽 平壌 漢城 開城 慶州 日本 大和 中国 中華 高麗 百済 新羅 朝鮮 大韓 渤海 琉球 首里 江戸 京都 大阪 奈良 長崎 長野 高知 高松 山口 石川 福島 広島 鹿児島 千葉 岡山 富山 秋田 青森 岩手 宮城 山形 茨城 埼玉 神奈川 新潟
福井 山梨 岐阜 静岡 愛知 三重 滋賀 兵庫 和歌山 鳥取 島根 徳島 香川 愛媛 佐賀 熊本 大分 宮崎 沖縄 江南 江北 江東 江西 山東 山西 河南 河北 湖南 湖北 海南 青海 雲南 金沢 金陵 成都 杭州 蘇州 台湾 台北 大都 上都""".split())
SECTS = set("シャマン マニ イエス シク ブッダ ムハンマド モーセ アブラハム イブラヒム イブラーヒーム シャンカラ シャンカラン マルティン ヤン ヨハン ジャン アリー アリ ハサン ハサニ ウマル イスマイル ザイド ドナトゥス アリウス ラーマ ラーマン クリシュナン ムスタファ ルカ マルコ マッテオ トマ トマス ペドロ ピエトロ ペトル ペトロ ペタル ペーテル シモナス サイモン ゴーヴィンダン ヴィシュヌミトラ シヴァン シヴァ シヴァッパ バサヴァ ムルガン ソロモン ダウィト ダヴィト ダウダ ダウディ イェンゲ カオダイ ユースフ ユスフ ムーサー ムサ トゥパ テンジン ツォンカパ".split())
FAMOUS = set("カエサル アウグストゥス ナポレオン クレオパトラ アレクサンドロス ダレイオス キュロス アショーカ アクバル チンギス テムジン フビライ クビライ サラディン スレイマン メフメト シャルルマーニュ ヴラド ネロ".split())

# 飾りに使う語: 地形ごとの好み
MODS = {"山": "白 黒 高 雪 神 赤 鷲 雷 銀 聖 炎 大 天 鉄 石", "砂": "赤 金 火 塩 静 苦 長 大 風 日", "海": "青 深 大 風 静 霧 塩 北 南 東 西 遠", "川": "大 長 母 青 黒 甘 聖 深 金 白 強", "湖": "青 静 深 月 塩 聖 魚 天 鳥",
        "氷": "白 雪 静 北 遠 風", "森": "深 黒 古 青 霧 大 熊 狼 鹿", "沼": "黒 霧 深 魚 蛇 静 鳥", "国": "大 東 西 南 北 日 高 遠 新 古 神 金 良 強", "島": "遠 火 鷲 花 青 静 三 七 鳥 石", "野": "大 風 馬 草 平 金 長 日"}
SITE = {"港": "海 塩 魚 風 白 青 鳥 星", "川": "水 大 甘 魚 橋 草 長 母", "湖": "水 月 静 魚 青 鳥", "山": "石 鷲 雪 高 鉄 銀 金 熊 雷", "野": "麦 花 馬 草 平 風 鹿 日"}
ANY = "大 新 新 古 黒 白 赤 青 日 月 星 神 王 石 風 北 南 東 西 金 塩 馬 狼 鷲 聖 高 花 三 七 天 良 木 人 強 牛 根 剣 家".split()
HEAD = {"港": ["岸", "門", "海"], "川": ["川", "橋", "水"], "山": ["山", "谷", "石"], "湖": ["湖", "水"], "野": ["野", "村", "森"]}
FEATURE = {"山": "山", "砂": "砂", "海": "海", "川": "川", "湖": "湖", "氷": "氷", "森": "森", "沼": "沼", "国": "国", "島": "島", "野": "野"}
# 日本語などでは、後ろに「山脈」「川」が付くので、主な語を重ねない
JTAIL = {"山": [("根", "ne"), ("尾", "o"), ("嶺", "mine")], "川": [("瀬", "se"), ("沢", "sawa"), ("田", "ta"), ("野", "no")], "湖": [("沢", "sawa"), ("江", "e")], "海": [("波", "nami"), ("津", "tsu")], "島": [("崎", "saki"), ("津", "tsu")],
         "砂": [("原", "hara"), ("野", "no")], "氷": [("原", "hara"), ("野", "no")], "森": [("木", "ki"), ("野", "no")], "沼": [("田", "ta"), ("江", "e")], "野": [("野", "no"), ("原", "hara")], "国": [("津", "tsu"), ("原", "hara")]}
HANSTATE = {"中国語": "jou", "広東語": "jau", "韓国語": "ju"}
SAME = {"川": "川河江水", "湖": "湖沢", "塩湖": "湖沢", "海": "海", "湾": "海湾", "島": "島", "山脈": "山", "山": "山", "大森林": "森林", "平原": "原", "砂漠": "砂沙"}      # 漢字の名の終わりの字が、後ろに付ける語と重なるもの
STAY = {"大河": 1.3, "川": -0.3, "湖": 0.8, "海": 0.8, "洋": 0.8, "山脈": -0.8, "大都市": 0.3, "町": -2.8}      # ほかは -1.8
TEMPLE = "太宗 高宗 世宗 仁宗 成宗 宣宗 明宗 景宗 文宗 武宗 孝宗 英宗 順宗 徳宗 穆宗 恵宗 定宗 光宗 顕宗 靖宗 粛宗 睿宗 毅宗 神宗 哲宗 理宗 度宗 憲宗 玄宗 昭宗 康宗 元宗 章宗 熙宗".split()
DIG = "〇一二三四五六七八九"


def label(n, suffix):
    """地形の名の表示。黒河＋川 → 黒河、大山＋山脈 → 大山脈。"""
    t = n.text
    if not n.head and len(t) > 1 and t.endswith(suffix):                     # 白川＋川 → 白川
        return t
    if n.yomi and n.head and t[-1] in SAME.get(suffix, ""):                   # 一般名詞の名（主な語がない）は、そのまま後ろに付ける
        return t if suffix in ("川", "湖", "海", "島", "山", "湾") else t[:-1] + suffix
    return t + suffix


def number(n):
    """漢数字（〇世用）。"""
    return DIG[n] if n < 10 else ("" if n < 20 else DIG[n // 10]) + "十" + (DIG[n % 10] if n % 10 else "")


VOICE = {"k": "g", "sh": "j", "s": "z", "ts": "z", "t": "d", "ch": "j", "h": "b"}


def join(t, a, b, g=None):
    """2つの語をつなぐ。日本語の連濁、韓国語の有声化を入れる。"""
    if t.family == "日本" and g is not None and b and not re.search(r"[bdgzj]", b) and not re.search(r"[bdgzj][aeiou]+$", a) and g.random() < 0.5:
        m = re.match(r"sh|ts|ch|[ksth]", b)
        if m:
            b = VOICE[m.group(0)] + b[len(m.group(0)):]
    if t.family == "朝鮮" and re.search(r"[aeiounml]$|ng$", a):
        m = re.match(r"ch|[ktp]", b)
        if m:
            b = {"k": "g", "t": "d", "p": "b", "ch": "j"}[m.group(0)] + b[len(m.group(0)):]
    if a and b and a[-1] in "aeiou" and a[-1] == b[0] and t.kind != "架空":
        return a + "'" + b if t.family == "日本" else a + b[1:]
    if a and b and a[-1] in "aeiou" and b[0] in "aeiou" and t.family not in ("日本", "シナ・チベット"):       # 母音が並ぶ所は、間を詰める
        return a + b if len(a) < 4 else a[:-1] + b
    return a + b


def short(w, n=7):
    """長い語を、音の切れ目で縮める。"""
    if len(w) <= n:
        return w
    m = re.match(r"(?:[^aeiou]*[aeiou]+){1,3}(?:[nmrls](?![aeiou]))?", w)
    x = m.group(0) if m else w[:n]
    return x if len(x) >= 3 else w[:n]


class Namer:
    def __init__(self, tongues, seed):
        self.t, self.seed = tongues, seed
        self.used, self.faiths = {}, set()

    def rng(self, *k):
        return np.random.default_rng([self.seed, 21, *(int(x) + 1 for x in k)])

    # ---- 部品 -----------------------------------------------------------
    def make(self, t, mod, head, a, b, front, ka="", kb="", mean="", g=None):
        """飾る語 a と主な語 b から名前を作る。front: 飾る語が前に来るか。"""
        a, b = short(a), short(b)
        w = join(t, a, b, g) if front else join(t, b, a, g)
        yomi = kana(w)
        text = (ka + kb if front else kb + ka) if ka and kb else ""
        return Name(text or yomi, yomi if text else "", mean, w, mod, head, t.id)

    def compound(self, t, mod, head, g):
        if t.family == "日本" and head in JTAIL and g.random() < 0.8:
            k, r = JTAIL[head][g.integers(len(JTAIL[head]))]
            return self.make(t, mod, head, t.words[mod], r, True, t.kanji.get(mod, ""), k, of(mod) + gloss(head), g)
        front = t.order[0 if mod in ADJ else 1]
        if head == "国" and t.seat in HANSTATE:                                  # 大陸の名: 〇州
            return self.make(t, mod, head, t.words[mod], HANSTATE[t.seat], True, t.kanji.get(mod, ""), "州", of(mod) + "土地", g)
        return self.make(t, mod, head, t.words[mod], t.words[head], front, t.kanji.get(mod, ""), t.kanji.get(head, ""), of(mod) + gloss(head), g)

    def tail(self, t, mod, a, ka, mean, tails, noun, g):
        """決まった語尾（-プラム、-ブルク、マディーナト- など）を付ける。"""
        r, k, pre = tails[g.integers(len(tails))]
        return self.make(t, mod, noun, a, r, not pre, ka, k, mean + gloss(noun), g)

    @staticmethod
    def good(n, most=8):
        y = n.yomi or n.text
        return 2 <= len(y) <= most and y[0] not in "ンッー" and n.text not in AVOID and y not in AVOID

    def fit(self, make, used, most=8, tries=40):
        """条件に合う名前が出るまで引き直す。"""
        best = None
        for _ in range(tries):
            n = make()
            if self.good(n, most) and n.text not in used:
                return n
            if n.text not in AVOID and n.yomi not in AVOID and (best is None or (n.text in used, len(n.yomi or n.text)) < (best.text in used, len(best.yomi or best.text))):
                best = n
        return best or n

    # ---- 町 --------------------------------------------------------------
    def town(self, t, g, kind, used=()):
        def make():
            mod = t.pick(g, SITE[kind].split() if g.random() < 0.4 else ANY)
            r = g.random()
            if t.style.city and r < 0.72:
                return self.tail(t, mod, t.words[mod], t.kanji.get(mod, ""), of(mod), t.style.city, "都", g)
            if r < 0.93 or len(t.words[mod]) < 4:
                return self.compound(t, mod, t.pick(g, HEAD[kind] if g.random() < 0.6 else ("都", "村", "家")), g)
            return self.make(t, mod, "", t.words[mod], "", True, "", "", ADJ.get(mod, gloss(mod)), g)
        return self.fit(make, used)

    def grown(self, n, used=()):
        """都になった町の名。この方式の名には「村」などが付かないので、変わらない。"""
        return n

    # ---- 地形 ------------------------------------------------------------
    def feature(self, t, g, head, used=()):
        def make():
            mod = t.pick(g, MODS[head].split())
            h = t.pick(g, (FEATURE[head],))
            if g.random() < 0.3 and len(t.words[mod]) > 3 and not t.kanji:
                return self.make(t, mod, "", t.words[mod], "", True, "", "", gloss(mod) if mod not in ADJ else ADJ[mod], g)
            return self.compound(t, mod, h, g)
        return self.fit(make, used)

    # ---- 民族と国 --------------------------------------------------------
    def folk(self, t, g, used=()):
        """民族の名（自分たちの言葉での呼び名）。後ろに「人」を付けて表示する。"""
        def make():
            mod = t.pick(g, "民 日 山 川 海 狼 鷲 馬 星 石 風 森 神 熊 鹿 火 月 平 高 良 野 剣 北 南 東 西 花 根".split())
            w = t.words[mod]
            if len(w) < 5 or g.random() < 0.25:
                h = t.pick(g, ("人", "民"))
                if h != mod:
                    return self.make(t, mod, h, w, t.words[h], t.order[1], "", "", of(mod) + "人々" if mod != "民" else "人々", g)
            return self.make(t, mod, "", w, "", True, "", "", of(mod) + "人々" if mod != "民" else "人々", g)
        return self.fit(make, used, 7)

    def land(self, t, g, folk, town, used=(), living=(), kin=(), folks=(), side={}):
        """国の名（後ろに「王国」などを付けて表示する）。used はこれまでに使った名、living はそのうち今ある国の名（こちらとは決して重ねない）。kin・folks・side は nouns.py だけが使う。"""
        S = t.style

        def make():
            r = g.random()
            if t.kanji and S.land and t.family != "日本":                     # 漢字1字の国名
                w, k, _ = S.land[g.integers(len(S.land))]
                n = Name(k, kana(w), "", w, "", "", t.id)
                if k not in used and r < 0.85:
                    return n
                m = t.pick(g, "東 西 南 北 大 高 新 古 平 白 金 天 良".split())        # 2字の国名: 方角や形容の字か、もう1つの国の字
                p, q = t.words[m], t.kanji[m]
                if r < 0.5:
                    p, q, _ = S.land[g.integers(len(S.land))]
                return Name(q + k, kana(join(t, p, w, g)), "", p + w, "", "", t.id) if q != k else n
            if r < 0.45 and folk is not None and (t.kanji or S.land or "国" in t.words):
                a = re.sub(r"[aeiou]$", "", folk.roman) if len(folk.roman) > 5 else folk.roman
                if S.land and not t.kanji:
                    x, _, pre = S.land[g.integers(len(S.land))]
                    n = self.make(t, "", "", a, x, not pre, mean=f"{folk.text}人の国", g=g)
                    return n
                if not t.kanji:
                    return self.make(t, "", "", a, t.words[t.pick(g, ("国",))], t.order[1], mean=f"{folk.text}人の国", g=g)
            if r < 0.70 and town is not None:
                return town._replace(mean=town.mean and town.mean + "（都の名）")
            mod = t.pick(g, MODS["国"].split())
            if S.land:
                return self.tail(t, mod, t.words[mod], t.kanji.get(mod, ""), of(mod), S.land, "国", g)
            return self.compound(t, mod, t.pick(g, ("国", "野", "山")), g)
        n = self.fit(make, used, 8)
        if n.text in used and town is not None and town.text not in used:
            return town._replace(mean=town.mean + "（都の名）")
        if n.text not in used:
            return n
        one = [p + n.text for p in "新 北 南 東 西 後 上 下 奥".split()]                   # 前にあった国の名を受けつぐ
        two = [p + x for p in "東西南北" for x in one[:1] + one[5:]]
        for block, names in ((used, one), (living, [n.text] + one + two)):    # 使い切ったら、滅びた国の名をそのまま使う
            for x in names:
                if x not in block and x not in FAMOUS and x not in AVOID and x[0] != x[1:2]:
                    return n._replace(text=x)
        return n

    # ---- 君主 -----------------------------------------------------------
    def person(self, t, g, woman=False):
        """人名: (表示, 姓のある言葉なら姓)。"""
        S = t.style
        if woman and S.women:
            x = str(S.women[g.integers(len(S.women))])
            if S.sur:
                k = str(S.sur[g.integers(len(S.sur))])
                return k + x, k
            return x, ""
        if S.pre:
            return str(S.pre[g.integers(len(S.pre))]) + str(S.post[g.integers(len(S.post))]), ""
        if S.sur:
            k = str(S.sur[g.integers(len(S.sur))])
            return k + str(S.given[g.integers(len(S.given))]), k
        if S.men and g.random() < 0.35 + 0.05 * len(S.men):
            x = str(S.men[g.integers(len(S.men))])
            return x, ""
        for _ in range(20):                                                   # 名簿のない言葉では、強いものや吉いものの名を付ける
            a = t.pick(g, "狼 鷲 熊 鉄 石 日 星 雷 火 剣 良 強 馬 天 風 神".split() if not woman else "月 花 星 銀 鳥 雪 甘 静 良 水".split())
            w = short(t.words[a], 6)
            if len(w) < 4 or g.random() < 0.3:
                w = join(t, w, short(t.words[t.pick(g, ("人", "王", "強", "良", "大", "父"))], 4), g)
            k = kana(w)
            if 2 <= len(k) <= 6 and k[0] not in "ンッー" and k not in FAMOUS:
                return k, ""
        return k.lstrip("ンッー")[:6], ""

    def faith(self, t, g, up=None):
        """宗教の名。開いた人の名に「教」、分かれたものは「派」を付ける。戻り値: (名, 開いた人)。"""
        for _ in range(60):
            x, s = self.person(t, g)
            k = x[len(s):]
            if k not in SECTS and k not in FAMOUS and k not in self.faiths and len(k) > 1:
                break
        self.faiths.add(k)
        return k + ("派" if up else "教"), x

    # ---- 言葉が替わった時 -------------------------------------------------
    def adapt(self, w, t):
        """よその言葉の名を、この言葉の音に合わせる。"""
        if t.sounds is None:
            s = "|".join(t.words.values())
            on = set(re.findall(r"(sh|ch|zh|ts|ny|kh|th|[bcdfghjklmnprstvwyz])(?=[aeiou])", s))
            co = set(re.findall(r"(sh|ch|zh|ts|ny|kh|th|ng|[bcdfghjklmnprstvwyz])(?![aeiouhy])", s)) | {"n"}
            t.sounds = on, co, set(re.findall("[aeiou]", s))
        on, co, vs = t.sounds
        near = {"f": "hp", "v": "bw", "z": "js", "sh": "s", "ch": ["t", "s"], "ts": ["ch", "s"], "l": "r", "r": "l", "th": "ts", "kh": "kh", "zh": "jz", "b": "p", "p": "b", "d": "tr", "g": "k", "k": "g", "j": ["z", "ch", "d"],
                "ny": "n", "w": "bv", "y": "", "h": "", "t": "d", "s": ["sh", "h"], "m": "n", "n": "m", "ng": "n"}

        def find(c, ok):
            seen, line = {c}, [c]
            while line:
                x = line.pop(0)
                if x in ok:
                    return x
                for q in near.get(x, ""):
                    if q not in seen:
                        seen.add(q)
                        line.append(q)
            return None
        out = ""
        tok = re.findall(r"sh|ch|zh|ts|ny|kh|th|ng(?![aeiou])|[a-z]", w.replace("'", ""))
        for i, c in enumerate(tok):
            nx = tok[i + 1] if i + 1 < len(tok) else ""
            if c in "aeiou":
                out += c if c in vs else {"e": "i", "o": "u"}.get(c, "a")
            elif nx and nx in "aeiou":
                out += find(c, on) or ""
            else:
                x = find(c, co) if c in ("n", "m", "ng") or c in co else None
                if x:
                    out += x
                else:
                    y = find(c, on)
                    out += (y + ("o" if y in ("t", "d") else "u")) if y else ""
        out = re.sub(r"([aeiou])\1\1+", r"\1\1", out)
        return out if len(re.findall("[aeiou]", out)) >= 1 and len(out) > 2 else w

    def keep(self, n, t, age=0.0):
        """名を残し、音だけ変える。"""
        if n.lang == t.id:
            return n
        old = self.t[n.lang]
        w = self.adapt(n.roman, t)
        if t.seat and t.seat == old.seat:                                     # 近い姉妹の言葉どうしなら、文字も音もほぼそのまま
            return n._replace(lang=t.id)
        return Name(kana(w), "", n.mean, w, n.mod, n.head, t.id)

    def translate(self, n, t, g):
        if n.mod in t.words and n.head in t.words:
            return self.compound(t, n.mod, n.head, g)
        return None

    def history(self, line, make, stay, g, used=()):
        """言葉の移り変わり line = [(年, 言語, 移住の割合, 文字の度合い)] から、名の履歴 [(年, 名, 起こり)] を作る。

        起こり: 0 最初の名、1 音が変わって残った、2 訳した、3 新しく付けた
        """
        y, l, _, _ = line[0]
        n = make(self.t[l], g)
        out = [(y, n, 0)]
        for y, l, rep, wri in line[1:]:
            t = self.t[l]
            n = out[-1][1]
            if l == n.lang:
                continue
            close = t.seat and t.seat == self.t[n.lang].seat
            if close or g.random() < 1 / (1 + np.exp(-(stay + 5 * wri - rep))):
                q, how = self.keep(n, t), 1
            elif g.random() < 0.12 and (q := self.translate(n, t, g)) and self.good(q, 9):
                how = 2
            else:
                q, how = make(t, g), 3
            if q.text != n.text:
                out.append((y, q, how))
            else:
                out[-1] = (out[-1][0], q, out[-1][2])
        return out
