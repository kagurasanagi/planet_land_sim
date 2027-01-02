"""気候（GPU）。地形から月ごとの気温・風・降水を求める。

  気温: 季節つき2次元エネルギー収支モデル（North & Coakley 1979 の系統）。海と陸で熱容量が違い、氷で反射率が上がる
  風  : 緯度帯の気圧（熱帯収束帯・亜熱帯高圧帯・寒帯低圧帯）＋気温差による気圧（季節風）から、摩擦つき地衡風
  海流: 風の回転力による循環（Stommel 1948）。西岸の暖流と東岸の寒流を作り、気温の式で熱を運ぶ
  降水: 水蒸気の輸送を解く。雨の強さは相対的な湿り具合の指数関数（Bretherton et al. 2004）、
        山の風上で増え、風下は乾く（Smith & Barstad 2004 の考え方を格子幅に合わせて簡単にしたもの）
"""
from __future__ import annotations

from dataclasses import dataclass

import numpy as np
import warp as wp
from scipy.interpolate import CubicSpline
from scipy.sparse import coo_matrix, csc_matrix
from scipy.sparse.linalg import spsolve

from .mesh import DEV, R_KM, downsample, get_mesh, upsample
from .setting import HERE

wp.set_module_options({"enable_backward": False})
R_M = R_KM * 1000.0
YEAR = 365.0 * 86400.0
CAP_LAND = 0.9e7                     # 陸と大気の熱容量 J/m2/K


@dataclass
class ClimateParams:
    f: int = 64
    solar: float = 1361.0
    obliquity: float = 23.44
    ecc: float = 0.0167
    olr_a: float = 211.0             # 放射 A + B T（W/m2）。A を下げると温暖になる（温室効果）
    olr_b: float = 2.05
    years: int = 10
    d_ocean: float = 0.75            # 高緯度の海の熱輸送 W/m2/K
    d_land: float = 0.30             # 高緯度の陸の熱輸送
    air: float = 1.0e6               # 風が運ぶ熱の係数 J/m2/K（地表の気温に効く分）
    lapse: float = 6.0               # K/km


def here(f=64, star=False) -> ClimateParams:
    """いまの惑星の設定での係数。star: 恒星の明るさも入れるか（大地の歴史では、明るさは ages.py がまとめて扱う）。"""
    p = ClimateParams(f=f, obliquity=HERE.tilt)
    if star:
        p.solar *= HERE.star
    return p


@wp.struct
class Moist:
    """水蒸気の式の係数。地球の地形で、緯度平均と各地の降水量に合うように決めた。"""
    kd: wp.float32        # 渦による拡散 m2/s
    eddy: wp.float32      # 中緯度の低気圧による拡散の上乗せ
    jet: wp.float32       # 上空の西風 m/s
    low: wp.float32       # 地表の風のうち水蒸気を運ぶ割合
    rate: wp.float32      # 雨の強さの指数
    crit: wp.float32      # 雨が強まる湿り具合
    front: wp.float32     # 温帯低気圧の雨
    sub: wp.float32       # 上昇・下降で雨が増減する目安 1/s
    sub_lo: wp.float32
    sub_hi: wp.float32
    oro: wp.float32       # 斜面で雨になる割合
    evap: wp.float32
    storm: wp.float32     # 低気圧が発達する気温の傾き K/1000km
    turn: wp.float32      # 極へ向かう風で空気が上がる目安 m/s
    wet: wp.float32       # 陸の蒸発の割合
    life: wp.float32      # 水蒸気が雨になるまでの最短の日数
    side: wp.float32      # 低気圧の発達で、東西の気温の傾きが南北に比べて効く割合
    gust: wp.float32      # 低気圧の風が海の蒸発を増やす分 m/s
    bake: wp.float32      # 乾ききった土の上で、夏の空気が暖まる分 K
    dry: wp.float32       # 低気圧の雨のうち、平均の風の下降に消されない割合


def moist_params(**kw) -> Moist:
    m = Moist()
    for k, v in {**MOIST, **kw}.items():
        setattr(m, k, float(v))
    return m


MOIST = dict(kd=2.9e6, eddy=0.47, jet=1.15, low=1.3, rate=14.5, crit=0.20, front=0.50, sub=1.0e-6, sub_lo=0.56, sub_hi=3.0,
             oro=0.06, evap=0.63, storm=9.8, turn=4.7, wet=0.40, life=3.0, side=2.0, gust=9.0, bake=6.3, dry=0.68)
# 気圧の形: 熱帯収束帯の深さ hPa と幅 度、陸と海の気温差が気圧に変わる割合 hPa/K、収束帯が暖かい所へ寄る割合、暖かさを選ぶ幅 K、亜熱帯高圧帯の強さ hPa
WIND = dict(trough=9.0, width=22.0, heat=2.15, seek=0.72, warm=0.40, high=6.85)


@wp.func
def qsat(t: wp.float32):
    """飽和比湿 kg/kg（t は℃）。"""
    return 0.622 * 6.112 * wp.exp(17.67 * t / (t + 243.5)) / 1000.0


@wp.kernel
def k_ebm(nb: wp.array2d(dtype=wp.int32), cond: wp.array2d(dtype=wp.float32), adv: wp.array2d(dtype=wp.float32),
          ocean: wp.array(dtype=wp.int32), z: wp.array(dtype=wp.float32), lat: wp.array(dtype=wp.float32), q: wp.array(dtype=wp.float32),
          qf: wp.array(dtype=wp.float32), a0: wp.float32, b0: wp.float32, dt: wp.float32,
          t0: wp.array(dtype=wp.float32), t1: wp.array(dtype=wp.float32)):
    c = wp.tid()
    t = t0[c]
    s = wp.sin(lat[c])
    ab = 0.295 + 0.08 * (1.5 * s * s - 0.5)
    cap = 2.1e8
    if ocean[c] != 0:
        ice = wp.clamp((-1.0 - t) / 5.0, 0.0, 1.0)
        ab = ab - 0.02 + ice * (0.52 - ab)
        cap = 2.1e8 + ice * (4.0e7 - 2.1e8)
    else:
        ts = t - 0.006 * z[c]                                 # 雪は、その標高での気温で決まる
        snow = wp.clamp((-1.0 - ts) / 10.0, 0.0, 1.0)
        ab = ab - 0.02 + snow * (0.54 - ab)
        ab = ab + 0.16 * wp.clamp((-18.0 - ts) / 12.0, 0.0, 1.0)   # 年中凍った雪原
        cap = CAP_LAND
    f = q[c] * (1.0 - ab) - a0 - b0 * t + qf[c]
    for k in range(6):
        n = nb[c, k]
        if n >= 0:
            f += (cond[c, k] + adv[c, k]) * (t0[n] - t)   # adv: 流れ込む海流と風（風上差分）
    t1[c] = t + dt * f / cap


@wp.kernel
def k_smooth(nb: wp.array2d(dtype=wp.int32), w: wp.array2d(dtype=wp.float32), a: wp.array(dtype=wp.float32),
             b: wp.array(dtype=wp.float32)):
    """拡散の式でならす。重みにマスの形を入れてあるので、格子のゆがみが模様にならない。"""
    c = wp.tid()
    s = a[c]
    for k in range(6):
        q = nb[c, k]
        if q >= 0:
            s += w[c, k] * (a[q] - a[c])
    b[c] = s


@wp.func
def grad(c: wp.int32, p: wp.array(dtype=wp.float32), pos: wp.array(dtype=wp.vec3), nb: wp.array2d(dtype=wp.int32)):
    """勾配（単位球の1ラジアンあたり、接平面のベクトル）。"""
    x = pos[c]
    # 最小二乗。格子がゆがんだ所でも模様が出ない
    g = wp.vec3(0.0, 0.0, 0.0)
    l2 = wp.length_sq(pos[nb[c, 0]] - x)
    m = wp.outer(x, x)
    for k in range(6):
        q = nb[c, k]
        if q >= 0:
            d = pos[q] - x
            d = d - x * wp.dot(d, x)
            m += wp.outer(d, d) / l2
            g += d * ((p[q] - p[c]) / l2)
    return wp.inverse(m) * g


@wp.kernel
def k_wind(pos: wp.array(dtype=wp.vec3), nb: wp.array2d(dtype=wp.int32), p: wp.array(dtype=wp.float32),
           ocean: wp.array(dtype=wp.int32), u: wp.array(dtype=wp.vec3)):
    c = wp.tid()
    x = pos[c]
    g = grad(c, p, pos, nb) * (-100.0 / 1.2 / R_M)
    f = 1.458e-4 * x[2]
    e = wp.where(ocean[c] != 0, 2.2e-5, 3.6e-5)
    u[c] = (g * (0.5 * e) - wp.cross(x, g) * f) / (e * e + f * f)   # 0.5: 収束は地表近くの層だけで起こる


@wp.kernel
def k_steer(pos: wp.array(dtype=wp.vec3), nb: wp.array2d(dtype=wp.int32), u: wp.array(dtype=wp.vec3),
            mp: Moist, itcz: wp.float32, um: wp.array(dtype=wp.vec3)):
    """水蒸気を運ぶ風。地表の風に、中緯度の上空の西風を足す。"""
    c = wp.tid()
    x = pos[c]
    la = wp.asin(wp.clamp(x[2], -1.0, 1.0)) - 0.35 * itcz
    y = (wp.abs(la) - 0.82) / 0.36
    e = wp.cross(wp.vec3(0.0, 0.0, 1.0), x)
    um[c] = u[c] * mp.low + wp.normalize(e + wp.vec3(1.0e-9, 0.0, 0.0)) * (mp.jet * wp.exp(-y * y))


@wp.kernel
def k_storm(pos: wp.array(dtype=wp.vec3), nb: wp.array2d(dtype=wp.int32), t: wp.array(dtype=wp.float32), mp: Moist, st: wp.array(dtype=wp.float32)):
    """温帯低気圧の強さ。極へ向かって冷える傾きと自転の効き（緯度）に比例して発達する（Eady の成長率の形）。

    西が冷たく東が暖かい所（冬の大陸の東岸）では強まり、その逆（西岸）では弱まる。"""
    c = wp.tid()
    x = pos[c]
    pole = wp.normalize(wp.vec3(0.0, 0.0, 1.0) - x * x[2] + wp.vec3(1.0e-9, 0.0, 0.0)) * wp.sign(x[2])
    west = wp.normalize(wp.cross(x, wp.vec3(0.0, 0.0, 1.0)) + wp.vec3(1.0e-9, 0.0, 0.0))
    g = wp.max(-wp.dot(grad(c, t, pos, nb), pole + west * mp.side), 0.0) / (R_M * 1.0e-6)     # K/1000km
    st[c] = wp.min(g / mp.storm, 2.0) * wp.min(wp.abs(pos[c][2]) / 0.6, 1.0)


@wp.kernel
def k_edge(pos: wp.array(dtype=wp.vec3), nb: wp.array2d(dtype=wp.int32), wid: wp.array2d(dtype=wp.float32),
           area: wp.array(dtype=wp.float32), um: wp.array(dtype=wp.vec3), z: wp.array(dtype=wp.float32), st: wp.array(dtype=wp.float32),
           mp: Moist, inflow: wp.array2d(dtype=wp.float32), dif: wp.array2d(dtype=wp.float32),
           out: wp.array(dtype=wp.float32), div: wp.array(dtype=wp.float32), lift: wp.array(dtype=wp.float32)):
    """マスの境を通る風の量（1/秒）。lift は斜面を上がる速さ m/s。"""
    c = wp.tid()
    x = pos[c]
    o = 0.0
    dv = 0.0
    eddy = mp.kd * (1.0 + mp.eddy * st[c])
    for k in range(6):
        q = nb[c, k]
        inflow[c, k] = 0.0
        dif[c, k] = 0.0
        if q < 0:
            continue
        d = pos[q] - x
        l = wp.length(d)
        v = wp.dot((um[c] + um[q]) * 0.5, d / l)
        # 高い山脈は低い層の水蒸気を通しにくい
        block = wp.clamp(1.0 - (wp.max(z[q], z[c]) - 1500.0) / 6000.0, 0.3, 1.0)
        g = v * wid[c, k] / area[c] / R_M * block
        dv += v * wid[c, k] / area[c] / R_M
        if g > 0.0:
            o += g
        else:
            inflow[c, k] = -g
        dif[c, k] = eddy * wid[c, k] / l / area[c] / (R_M * R_M) * block
    # 格子がゆがんだ所では、マスの境で数えた発散 dv に偽の模様が出る。最小二乗で求めた値 tr との差を打ち消す
    l2 = wp.length_sq(pos[nb[c, 0]] - x)
    m = wp.outer(x, x)
    a = wp.mat33(0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0)
    for k in range(6):
        q = nb[c, k]
        if q >= 0:
            d = pos[q] - x
            d = d - x * wp.dot(d, x)
            m += wp.outer(d, d) / l2
            a += wp.outer(um[q] - um[c], d) / l2
    tr = wp.trace(a * wp.inverse(m)) / R_M
    out[c] = o + (tr - dv)
    div[c] = tr
    gz = grad(c, z, pos, nb) / R_M
    lift[c] = wp.max(wp.dot(um[c], gz), 0.0)


@wp.kernel
def k_moist(nb: wp.array2d(dtype=wp.int32), inflow: wp.array2d(dtype=wp.float32), dif: wp.array2d(dtype=wp.float32),
            out: wp.array(dtype=wp.float32), div: wp.array(dtype=wp.float32), lift: wp.array(dtype=wp.float32),
            ts: wp.array(dtype=wp.float32), us: wp.array(dtype=wp.vec3), ocean: wp.array(dtype=wp.int32),
            mp: Moist, dt: wp.float32,
            w0: wp.array(dtype=wp.float32), w1: wp.array(dtype=wp.float32),
            soil: wp.array(dtype=wp.float32), pr: wp.array(dtype=wp.float32), acc: wp.float32,
            pos: wp.array(dtype=wp.vec3), st: wp.array(dtype=wp.float32)):
    """水蒸気の柱 W（mm）。P, E は mm/秒。"""
    c = wp.tid()
    w = w0[c]
    q = qsat(ts[c])
    ws = q * 1.2 * 2300.0
    u = wp.length(us[c])
    rr = wp.min(w / ws, 1.1)
    e = mp.evap * 1.2 * 1.25e-3 * (u + 2.6 + mp.gust * st[c]) * q * (0.36 - 0.24 * rr)     # 地表近くの湿度は、柱が乾いていても65%ほどある
    e = wp.min(e, 6.5 / 86400.0)                               # 蒸発に使える熱の上限
    if ocean[c] == 0:
        e = e * wp.clamp(soil[c], 0.0, 1.0) * mp.wet
    elif ts[c] < -2.0:
        e = e * 0.25                                         # 海氷
    if ocean[c] == 0:                                          # 乾いた土は蒸発で冷えないので、空気が暖まって雨になりにくくなる
        ws = qsat(ts[c] + mp.bake * (1.0 - soil[c]) * wp.clamp(ts[c] / 20.0, 0.0, 1.0)) * 1.2 * 2300.0
    r = wp.min(w / ws, 1.5)
    # 下降する空気では雨が減る。極へ向かう風（亜熱帯高気圧の西側）は暖かい空気を運んで上昇し、赤道へ向かう風（東側）は下降する
    x = pos[c]
    s = x[2]
    up = wp.dot(us[c], wp.vec3(0.0, 0.0, 1.0) - x * s) / wp.max(wp.sqrt(1.0 - s * s), 0.05) * wp.clamp(s / 0.35, -1.0, 1.0)
    sub = wp.clamp(1.0 - div[c] / mp.sub + up / mp.turn, mp.sub_lo, mp.sub_hi)
    p = ((wp.exp(mp.rate * (r - mp.crit)) - wp.exp(-mp.rate * mp.crit)) * sub + mp.front * w * r * st[c] * (mp.dry + (1.0 - mp.dry) * sub)) / 86400.0
    p += wp.min(mp.oro * 1.2 * q * lift[c] * r * r, 8.0 / 86400.0)
    p = wp.min(p, w / (mp.life * 86400.0))
    f = e - p - out[c] * w
    for k in range(6):
        n = nb[c, k]
        if n >= 0:
            f += inflow[c, k] * w0[n] + dif[c, k] * (w0[n] - w)
    w1[c] = wp.max(w + dt * f, 0.0)
    pr[c] = pr[c] + acc * p
    if ocean[c] == 0:                                          # 土壌の水分: 雨と蒸発の差でゆっくり変わる
        soil[c] = wp.clamp(soil[c] + dt * (p - e) / 150.0, 0.0, 1.0)


class Climate:
    def __init__(self, par: ClimateParams | None = None):
        self.par = par or ClimateParams()
        self.m = m = get_mesh(self.par.f)
        self.lat = m.array(m.lat)
        l = np.linalg.norm(m.pos_np[m.nb_np] - m.pos_np[:, None], axis=2)
        sw = np.where(m.nb_np >= 0, m.wid.numpy() / np.maximum(l, 1e-9), 0) / m.area_np[:, None]
        self.sw = wp.array((sw * (0.8 / sw.sum(1).max())).astype(np.float32), dtype=wp.float32, device=DEV)

    def _run(self, k, args):
        wp.launch(k, self.m.n, args, device=DEV)

    # ---- 日射 -----------------------------------------------------------
    def insolation(self, day: float) -> np.ndarray:
        P = self.par
        lam = 2 * np.pi * (day - 80.0) / 365.0
        dec = np.arcsin(np.sin(np.deg2rad(P.obliquity)) * np.sin(lam))
        r = 1 + P.ecc * np.cos(lam - np.deg2rad(283.0))
        la = self.m.lat
        h = np.arccos(np.clip(-np.tan(np.clip(la, -1.5707, 1.5707)) * np.tan(dec), -1, 1))
        q = P.solar / np.pi * r * r * (h * np.sin(la) * np.sin(dec) + np.cos(la) * np.cos(dec) * np.sin(h))
        return np.maximum(q, 0).astype(np.float32)

    # ---- 気圧と風 -------------------------------------------------------
    def zonal_mean(self, a, bins=60):
        """なめらかな緯度平均。"""
        x = self.m.pos_np[:, 2]
        k = np.clip(((x + 1) / 2 * bins).astype(int), 0, bins - 1)
        s = np.bincount(k, a * self.m.area_np, bins) / np.bincount(k, self.m.area_np, bins)
        s = np.convolve(np.pad(s, 2, mode="edge"), np.ones(5) / 5, "valid")
        return s, np.interp(x, (np.arange(bins) + 0.5) / bins * 2 - 1, s)

    def pressure(self, t_sl: np.ndarray):
        """気圧の偏差 hPa と、熱帯収束帯の緯度（ラジアン）。"""
        m = self.m
        _, zon = self.zonal_mean(t_sl)
        # 熱帯収束帯は、その経度で一番暖かい緯度に寄る（夏の大陸では内陸へ入り、季節風になる）
        nl = 72
        k = ((m.lon + np.pi) / (2 * np.pi) * nl).astype(int) % nl
        x = m.pos_np[:, 2]
        trop = np.abs(x) < 0.56
        tm = np.array([t_sl[trop & (k == i)].max() for i in range(nl)])
        w = np.where(trop, np.exp((t_sl - tm[k]) / WIND["warm"]), 0) * m.area_np
        loc = np.bincount(k, w * x, nl) / np.bincount(k, w, nl)
        g = np.exp(-0.5 * (np.arange(-14, 15) / 3.5) ** 2)
        loc = np.convolve(np.pad(loc, 14, mode="wrap"), g / g.sum(), "valid")
        fx = (m.lon + np.pi) / (2 * np.pi) * nl - 0.5
        loc_c = np.interp(fx, np.arange(-1, nl + 1), np.r_[loc[-1], loc, loc[0]])
        itcz = float(np.arcsin(loc.mean())) * 0.8
        itc = np.arcsin(np.clip((0.95 - WIND["seek"]) * loc.mean() + WIND["seek"] * loc_c, -1, 1))
        la = np.rad2deg(m.lat) - 0.45 * np.rad2deg(itcz)
        eq = np.rad2deg(m.lat - itc)
        W = WIND
        pz = CubicSpline([0, 14, 31, 46, 62, 76, 90], [2.0, 4.0, W["high"], 1.0, -8.0, -4.0, 0.0],
                         bc_type=((1, 0.0), (1, 0.0)))(np.minimum(np.abs(la), 90))
        pz -= W["trough"] * np.exp(-(eq / W["width"]) ** 2)
        a, b = m.array(t_sl), m.zeros()
        for _ in range(int(14 * (120 / m.dx_km) ** 2)):
            self._run(k_smooth, [m.nb, self.sw, a, b])
            a, b = b, a
        dt = a.numpy() - zon
        pt = -W["heat"] * dt
        p, b = m.array((pz + pt).astype(np.float32)), m.zeros()
        for _ in range(6):
            self._run(k_smooth, [m.nb, self.sw, p, b])
            p, b = b, p
        return p, itcz

    def wind(self, t_sl, ocean):
        p, itcz = self.pressure(t_sl)
        u = self.m.zeros(wp.vec3)
        self._run(k_wind, [self.m.pos, self.m.nb, p, ocean, u])
        return u, itcz, p

    def storms(self, t_sl, mp):
        """温帯低気圧の強さ（約1でふつうの通り道）。"""
        m = self.m
        a, b, st = m.array(np.asarray(t_sl, np.float32)), m.zeros(), m.zeros()
        for k in range(2):
            for _ in range(int(14 * (120 / m.dx_km) ** 2)):
                self._run(k_smooth, [m.nb, self.sw, a, b])
                a, b = b, a
            if k == 0:
                self._run(k_storm, [m.pos, m.nb, a, mp, st])
                a = st
        return a

    # ---- 海流 -----------------------------------------------------------
    def ocean_currents(self, u: np.ndarray, ocean: np.ndarray):
        """年平均の風から流線関数を解き、隣へ運ぶ熱の係数（W/m2/K）にする。"""
        m = self.m
        nb, wid, area = m.nb_np, m.wid.numpy().astype(np.float64), m.area_np.astype(np.float64)
        ok = nb >= 0
        n = m.n
        tau = 1.3e-3 * 1.2 * np.linalg.norm(u, axis=1, keepdims=True) * u          # N/m2
        d = m.pos_np[nb] - m.pos_np[:, None]
        l = np.linalg.norm(d, axis=2)
        l[~ok] = 1
        tang = np.cross(m.pos_np[:, None], d / l[:, :, None])                      # 境に沿う向き（反時計回り）
        curl = (np.where(ok, ((tau[:, None] + tau[nb]) * 0.5 * tang).sum(2) * wid, 0)).sum(1) / area / R_M
        r = 5.0e-6                                                                  # 海底の摩擦 1/s
        H = 500.0
        rhs = curl / (1025.0 * H)
        # r ∇²ψ + (2Ω/R) ∂ψ/∂λ(東向き) = curl τ / ρH
        beta = 1.458e-4 * np.sqrt(1 - m.pos_np[:, 2] ** 2) / R_M
        east = np.cross([0, 0, 1.0], m.pos_np)
        east /= np.linalg.norm(east, axis=1, keepdims=True) + 1e-9
        lap = np.where(ok, wid / l, 0) / area[:, None] / R_M ** 2
        cosang = np.where(ok, ((d / l[:, :, None]) * east[:, None]).sum(2), 0)
        # 東向きの微分。西岸の流れが細く残るよう、西の壁側は風上差分にする
        de = np.where(ok, 2.0 / 6 * cosang / l / R_M, 0)
        A = r * lap + beta[:, None] * de + np.abs(beta[:, None] * de) * 0.6
        diag = -(r * lap).sum(1) - (beta[:, None] * de).sum(1) - (np.abs(beta[:, None] * de) * 0.6).sum(1)
        oc = ocean.astype(bool)
        idx = -np.ones(n, np.int64)
        idx[oc] = np.arange(oc.sum())
        ro = np.repeat(np.arange(n), 6)
        co = nb.ravel()
        k = oc[ro] & (co >= 0)
        k &= oc[np.maximum(co, 0)]
        M = coo_matrix((A.ravel()[k], (idx[ro[k]], idx[co[k]])), shape=(oc.sum(),) * 2) + \
            coo_matrix((diag[oc], (np.arange(oc.sum()),) * 2), shape=(oc.sum(),) * 2)
        psi = np.zeros(n)
        if oc.sum() > 100:
            scale = 1.0 / np.abs(diag[oc]).mean()
            psi[oc] = spsolve(csc_matrix(M) * scale, rhs[oc] * scale)
        # 境の両端（三角形の中心）のψの差 = 通る水の量
        m6 = np.where(nb[:, 5] < 0, 5, 6)
        kk = np.arange(6)[None, :]
        nx = np.take_along_axis(nb, (kk + 1) % m6[:, None], 1)
        pv = np.take_along_axis(nb, (kk - 1) % m6[:, None], 1)
        c1 = (psi[:, None] + psi[nb] + psi[nx]) / 3
        c0 = (psi[:, None] + psi[nb] + psi[pv]) / 3
        q = np.where(ok, c1 - c0, 0)            # m2/s。外向きが正（u = k×∇ψ）
        q = -q
        both = oc[:, None] & ok & oc[nb]
        q[~both] = 0
        coef = np.maximum(-q, 0) / (area[:, None] * R_M ** 2) * 1025 * 3990 * 120.0   # 上から120mが熱を運ぶ
        self.psi = psi
        return np.minimum(coef, 900.0).astype(np.float32), q

    def air_heat(self, u):
        """風が隣のマスから運び込む熱の係数 W/m2/K（中緯度の西風で大陸の西岸が暖かくなる）。"""
        m = self.m
        nb = m.nb_np
        east = np.cross([0, 0, 1.0], m.pos_np)
        east /= np.linalg.norm(east, axis=1, keepdims=True) + 1e-9
        v = 0.5 * u + east * (9.0 * np.exp(-((np.abs(m.lat) - 0.87) / 0.33) ** 2))[:, None]
        d = m.pos_np[nb] - m.pos_np[:, None]
        l = np.linalg.norm(d, axis=2)
        out = ((v[:, None] + v[nb]) * 0.5 * d).sum(2) / np.maximum(l, 1e-9)
        return np.where(nb >= 0, np.maximum(-out, 0) * m.wid.numpy() / (m.area_np[:, None] * R_M) * self.par.air, 0)

    # ---- 本体 -----------------------------------------------------------
    def run(self, z: np.ndarray, ocean: np.ndarray, currents=True, warm=0.0, moist=True):
        """z: 海面からの高さ m（この格子）。月ごとの結果を辞書で返す。"""
        P, m = self.par, self.m
        oc = m.array(ocean.astype(np.int32), wp.int32)
        ok = m.nb_np >= 0
        l = np.linalg.norm(m.pos_np[m.nb_np] - m.pos_np[:, None], axis=2)
        # 熱の輸送 W/m2/K。海と陸、緯度で変える（Zhuang et al. 2017 の2次元EBMと同じ形）
        s5 = np.abs(np.sin(m.lat)) ** 3
        D = np.where(ocean, 0.65 + (P.d_ocean - 0.65) * s5, 0.65 + (P.d_land - 0.65) * np.abs(np.sin(m.lat)))
        D = np.where(np.abs(m.lat) < 0.45, D * (1 + 0.45 * np.cos(m.lat / 0.45 * np.pi / 2) ** 2), D)
        cond = np.where(ok, m.wid.numpy() / np.maximum(l, 1e-9), 0) / m.area_np[:, None]
        cond *= 0.5 * (D[:, None] + D[m.nb_np])
        gcond = wp.array(cond.astype(np.float32), dtype=wp.float32, device=DEV)
        adv = wp.zeros((m.n, 6), dtype=wp.float32, device=DEV)
        s2 = np.sin(m.lat) ** 2
        t0, t1 = m.array((28 - 48 * s2).astype(np.float32)), m.zeros()
        qf = m.zeros()
        steps = int(np.ceil(YEAR / (CAP_LAND / (cond.sum(1).max() + 900.0) * 0.95) / 480)) * 480
        dt = YEAR / steps
        sm = steps // 12
        q = [m.array(self.insolation((k + 0.5) * 365 / 48)) for k in range(48)]
        z_g = m.array(np.maximum(z, 0).astype(np.float32))
        qc = m.zeros()
        with wp.ScopedCapture(device=DEV) as cap:                     # くり返しをまとめてGPUに置く
            for a, b in ((t0, t1), (t1, t0)) * 5:
                self._run(k_ebm, [m.nb, gcond, adv, oc, z_g, self.lat, qc, qf, P.olr_a - warm * P.olr_b, P.olr_b, dt, a, b])
        for y in range(P.years):
            mon = []
            for mo in range(12):
                mean = np.zeros(m.n, np.float32)
                for part in range(4):
                    wp.copy(qc, q[mo * 4 + part])
                    for _ in range(sm // 40):
                        wp.capture_launch(cap.graph)
                    mean += t0.numpy() / 4
                mon.append(mean)
            if currents and y in (P.years // 3, 2 * P.years // 3):
                us = np.mean([self.wind(t, oc)[0].numpy() for t in mon], 0)
                c, _ = self.ocean_currents(us, ocean)
                adv.assign(np.minimum(c + self.air_heat(us), 1500.0).astype(np.float32))
        T = np.stack(mon)
        out = dict(T_sl=T, T=T - P.lapse * np.maximum(z, 0) / 1000)
        if moist:
            out.update(self.moisture(T, out["T"], z_g, oc))
        return out

    def moisture(self, T_sl, T, z_g, oc, days=12.0, spin=40.0, avg=18.0, mp=None, init=None):
        """init: 粗い格子で解いた月ごとの (水蒸気, 土壌水分)。あれば、そこから短い時間だけ解く。"""
        m = self.m
        mp = mp or moist_params()
        w0 = m.array((12 * np.exp(0.06 * T[0])).astype(np.float32))
        w1, soil, pr = m.zeros(), m.zeros(), m.zeros()
        soil.fill_(0.5)
        inflow = wp.zeros((m.n, 6), dtype=wp.float32, device=DEV)
        dif = wp.zeros((m.n, 6), dtype=wp.float32, device=DEV)
        out, div, lift, um = m.zeros(), m.zeros(), m.zeros(), m.zeros(wp.vec3)
        Ps, Us, ps, Ws, Ss = [], [], [], [], []
        nm = len(T)
        cache = []
        for k in range(nm):
            u, itcz, p = self.wind(T_sl[k], oc)
            # 水蒸気の柱の気温。山のマスでも、まわりの低い空気がかなり残っているので、標高の影響は半分にする
            cache.append((u, itcz, p, m.array((0.5 * (T[k] + T_sl[k])).astype(np.float32))))
        warmup = 0 if init else 2
        for rnd, k in enumerate([(-2) % nm, (-1) % nm][:warmup] + list(range(nm))):
            if init:
                w0.assign(init[0][k])
                soil.assign(init[1][k])
            u, itcz, p, ts = cache[k]
            self._run(k_steer, [m.pos, m.nb, u, mp, itcz, um])
            st = self.storms(T_sl[k], mp)
            self._run(k_edge, [m.pos, m.nb, m.wid, m.area, um, z_g, st, mp, inflow, dif, out, div, lift])
            tmp = m.zeros()
            for _ in range(4):
                self._run(k_smooth, [m.nb, self.sw, div, tmp])
                div, tmp = tmp, div
            rate = float((out.numpy() + dif.numpy().sum(1)).max())
            dt = min(0.8 / (rate + 1.0 / (mp.life * 86400)), 7200.0)
            n0, n1 = int((spin if rnd == 0 and warmup else days) * 86400 / dt), int(avg * 86400 / dt)
            n0, n1 = n0 // 20 + 1, n1 // 20 + 1
            with wp.ScopedCapture(device=DEV) as cap:
                for a, b in ((w0, w1), (w1, w0)) * 10:
                    self._run(k_moist, [m.nb, inflow, dif, out, div, lift, ts, u, oc, mp, dt, a, b, soil, pr,
                                        1.0 / (20 * n1), m.pos, st])
            for i in range(n0 + n1):
                if i == n0:
                    pr.zero_()
                wp.capture_launch(cap.graph)
            if rnd >= warmup:
                Ws.append(w0.numpy())
                Ss.append(soil.numpy())
                Ps.append(pr.numpy() * 86400)
                Us.append(um.numpy())
                ps.append(p.numpy())
        return dict(P=np.stack(Ps), U=np.stack(Us), slp=np.stack(ps), W=np.stack(Ws), soil=np.stack(Ss))   # mm/日, m/s, hPa


def coarse_annual(clim: Climate, z, ocean, warm=3.0):
    """地質時代用の簡易版。気温は緯度と、海からの遠さだけで決め、降水は夏と冬の2回だけ解く。"""
    m = clim.m
    x = np.sin(m.lat)
    a, b = m.array((~ocean).astype(np.float32)), m.zeros()
    for _ in range(int(40 * (111 / m.dx_km) ** 2)):              # まわりの約700kmに占める陸の割合
        clim._run(k_smooth, [m.nb, clim.sw, a, b])
        a, b = b, a
    t = 28.0 - 46.0 * x ** 2 + warm * (0.4 + x ** 2)
    swing = (4.0 + 11.0 * a.numpy()) * x                         # 夏と冬の振れ幅の半分。内陸ほど大きい
    T = np.array([t + swing, t - swing], np.float32)
    high = 6.0 * np.maximum(z, 0) / 1000
    r = clim.moisture(T, (T - high).astype(np.float32), m.array(np.maximum(z, 0).astype(np.float32)),
                      m.array(ocean.astype(np.int32), wp.int32), days=0.0, spin=0.0)
    return (t - high).astype(np.float32), r["P"].mean(0) * 0.365, r["U"].mean(0)      # ℃, m/年, m/s


def to_mesh(a: np.ndarray, f: int, f2: int):
    return upsample(a, f, f2) if f2 >= f else downsample(a, f, f2)
