"""地殻変動の出来事が、なぜ起きたか。起きた時点の計算の値から、短い文にする。

luck は、起きた時期や場所がどう決まったか。
  RULE   条件がそろえば必ず起きる（乱数を使わない）
  CHANCE 条件で起きやすさが変わり、時期や場所は乱数で決まる
  DICE   ほぼ乱数だけで決まる
  EARTH  時期を計算せず、地球の年代を借りて決めてある（生き物の節目。life.py）
理由は計算の中での理由で、地球で同じことが起きるときの原因がこれだけという意味ではない。"""
from __future__ import annotations

import numpy as np

RULE, CHANCE, DICE, EARTH = 0, 1, 2, 3


def span(my: float) -> str:
    """百万年 → 「2億2200万年」。"""
    n = int(round(my * 100))
    return (f"{n // 10000}億" if n >= 10000 else "") + (f"{n % 10000}万" if n % 10000 or n < 10000 else "") + "年"


def angle(a, b) -> float:
    """2つの軸の間の角度（度）。軸なので、向きの正負は区別しない。"""
    return float(np.degrees(np.arccos(min(1.0, abs(float(a @ b))))))


def top(I):
    return np.linalg.eigh(I)[1][:, 2]


def pole(old, now, fresh, gap) -> str:
    """真の極移動。old, now: 動く前と後の (沈んだ板, 底の熱い塊) による慣性モーメント。fresh: now の板のうち、動く間に沈んだ分。gap: 動く間で一番小さかった、1位と2位の軸の差。"""
    a = top(sum(old))
    turn = [(angle(top(sum(old) + fresh), a), "新しく沈み込んだ板の重さで"), (angle(top(now[0] - fresh + old[1]), a), "前に沈んだ板がマントルの深くへ落ちて重さの効き方が変わり、"),
            (angle(top(old[0] + now[1]), a), "マントルの底の熱い塊が育って")]                # それだけが変わったときに、安定な軸が動く角度
    turn.sort(reverse=True)
    s = f"{turn[0][1]}、".replace("、、", "、") + f"自転の安定な軸が{angle(top(sum(now)), a):.0f}度動いた"
    gap /= 0.78e-5
    return s + (f"。1位と2位の軸の差が地球の{max(gap, 0.01):.2g}倍まで縮まり、順位が入れかわりやすかった" if gap < 0.5 else "") + "。板の沈む場所しだいで、乱数は使わない"


def merge(km, my, v) -> str:
    return f"大陸どうしが約{round(km, -2):.0f}kmにわたって接し、{span(my)}押し合った" + ("。近づく動きがほぼ止まり、縫い合わさった" if v < 8 else f"。まだ年{v / 10:.1f}cmで近づいている")


def rift(warm, share, cold, heat, wide, plates, aim, lack) -> str:
    """分裂。cold, heat, wide: 割れやすさのうち、大陸の広さ、下にたまった熱、プレートの広さによる分。"""
    q = max((heat, 0), (cold, 1), (wide, 2))[1]
    s = [(f"大陸の下のマントルに熱がたまっていた（割れやすくなる目安の{warm / 0.25:.1f}倍）", "大陸が広く、割れやすかった（下の熱は少ない）", f"プレートが広すぎた（地表の{share:.0%}）")[q]]
    if lack > 1.25 or lack < 0.8:
        s.append(f"プレートが{plates}枚と、目安の{aim}枚より{'少なく、起きやすい' if lack > 1 else '多く、起きにくい'}時期（通常の{lack:.1f}倍）")
    return "。".join(s) + "。時期と割れ目の位置は乱数"


def crack(share, wide, heat, plates, aim, lack) -> str:
    """大陸を通らずに、海のプレートだけが割れたとき。"""
    s = [f"プレートが広すぎた（地表の{share:.0%}）" if wide >= heat else "大陸の下の熱で割れやすくなり、割れ目は薄くて弱い海の側を通った"]
    if lack > 1.25 or lack < 0.8:
        s.append(f"プレートが{plates}枚と、目安の{aim}枚より{'少なく、起きやすい' if lack > 1 else '多く、起きにくい'}時期（通常の{lack:.1f}倍）")
    return "。".join(s) + "。時期と割れ目の位置は乱数"


def trench(age, old, want) -> str:
    return f"約{span(round(age, -1))}たって冷えた海底が、重くなって沈み始めた。古い海底が全体の{old:.0%}あり、起きやすさは地球の{want:.1f}倍。時期と場所は乱数"


def plume(heat) -> str:
    where = "底の熱い塊の縁" if 0.15 < heat < 0.85 else "底の熱い塊の中" if heat >= 0.85 else "熱い塊から離れた所"
    return f"前のホットスポットが消え、マントルの{where}から新しい熱い柱が上がってきた。時期・場所・大きさは乱数"


def round2(x: float) -> str:
    """有効数字2桁。"""
    return f"{float(f'{x:.2g}'):.0f}"


def climate(now, old) -> str:
    """氷河時代と全球凍結の前後で、効いた変化。now, old: co2 ppm、volcano、wear、polar（緯度60度より高い所の陸の割合）、high（その陸の平均の高さ m）、pole（極が動いた角度）。"""
    colder = now["ice"] >= old["ice"]
    sign = 1 if colder else -1
    s = []
    r = now["co2"] / old["co2"]
    if sign * np.log(r) < -0.10:
        v, w = now["volcano"] / old["volcano"], now["wear"] / old["wear"]
        by = []
        if sign * np.log(v) < -0.05:
            by.append("火山活動の低下" if colder else "火山活動の活発化")
        if sign * np.log(w) > 0.05:
            by.append("山の侵食と風化の増加" if colder else "山の侵食と風化の減少")
        s.append((abs(np.log(r)) / 0.10, f"二酸化炭素が約{round2(old['co2'])}から{round2(now['co2'])}ppmに{'減った' if colder else '増えた'}" + (f"（{'、'.join(by)}）" if by else "")))
    d = now["polar"] - old["polar"]
    if sign * d > 0.03:
        s.append((abs(d) / 0.03, f"高緯度の陸が{old['polar']:.0%}から{now['polar']:.0%}に{'増えた' if colder else '減った'}" + (f"（極が{now['pole']:.0f}度移動）" if now["pole"] > 10 else "")))
    d = now["high"] - old["high"]
    if sign * d > 150:
        s.append((abs(d) / 150, f"高緯度の陸が{abs(d):.0f}m{'高く' if colder else '低く'}なった"))
    if not s:
        return "はっきりした変化はなく、氷が残るかどうかの境目をわずかに越えた"
    return "。".join(t for _, t in sorted(s, key=lambda x: -x[0])[:2])
