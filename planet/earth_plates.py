"""今の地球のプレートと地形を入れて、力の釣り合いの式が実際の速さと向きを、川の侵食が実際の土砂の量を出せるかを確かめる。

    uv run python -m planet.earth_plates

data/earth_plates.npz の中身と出どころ:
  plate, code  プレートの形（Bird 2003, PB2002。https://github.com/fraxen/tectonicplates ）
  sub          沈み込む側と上側の組（PB2002 の境界の表）
  spin         過去500万年の平均の回転 度/百万年（Müller et al. 2022 の、マントルに対する動き）。主なプレートだけ
  slab_age, slab_kg, hot
               過去10億年の海溝（Müller et al. 2022 の復元、2千万年ごと）から、どこも年5cmで、平均的な年齢の海底が沈んだとして
               求めた、マントルの中の板（10^15 kg、mesh 16）と、底の熱い塊
海底の年齢は、水深から冷却の式で求める。
"""
from __future__ import annotations

from pathlib import Path

import numpy as np
import warp as wp

from .earth import earth_topo
from .mesh import R_KM
from .tectonics import NP, TectParams, Tectonics

DATA = Path(__file__).parent.parent / "data/earth_plates.npz"


class EarthPlates:
    def __init__(self, f=64):
        d = np.load(DATA)
        self.T = T = Tectonics(TectParams(f=f, seed=1, t_total=10.0))
        self.m = m = T.m
        tri, wt = _mesh(64).locate(m.pos_np)
        self.plate = d["plate"][tri[np.arange(m.n), wt.argmax(1)]].astype(np.int32)
        self.code = [str(c) for c in d["code"]]
        z = earth_topo(f)
        self.land = z > -2000
        age = np.clip((np.maximum(-z - 2600, 0) / 350.0) ** 2, 1, 160)
        T.plate, T.kind = m.array(self.plate, wp.int32), m.array(self.land.astype(np.int32), wp.int32)
        T.age, T.hc = m.array(age.astype(np.float32), wp.float32), m.array(np.where(self.land, 38.0, 7.0).astype(np.float32), wp.float32)
        T.pol[:], T.young[:] = 0, 0
        a, b = d["sub"].T.astype(int)
        T.pol[a, b], T.pol[b, a] = 1, -1
        M = T.mantle
        M.slab = [(-float(t), w.astype(np.float64) * 1e15) for t, w in zip(d["slab_age"], d["slab_kg"])]
        M.hot = d["hot"].astype(np.float64)
        x = m.pos_np.astype(np.float64)
        spin = np.zeros((NP, 3))
        spin[:len(d["spin"])] = np.nan_to_num(d["spin"])
        self.known = np.isin(self.plate, np.flatnonzero(np.isfinite(d["spin"][:, 0])))
        self.real = np.cross(np.deg2rad(spin)[self.plate], x) * R_KM          # 実際の速さ km/百万年

    def solve(self):
        """力の釣り合いから求めた速さ km/百万年（マスごとのベクトル）。"""
        T, m = self.T, self.m
        T.w[:] = 0
        T._upload_plates()
        T.pull_under()
        for _ in range(25):                                                   # 境界の力は速さで変わるので、落ち着くまでくり返す
            T.velocities(relax=0.5)
        return np.cross(T.w[self.plate], m.pos_np) * R_KM

    def score(self, v):
        a, k = self.m.area_np * self.known, self.land
        size = lambda q, s: float(np.sqrt((q ** 2).sum(1)[s] @ a[s] / a[s].sum()))
        every = np.ones(len(a), bool)
        return dict(land=size(v, k), land_real=size(self.real, k), sea=size(v, ~k), sea_real=size(self.real, ~k),
                    miss=size(v - self.real, every) / size(self.real, every),
                    match=float((v * self.real).sum(1) @ a / a.sum()) / size(v, every) / size(self.real, every),
                    plates={c: (size(v, self.plate == i), size(self.real, self.plate == i)) for i, c in enumerate(self.code)
                            if self.known[self.plate == i].any()})


def converging() -> np.ndarray:
    """今の地球で、プレートが近づき合っている境界の場所（単位ベクトルの並び）。"""
    d, m = np.load(DATA), _mesh(64)
    p, x, nb = d["plate"].astype(int), m.pos_np.astype(np.float64), np.maximum(m.nb_np, 0)
    v = np.cross(np.deg2rad(d["spin"])[p], x) * R_KM                          # 動きのわからない小さなプレートは nan
    e = x[nb] - x[:, None]
    e /= np.maximum(np.linalg.norm(e, axis=2, keepdims=True), 1e-9)
    close = ((v[:, None] - v[nb]) * e).sum(2) > 8                             # 年8mm を超える速さで近づく
    sub = np.zeros((p.max() + 1,) * 2, bool)
    a, b = d["sub"].T.astype(int)
    sub[a, b] = sub[b, a] = True
    return x[((p[nb] != p[:, None]) & (close | sub[p[:, None], p[nb]])).any(1)]


# 川が海へ運んでいた土砂 億トン/年（人間の影響がない時代の見積もり。Syvitski et al. 2005 の表1。川底を転がる分は入っていない）と、およその範囲
LOADS = {"アジア": (54.5, lambda la, lo: (la > 9) & (lo > 45) & ~((la < 13) & (lo < 52))), "南米": (26.8, lambda la, lo: (la < 8) & (la > -57) & (lo > -82) & (lo < -34)),
         "北米": (23.5, lambda la, lo: (la > 8) & (lo < -52)), "アフリカ": (13.1, lambda la, lo: (la > -36) & (la < 37) & (lo > -19) & (lo < 52) & ~((lo > 43) & (la > 13)) & ~((la > 31) & (lo > 33))),
         "欧州": (9.2, lambda la, lo: (la > 37) & (lo > -12) & (lo <= 45)), "インドネシア": (9.0, lambda la, lo: (la > -11) & (la < 9) & (lo > 95) & (lo < 160)),
         "豪州": (4.2, lambda la, lo: (la < -11) & (la > -50) & (lo > 110))}
ROCK = 2700.0                 # 土砂を岩の体積に直すときの密度 kg/m3
BELT_KM = 1000.0              # 縮んでいる境界からこの距離までを、造山の続く所（岩が削れやすい）とみなす。自分で決めた値


def river_load(f=128, k=None, dt=2e5) -> dict:
    """今の地球の地形で、モデルの川（と氷河）が海へ運ぶ土砂 億トン/年。氷床の地域（南極、グリーンランド、アイスランド）を除く。k: 侵食の強さ。"""
    from .climate import Climate, ClimateParams
    from .pipeline import coarse_annual, to_mesh
    from .surface import Surface, SurfaceParams
    from .tectonics import RHO_C, RHO_M, RHO_S, RHO_W
    m, k = _mesh(f), k or SurfaceParams.k_river
    z, zc = earth_topo(f), earth_topo(64).astype(float)
    ts, p, u = coarse_annual(Climate(ClimateParams(f=64)), zc, zc <= 0)
    up = lambda a: m.array(to_mesh(np.asarray(a, np.float32), 64, f).astype(np.float32))
    near = np.arccos(np.clip((m.pos_np @ converging().T).max(1), -1, 1)) * R_KM < BELT_KM
    hard = 1.1 * (0.22 + 0.9 * np.exp(-np.where(near, 10.0, 300.0) / 90.0))      # 地殻変動の計算と同じ式。1.1 は岩ごとのばらつきの平均
    out = []
    for kr in (k, 1e-14):                                                         # 風や化学的風化の分は、川のない計算との差で除く
        s = Surface(m, SurfaceParams(k_river=kr))
        dz, _ = s.step(m.array(z), 0.0, dt, up(np.maximum(p, 0.01)), up(ts), up(np.maximum(zc, 0)), m.array(to_mesh(u.astype(np.float32), 64, f), wp.vec3),
                       m.array(hard.astype(np.float32)), m.array(np.where((z > 0) & (z < 300), 1000.0, 0.0).astype(np.float32)),
                       (RHO_M - RHO_C) / RHO_M, (RHO_M - RHO_S) / (RHO_M - RHO_W), ice_iters=24, marine_iters=8, wind_iters=8)
        out.append(-dz.numpy().astype(float) * s.area.numpy() / 1000 / dt * ROCK / 100)      # km3/年 → 億トン/年
    la, lo = np.rad2deg(m.lat), np.rad2deg(m.lon)
    v = (out[0] - out[1]) * ((s.base.numpy() == 0) & (la > -60) & ~((la > 59) & (lo > -73) & (lo < -12)))
    return {"全体": float(v.sum())} | {n: float(v[where(la, lo)].sum()) for n, (_, where) in LOADS.items()}


def _mesh(f):
    from .mesh import get_mesh
    return get_mesh(f)


def main():
    E = EarthPlates()
    s = E.score(E.solve())
    print(f"大陸 {s['land']:.0f}（実際 {s['land_real']:.0f}） 海 {s['sea']:.0f}（実際 {s['sea_real']:.0f}） km/百万年")
    print(f"向きの一致 {s['match']:.2f}（1で完全に一致） 食い違いの大きさ {s['miss']:.2f}（実際の速さに対する比）")
    for c, (v, r) in s["plates"].items():
        print(f"  {c}  {v:3.0f}（実際 {r:.0f}）")
    q = river_load(256)
    print(f"川が海へ運ぶ土砂 {q.pop('全体'):.0f} 億t/年（過去5.4億年の平均 50、氷河期の260万年 114、人間の影響の前 140）")
    print("  " + "、".join(f"{n} {v:.0f}（{LOADS[n][0]:.0f}）" for n, v in q.items()))


if __name__ == "__main__":
    main()
