"""気候・氷・植生・湖の見本を、Python の計算から取る。

  python tools/golden_c.py [climate ...]     # out/golden に作る。続けて native/build/core_test.exe で比べる

CPU の関数は、入力と答えを .npz に書く（test_climate.cpp などが読む）。GPU のカーネルは、tools/golden.py の record で取り、core_test gpu で比べる。
"""
from __future__ import annotations

import contextlib
import sys
import time
from pathlib import Path

import numpy as np
import warp as wp

sys.path[:0] = [str(Path(__file__).parent), str(Path(__file__).parent.parent)]
import golden  # noqa: E402
from planet.earth import earth_topo  # noqa: E402
from planet.mesh import get_mesh  # noqa: E402

OUT = golden.ROOT / "out" / "golden"
RENAME = dict(k_smooth="k_air_smooth", k_sum="k_ice_top")                                       # C++ では、名前が重なるので変えたカーネル
TOL = dict(k_wind=1e-5)                                                       # 差を許す大きさ。風は、となりとの気圧のわずかな差から求めるので、桁落ちする
plain_save = golden.save


def save_gpu(p, **d):
    """C++ のカーネルで変えた所（名前、CPU で計算して渡すことにした配列、数で渡すことにした配列）に、見本を合わせる。"""
    text = lambda k: bytes(d[k]).decode()
    name = text("kernel")
    names, nums = text("names").split("\n"), d["nums"].tolist()
    if name == "k_ebm":
        d["in/lat"] = d["out/lat"] = np.sin(d["in/lat"])
    if name == "k_steer":
        d["in/nb"] = d["out/nb"] = np.arcsin(np.clip(d["in/pos"][:, 2], -1, 1)).astype(np.float32)
        names = ["nb", "pos", "u", "um"]
    if "now" in names and "in/now" in d:                                     # 氷床の、時間の幅などの5つの数
        now = d["in/now"].tolist()
        names.remove("now")
        if name == "k_massbal_year":
            nums = nums + now
        elif name == "k_sia_d":
            nums = nums + [now[1]]
        elif name == "k_sia":
            nums = nums + [now[0]]
    if name in TOL:
        d["tol"] = np.array([TOL[name]])
    name = RENAME.get(name, name)
    b = lambda s: np.frombuffer(s.encode(), np.uint8)
    d |= dict(kernel=b(name), names=b("\n".join(names)), nums=np.array(nums, float))
    plain_save(p.with_name(p.stem.rsplit("_k_", 1)[0] + "_" + name + ".gold"), **d)


golden.save = save_gpu


class Tape:
    """GPU に命令をまとめて置く ScopedCapture の代わりに、命令を覚えておいて1つずつ呼ぶ（まとめて置いた中では、配列を読み出せないため）。"""
    def __init__(self, device=None):
        self.graph = []

    def __enter__(self):
        self.launch, wp.launch = wp.launch, lambda *a, **k: self.graph.append((a, k))
        return self

    def __exit__(self, *_):
        wp.launch = self.launch


@contextlib.contextmanager
def record(tag, kernels, skip=0):
    """kernels の見本を取る。skip: はじめの、この回数の呼び出しは飛ばす。"""
    real, count = (wp.ScopedCapture, wp.capture_launch), [0]

    def ready():
        count[0] += 1
        return count[0] > skip
    wp.ScopedCapture, wp.capture_launch = Tape, lambda g: [wp.launch(*a, **k) for a, k in g]
    try:
        with golden.record(OUT, tag, kernels, ready):
            yield
    finally:
        wp.ScopedCapture, wp.capture_launch = real


def climate():
    from planet.climate import Climate, ClimateParams, coarse_annual
    C = Climate(ClimateParams(years=3))
    m = C.m
    z = earth_topo(64)
    ocean = z <= 0
    with record("c064", ("k_ebm", "k_smooth", "k_wind", "k_steer", "k_storm", "k_edge", "k_moist"), skip=65000):
        C.run(z, ocean)
    t = time.time()
    r = C.run(z, ocean)
    print(f"気候 {time.time() - t:.1f} 秒")
    u = r["U"].mean(0)
    flow, _ = C.ocean_currents(u, ocean)
    p, itcz = C.pressure(r["T_sl"][6])
    np.savez(OUT / "climate_064.npz", z=z, day=100.5, sun=C.insolation(100.5), u=u, flow=flow, psi=C.psi, air=C.air_heat(u), p6=p.numpy(), itcz=itcz, **{k: r[k] for k in ("T_sl", "P", "U", "slp", "soil", "W")})
    for f in (64, 128):
        C, z = Climate(ClimateParams(f=f)), earth_topo(f)
        coarse_annual(C, z, z <= 0)
        t = time.time()
        T, P, U = coarse_annual(C, z, z <= 0, warm=1.5)
        print(f"簡易版 f={f} {time.time() - t:.2f} 秒")
        np.savez(OUT / f"coarse_{f:03d}.npz", z=z, warm=1.5, t=T, p=P, u=U)


def ages():
    """地球の地形で、較正の答えと、暗い太陽の時代から100万年ずつ進めた気温・二酸化炭素・氷。"""
    from planet.pipeline import earth_ages
    d = np.load(golden.ROOT / "data" / "earth_climate.npz")
    z, rain = d["z"].astype(np.float32), d["rain"].astype(np.float64)
    with record("ages", ("k_massbal_year", "k_sia_d", "k_sia"), skip=300):
        earth_ages(1000.0).step(1000.0, 5.0, z, rain)
    A = earth_ages(1000.0)
    out = dict(plain=A.plain, ref=A.ref, earth=A.earth, T0=A.T)
    A.settle(-150.0, z, rain)
    row, t0 = [], time.time()
    for k in range(40):
        A.step(600.0 + 10 * k, 1.0, z, rain, 1 + 0.5 * np.sin(k), 1 + 0.3 * np.cos(k))
        row.append([A.co2, A.mean, A.ice_frac, A.edge, A.fall, A.chill, A.v_warm, A.v_cold, A.albedo, A.albedo_bare, A.warmer])
    print(f"大地の歴史の気候 1回 {(time.time() - t0) / 40 * 1e3:.0f} ミリ秒")
    np.savez(OUT / "ages_0.npz", **out, row=np.array(row), T=A.T, h_warm=A.h_warm, h_cold=A.h_cold, probe=A.probe(2 * A.co2), drop=A.drop(A.m.area_np, z <= 0))


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    parts = dict(climate=climate, ages=ages)
    for k in sys.argv[1:] or parts:
        parts[k]()
