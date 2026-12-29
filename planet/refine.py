"""目的の時代の地形を細かくする（GPU）。

地殻変動の結果（約30km格子）を 15km → 7.5km と細かくしながら、侵食を計算して谷や平野を刻む。
  1. 地殻の厚さの増え方から隆起の速さを決める
  2. しゅう曲の向きにそろった起伏（山地）、海嶺に平行な起伏（海底）、弱い不規則な起伏を加える
  3. 1300万年ぶんの侵食。削れて軽くなった分は、まわり約100kmがゆっくり浮き上がる（アイソスタシー）
  4. 氷期と間氷期を10回くり返す。氷期は寒く、氷床になった水の分だけ海面が下がる（ages.py で求めた深さ）。
     U字谷・フィヨルド・氷河湖・溺れ谷ができる
"""
from __future__ import annotations

import time

import numpy as np
import warp as wp

from .climate import Climate, coarse_annual, here, to_mesh
from .label import drop_small
from .mesh import DEV, R_KM, _fine_table, get_mesh
from .setting import HERE
from .surface import Surface, SurfaceParams
from .tectonics import RHO_C, RHO_M, RHO_S, RHO_W

wp.set_module_options({"enable_backward": False})


@wp.kernel
def k_up(par: wp.array2d(dtype=wp.int32), a: wp.array(dtype=wp.float32), b: wp.array(dtype=wp.float32)):
    c = wp.tid()
    b[c] = 0.5 * (a[par[c, 0]] + a[par[c, 1]])


@wp.kernel
def k_down(idx: wp.array(dtype=wp.int32), nb: wp.array2d(dtype=wp.int32), a: wp.array(dtype=wp.float32),
           b: wp.array(dtype=wp.float32)):
    c = wp.tid()
    i = idx[c]
    s = a[i]
    for k in range(6):
        q = nb[i, k]
        s += 0.5 * wp.where(q >= 0, a[wp.max(q, 0)], a[i])
    b[c] = s / 4.0


@wp.kernel
def k_smooth(nb: wp.array2d(dtype=wp.int32), a: wp.array(dtype=wp.float32), b: wp.array(dtype=wp.float32)):
    c = wp.tid()
    s = a[c]
    m = 1.0
    for k in range(6):
        q = nb[c, k]
        if q >= 0:
            s += a[q]
            m += 1.0
    b[c] = s / m


@wp.kernel
def k_noise(pos: wp.array(dtype=wp.vec3), seed: wp.int32, freq: wp.float32, octaves: wp.int32, gain: wp.float32,
            out: wp.array(dtype=wp.float32)):
    c = wp.tid()
    s = float(0.0)
    a = float(1.0)
    n = float(0.0)
    f = float(freq)
    for o in range(octaves):
        st = wp.rand_init(seed, o)
        s += a * wp.noise(st, pos[c] * f + wp.vec3(13.7, 5.1, 9.3) * float(o + 1))
        n += a * a
        a *= gain
        f *= 2.03
    out[c] = s / wp.sqrt(n) * 3.2


@wp.kernel
def k_white(seed: wp.int32, out: wp.array(dtype=wp.float32)):
    c = wp.tid()
    out[c] = wp.randn(wp.rand_init(seed, c))


@wp.kernel
def k_along(pos: wp.array(dtype=wp.vec3), nb: wp.array2d(dtype=wp.int32), d: wp.array(dtype=wp.vec3),
            a: wp.array(dtype=wp.float32), b: wp.array(dtype=wp.float32)):
    """d の向きにだけならす。くり返すと、向きのそろった細長い模様になる。"""
    c = wp.tid()
    s = a[c]
    w = 1.0
    for k in range(6):
        q = nb[c, k]
        if q >= 0:
            e = wp.dot(wp.normalize(pos[q] - pos[c]), d[c])
            h = 1.6 * e * e * e * e
            s += a[q] * h
            w += h
    b[c] = s / w


@wp.kernel
def k_isos(dz: wp.array(dtype=wp.float32), dep: wp.array(dtype=wp.float32), out: wp.array(dtype=wp.float32)):
    c = wp.tid()
    out[c] = -(RHO_C / RHO_M) * dz[c] - ((RHO_S - RHO_W) / RHO_M) * dep[c]


@wp.kernel
def k_update(z: wp.array(dtype=wp.float32), dz: wp.array(dtype=wp.float32), dep: wp.array(dtype=wp.float32),
             iso: wp.array(dtype=wp.float32), up: wp.array(dtype=wp.float32), dt: wp.float32,
             sed: wp.array(dtype=wp.float32)):
    c = wp.tid()
    d = dz[c] + dep[c]
    z[c] = z[c] + d + iso[c] + up[c] * dt
    sed[c] = wp.max(sed[c] + d, 0.0)


class Transfer:
    """GPU上での格子の変換。"""

    def __init__(self):
        self.par, self.idx = {}, {}

    def up(self, a: wp.array, f: int, f2: int) -> wp.array:
        while f < f2:
            if f not in self.par:
                self.par[f] = wp.array(_fine_table(f), dtype=wp.int32, device=DEV)
            b = wp.zeros(self.par[f].shape[0], dtype=wp.float32, device=DEV)
            wp.launch(k_up, b.shape[0], [self.par[f], a, b], device=DEV)
            a, f = b, 2 * f
        return a

    def down(self, a: wp.array, f: int, f2: int) -> wp.array:
        while f > f2:
            h = f // 2
            if f not in self.idx:
                i, j = np.meshgrid(np.arange(1, h + 1), np.arange(h), indexing="ij")
                ids = np.concatenate([d * f * f + ((2 * i - 1) * f + 2 * j).ravel() for d in range(10)]
                                     + [[10 * f * f, 10 * f * f + 1]]).astype(np.int32)
                self.idx[f] = wp.array(ids, dtype=wp.int32, device=DEV)
            b = wp.zeros(self.idx[f].shape[0], dtype=wp.float32, device=DEV)
            wp.launch(k_down, b.shape[0], [self.idx[f], get_mesh(f).nb, a, b], device=DEV)
            a, f = b, h
        return a


def smooth(m, a: wp.array, n: int) -> wp.array:
    b = m.zeros()
    a = wp.clone(a)
    for _ in range(n):
        wp.launch(k_smooth, m.n, [m.nb, a, b], device=DEV)
        a, b = b, a
    return a


class Refiner:
    def __init__(self, d: dict, seed: int, land=0.31, verbose=True):
        self.f = int(d["f"])
        self.seed, self.land, self.verbose = seed, land, verbose
        self.tr = Transfer()
        m = get_mesh(self.f)
        kind = d["c_kind"]
        self.kind = m.array(kind.astype(np.float32))
        z = (d["c_z"] - d["sea"]).astype(np.float32)
        # 粗い格子の1マスごとのがたつきを、低い所だけ軽くならす
        zs = smooth(m, m.array(z), 2).numpy()
        w = np.clip(1.0 - np.abs(z) / 1500.0, 0, 1) * (kind == 1)
        self.z = m.array(z * (1 - w) + zs * w)
        self.hard = m.array((d["c_hard"] * (0.22 + 0.9 * np.exp(-d["orogt"] / 90.0))).astype(np.float32))
        self.sed = m.array((d["c_sed"] * 1000).astype(np.float32))
        orog = np.clip(d["c_orog"], 0, 2.5) * (kind == 1)
        self.up = smooth(m, m.array((orog * 1000 * (RHO_M - RHO_C) / RHO_M * 1e-6).astype(np.float32)), 2)   # m/年
        self.fdir = d["fdir"].astype(np.float32)
        self.age = m.array(np.where(kind == 0, d["c_age"], 200).astype(np.float32))
        self.orogt = m.array(np.where(kind == 1, d["orogt"], 500).astype(np.float32))
        self.sea = 0.0
        self.t0 = time.time()

    def say(self, *a):
        if self.verbose:
            print(f"[{time.time() - self.t0:5.0f}s]", *a, flush=True)

    # ---- 細かい起伏を加える --------------------------------------------
    def grow(self, f2: int, amp=1.0):
        """格子を f2 に細かくし、その格子で初めて表せる大きさの起伏を加える。"""
        f, tr = self.f, self.tr
        for k in ("z", "hard", "sed", "up", "age", "orogt", "kind"):
            setattr(self, k, tr.up(getattr(self, k), f, f2))
        fd = to_mesh(self.fdir, f, f2)
        m = get_mesh(f2)
        fd -= m.pos_np * (fd * m.pos_np).sum(1, keepdims=True)
        self.fdir = (fd / (np.linalg.norm(fd, axis=1, keepdims=True) + 1e-9)).astype(np.float32)
        self.f = f2
        gd = m.array(self.fdir, wp.vec3)
        a, b = m.zeros(), m.zeros()
        wp.launch(k_white, m.n, [self.seed * 7919 + f2, a], device=DEV)
        a = smooth(m, a, 1)
        for _ in range(9):
            wp.launch(k_along, m.n, [m.pos, m.nb, gd, a, b], device=DEV)
            a, b = b, a
        fold = a.numpy()
        fold /= fold.std()
        wp.launch(k_noise, m.n, [m.pos, self.seed * 31 + f2, f2 / 14.0, 4, 0.62, a], device=DEV)
        n = a.numpy()
        n /= n.std()
        z, kind = self.z.numpy(), self.kind.numpy()
        up, ot, age = self.up.numpy() * 1e6, self.orogt.numpy(), self.age.numpy()
        relief = np.clip(up / 60.0, 0, 1) * 0.6 + np.exp(-ot / 60.0) * 0.4
        land = np.clip((z + 100) / 400.0, 0, 1)
        h = np.clip(z, 0, 5000)
        # 山地: 標高に比例した起伏。平野と浅い海: 数十m
        dz = land * relief * (0.16 * h + 60) * (0.75 * fold + 0.45 * n) + land * (0.05 * h + 14) * n
        shelf = (kind > 0.5) & (z <= 0)
        dz += np.where(shelf, 10 + 0.03 * np.minimum(-z, 2500), 0) * n
        # 海底: 海嶺に平行な丘（若いほど大きい）と海山
        oc = kind <= 0.5
        dz += np.where(oc, (70 + 190 * np.exp(-age / 25.0)) * fold + 60 * n, 0)
        dz += np.where(oc & (z < -2500), np.clip(n - 2.6, 0, 1.2) * 1500, 0)
        self.z.assign(z + (amp * dz).astype(np.float32))
        self.s = Surface(m, SurfaceParams(k_river=SurfaceParams.k_river * HERE.erosion, s_crit=0.13 if f2 <= 512 else 0.17))

    def set_sea(self, max_drop=300.0):
        """目的の時代の海面を決める。陸が少なすぎるときは、陸の割合が land になるまで海面を下げる。

        大陸の平らな所は、長い侵食で海面すれすれにそろっている。そのため海面が200mほど動くだけで陸の広さは大きく変わる
        （地球でも、白亜紀の海面は今より200mほど高く、陸が狭かった）。この後の1300万年は海面を動かさない
        （海にたまる土砂と、沈み込みで減る土砂がつり合っているとみなす）。
        """
        m = get_mesh(self.f)
        z = self.z.numpy()
        o = np.argsort(-z)
        c = np.cumsum(m.area_np[o]) / m.area_np.sum()
        s = float(np.clip(z[o[np.searchsorted(c, self.land)]], -max_drop, 0.0))
        z = z - np.float32(s)
        # 大陸に囲まれた小さく深い穴（消えた海の残り）は、まわりからの土砂で埋まっているとみなす
        sea = m.array((z <= 0).astype(np.int32), wp.int32)
        drop_small(m, sea, int(4e5 / (4 * np.pi * R_KM ** 2 / m.n)))
        hole = (z < 0) & (sea.numpy() == 0)
        z2 = np.where(hole, 60 * np.tanh(z / 60), z).astype(np.float32)
        self.sed.assign(self.sed.numpy() + (z2 - z))
        self.z.assign(z2)
        self.say(f"海面を {-s:.0f}m 下げた。海水の量 {self.water():.3e} km3")

    def water(self):
        m = get_mesh(self.f)
        return float((np.maximum(-self.z.numpy(), 0) / 1000 * m.area_np).sum() * R_KM ** 2)

    def land_frac(self):
        return self.land_at(0.0)

    def land_at(self, sea):
        m = get_mesh(self.f)
        return float(m.area_np[self.z.numpy() > sea].sum() / m.area_np.sum())

    # ---- 気候 -----------------------------------------------------------
    def climate(self, fc: int, warm: float):
        f, tr, m = self.f, self.tr, get_mesh(self.f)
        clim = Climate(here(fc))
        zc = tr.down(self.z, f, fc).numpy()
        ts, p, u = coarse_annual(clim, zc, zc <= 0, warm=warm)
        c = clim.m
        self.p = tr.up(c.array(np.maximum(p, 0.01).astype(np.float32)), fc, f)
        self.t = tr.up(c.array(ts.astype(np.float32)), fc, f)
        self.tz = tr.up(c.array(np.maximum(zc, 0).astype(np.float32)), fc, f)
        self.u = m.array(to_mesh(u.astype(np.float32), fc, f), wp.vec3)

    # ---- 侵食 -----------------------------------------------------------
    def evolve(self, dt: float, steps: int, cool=0.0, sea=0.0, uplift=True, ice_iters=40):
        m, f, tr = get_mesh(self.f), self.f, self.tr
        iso = m.zeros()
        zero = None if uplift else m.zeros()
        cells = 30.0 / m.dx_km
        for _ in range(steps):
            dz, dep = self.s.step(self.z, sea, dt, self.p, self.t, self.tz, self.u, self.hard, self.sed,
                                  cool=cool, ice_iters=ice_iters, marine_iters=int(30 * cells), wind_iters=int(8 * cells))
            wp.launch(k_isos, m.n, [dz, dep, iso], device=DEV)
            c = get_mesh(256)
            back = tr.up(smooth(c, tr.down(iso, f, 256), 10), 256, f)
            wp.launch(k_update, m.n, [self.z, dz, dep, back, self.up if uplift else zero, dt, self.sed], device=DEV)


def refine(d: dict, seed: int, f_end=1024, land=0.31, verbose=True, on_frame=None) -> Refiner:
    """on_frame(r, 見出し, 寒さ ℃, 海面 m): 途中の絵を作るための呼び出し。"""
    r = Refiner(d, seed, land, verbose=verbose)
    r.drop = float(d.get("drop", 120.0))
    cool = 7.0 * float(d.get("chill", 6.2)) / 6.2         # 氷期の冷え込み ℃（地球の最寒期を7℃とする。暖かい時代には小さい）
    warm = float(d.get("warm", 0.0))                      # 目的の時代が、地球の今よりどれだけ暖かいか ℃
    show = on_frame or (lambda *a: None)
    r.grow(512)
    r.set_sea()
    r.climate(64, warm=2.0 + warm)
    show(r, "1300万年前", 0.0, 0.0)
    r.say("15km格子", get_mesh(512).n)
    for k in range(2):
        for j in range(5):
            r.evolve(5e5, 2)
            show(r, f"{1300 - 100 * (5 * k + j + 1)}万年前", 0.0, 0.0)
        if k == 0:
            r.climate(64, warm=1.0 + warm)
    r.say("1000万年の侵食が終わり。陸", round(r.land_frac(), 3))
    if f_end > 512:
        r.grow(f_end, amp=0.6)
        r.say("7.5km格子", get_mesh(f_end).n)
        r.climate(128, warm=0.5 + warm)
        r.evolve(2.5e5, 12)
        r.say("300万年の侵食が終わり。陸", round(r.land_frac(), 3))
    r.climate(128, warm=warm)
    for k in range(10):                                  # 氷期（8万年）と間氷期（2万年）
        r.evolve(8e4, 1, cool=cool, sea=-r.drop, ice_iters=100)
        show(r, f"{100 - 10 * k - 8}万年前（氷期）", cool, -r.drop)
        r.evolve(2e4, 1, cool=0.0, sea=0.0, ice_iters=40)
        show(r, f"{90 - 10 * k}万年前（間氷期）" if k < 9 else "現在（間氷期）", 0.0, 0.0)
    r.say("氷期のくり返しが終わり。陸", round(r.land_frac(), 3))
    return r
