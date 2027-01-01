"""惑星の初期設定。計算を始める前に決め、計算のあいだは変えない。何も変えなければ地球の値。"""
from __future__ import annotations

import hashlib
import unicodedata
from dataclasses import dataclass, fields


@dataclass
class Setting:
    name: str = ""                   # 惑星の名前
    seed: str = ""                   # 好きな文字や数字（空でもよい）
    total: float = 1000.0            # 大地の歴史の長さ 百万年
    plates: int = 14                 # はじめのプレートの枚数（その後も、この枚数へ近づく）
    continents: float = 0.40         # はじめの大陸地殻の面積（大陸棚を含む。地球は約0.40）
    water: float = 1.0               # 海水の量（地球を1とする）
    hotspots: int = 36               # マントルから熱いかたまりが上がる所の数
    erosion: float = 1.0             # 川の侵食の強さ（地球に合わせた値を1とする）
    stiff: float = 30.0              # 下部マントルの硬さ（上部を1とする）
    star: float = 1.0                # 目的の時代の恒星の明るさ（太陽を1とする）
    tilt: float = 23.44              # 自転軸の傾き 度
    naming: int = 0                  # 名前の付け方。0 = 言語の単語から、1 = 日本語の一般名詞から（乱数の種には入れないので、歴史は変わらない）
    people: int = 0                  # 人名の付け方。0 = 国や町と同じ、1 = 戦国武将風（これも、歴史は変わらない）

    LIMITS = dict(total=(50, 3000), plates=(5, 30), continents=(0.10, 0.70), water=(0.2, 2.0), hotspots=(4, 80), erosion=(0.1, 5.0),
                  stiff=(1.0, 100.0), star=(0.85, 1.15), tilt=(0.0, 60.0), naming=(0, 1), people=(0, 1))

    @classmethod
    def of(cls, d: dict) -> "Setting":
        """辞書から作る。範囲の外の値は、範囲の端にそろえる。"""
        s = cls()
        for f in fields(cls):
            if f.name in d and d[f.name] is not None:
                v = d[f.name]
                if f.name in cls.LIMITS:
                    lo, hi = cls.LIMITS[f.name]
                    v = type(getattr(s, f.name))(min(max(float(v), lo), hi))
                setattr(s, f.name, str(v) if f.name in ("name", "seed") else v)
        return s

    def number(self) -> int:
        """名前とシードから決まる、乱数の種。同じ名前と同じシードなら、いつも同じ惑星になる。"""
        n, s = (unicodedata.normalize("NFKC", v).strip() for v in (self.name, self.seed))
        if not n:                                                      # 名前がなく、シードが整数なら、その数をそのまま使う（これまでの --seed と同じ）
            try:
                return abs(int(s or "1")) % 2 ** 31
            except ValueError:
                pass
        return int.from_bytes(hashlib.sha256(f"{n}\n{s}".encode()).digest()[:4], "big") % 2 ** 31


HERE = Setting()                     # いま計算している惑星


def use(s: Setting) -> Setting:
    for f in fields(s):
        setattr(HERE, f.name, getattr(s, f.name))
    return HERE
