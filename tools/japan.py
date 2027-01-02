# /// script
# requires-python = ">=3.11"
# dependencies = ["openpyxl"]
# ///
"""native/data/japan.txt（「一般名詞」の名付けで使う、日本の地名の表）を作る。

市区町村名と読みは、総務省「全国地方公共団体コード」（令和6年1月1日現在）の Excel から取る。旧国名は手書き。
  curl -L -o code.xlsx https://www.soumu.go.jp/main_content/000925835.xlsx
  uv run tools/japan.py code.xlsx
"""
import re
import sys
import unicodedata
from pathlib import Path

import openpyxl

AREA = {"北海道": "北海道", "東北": "青森県 岩手県 宮城県 秋田県 山形県 福島県", "関東": "茨城県 栃木県 群馬県 埼玉県 千葉県 東京都 神奈川県",
        "中部": "新潟県 富山県 石川県 福井県 山梨県 長野県 岐阜県 静岡県 愛知県", "近畿": "三重県 滋賀県 京都府 大阪府 兵庫県 奈良県 和歌山県",
        "中国": "鳥取県 島根県 岡山県 広島県 山口県", "四国": "徳島県 香川県 愛媛県 高知県", "九州・沖縄": "福岡県 佐賀県 長崎県 熊本県 大分県 宮崎県 鹿児島県 沖縄県"}
# 旧国名。二つ以上の県にまたがる国は、国府のあった県か、主な部分のある県に入れた。
# 琉球は、実在した「琉球王国」と同じ名になるので入れない。陸奥と出羽は、明治に分けた後の名も入れた。
OLD = {
    "北海道": "渡島:おしま 後志:しりべし 胆振:いぶり 石狩:いしかり 天塩:てしお 北見:きたみ 日高:ひだか 十勝:とかち 釧路:くしろ 根室:ねむろ 千島:ちしま", "青森県": "陸奥:むつ", "岩手県": "陸中:りくちゅう", "宮城県": "陸前:りくぜん",
    "秋田県": "羽後:うご", "山形県": "出羽:でわ 羽前:うぜん", "福島県": "磐城:いわき 岩代:いわしろ", "茨城県": "常陸:ひたち", "栃木県": "下野:しもつけ", "群馬県": "上野:こうずけ", "千葉県": "下総:しもうさ 上総:かずさ 安房:あわ", "東京都": "武蔵:むさし", "神奈川県": "相模:さがみ",
    "新潟県": "越後:えちご 佐渡:さど", "富山県": "越中:えっちゅう", "石川県": "加賀:かが 能登:のと", "福井県": "越前:えちぜん 若狭:わかさ", "山梨県": "甲斐:かい", "長野県": "信濃:しなの", "岐阜県": "美濃:みの 飛騨:ひだ", "静岡県": "駿河:するが 遠江:とおとうみ 伊豆:いず", "愛知県": "尾張:おわり 三河:みかわ",
    "三重県": "伊勢:いせ 伊賀:いが 志摩:しま", "滋賀県": "近江:おうみ", "京都府": "山城:やましろ 丹後:たんご 丹波:たんば", "大阪府": "摂津:せっつ 河内:かわち 和泉:いずみ", "兵庫県": "播磨:はりま 但馬:たじま 淡路:あわじ", "奈良県": "大和:やまと", "和歌山県": "紀伊:きい",
    "鳥取県": "因幡:いなば 伯耆:ほうき", "島根県": "出雲:いずも 石見:いわみ 隠岐:おき", "岡山県": "備前:びぜん 備中:びっちゅう 美作:みまさか", "広島県": "安芸:あき 備後:びんご", "山口県": "周防:すおう 長門:ながと", "徳島県": "阿波:あわ", "香川県": "讃岐:さぬき", "愛媛県": "伊予:いよ", "高知県": "土佐:とさ",
    "福岡県": "筑前:ちくぜん 筑後:ちくご 豊前:ぶぜん", "佐賀県": "肥前:ひぜん", "長崎県": "壱岐:いき 対馬:つしま", "熊本県": "肥後:ひご", "大分県": "豊後:ぶんご", "宮崎県": "日向:ひゅうが", "鹿児島県": "薩摩:さつま 大隅:おおすみ"}
FIX = dict(w.split(":") for w in "庄内:しょうない 中之条:なかのじょう 行田:ぎょうだ 本庄:ほんじょう 羽生:はにゅう 九十九里:くじゅうくり 御宿:おんじゅく 鋸南:きょなん 竜王:りゅうおう 四條畷:しじょうなわて 広陵:こうりょう 北谷:ちゃたん 総社:そうじゃ".split())      # もとの表で、小さい「ょ」などが普通の大きさになっているもの
DROP = {"中央", "港", "東", "西", "南", "北"}                                 # 市・区・町・村を取ると、地名と分からなくなるもの


NOUN = {w.split(":")[0] for x in (Path(__file__).parents[1] / "native" / "data" / "nouns.txt").read_text(encoding="utf8").splitlines() if ": " in x and x[0] != "#" for w in x.split(": ", 1)[1].split()}   # 一般名詞の表と同じ字の名は入れない


def hira(s):
    return "".join(chr(ord(c) - 96) if "ァ" <= c <= "ヶ" else c for c in unicodedata.normalize("NFKC", s))


def show(a, y):
    return f"{a}:{y}" if re.search("[一-鿿々]", a) else a


def main(path):
    rows = list(openpyxl.load_workbook(path, read_only=True).worksheets[0].iter_rows(values_only=True))[1:]
    pref, towns = {}, {}
    for _, p, c, pk, ck, *_ in rows:
        if not c:
            pref[p] = p if p == "北海道" else p[:-1], hira(pk) if p == "北海道" else re.sub("(けん|と|ふ)$", "", hira(pk))
            continue
        y = hira(ck)
        for tail in dict(市=["し"], 区=["く"], 町=["ちょう", "まち"], 村=["むら", "そん"])[c[-1]]:
            if y.endswith(tail):
                y = y[:-len(tail)]
                break
        else:
            raise SystemExit(f"読みが合わない: {c} {y}")
        towns.setdefault(p, []).append((c[:-1], y))
    assert len(pref) == 47 and sum(map(len, towns.values())) == 1747, (len(pref), sum(map(len, towns.values())))
    seen = {w.split(":")[0] for v in OLD.values() for w in v.split()} | {a for a, _ in pref.values()} | DROP | NOUN      # 同じ字の名は1つだけ。旧国名、県名、市区町村名の順に残す
    old = [w for v in OLD.values() for w in v.split()]
    out = ["# 「一般名詞」で名前を付けるときの、日本の地名の表。形は nouns.txt と同じ。tools/japan.py で作る。",
           "# 市区町村名と読みの出典: 総務省「全国地方公共団体コード」（令和6年1月1日現在）を加工。旧国名は手書き。",
           "# 同じ字の名は、旧国名、都道府県名、市区町村名の順に1つだけ残した。", "", "[日本の地名]", "旧国名: " + " ".join(old), "都道府県名: " + " ".join(show(*v) for v in pref.values())]
    for area, ps in AREA.items():
        ts = []
        for a, y in (t for p in ps.split() for t in towns[p]):
            if a not in seen:
                seen.add(a)
                ts.append(show(a, FIX.get(a, y)))
        out.append(f"{area}: {' '.join(ts)}")
    f = Path(__file__).parents[1] / "native" / "data" / "japan.txt"
    f.write_text("\n".join(out) + "\n", encoding="utf8", newline="\n")
    print(f, len(old), len(pref), len(seen) - len(old) - len(pref) - len(DROP | NOUN))


main(sys.argv[1])
