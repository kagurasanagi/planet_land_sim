"""戦国武将のような響きの人名（初期設定の people=1）。国と地名の付け方とは別に選べ、歴史の計算は変わらない。

  名字  日本の名字によくある漢字の組み合わせ。3割は、その家の出身地の地名（漢字2〜3字で、読みがひらがなのとき）
  諱    武将の名によく使われる漢字を2字組み合わせる。漢字ごとに、読みと、前に来るか後ろに来るかを持つ
  通字  同じ家では、諱の1字を代々受け継ぐ
  偏諱  君主や家臣が、主君の諱から1字をもらうことがある
  女性の君主は、名字と、女性の名の表から選んだ名。教皇と神権国の長は、名字を持たず、僧のような名（音読みの2字）
  通称（○○左衛門）、官職風の呼び名（○○守）、幼名、出家したあとの名は付けない。1人に名が2つ以上あると、年表で同じ人を追えなくなるため
実在の武将と同じ名になるものは、名字と諱の組み合わせの一覧で除く。有名な大名の名字と、諱だけで誰か分かるものも使わない。
選ぶ割合は、ここで決めた値（出典なし）。
"""
from __future__ import annotations

import re

from .forms import ELECTED, PAPAL, THEO
from .names import AVOID, FAMOUS

# 漢字、読み、位置（f=前、b=後ろ、*=両方）
SEI = [x.split(":") for x in """信:のぶ:* 長:なが:* 政:まさ:* 宗:むね:* 勝:かつ:* 義:よし:f 景:かげ:* 隆:たか:* 元:もと:* 晴:はる:* 輝:てる:* 氏:うじ:* 家:いえ:* 康:やす:* 忠:ただ:* 秀:ひで:* 吉:よし:* 利:とし:* 直:なお:*
重:しげ:* 清:きよ:* 正:まさ:* 行:ゆき:* 幸:ゆき:* 村:むら:* 昌:まさ:* 盛:もり:* 親:ちか:* 久:ひさ:* 高:たか:* 虎:とら:b 綱:つな:* 朝:とも:* 持:もち:* 満:みつ:* 尚:なお:f 貞:さだ:* 定:さだ:* 則:のり:* 範:のり:* 教:のり:f
通:みち:* 道:みち:f 広:ひろ:* 光:みつ:* 実:さね:* 真:さね:f 種:たね:* 時:とき:* 経:つね:* 頼:より:f 泰:やす:f 安:やす:* 資:すけ:* 助:すけ:b 俊:とし:f 茂:しげ:* 鎮:しげ:f 統:むね:* 祐:すけ:* 常:つね:f 成:なり:b 就:なり:b
倫:とも:b 春:はる:* 基:もと:* 房:ふさ:* 枝:えだ:b 辰:たつ:f 顕:あき:* 明:あき:* 澄:すみ:* 純:すみ:f 興:おき:* 弘:ひろ:f 昭:あき:b 為:ため:f 師:もろ:f 業:なり:b 憲:のり:* 知:とも:f 友:とも:* 豊:とよ:f 英:ひで:f 繁:しげ:*
国:くに:* 兼:かね:* 包:かね:b 継:つぐ:* 次:つぐ:b 嗣:つぐ:b 武:たけ:f 胤:たね:b 守:もり:b 衡:ひら:b 平:ひら:b 連:つら:b 貫:つら:b 季:すえ:* 仲:なか:f 員:かず:b 和:かず:f 数:かず:f""".split()]
# 名字の前の字と後ろの字
HEAD = [x.split(":") for x in """大:おお 小:お 中:なか 高:たか 松:まつ 竹:たけ 杉:すぎ 石:いし 岩:いわ 白:しら 黒:くろ 青:あお 赤:あか 長:なが 広:ひろ 深:ふか 浅:あさ 吉:よし 福:ふく 富:とみ 岡:おか 坂:さか 川:かわ 山:やま 森:もり 沢:さわ 水:みず
滝:たき 瀬:せ 北:きた 南:みなみ 西:にし 東:ひがし 藤:ふじ 桜:さくら 梅:うめ 栗:くり 柳:やなぎ 楠:くす 鳥:とり 鷲:わし 熊:くま 稲:いな 米:よね 金:かな 鬼:おに 宮:みや 寺:てら 堀:ほり 片:かた 横:よこ 荒:あら 秋:あき 朝:あさ 夏:なつ
若:わか 新:にい 古:ふる 細:ほそ 笹:ささ 柏:かしわ 菅:すが 芦:あし 椎:しい 榎:えの 桑:くわ 麻:あさ 塩:しお 砂:すな 雪:ゆき 風:かざ 影:かげ 星:ほし 月:つき 日:ひ 雲:くも 霧:きり 波:なみ 浪:なみ 磯:いそ 潮:しお 庭:にわ 牧:まき 矢:や 弓:ゆみ""".split()]
TAIL = [x.split(":") for x in """田:だ 田:だ 田:だ 川:かわ 川:かわ 山:やま 野:の 野:の 原:はら 原:はら 沢:さわ 村:むら 島:しま 崎:さき 岡:おか 谷:たに 井:い 井:い 木:き 瀬:せ 倉:くら 尾:お 本:もと 口:ぐち 林:ばやし 森:もり 坂:さか 塚:つか 浜:はま 津:つ
見:み 部:べ 越:こし 橋:はし 内:うち 根:ね 垣:がき 屋:や 江:え 波:なみ 平:ひら 戸:と 宮:みや 堀:ぼり 淵:ぶち 沼:ぬま 城:き 館:だて 関:せき 梨:なし 賀:が 名:な 保:ほ 代:しろ 羽:ば""".split()]
WOMEN = [x.split(":") for x in """千代:ちよ 菊:きく 鶴:つる 松:まつ 初:はつ 楓:かえで 琴:こと 雪:ゆき 蘭:らん 綾:あや 千鶴:ちづる 小夜:さよ 八重:やえ 志乃:しの 千草:ちぐさ 梢:こずえ 早苗:さなえ 桔梗:ききょう 葵:あおい 楠葉:くずは 霞:かすみ 渚:なぎさ 玉緒:たまお 真弓:まゆみ 珠:たま
花:はな 藤:ふじ 鈴:すず 露:つゆ 虎:とら 梅:うめ 萩:はぎ 若菜:わかな 浜:はま 波:なみ 茜:あかね 静:しず 巴:ともえ 京:きょう 絹:きぬ 律:りつ 瑠璃:るり 小萩:こはぎ 千歳:ちとせ 八千代:やちよ 初音:はつね 篠:しの 撫子:なでしこ 小雪:こゆき 百合:ゆり""".split()]
MONK_A = [x.split(":") for x in "顕:けん 証:しょう 教:きょう 妙:みょう 慈:じ 覚:かく 義:ぎ 玄:げん 円:えん 浄:じょう 宗:しゅう 月:げっ 快:かい 栄:えい 良:りょう 道:どう 智:ち 宥:ゆう 尊:そん 聖:しょう 祐:ゆう 光:こう 善:ぜん 静:じょう 澄:ちょう 源:げん 定:じょう 明:みょう".split()]
MONK_B = [x.split(":") for x in "恵:え 信:しん 俊:しゅん 祐:ゆう 賢:けん 山:ざん 雲:うん 順:じゅん 誉:よ 宝:ほう 深:しん 真:しん 継:けい 範:はん 澄:ちょう 算:さん 瑞:ずい 照:しょう 岳:がく 心:しん 応:おう 道:どう 聡:そう 海:かい 珍:ちん 忍:にん 弁:べん".split()]

# 使わない名字（大名や、歴史の本によく出る家）
CLANS = set("""織田 徳川 豊臣 武田 上杉 毛利 島津 伊達 北条 今川 足利 明智 羽柴 柴田 前田 石田 福島 黒田 松平 松永 竹中 浅井 浅野 長尾 吉川 大内 大友 朝倉 滝川 山内 大谷 片倉 大野 木村 北畠 小西 石川 高山 富田 岡部 水野 中川 中村 堀尾 宮部 島 龍造寺 鍋島
立花 高橋 長宗我部 真田 藤堂 加藤 池田 蒲生 森 丹羽 佐久間 佐竹 宇喜多 山県 馬場 内藤 山本 秋山 小山田 後藤 明石 三好 六角 山名 細川 斎藤 尼子 井伊 本多 榊原 酒井 鳥居 服部 大久保 平岩 最上 南部 津軽 相馬 蘆名 芦名 結城 里見 村上 小笠原 木曽 諏訪
朝比奈 岡崎 雑賀 鈴木 古田 千 九鬼 村田 長岡 稲葉 安藤 氏家 河尻 金森 佐々 不破 原田 平手 源 平 藤原 橘 菅原 楠木 新田 北山 吉良 大石 浪岡 安東 由利 戸沢 大崎 葛西 田村 二本松 白河 白川 宇都宮 那須 小山 千葉 正木 太田 成田 長野 小幡 安中 神保 椎名
畠山 遊佐 富樫 温井 浅利 飯富 板垣 甘利 横田 原 小畠 多田 三枝 穴山 仁科 保科 高梨 高坂 春日 直江 柿崎 宇佐美 甘粕 斎藤 本庄 色部 中条 新発田 安田 北信""".split())
# 諱だけで誰か分かるもの
GIVEN = set("""信長 秀吉 家康 政宗 元就 光秀 三成 幸村 信繁 利家 勝家 義元 氏康 義昭 信忠 信雄 信孝 秀頼 秀忠 秀次 秀長 家光 家綱 家重 家治 家定 家茂 家宣 義経 頼朝 頼家 実朝 清盛 重盛 正成 正行 尊氏 義満 義政 義輝 義久 義弘 義久 家久 歳久 隆元 元春 隆景 輝元 元親 盛親 晴信 信虎
勝頼 景虎 景勝 兼続 長政 久政 義景 長秀 恒興 輝政 一益 利益 直政 忠勝 康政 忠次 昌幸 信之 信幸 幸隆 高虎 清正 正則 行長 氏郷 宗麟 宗茂 鎮種 道雪 隆信 直茂 秀家 直家 久秀 長慶 早雲 氏綱 氏政 氏直 氏照 氏邦 義光 晴宗 輝宗 成実 景綱 村正 正宗 元康 忠興 藤孝 重治 孝高
嘉隆 秀満 道三 義龍 龍興 晴久 経久 義隆 晴賢 宗治 頼光 将門 純友 義仲 義貞 顕家 時宗 時頼 泰時 義時 時政 高時 政子 親房 師直 持氏 宗全 勝元 正信 正純 忠直 忠輝 頼宣 頼房 光圀 綱吉 吉宗 家斉 慶喜""".split())
# 上の一覧に入らない名字の、実在の人
REAL = set("""大島光義 大島澄月 長野業正 長井長弘 長井道利 長井利隆 長井規秀 長沼宗秀 長坂光堅 長坂信政 松田憲秀 松田康長 松井友閑 松井康之 松井興長 松浦隆信 松浦鎮信 松倉重政 松倉重信 松倉勝家 松下之綱 松下重綱 松本景繁 竹田永翁 竹内久盛 杉原家次 杉原長房 杉谷善住坊 石黒成綱 石母田景頼
岩成友通 岩城重隆 岩城常隆 岩城貞隆 岩井信能 岩松守純 岩松尚純 岩間大蔵 白石宗実 白石宗直 黒川晴氏 黒川清実 黒沢長顕 青木一重 青木重直 青木重兼 青木信時 青山忠成 青山忠俊 青山忠門 青山宗勝 赤松則村 赤松満祐 赤松政則 赤松義祐 赤松則房 赤松広通 赤井直正 赤井忠家 赤座直保 赤尾清綱 赤川元保
長谷川秀一 長束正家 広瀬景房 深沢勝光 深沢幸隆 深尾重良 浅利勝頼 浅利則祐 浅利信種 吉田兼見 吉田兼倶 吉田重政 吉田政重 吉田長利 吉田好寛 吉見正頼 吉見広頼 吉見広長 吉岡直綱 吉弘鎮信 吉弘統幸 吉弘鑑理 吉江景資 吉江宗信 福原貞俊 福原広俊 福原長堯 福留親政 富田信高 富田長繁 富田景政 富田重政
岡本政秀 岡本良勝 岡本頼氏 岡定俊 岡見治広 岡田重孝 岡田重善 岡田義同 岡田利世 坂井政尚 坂井久蔵 坂崎直盛 坂本晴 川田長親 川尻秀隆 川村重吉 山崎片家 山崎長徳 山崎家盛 山崎吉家 山口教継 山口教吉 山口正弘 山口重政 山口宗永 山口直友 山岡景隆 山岡景友 山岡景佐 山田宗昌 山田有信 山田有栄
山田重忠 山中長俊 山中幸盛 山中鹿介 山浦景国 山吉豊守 山家信成 山下氏勝 山路正国 山口軍八郎 森長可 森可成 森忠政 森岡 沢村吉重 沢井雄重 水原親憲 水谷正村 水谷勝俊 滝田 北郷時久 北郷忠相 北郷忠能 北郷三久 北村季吟 北川親孝 北川信愛 北川宣勝 北楯利長 南条元続 南条元忠 南条宗勝 西尾吉次 西尾忠永 西尾宗次 西村 東家
藤田信吉 藤田能登 藤林長門 藤井直次 桜井信定 桜井家次 梅津憲忠 梅津政景 梅原 栗山利安 栗山利章 栗山大膳 栗田寛久 柳生宗厳 柳生宗矩 柳生三厳 柳生利厳 柳沢吉保 楠見 鳥屋尾満栄 熊谷直実 熊谷信直 熊谷元直 熊谷直盛 熊沢 稲富祐直 稲富直家 米倉重継 金山 金井 鬼庭綱元 鬼庭良直 宮本武蔵 宮崎 宮城豊盛 宮沢
寺沢広高 寺沢堅高 寺島職定 寺田生家 寺田正家 堀田正盛 堀田正俊 堀田盛重 堀江景忠 堀内氏善 堀越公方 片山 片桐且元 片桐貞隆 横山長知 横山長隆 横田高松 横田康景 荒木村重 荒木村次 荒木氏綱 荒木元清 荒木重堅 荒川長実 秋月種実 秋月種長 秋月文種 秋田実季 秋元長朝 秋元泰朝 秋庭 朝倉宗滴 朝比奈泰朝 朝山
若山 若江 新井白石 新納忠元 新納忠増 新田義貞 新庄直頼 新庄直定 古川 古橋 細井 笹川 笹部 柏木 柏山明助 菅野 芦田信蕃 芦屋 桑山重晴 桑山一晴 桑山元晴 桑原 塩川長満 塩谷義孝 塩谷孝信 塩冶高貞 砂川 雪下 風間 影山 星野 月山富田 雲居 浪川 牧野成定 牧野康成 牧野忠成 牧野信成 矢野 矢部 矢沢頼綱 矢沢頼康
中山家範 中山信吉 中山勝時 中島可之助 中島元行 中西 中井正清 中江藤樹 中条景泰 中条藤資 中野宗時 中根正盛 高木清秀 高木正次 高力清長 高力忠房 高田 高原 高野 高松 高井 大河内政綱 大河内秀綱 大河内信綱 大道寺政繁 大道寺直次 大崎義隆 大熊朝秀 大村純忠 大村喜前 大村由己 大島 大井貞隆 大井貞清 大須賀康高 大須賀忠政 大関高増
大田原資清 大田原晴清 大場 大森藤頼 大森氏頼 大宝寺義氏 大宝寺義増 小川祐忠 小野鎮幸 小野忠明 小野寺義道 小野寺輝道 小堀政一 小堀正次 小寺政職 小田氏治 小田政治 小島職鎮 小島弥太郎 小出秀政 小出吉政 小出吉英 小梁川宗朝 小栗忠順 小幡憲重 小幡信貞 小幡景憲 小倉実隆 小原鎮実 小松 小林""".split())
KANJI, HIRA = re.compile("[一-龥々]{2,3}"), re.compile("[ぁ-ゖー]+")
LORD = {"朝貢", "属国", "封土"}


class Samurai:
    """人名を作る。君主と家臣を始まった順に見て、家ごとに名字と通字を決める。"""

    def __init__(self, C):
        self.C, self.used, self.home, self.taken = C, set(), {}, {}
        self.gift = {}                                                       # 1字をもらった行 ("rg" か "rt", 行) → くれた君主の行
        self.front, self.back = [x for x in SEI if x[2] != "b"], [x for x in SEI if x[2] != "f"]

    def family(self, g, u, cell, y):
        """家の (名字, 読み)。同じ国では、ほかの家と違うものにする。"""
        C, town = self.C, None
        if cell is not None:
            n = C.town_at(cell, y)
            if KANJI.fullmatch(n.text) and HIRA.fullmatch(n.yomi):
                town = n.text, n.yomi
        for i in range(60):
            if town and i < 2 and g.random() < 0.3:
                x = town
            else:
                a, b = HEAD[g.integers(len(HEAD))], TAIL[g.integers(len(TAIL))]
                x = a[0] + b[0], a[1] + b[1]
                if a[0] == b[0] or x[0] in ("長谷", "日本", "大平", "中国", "日田", "夏木"):
                    continue
            if x[0] not in CLANS and x[0] not in AVOID and x[0] not in FAMOUS and (u, x[0]) not in self.taken:
                break
        self.taken[(u, x[0])] = True
        return x

    def house(self, key, u, cell, y):
        """家の [名字, 読み, 通字]。"""
        if key not in self.home:
            g = self.C.N.rng(12, 0 if key[0] == "h" else 1 if key[0] == "d" else 2, key[1])
            self.home[key] = [*self.family(g, u, cell, y), SEI[g.integers(len(SEI))]]
        return self.home[key]

    def given(self, g, sur, mark=None, gift=None):
        """諱 (字, 読み)。mark: 家の通字。gift: もらった1字（前に置く）。"""
        for i in range(200):
            a, b = self.front[g.integers(len(self.front))], self.back[g.integers(len(self.back))]
            if i < 120:
                if gift and gift[2] != "b":
                    a = gift
                    if mark and mark[2] != "f":
                        b = mark if i < 20 else b
                elif mark:
                    if mark[2] == "f" or mark[2] == "*" and g.random() < 0.5:
                        a = mark
                    else:
                        b = mark
            x = a[0] + b[0]
            if a[1] != b[1] and x not in GIVEN and sur + x not in REAL and sur + x not in self.used:
                break
        self.used.add(sur + x)
        return x, a[1] + b[1], (a, b)

    def other(self, g, sur, A, B=None):
        """女性の名と、僧の名。同じ名がもうあれば、ほかを探す。"""
        for _ in range(300):
            a = A[g.integers(len(A))]
            b = B[g.integers(len(B))] if B else ("", "")
            x = a[0] + b[0]
            if sur + x not in self.used and a[0] != b[0] and x not in ("顕如", "教信", "円珍", "覚心"):
                break
        self.used.add(sur + x)
        return x, a[1] + b[1], ()

    def run(self):
        """(君主の (名, 王朝の名), 君主の読み, 家臣の (名, 家名), 家臣の読み)"""
        C, st = self.C, self.C.st
        R, P, H = st.rulers, st.court.people, st.court.houses
        where = {int(c): k for k, c in enumerate(st.cell)}
        lords = {}
        for kind, a, b, t0, t1 in st.wars.pacts:
            if st_kind(kind) in LORD:
                lords.setdefault(a, []).append((t0, t1, b))                   # a が b に従う
        row = [None] * len(R.reign)
        man = [None] * len(P)                                                # (名字, 読み, 諱, 読み, 字)
        todo = sorted([(p[2], 1, i) for i, p in enumerate(P)] + [(r[2] * 12 + r[17], 0, i) for i, r in enumerate(R.reign)])
        now, last = {}, {}                                                   # 国 → いまの君主の行、王朝 → 最後の君主の行

        def serve(i):
            """家臣の名を決める。君主になった人は、仕え始めの行より先に見ることがある。"""
            if man[i] is None:
                p = P[i]
                if p[19] >= 0:                                               # 国号が替わっても、同じ人
                    man[i] = serve(p[19])
                    return man[i]
                g = C.N.rng(14, i)
                h = self.house(("h", p[5]), p[0], where.get(H[p[5]][2]), H[p[5]][1])
                up = now.get(p[0], -1)
                gift = self.share(g, up, row) if up >= 0 and row[up] and g.random() < 0.15 else None
                man[i] = (h[0], h[1], *self.given(g, h[0], h[2] if g.random() < 0.7 else None, gift))
                if gift and gift in man[i][4]:
                    self.gift[("rt", i)] = up
            return man[i]
        for _, k, i in todo:
            if k:
                serve(i)
                continue
            g = C.N.rng(13, i)
            r = R.reign[i]
            u, dyn, sex, form = r[0], r[1], r[5], r[16]
            now[u] = i
            if r[12] == 6 and dyn in last:                                   # 同君連合: 上の国の君主と同じ人
                row[i] = row[last[dyn]]
                continue
            if r[19] >= 0:                                                   # 家臣だった人は、そのときの名のまま
                row[i] = serve(r[19])
                self.home.setdefault(self.key(R, dyn), [row[i][0], row[i][1], SEI[g.integers(len(SEI))]])
            elif form in (PAPAL, THEO):
                row[i] = ("", "", *self.other(g, "", MONK_A, MONK_B))
            else:
                h = self.house(("p", i) if form in ELECTED else self.key(R, dyn), u, int(R.dynasty[dyn][3]) if 0 <= R.dynasty[dyn][3] < st.K else None, r[2])
                if sex:
                    row[i] = (h[0], h[1], *self.other(g, h[0], WOMEN))
                else:
                    gift, up = None, next((a for t0, t1, a in lords.get(u, ()) if t0 <= r[2] + r[17] / 12 <= t1), None)
                    up = now.get(up, -1)
                    if up >= 0 and row[up] and row[up][4] and g.random() < 0.3:
                        gift = self.share(g, up, row)
                    row[i] = (h[0], h[1], *self.given(g, h[0], h[2] if g.random() < 0.8 else None, gift))
                    if gift and gift in row[i][4]:
                        self.gift[("rg", i)] = up
            last[dyn] = i
        clan = lambda i: self.home[self.key(R, R.reign[i][1])][0] + "氏" if R.reign[i][16] not in ELECTED and self.key(R, R.reign[i][1]) in self.home else ""
        return ([(a[0] + a[2], clan(i)) for i, a in enumerate(row)], [a[1] + a[3] for a in row], [(a[2], a[0]) for a in man], [a[1] + a[3] for a in man])

    @staticmethod
    def key(R, dyn):
        h = R.dynasty[dyn][4]
        return ("h", h) if h >= 0 else ("d", dyn)

    @staticmethod
    def share(g, up, row):
        """主君の諱から、もらう1字。前に置ける字だけ。"""
        x = [c for c in row[up][4] if c[2] != "b"]
        return x[g.integers(len(x))] if x else None


def st_kind(k):
    from .wars import PACT
    return k if isinstance(k, str) else PACT[k]
