"""生き物を大きく減らす出来事: 巨大噴火による急な温暖化、急な寒冷化と全球凍結、小惑星の衝突、近くの超新星、ガンマ線バースト。

  1. 大陸の巨大噴火 : 消える割合は、噴火の速さとの統計（Green et al. 2022、life.py の extinction）。
     噴き出した二酸化炭素で気温がどれだけ上がるかは、その時代の太陽と大陸で、気温の式を解いて求める
  2. 急な寒冷化     : 氷河時代に入り、はじめての氷期で冷えた幅が大きいほど減る（Kaiho 2022: 全球平均で約7℃を超えると、属の35%以上）
  3. 小惑星の衝突   : 直径5kmを超えるものが10億年に約25回（Nesvorny et al. 2021）。大きさと、落ちた場所の岩で、減り方が変わる
  4. 超新星         : 20パーセク（約65光年）以内で10億年に約2.5回（Quintana et al. 2025）。オゾン層が薄くなり、紫外線が強まる
  5. ガンマ線バースト: 地球に届くエネルギーごとの回数は Piran & Jimenez 2014、オゾンの減り方は Thomas et al. 2005
  6. 恒星の接近     : 3000天文単位以内で10億年に約4回（Bailer-Jones et al. 2018 の 1パーセク以内の回数から）。彗星が乱され、しばらく衝突が増える
どれも数十万年より短く、地質時代の1ステップ（200万年）の間に元へ戻る。そこで、長期の気候と大陸の動きには影響させず、
生き物の多様さと記録だけを変える。乱数も専用のものを使う。
回数は論文の値だが、「どれだけ起きれば何割が消えるか」には確かな式がない。「自分で決めた」と書いた値は、地球の実例に合うように決めた仮のもの。
消える割合は、化石がよく残る海の動物の属で数える（life.py）。陸の生き物は数えていない。
"""
from __future__ import annotations

import numpy as np

from .life import ANIMALS, extinction
from .why import CHANCE, DICE, round2

LY = 3.2616                                                    # 1パーセクは何光年か
CLASSES = ((4.6, "シベリア・トラップを超える規模"), (3.1, "シベリア・トラップ級"), (2.3, "中央大西洋の巨大噴火級"), (1.3, "デカン・トラップ級"), (0.0, ""))      # 溶岩 km3/年（Green et al. 2022 の図から: 約3.4、2.8、1.7）
ROCK = {"thick": 1.0, "land": 0.4, "sea": 0.25}                # 落ちた場所による、威力の倍率（自分で決めた）。大量絶滅になるのは、硫黄とすすを大量に出す厚い堆積岩（地表の約13%）に落ちたときだけとする計算がある（Kaiho & Oshima 2017）


def rank(r) -> str:
    """噴火の規模の呼び名。r: 溶岩 km3/年。"""
    return next(n for a, n in CLASSES if r >= a)


def gas(r) -> float:
    """噴火で大気に増える二酸化炭素 ppm。

    シベリア級の約2080ppm（426→2507。Wu et al. 2021）に合わせた。速さの2乗に比例させたのは自分で決めた式で、中央大西洋級で約1.7倍、
    デカン級で約2〜3℃となり、地球の記録（約2倍、2〜4℃）に近い。ゆっくり出た分は、噴火の間に海と岩が吸う。"""
    return float(min(2080.0 * (r / 3.4) ** 2, 8000.0))


def airless(warm) -> float:
    """海の酸素が減る割合。warm: 上がった気温の全球平均 ℃。シベリア級で76%減（Penn et al. 2018）に合わせた、自分で決めた式。"""
    return float(1 - np.exp(-0.16 * max(warm, 0.0)))


def shiver(cool) -> float:
    """急な寒冷化で消える属の割合。cool: 下がった気温の全球平均 ℃。

    7℃で35%、10℃で約46%（Kaiho 2022 のオルドビス紀末 40〜52%）。5℃では約1割（石炭紀の氷河時代の始まりは13〜15%。Stanley 2016）。間は自分で決めた。"""
    return float(np.interp(cool, (4.0, 5.0, 7.0, 10.0, 20.0), (0.0, 0.10, 0.35, 0.46, 0.70)))


FREEZE = 0.75                                                  # 全球凍結で消える割合。動物がいる時代の実例はないので、自分で決めた


def crater(d) -> float:
    """クレーターの直径 km。d: 小惑星の直径 km。約11kmで180km（白亜紀末のチクシュルーブ）。"""
    return 180.0 * (d / 11.0) ** 0.9


def strike(d, rock) -> float:
    """衝突で消える属の割合。直径10kmが厚い堆積岩に落ちて40%（白亜紀末）、上限は60%。直径100km未満のクレーターでは、地球の絶滅との関係が見つからない。"""
    e = 0.60 * (1 - np.exp(-1.1 * (d / 10.0) ** 4)) * ROCK[rock]
    return float(e if e > 0.05 else 0.0)


def ozone_nova(pc) -> float:
    """超新星で減るオゾンの割合（全球平均）。10〜20パーセクで約62〜65%、100パーセクで2%。50パーセクは、17%と10%の2つの計算の間をとる。"""
    return float(np.interp(np.log(pc), np.log((10.0, 20.0, 50.0, 100.0)), (0.65, 0.62, 0.135, 0.02)))


def ozone_burst(kj) -> float:
    """ガンマ線バーストで減るオゾンの割合（全球平均）。kj: 届いたエネルギー kJ/m2。"""
    return float(np.interp(np.log(kj), np.log((10.0, 100.0, 1000.0)), (0.145, 0.33, 0.65)))


def scorch(ozone, near=1.0) -> float:
    """紫外線で消える属の割合。絶滅を起こした証拠はまだないので、控えめに決めた。オゾンが約半分になると、紫外線は約2倍。"""
    return float(np.interp(ozone, (0.45, 0.62, 0.65), (0.0, 0.15, 0.30))) * near


NOVA, NOVA_PC = 2.5e-3, 30.0                                   # 20パーセク以内の回数 /Myr と、記録する距離
BURST = ((10.0, 100.0, 1000.0, 3000.0), (6.0e-3, 1.39e-3, 8.2e-5, 1.2e-5))      # 届くエネルギー kJ/m2 と、それを超える回数 /Myr（5億年で95%、50%、4%から）
ROCKS, ROCK_KM = 0.025, 5.0                                    # 直径5kmを超える小惑星の衝突 /Myr
STARS, STAR_AU = 4.2e-3, 3000.0


class Perils:
    """時刻を進めながら、上の出来事を起こす。消える割合をためておき、history（pipeline.py）が生き物の多様さから引く。"""

    def __init__(self, seed):
        self.rng = np.random.default_rng(seed + 7002)
        self.toll = []                                         # この回に効いた原因: (消える割合, 理由の文)
        self.comets = []                                       # 恒星の接近で乱され、これから落ちてくる彗星の時刻
        self.jolt, self.puff = 0.0, 0.0                        # 記録と記録の間で一番大きい、短い気温の変化 ℃ と、二酸化炭素の頂点 ppm

    def hit(self, share, text):
        if share > 0:
            self.toll.append((share, text))

    def jump(self, dT, co2=0.0):
        self.jolt = dT if abs(dT) > abs(self.jolt) else self.jolt
        self.puff = max(self.puff, co2)

    def take(self):
        """消える割合の合計と、大量絶滅のときの理由の文。"""
        toll, self.toll = sorted(self.toll, reverse=True), []
        lost = 1 - float(np.prod([1 - a for a, _ in toll]))
        more = [t for a, t in toll[1:] if a > 0.08]
        return lost, "".join(t for _, t in toll[:1]) + (f"。{'、'.join(more)}も重なった" if more else "")

    # ---- それぞれの出来事 --------------------------------------------------
    @staticmethod
    def then(text, share, alive):
        """その後の影響の文。"""
        return text + (f"。海の動物の属の約{share:.0%}が消失" if alive and share > 0 else "。生き物への影響は小さい" if alive else "")

    def erupt(self, T, r, land, event):
        """巨大噴火。r: 溶岩 km3/年、land: 大陸の上か、event: 記録（小さい噴火ではない）。"""
        g, alive = T.ages, T.life.total - T.t <= ANIMALS
        if not land:                                           # 絶滅との関係が見つかっているのは、大陸の噴火だけ
            if event:
                event["then"] = "海の中の噴火で、気候と生き物への影響は小さい"
            return
        top = g.co2 + gas(r)
        warm = 0.0 if g.frozen else g.probe(top)
        dead = extinction(r) if event else 0.0
        self.jump(warm, top)
        air = airless(warm)
        if event:
            s = f"二酸化炭素が約{round2(g.co2)}から{round2(top)}ppmに増え" + (f"、数十万年にわたって気温が約{warm:.1f}℃上がった" if warm > 0.3 else "たが、凍った惑星を溶かすほどではなかった" if g.frozen else "た")
            if warm < 0.5 and not g.frozen:
                s = f"もともと二酸化炭素が多い時代（約{round2(g.co2)}ppm）で、噴き出した分による温暖化は小さかった" if g.co2 > 3000 else "噴き出した二酸化炭素は少なく、温暖化は小さかった"
            s += f"。海の酸素が約{air:.0%}減り、{'広い範囲が酸欠になった' if air > 0.6 else '所々で酸欠になった'}" if air > 0.3 else ""
            if alive and dead > 0 and warm < 0.5:                # 消える割合は噴火の規模との統計なので、気温がほとんど変わらなくても0にはならない
                s += "が、火山ガスで環境が悪化した"
            event["then"] = self.then(s, dead, alive)
        kind = rank(r)
        self.hit(dead, f"大陸での巨大噴火（{kind + '、' if kind else ''}溶岩 約{r:.1f} km³/年）による、" + ("急な温暖化と海の酸欠" if air > 0.3 else "急な温暖化" if warm >= 0.5 else "火山ガスでの環境の悪化"))

    def impact(self, T, t, comet=False):
        rng = self.rng
        d = min(ROCK_KM * rng.uniform(1e-3, 1) ** (-1 / 3), 40.0)
        x = rng.normal(size=3)
        x /= np.linalg.norm(x)
        c = int((T.m.pos_np @ x).argmax())
        z = float(T.z.numpy()[c] - T.sea)
        land = T.kind.numpy()[c] == 1
        rock = "sea" if not land else "thick" if T.sed.numpy()[c] > 2.0 else "land"
        dead, hole = strike(d, rock), crater(d)
        cool = 10.0 * (d / 10.0) * ROCK[rock]
        where = {"thick": "厚い堆積岩の上に落ち、硫黄とすすが空をおおった", "land": "古く硬い岩の上に落ち、硫黄とすすは少なかった", "sea": "深い海に落ち、巻き上がったちりは少なかった"}[rock]
        s = (f"直径約{round(hole, -1):.0f}kmのクレーターができた。" if land else "大津波が海岸をおそった。") + where + f"。日光がさえぎられ、数年間、気温が約{cool:.0f}℃下がった"
        alive = T.life.total - t <= ANIMALS
        self.jump(-cool)
        name = "彗星" if comet else "小惑星"
        T.note("impact", f"{name}の衝突（直径 約{d:.0f}km、{'陸' if z > 0 else '浅い海' if land else '海'}）", x, t=t, size=round(hole if land else 0.0), then=self.then(s, dead, alive), luck=CHANCE if comet else DICE,
               why="恒星の接近で乱された彗星が、惑星に向かってきた。時期・場所・大きさは乱数" if comet else "小惑星の軌道が、偶然に惑星と交わった。時期・場所・大きさは乱数")
        if alive:
            self.hit(dead, f"直径約{d:.0f}kmの{name}の衝突による、数年の闇と寒さ")

    def nova(self, T, t):
        pc = NOVA_PC * self.rng.uniform(0.004, 1) ** (1 / 3)
        o = ozone_nova(max(pc, 10.0))
        dead, alive = scorch(o, float(np.interp(pc, (5, 10), (1.8, 1.0)))), T.life.total - t <= ANIMALS
        T.note("nova", f"近くの超新星爆発（約{pc * LY:.0f}光年）", t=t, then=self.then(f"オゾン層が約{o:.0%}失われ、数百〜数千年のあいだ紫外線が強まった", dead, alive),
               why="寿命の尽きた重い恒星が、近くにあった。時期と距離は乱数", luck=DICE)
        if alive:
            self.hit(dead, f"約{pc * LY:.0f}光年先の超新星爆発による、オゾン層の破壊と強い紫外線")

    def burst(self, T, t):
        a, n = np.log(BURST[0]), np.log(BURST[1])
        top = np.interp(np.log(30.0), a, n)
        kj = float(np.exp(np.interp(max(top + np.log(self.rng.uniform(1e-6, 1)), n[-1]), n[::-1], a[::-1])))
        o = ozone_burst(kj)
        dead, alive = scorch(o), T.life.total - t <= ANIMALS
        T.note("burst", f"ガンマ線バーストの直撃（約{round2(kj)} kJ/m²）", t=t, then=self.then(f"数秒の閃光で、オゾン層が約{o:.0%}失われ、約10年にわたって紫外線が強まった", dead, alive),
               why="銀河の中の遠い恒星の爆発で、放たれたビームが偶然こちらを向いていた。時期と強さは乱数", luck=DICE)
        if alive:
            self.hit(dead, "ガンマ線バーストによる、オゾン層の破壊と強い紫外線")

    def visitor(self, T, t):
        """恒星の接近。惑星の軌道はほとんど変わらない（100天文単位以内でも約92%は今に近いまま。Raymond et al. 2024）。"""
        au = STAR_AU * self.rng.uniform(0.001, 1) ** 0.5
        mass, speed = float(np.clip(self.rng.lognormal(np.log(0.35), 0.7), 0.08, 3.0)), self.rng.uniform(20, 60)
        kick = 1774.0 * mass / (au * speed) * 1000.0           # 太陽が受ける速度の変化 m/s（Fouchard et al.、Kaib & Quinn 2009）
        n = int(self.rng.poisson(min(0.25 * kick / 17.5, 3.0)))        # 直径5kmを超える彗星の数。2km超が最強の群れで2〜3個という値から決めた
        self.comets += [round(t + float(self.rng.uniform(0.2, 3.0)), 1) for _ in range(n)]
        s = f"約{au * 1.496e8 / 9.461e12:.2f}光年（{round(au, -2):.0f}天文単位）まで近づいた" if au >= 100 else f"約{round(au):.0f}天文単位まで近づいた"
        T.note("star", f"恒星の接近（太陽の約{mass:.1f}倍の重さ）", t=t, then=s + "。惑星の軌道は変わらず、" + ("外側の彗星の群れが乱され、衝突が増えた" if n else "彗星の群れが少し乱れただけだった"),
               why="銀河の中を動く恒星が、偶然に近くを通った。時期と距離は乱数", luck=DICE)

    def step(self, T, dt):
        """T.t までの dt 百万年に起きた、宇宙からの出来事。"""
        rng, t0 = self.rng, T.t - dt
        todo = [(t, self.impact, True) for t in self.comets if t <= T.t]
        self.comets = [t for t in self.comets if t > T.t]
        for rate, f in ((ROCKS, self.impact), (NOVA * (NOVA_PC / 20) ** 3, self.nova), (float(np.exp(np.interp(np.log(30.0), np.log(BURST[0]), np.log(BURST[1])))), self.burst), (STARS, self.visitor)):
            todo += [(round(t0 + float(rng.uniform(0, dt)), 1), f) for _ in range(rng.poisson(rate * dt))]
        for t, f, *k in sorted(todo, key=lambda q: q[0]):
            if t >= 0:
                f(T, t, *k)
