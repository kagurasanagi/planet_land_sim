# /// script
# requires-python = ">=3.11"
# dependencies = []
# ///
"""公開の語彙データベースから、地名づくりに使う単語の表（native/data/words.json）を作る。1回だけ動かせばよい。

  uv run tools/make_words.py データの置き場
      置き場には nel / wold / ids の3つのフォルダーと、それぞれの forms.csv, parameters.csv を置く。

出典（どれも CLDF 形式・CC BY 4.0）
  nel  : Dellert et al. 2020, NorthEuraLex 0.9        https://github.com/lexibank/northeuralex
  wold : Haspelmath & Tadmor (eds.) 2009, World Loanword Database   https://github.com/lexibank/wold
  ids  : Key & Comrie (eds.) 2023, Intercontinental Dictionary Series   https://github.com/lexibank/ids

発音記号（IDS は言語ごとの書き方）を、native/world/language.cpp のローマ字に直す。声調・放出音・咽頭化などは落とす。
"""
import csv
import json
import re
import sys
import unicodedata
from pathlib import Path

# 概念 → 元データの見出し（先のものを優先）
WANT = {
    "山": "MOUNTAIN|MOUNTAIN OR HILL|HILL", "川": "RIVER|FLOWING BODY OF WATER|RIVER OR STREAM", "海": "SEA", "国": "COUNTRY|NATIVE COUNTRY|LAND",
    "都": "TOWN", "村": "VILLAGE", "野": "PLAIN|FIELD|MEADOW", "森": "FOREST", "砂": "SAND", "氷": "ICE", "湖": "LAKE", "島": "ISLAND",
    "岸": "SHORE|COAST|SHORE OF LAKE", "谷": "VALLEY", "大": "BIG", "新": "NEW", "古": "OLD|OLD (AGED)", "黒": "BLACK", "白": "WHITE", "赤": "RED",
    "青": "BLUE|GREEN", "日": "SUN", "月": "MOON", "星": "STAR", "神": "GOD|SPIRIT", "王": "KING|CHIEFTAIN", "民": "PEOPLE|PERSON", "人": "PERSON|MAN",
    "水": "WATER", "石": "STONE|STONE OR ROCK", "風": "WIND", "北": "NORTH", "南": "SOUTH", "東": "EAST", "西": "WEST", "金": "GOLD", "塩": "SALT",
    "馬": "HORSE", "狼": "WOLF", "鷲": "EAGLE|HAWK", "熊": "BEAR", "魚": "FISH", "木": "TREE", "麦": "WHEAT|GRAIN|BARLEY", "橋": "BRIDGE", "門": "GATE|DOOR",
    "聖": "HOLY", "高": "HIGH|TALL", "低": "LOW", "長": "LONG", "深": "DEEP", "火": "FIRE", "雪": "SNOW", "沼": "SWAMP", "平": "FLAT", "母": "MOTHER",
    "父": "FATHER", "狭": "NARROW", "甘": "SWEET", "苦": "BITTER", "遠": "FAR", "静": "QUIET|BE SILENT", "炎": "FLAME", "鉄": "IRON", "銀": "SILVER",
    "花": "FLOWER", "草": "GRASS", "鹿": "DEER", "蛇": "SNAKE", "霧": "FOG", "雷": "THUNDER|LIGHTNING", "天": "SKY|HEAVEN", "良": "GOOD", "強": "STRONG|MIGHTY OR POWERFUL OR STRONG",
    "鳥": "BIRD", "牛": "COW|BULL", "犬": "DOG", "三": "THREE", "七": "SEVEN", "道": "ROAD|PATH OR ROAD", "家": "HOUSE", "根": "ROOT", "剣": "SWORD",
}

# 言語（表の名前, 語族, 枝, 元データ）。枝は大きい分かれ目から順に / で区切る
LANGS = """
琉球語|日本|琉球|hand
ドイツ語|印欧|ゲルマン/西|nel:deu
オランダ語|印欧|ゲルマン/西|nel:nld
英語|印欧|ゲルマン/西|nel:eng
スウェーデン語|印欧|ゲルマン/北|nel:swe
アイスランド語|印欧|ゲルマン/北|nel:isl
ゴート語|印欧|ゲルマン/東|ids:184
ラテン語|印欧|イタリック|nel:lat
イタリア語|印欧|イタリック/ロマンス|nel:ita
フランス語|印欧|イタリック/ロマンス|nel:fra
スペイン語|印欧|イタリック/ロマンス|nel:spa
ポルトガル語|印欧|イタリック/ロマンス|nel:por
カタルーニャ語|印欧|イタリック/ロマンス|nel:cat
ルーマニア語|印欧|イタリック/ロマンス|nel:ron
ロシア語|印欧|スラヴ/東|nel:rus
ウクライナ語|印欧|スラヴ/東|nel:ukr
ポーランド語|印欧|スラヴ/西|nel:pol
チェコ語|印欧|スラヴ/西|nel:ces
ブルガリア語|印欧|スラヴ/南|nel:bul
クロアチア語|印欧|スラヴ/南|nel:hrv
リトアニア語|印欧|バルト|nel:lit
ラトビア語|印欧|バルト|nel:lav
アイルランド語|印欧|ケルト|nel:gle
ウェールズ語|印欧|ケルト|nel:cym
ブルトン語|印欧|ケルト|nel:bre
古代ギリシア語|印欧|ギリシア|ids:167
アルバニア語|印欧|アルバニア|nel:sqi
アルメニア語|印欧|アルメニア|nel:hye
サンスクリット語|印欧|インド・イラン/インド|ids:211
ヒンディー語|印欧|インド・イラン/インド|nel:hin
ベンガル語|印欧|インド・イラン/インド|nel:ben
ロマ語|印欧|インド・イラン/インド|wold:SeliceRomani
ペルシア語|印欧|インド・イラン/イラン|nel:pes
パシュトー語|印欧|インド・イラン/イラン|nel:pbu
クルド語|印欧|インド・イラン/イラン|nel:kmr
オセット語|印欧|インド・イラン/イラン|nel:oss
トカラ語|印欧|トカラ|ids:210
ヒッタイト語|印欧|アナトリア|ids:208
フィンランド語|ウラル|フィン|nel:fin
エストニア語|ウラル|フィン|nel:ekk
北サーミ語|ウラル|サーミ|nel:sme
エルジャ語|ウラル|モルドヴィン|nel:myv
マリ語|ウラル|マリ|nel:mhr
ウドムルト語|ウラル|ペルム|nel:udm
コミ語|ウラル|ペルム|nel:kpv
ハンガリー語|ウラル|ウゴル|nel:hun
ハンティ語|ウラル|ウゴル|nel:kca
ネネツ語|ウラル|サモエード|nel:yrk
トルコ語|テュルク|オグズ|nel:tur
アゼルバイジャン語|テュルク|オグズ|nel:azj
ウズベク語|テュルク|カルルク|nel:uzn
カザフ語|テュルク|キプチャク|nel:kaz
タタール語|テュルク|キプチャク|nel:tat
サハ語|テュルク|シベリア|nel:sah
チュヴァシ語|テュルク|オグル|nel:chv
モンゴル語|モンゴル|東|nel:khk
ブリヤート語|モンゴル|東|nel:bua
カルムイク語|モンゴル|西|nel:xal
満洲語|ツングース|南|nel:mnc
ナナイ語|ツングース|南|nel:gld
エヴェンキ語|ツングース|北|nel:evn
オロチョン語|ツングース|北|wold:Oroqen
ケット語|エニセイ||nel:ket
ユカギール語|ユカギール||nel:ykg
チュクチ語|チュクチ・カムチャツカ|北|nel:ckt
イテリメン語|チュクチ・カムチャツカ|南|nel:itl
ニヴフ語|ニヴフ||nel:niv
アイヌ語|アイヌ||nel:ain
アレウト語|エスキモー・アレウト|アレウト|nel:ale
ユピック語|エスキモー・アレウト|エスキモー|nel:ess
グリーンランド語|エスキモー・アレウト|エスキモー|nel:kal
マラヤーラム語|ドラヴィダ|南|nel:mal
カンナダ語|ドラヴィダ|南|nel:kan
テルグ語|ドラヴィダ|中南|nel:tel
ブルシャスキー語|ブルシャスキー||nel:bsk
ジョージア語|カルトヴェリ||nel:kat
バスク語|バスク||nel:eus
アブハズ語|北西コーカサス||nel:abk
アディゲ語|北西コーカサス||nel:ady
アヴァル語|北東コーカサス|アヴァル|nel:ava
レズギ語|北東コーカサス|レズギ|nel:lez
ラク語|北東コーカサス|ラク|nel:lbe
チェチェン語|北東コーカサス|ナフ|nel:che
アラビア語|アフロ・アジア|セム|nel:arb
ヘブライ語|アフロ・アジア|セム|nel:heb
ハウサ語|アフロ・アジア|チャド|wold:Hausa
ベルベル語|アフロ・アジア|ベルベル|wold:TarifiytBerber
イラクゥ語|アフロ・アジア|クシ|wold:Iraqw
ガワダ語|アフロ・アジア|クシ|wold:Gawwada
スワヒリ語|ニジェール・コンゴ|バントゥー|wold:Swahili
カヌリ語|サハラ||wold:Kanuri
ヌビア語|ヌビア||ids:318
マナン語|シナ・チベット|チベット|wold:Manange
タイ語|タイ・カダイ|タイ|wold:Thai
シャン語|タイ・カダイ|タイ|ids:409
チワン語|タイ・カダイ|タイ|ids:414
スイ語|タイ・カダイ|カム・スイ|ids:415
ベトナム語|オーストロアジア|ヴェト|wold:Vietnamese
クメール語|オーストロアジア|クメール|ids:836
ワ語|オーストロアジア|パラウン|ids:807
チュウォン語|オーストロアジア|アスリ|wold:CeqWong
モン語|ミャオ・ヤオ||wold:WhiteHmong
インドネシア語|オーストロネシア|マレー|wold:Indonesian
マダガスカル語|オーストロネシア|バリト|wold:Malagasy
ハワイ語|オーストロネシア|大洋州/ポリネシア|wold:Hawaiian
マオリ語|オーストロネシア|大洋州/ポリネシア|ids:236
トンガ語|オーストロネシア|大洋州/ポリネシア|ids:240
ラパヌイ語|オーストロネシア|大洋州/ポリネシア|ids:238
ロトゥマ語|オーストロネシア|大洋州|ids:239
タキア語|オーストロネシア|大洋州|wold:Takia
グリンジ語|パマ・ニュンガン||wold:Gurindji
ナワトル語|ユト・アステカ|南|ids:222
ヤキ語|ユト・アステカ|北|wold:Yaqui
ツォツィル語|マヤ|西|wold:ZinacantanTzotzil
ケクチ語|マヤ|東|wold:Qeqchi
オトミ語|オト・マンゲ|オトミ|wold:Otomi
チャティノ語|オト・マンゲ|サポテカ|ids:223
ケチュア語|ケチュア||wold:ImbaburaQuechua
アイマラ語|アイマラ||ids:269
カリナ語|カリブ||wold:Kalina
マクシ語|カリブ||ids:173
グアラニー語|トゥピ||ids:290
ムンドゥルク語|トゥピ||ids:287
ワユー語|アラワク||ids:262
ワピシャナ語|アラワク||ids:266
フプ語|ナダフプ||wold:Hup
ウィチ語|マタコ||wold:Wichi
マプチェ語|マプチェ||wold:Mapudungun
ムイスカ語|チブチャ||ids:243
トリンギット語|ナ・デネ||ids:228
ハイダ語|ハイダ||ids:227
ズニ語|ズニ||ids:226
ヌートカ語|ワカシュ||ids:230
ツィムシアン語|ツィムシアン||ids:229
カロック語|カロック||ids:224
セリ語|セリ||ids:225
エラム語|エラム||ids:216
カインガング語|ジェー||ids:294
シピボ語|パノ||ids:281
トバ語|グアイクル||ids:314
テウェルチェ語|チョン||ids:310
ヤーガン語|ヤーガン||ids:315
""".strip().splitlines()

VOW = {"a": "a", "ɑ": "a", "ɐ": "a", "ʌ": "a", "æ": "a", "ɒ": "o", "ə": "e", "ɘ": "e", "ɜ": "e", "ɞ": "e", "e": "e", "ɛ": "e", "ø": "e", "œ": "e", "ɶ": "a", "i": "i", "ɪ": "i", "ɨ": "i",
       "ı": "u", "y": "yu", "ʏ": "yu", "o": "o", "ɔ": "o", "ɤ": "o", "ɵ": "o", "u": "u", "ʊ": "u", "ɯ": "u", "ʉ": "u", "ʅ": "i", "ɿ": "i", "ᵻ": "i", "ʚ": "o"}
CON = {"p": "p", "b": "b", "ɓ": "b", "t": "t", "d": "d", "ɗ": "d", "ʈ": "t", "ɖ": "d", "k": "k", "g": "g", "ɡ": "g", "ɠ": "g", "q": "k", "ɢ": "g", "ʔ": "", "ʕ": "", "ʡ": "", "m": "m", "ɱ": "m",
       "n": "n", "ɳ": "n", "ȵ": "ny", "ɲ": "ny", "ŋ": "ng", "ɴ": "n", "f": "f", "ɸ": "f", "v": "v", "ʋ": "v", "β": "b", "ⱱ": "v", "s": "s", "z": "z", "θ": "th", "ð": "d", "ʃ": "sh", "ʂ": "sh", "ɕ": "sh",
       "ʒ": "zh", "ʐ": "zh", "ʑ": "zh", "ɧ": "sh", "x": "kh", "χ": "kh", "ç": "h", "ħ": "h", "h": "h", "ɦ": "h", "ɣ": "g", "ʁ": "r", "ʀ": "r", "r": "r", "ɾ": "r", "ɹ": "r", "ɽ": "r", "ɻ": "r", "ɺ": "r",
       "l": "l", "ɭ": "l", "ʎ": "ly", "ʟ": "l", "ɬ": "l", "ɮ": "l", "ɫ": "l", "j": "y", "ʝ": "y", "ɥ": "y", "w": "w", "ʍ": "w", "ɰ": "w", "c": "ch", "ɟ": "j", "ʦ": "ts", "ʧ": "ch", "ʣ": "z", "ʤ": "j",
       "ʄ": "j", "ʛ": "g", "ʜ": "h", "ʢ": "", "ʙ": "b"}
DIG = {"tʃ": "ch", "tɕ": "ch", "ʈʂ": "ch", "tʂ": "ch", "cç": "ch", "dʒ": "j", "dʑ": "j", "ɖʐ": "j", "dʐ": "j", "ɟʝ": "j", "ts": "ts", "dz": "z", "tɬ": "tl", "dɮ": "dl", "kx": "k", "qχ": "k", "pf": "pf", "tθ": "th"}
# IDS の、発音記号でない書き方
OLD = {"š": "ʃ", "ž": "ʒ", "č": "tʃ", "ǰ": "dʒ", "ǯ": "dʒ", "c̷": "ts", "¢": "ts", "ć": "tɕ", "ś": "ɕ", "ź": "ʑ", "ň": "ɲ", "ñ": "ɲ", "ń": "ɲ", "ł": "ɬ", "ƛ": "tɬ", "þ": "θ", "ƀ": "β", "đ": "ð", "ǥ": "ɣ", "ġ": "g", "ḱ": "k", "ǵ": "g",
       "y": "j", "ü": "y", "ö": "ø", "ä": "æ", "å": "o", "ï": "ɯ", "ë": "ə", "ê": "ə", "ĩ": "in", "ã": "an", "ẽ": "en", "õ": "on", "ũ": "un", "ƕ": "w", "λ": "tɬ", "ʒ́": "dʑ", "ṣ": "ʂ", "ṭ": "ʈ", "ḍ": "ɖ", "ṇ": "ɳ", "ṅ": "ŋ", "ḥ": "h", "ṛ": "ri", "ṃ": "m", "ḷ": "l"}
STRIP = "ʰʱʼˀˤˠʷⁿ’'`´‘ˈˌ̪̥̬̩̯̃̊ʲ"


def ipa(tok: str, ids=False) -> str:
    """発音記号1つ分（または、つづり全体）をローマ字へ。"""
    t = tok.split("/")[-1] if len(tok) > 1 and "/" in tok else tok
    t = unicodedata.normalize("NFC", t)
    out, i = "", 0
    if ids:
        t = re.sub("|".join(map(re.escape, sorted(OLD, key=len, reverse=True))), lambda m: OLD[m.group(0)], t)
    t = unicodedata.normalize("NFD", t)
    nas = "̃" in t
    pal = "ʲ" in t
    lab = "ʷ" in t
    t = "".join(c for c in t if not unicodedata.combining(c) and c not in STRIP and not c.isdigit() and c not in "⁰¹²³⁴⁵⁶⁷⁸⁹˥˦˧˨˩ꜛꜜ")
    t = t.replace("͡", "")
    while i < len(t):
        if t[i:i + 2] in DIG:
            s, n = DIG[t[i:i + 2]], 2
        elif t[i] in VOW:
            s, n = VOW[t[i]], 1
        elif t[i] in CON:
            s, n = CON[t[i]], 1
        elif t[i] in "ːˑ:" and out:
            c = out[-1]
            s, n = (c if c in "aeiou" else ""), 1
            if c not in "aeiou" and not out.endswith(c * 2):
                m = re.search(r"(sh|ch|zh|ts|kh|th|ny|ng|.)$", out).group(1)
                out = out[:-len(m)] + m[0] + m
        else:
            s, n = "", 1
        out += s
        i += n
    if pal and out and out[-1] not in "aeiouy" and not out.endswith(("sh", "ch", "zh", "j")):
        out += "y"
    if lab and out and out[-1] in "kgh":
        out += "w"
    if nas and out and out[-1] in "aeiou":
        out += "n"
    return out


# 言語ごとの直し（記号を読む前に）
PRE = {"ドイツ語": [("ɐ̯", "r"), ("ʏ", "u"), ("y", "u")], "サンスクリット語": [("j", "dʒ"), ("y", "j"), ("c", "tʃ"), ("v", "ʋ")], "ラテン語": [("w", "v")],
       "ヒンディー語": [("ə", "a")], "カンナダ語": [("ə", "a")], "カタルーニャ語": [("ə", "a")], "パシュトー語": [("ə", "a")], "ベンガル語": [("ɔ", "o")], "ポルトガル語": [("ɐ", "a")],
       "ロシア語": [("ː", ""), ("ˑ", "")], "ウクライナ語": [("ː", ""), ("ˑ", "")], "クロアチア語": [("ː", ""), ("ˑ", "")], "ブルガリア語": [("ː", ""), ("ˑ", ""), ("ɤ", "a")]}
POST = {"ベトナム語": [("ngm", "ng"), ("kp", "k")]}
DROP = {"nel": ("高", "低")}                                               # この表の HIGH・LOW は「上に」「下に」の意味
FINAL = {"英語": (r"(?<=[^aeiou])e$", "aa")}                               # 語末のあいまい母音
IDS_Y = {"サンスクリット語"}


def tidy(w: str) -> str:
    w = re.sub(r"[^a-z]", "", w)
    w = re.sub(r"([aeiou])([aeiou])\2", r"\1\2", w)
    w = re.sub(r"([^aeiou])\1(?=[^aeiou]|$)", r"\1", w)                    # 子音の隣や語末の重ね子音は1つに
    w = re.sub(r"(?<=[^aeiou])([^aeiou])\1", r"\1", w)
    w = re.sub(r"yi", "i", w)
    w = re.sub(r"y(?=[^aeiou]|$)", "", w) if not re.search(r"[aeiou]y$", w) else w[:-1] + "i"
    w = re.sub(r"(?<=[^aeiou])w(?=[^aeiou]|$)", "", w)
    w = re.sub(r"([aeiou])\1{2,}", r"\1\1", w)
    w = re.sub(r"([^aeiou])\1{2,}", r"\1\1", w)
    w = re.sub(r"(?<=n)y?ny", "ny", w)
    return w


def rows(p):
    return csv.DictReader(open(p, encoding="utf8"))


def main(D: Path, out: Path):
    need = {}
    for line in LANGS:
        name, fam, branch, src = line.split("|")
        if ":" in src:
            d, i = src.split(":")
            need.setdefault(d, {})[i] = name
    got = {}
    for d, ids in need.items():
        gl = {r["ID"]: (r["Concepticon_Gloss"] or r["Name"]).upper() for r in rows(D / d / "parameters.csv")}
        for r in rows(D / d / "forms.csv"):
            n = ids.get(r["Language_ID"])
            if n:
                got.setdefault(n, {}).setdefault(gl[r["Parameter_ID"]], []).append(r)
    res = {}
    for line in LANGS:
        name, fam, branch, src = line.split("|")
        W = {}
        for c, gs in WANT.items():
            if c in DROP.get(src.split(":")[0], ()):
                continue
            best = None
            for rank, g in enumerate(gs.split("|")):
                for k, r in enumerate(got.get(name, {}).get(g, [])):
                    seg = r["Segments"]
                    for a, b in PRE.get(name, ()):
                        seg = seg.replace(a, b)
                    if seg:
                        w = "".join(ipa(t) for t in seg.replace("+", "").split() if t not in "_#")
                        many = "_" in seg.split() or "#" in seg.split()
                    else:
                        f = re.split(r"[;,~(\[/]", (r["Form"] or r["Value"]).lower())[0].strip().strip("-*")
                        many = " " in f
                        f = re.sub(r"[ab]\. |^\d+", "", f)
                        f = f.replace("-", "").replace(" ", "")
                        for a, b in PRE.get(name, ()):
                            f = f.replace(a, b) if a != "y" else f
                        w = ipa(f.replace("y", "j") if name in IDS_Y else f, ids=name not in IDS_Y or True)
                    for a, b in POST.get(name, ()):
                        w = w.replace(a, b)
                    w = tidy(w)
                    if name in FINAL and seg.split()[-1:] == ["ə"]:
                        w = re.sub(*FINAL[name], w)
                    if len(w) < 2 or not re.search("[aeiou]", w):
                        continue
                    s = 6 * rank + k * 0.8 + 3 * many + 0.9 * max(len(w) - 7, 0) + (1.5 if r.get("Loan") == "true" else 0)
                    if best is None or s < best[0]:
                        best = (s, w)
            if best and len(best[1]) <= 13:
                W[c] = best[1]
        res[name] = dict(family=fam, branch=branch, src=src, words=W)
    out.write_text(json.dumps(res, ensure_ascii=False, indent=0), encoding="utf8")
    return res


if __name__ == "__main__":
    R = main(Path(sys.argv[1]), Path(sys.argv[2]) if len(sys.argv) > 2 else Path(__file__).parent.parent / "native/data/words.json")
    for n, r in R.items():
        print(n, len(r["words"]))
