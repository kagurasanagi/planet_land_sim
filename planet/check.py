"""大地の歴史が、地球らしいかを確かめる。

    uv run python -m planet.check 28 29 30          # 種28〜30で判定する（本番と同じ約30kmの格子）
    uv run python -m planet.check 1 2 3 --f 64      # 種1〜3（調整に使う種）を、粗い格子で下見する

目標の範囲は、係数を調整する前に、地球の値から決めた。調整には種1〜3だけを使い、合否は調整に使っていない種で見る。
種4〜21は、直しの途中や前の版の判定で結果を見たので、もう判定には使わない。
粗い格子では山の高さなどが少し違うので、合否は本番の格子で見る。
陸の割合や高さなどの地形の値は、地球の地形を同じ格子にならし、同じ数え方で求めた値と比べる。
プレートの動きは少しの違いで大きく変わるので、1つの種ではなく、平均で比べる。
"""
from __future__ import annotations

import argparse
import json
import subprocess
import sys
import time

import numpy as np

from .mesh import get_mesh

# 名前: (説明, 地球の値, 下限, 上限, 種ごとの値のまとめ方)。範囲は、地球の値の幅か、±35〜50% を目安に決めた
GOALS = dict(
    land=("陸の割合", "0.29", 0.22, 0.34, "平均"),
    height=("陸の平均の高さ m（南極とグリーンランドを除く）", None, 0.65, 1.35, "平均"),
    high2=("2000m を超える割合 %（同上）", None, 0.5, 1.6, "平均"),
    high3=("3000m を超える割合 %（同上）", None, 0.4, 1.7, "平均"),
    near=("2000m を超える山地から 100〜300km の所の高さ m（同上）", None, 0.65, 1.35, "平均"),
    wear=("陸から海へ出る土砂 km³/年", "2（過去5億年の地層）〜8（今の自然の川）", 2.0, 8.0, "平均"),
    close=("境界で縮む面積 km²/年", "3.5（Bird 2003 の公開データの集計）", 2.3, 4.7, "平均"),
    speed=("プレートの速さ km/百万年", "約45", 30.0, 65.0, "平均"),
    floor=("海底の平均の年齢 百万年", "64", 40.0, 85.0, "平均"),
    crust=("大陸地殻の体積の変化 %", "ほぼ釣り合い", -15.0, 15.0, "平均"),
    super=("超大陸のある時間 %", "20〜45（パンゲア、ロディニア）", 12.0, 55.0, "平均"),
    longest=("一番長く続いた超大陸 百万年", "150（パンゲア）〜470（ヌーナの長い見積もり）", 80.0, 500.0, "最大"),
    tpw=("真の極移動の速さ 度/百万年", "0.34±0.14（過去3.2億年）", 0.1, 0.7, "平均"),
    fast=("極移動が1度/百万年を超える時間 %", "過去3.2億年では0", 0.0, 12.0, "平均"),
    ice=("間氷期にも氷床が残る時代 %", "20〜30", 5.0, 50.0, "平均"),
    snow=("全球凍結の時間 %", "約7（7.2億〜6.35億年前）", 0.0, 15.0, "平均"),
    fall=("氷期の海面の下がり方の最大 m（全球凍結を除く）", "130（最近）、60〜120（古生代後期）", 40.0, 250.0, "最大"),
)


def shape(z, m, ok):
    """地形の値。z: 海面からの高さ、ok: 数える陸。"""
    nb, a, on = np.maximum(m.nb_np, 0), m.area_np, (z > 0) & ok
    far = np.where((z > 2000) & ok, 0.0, 1e9)
    for _ in range(int(400 / m.dx_km) + 1):
        far = np.minimum(far, np.where(m.nb_np >= 0, far[nb], 1e9).min(1) + m.dx_km)
    share = lambda k: 100 * a[k & on].sum() / a[on].sum()
    ring = on & (far >= 100) & (far < 300)
    return dict(height=np.average(z[on], weights=a[on]), high2=share(z > 2000), high3=share(z > 3000),
                near=np.average(z[ring], weights=a[ring]) if ring.any() else np.nan)


def earth_shape(f):
    from .earth import earth_topo
    m = get_mesh(f)
    la, lo = np.rad2deg(m.lat), np.rad2deg(m.lon)
    return shape(earth_topo(f).astype(float), m, (la > -60) & ~((la > 59) & (lo > -73) & (lo < -12)))


def run(seed, f, total, opts):
    from .pipeline import make_tectonics
    t0 = time.time()
    T = make_tectonics(f, seed, total, tune=opts)
    every, v0, R = 5, T.stats()["vol"], []
    area = 0.0
    while T.t < total:
        T.step()
        area += T.closure()
        if T.step_no % every:
            continue
        d, g = T.stats(), T.ages
        R.append(shape(T.z.numpy() - T.sea, T.m, True) | dict(
            land=d["land"], wear=T.surface.s.denudation(T.par.dt * T.par.erosion_every * 1e6)[1], close=area / every / 1e6, speed=d["vrms"], floor=d["ocean_age"],
            crust=100 * (d["vol"] / v0 - 1), super=100.0 * T.super, tpw=T.mantle.shift(T.t - 10, T.t) / 10, ice=100.0 * (g.house and not g.frozen),
            snow=100.0 * g.frozen, fall=0.0 if g.frozen else d["drop"], t=T.t, share=T.share, co2=g.co2, temp=g.mean))
        area = 0.0
    S = {k: np.array([r[k] for r in R], float) for k in R[0]}
    out = {k: float(np.nanmean(S[k])) for k in GOALS if k in S}
    long = n = 0
    for s in S["super"] > 0:
        n = n + every if s else 0
        long = max(long, n)
    out |= dict(crust=float(S["crust"][-1]), longest=float(long), fast=float(100 * (S["tpw"] > 1).mean()), fall=float(S["fall"].max()))
    return dict(seed=seed, out=out, wall=time.time() - t0, events=[(round(e["t"]), e["text"]) for e in T.event_list() if e["kind"] in ("super", "snow", "ice", "death")],
                series={k: np.round(S[k][3::8], 2).tolist() for k in ("share", "height", "wear", "fall", "temp")})


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("seeds", type=int, nargs="+")
    a.add_argument("--f", type=int, default=256)
    a.add_argument("--total", type=float, default=1000)
    a.add_argument("--set", nargs="*", default=[], metavar="名前=値", help="係数を変えて試す")
    a.add_argument("--jobs", type=int, default=3)
    a.add_argument("--one", action="store_true", help=argparse.SUPPRESS)
    o = a.parse_args()
    sys.stdout.reconfigure(encoding="utf8")
    if o.one:                                              # 1つの種を計算して、最後の行に結果を書く
        opts = {k: float(v) for k, v in (s.split("=") for s in o.set)}
        print(json.dumps(run(o.seeds[0], o.f, o.total, opts), ensure_ascii=False))
        return 0
    todo, going, res = list(o.seeds), [], []
    while todo or going:                                   # 種ごとに別のプロセスで、並べて計算する
        while todo and len(going) < o.jobs:
            s = todo.pop(0)
            cmd = [sys.executable, "-m", "planet.check", str(s), "--one", "--f", str(o.f), "--total", str(o.total), "--set", *o.set]
            going.append(subprocess.Popen(cmd, stdout=subprocess.PIPE, encoding="utf8"))
        p = going.pop(0)
        text, _ = p.communicate()
        if p.returncode:
            raise SystemExit("計算が途中で止まりました")
        res.append(json.loads(text.strip().splitlines()[-1]))
    E, bad = earth_shape(o.f), 0
    print(f"格子 {o.f}、{o.total:.0f}百万年", " ".join(o.set))
    for k, (name, earth, lo, hi, how) in GOALS.items():
        v = np.array([r["out"][k] for r in res])
        x = v.max() if how == "最大" else np.nanmean(v)
        if earth is None:
            earth, lo, hi = f"{E[k]:.1f}", lo * E[k], hi * E[k]
        ok = lo <= x <= hi
        bad += not ok
        print(f"{'○' if ok else '×'} {name}: {how} {x:.3g}（種ごと {' '.join(f'{a:.3g}' for a in v)}） 目標 {lo:.3g}〜{hi:.3g} 地球 {earth}")
    for r in res:
        print(f"種{r['seed']}（{r['wall']:.0f}秒）", " / ".join(f"{t} {s}" for t, s in r["events"]))
        for k, v in r["series"].items():
            print("   ", k, *v)
    print("範囲の外:", bad)
    return 0


if __name__ == "__main__":
    sys.exit(main())
