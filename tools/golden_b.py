"""川・侵食・細かい地形の見本。使い方:  python tools/golden_b.py surface refine --planet 惑星のフォルダー --out 見本のフォルダー

  surface : 格子64と、選んだ格子で、侵食の2ステップ。入力と答えの全体（surface_*.npz → core_test surface.gold）と、
            カーネルごとの、入る前と出た後（gpu_*.gold → core_test gpu）
  refine  : 途中の陸の割合と、終わりの地形（refine_*.npz → core_test refine.gold）
カーネルの引数は、シェーダーの BUF と PARAMS の並びに合わせて並べかえる（移すときに、使っていない引数を除いたため）。
"""
from __future__ import annotations

import argparse
import re
import time
from pathlib import Path

import numpy as np
import warp as wp

import golden
from golden import ROOT, record
from planet import flow, label, refine, surface
from planet.climate import Climate, coarse_annual, here, to_mesh
from planet.mesh import downsample, get_mesh
from planet.surface import Surface, SurfaceParams
from planet.tectonics import RHO_C, RHO_M, RHO_S, RHO_W


SKIP = {"k_jump", "k_saddle", "k_link", "k_dust", "k_wind1", "k_rest", "k_pond", "k_hook", "k_init"}   # 分け方を変えたものは、侵食の全体の答えで比べる
ALIAS = {"km": "dx"}                                                  # 数の名前。シェーダーでは dx が使えない
FIXED = {"rock": RHO_C / RHO_M, "mud": (RHO_S - RHO_W) / RHO_M}         # Python ではカーネルの中に書いてある係数
# 大きな数どうしの引き算で出る値は、もとの数の大きさを目もりにして比べる
UNIT = {("k_marine", "s1"): "s0", ("k_climate", "runoff"): "runoff", ("k_climate", "ice"): "ice"}
SHADERS = "\n".join((ROOT / "native/gpu/shaders" / f"{n}.hlsl").read_text(encoding="utf8") for n in ("flow", "label", "surface", "refine"))


def signature(kernel: str):
    """シェーダーの引数の名前（配列、数とその型）。"""
    body = re.search(rf"#ifdef {kernel}\n(.*?)#endif", SHADERS, re.S).group(1)
    nums = re.search(r"PARAMS\((.*?)\)\n", body).group(1)
    return [n.rstrip("_") for n in re.findall(r"BUF\(\w+, (\w+), \d+\)", body)], re.findall(r"(int|float) (\w+);", nums)


def wrap(t, v):
    return float((int(v) + 2 ** 31) % 2 ** 32 - 2 ** 31) if t == "int" else float(v)      # 乱数の種は、32ビットからあふれた分を捨てる


def save(p: Path, **a):
    """golden.save の代わり。シェーダーの引数の並びにして書く。"""
    k = bytes(a["kernel"]).decode()
    real = next(getattr(m, k) for m in (flow, label, surface, refine) if hasattr(m, k))
    names = [v.label for v in real.adj.args if not isinstance(v.type, wp.array)]
    have = FIXED | dict(zip(names, a["nums"]))
    bufs, nums = signature(k)
    text = lambda s: np.frombuffer("\n".join(s).encode(), np.uint8)
    b = dict(kernel=text([k]), names=text(bufs), n=a["n"], ms=a["ms"], ints=np.array([t == "int" for t, _ in nums]), nums=np.array([wrap(t, have.get(ALIAS.get(n, n.rstrip("_")), 0)) for t, n in nums]))
    b |= {f"unit/{n}": np.array([np.abs(a[f"out/{v}"]).max()]) for (kernel, n), v in UNIT.items() if kernel == k}
    raw(p, **b, **{f"{s}/{n}": a[f"{s}/{n}"] for s in ("in", "out") for n in bufs})


raw, golden.save = golden.save, save
KERNELS = {n for m in (flow, label, surface, refine) for n in dir(m) if n.startswith("k_") and getattr(m, n).module.name == m.__name__} - SKIP


def inputs(d, f):
    """計算ずみの惑星の、大地の計算の終わりの状態を、格子 f に粗くしたもの。"""
    m = get_mesh(f)
    down = lambda a: downsample(a.astype(np.float32), int(d["f"]), f)
    z = down(d["c_z"] - d["sea"])
    clim = Climate(here(min(f, 64)))
    zc = to_mesh(z, f, clim.m.f)
    t, p, u = coarse_annual(clim, zc, zc <= 0, warm=0.0)
    up = lambda a: to_mesh(a.astype(np.float32), clim.m.f, f)
    return dict(z=z, hard=down(d["c_hard"]), sed=down(d["c_sed"] * 1000), p=np.maximum(up(p), 0.01), t=up(t), tz=up(np.maximum(zc, 0)), u=up(u))


def surface_(out, d, fs=(64, 256)):
    for f in fs:
        m, v = get_mesh(f), inputs(d, f)
        s = Surface(m, SurfaceParams())
        a = {k: m.array(x, wp.vec3 if k == "u" else wp.float32) for k, x in v.items()}
        kw = dict(phi=0.5, phi_sea=1.5, cool=6.0, ice_iters=40, marine_iters=60, wind_iters=20)
        run = lambda: s.step(a["z"], -50.0, 2e5, a["p"], a["t"], a["tz"], a["u"], a["hard"], a["sed"], **kw)
        run()                                                            # 2回めの途中の値（前の回の残りがある状態）で、カーネルの見本を取る
        with record(out, f"b{f:03d}", KERNELS if f == 64 else set()):
            dz, dep = run()
        best = 1e9
        for _ in range(5):
            wp.synchronize()
            t0 = time.perf_counter()
            run()
            wp.synchronize()
            best = min(best, time.perf_counter() - t0)
        num = lambda x: x.numpy()
        np.savez(out / f"surface_{f:03d}.npz", f=f, ms=best * 1e3, **{"in_" + k: x for k, x in v.items()}, dz=num(dz), dep=num(dep), rec=num(s.flow.rec), zfill=num(s.flow.zfill),
                 base=num(s.base), qi=num(s.qi), kq=num(s.kq), ga=num(s.ga), gam=num(s.gam), qs=num(s.qs), acc=num(s.acc), q=num(s.q))
        print(f"surface {f}: {best * 1e3:.1f} ms", flush=True)


def refine_(out, d, seed, f_end, land):
    """細かい地形づくりの全体。"""
    frames = []
    t0 = time.time()
    with record(out, "bfine", {"k_noise", "k_along", "k_isos", "k_update"} if f_end == 512 else set()):
        r = refine.refine(d, seed, f_end, land, on_frame=lambda r, text, cool, sea: frames.append((text, cool, sea, r.land_at(sea))))
    sec = time.time() - t0
    np.savez(out / f"refine_{f_end:04d}.npz", seconds=sec, seed=seed, land=land, f=r.f, z=r.z.numpy(), sed=r.sed.numpy(), hard=r.hard.numpy(), up=r.up.numpy(), water_km3=r.water(), drop=r.drop,
             frames=np.array([v[1:] for v in frames]), heads=np.frombuffer("\n".join(v[0] for v in frames).encode(), np.uint8),
             **{"tect_" + k: d[k] for k in "f sea drop warm chill co2 c_kind c_z c_hard c_sed c_orog c_age orogt fdir".split()})
    print(f"refine {f_end}: {sec:.1f} 秒", flush=True)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("parts", nargs="*", default=["surface"])
    p.add_argument("--planet", type=Path, required=True)
    p.add_argument("--out", type=Path, default=ROOT / "out" / "golden")
    p.add_argument("--seed", type=int, default=3)
    p.add_argument("--f", type=int, default=512)
    p.add_argument("--land", type=float, default=0.31, help="これより陸が少なければ、海面を下げる")
    a = p.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    d = np.load(a.planet / "tect.npz")
    d = {k: d[k] for k in d.files if k != "events"}
    if "surface" in a.parts:
        surface_(a.out, d)
    if "refine" in a.parts:
        refine_(a.out, d, a.seed, a.f, a.land)
