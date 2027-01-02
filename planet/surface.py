"""地表の侵食・運搬・堆積（GPU）。地殻変動の時代（粗い格子）と、最後の細かい地形づくりの両方で使う。

  河川        : ストリームパワー則＋堆積（Yuan et al. 2019）。マスより細かい谷の高低差も入れるので、格子の細かさで強さを変えない
  氷河        : 氷の流量で書いたストリームパワー則（Hergarten 2021、Deal & Prasicek 2021）
  斜面        : 拡散（土壌の匍匐）と、限界勾配を超えた分の崩落（地すべり）
  海岸        : 波による削剥。沖に開けた岸ほど強い
  風          : 乾いた土地の砂を吹き払い、風下に積もらせる（砂丘・黄土）
  化学的風化  : 雨と気温で岩が溶ける。溶けた分の一部は暖かい浅い海で石灰岩になる
  海          : 河口からの土砂が大陸棚を埋め、斜面を下って深海へ広がる（混濁流）
標高は m、時間は年、土砂の量は km2・m（= 1000 m3 × 1000）。
"""
from __future__ import annotations

from dataclasses import dataclass

import numpy as np
import warp as wp

from .flow import Flow
from .label import drop_small, label
from .mesh import DEV, R_KM, Mesh

wp.set_module_options({"enable_backward": False})
R_M = R_KM * 1000.0


@dataclass
class SurfaceParams:
    k_river: float = 0.6e-6           # K（m=0.5、降水1m/年、基準の岩）。惑星の種1〜3で、陸の高さと土砂が目標の範囲に入る値。今の地球の地形では年37億トンで、過去5.4億年の平均（50億トン）より少ない（earth_plates.py の river_load）。どの格子でも同じ値を使う
    valley: float = 0.70             # マスより細かい谷の高低差の係数（川の網目を4つの格子で比べて決めた。tests/test_surface.py）
    head_km: float = 1.0             # 川の始まる、斜面の長さ km（これより細かい所は斜面とみなす。自分で決めた値）
    k_ice: float = 2.0               # 氷河の侵食されやすさ（河川に対する倍率。Hergarten 2021 の例と同じ）
    g_dep: float = 0.6               # 堆積の効き方 G
    diff: float = 0.02               # 土壌の匍匐 m2/年（格子幅に合わせて増やす）
    s_crit: float = 0.10             # 格子の幅で平均した限界勾配
    wave: float = 0.45               # 波が崩す土砂。開けた岸1mあたり m3/年
    wind: float = 1.2e-5             # 風食 m/年（完全な砂漠、風速8m/s）
    chem: float = 4.0e-6             # 化学的風化 m/年（降水1m/年、15℃）
    carbonate: float = 2.0e-5        # 石灰岩のたまり方 m/年
    min_sea_km2: float = 4.0e5       # これより小さく切り離された水域は湖とみなす
    closed_km2: float = 1.0e7        # 外洋から切り離された、これより小さい海は、土砂が外へ出ずに中で積もり、埋まれば平野になる（自分で決めた値。地中海は約250万km2）
    shelf_slope: float = 0.5         # 大陸棚の傾き m/km
    fan_km: float = 185.0            # 深海へ流れ下る土砂の量が 1/e になる距離 km（自分で決めた値）


@wp.kernel
def k_prep(z: wp.array(dtype=wp.float32), sea: wp.float32, nb: wp.array2d(dtype=wp.int32),
           base: wp.array(dtype=wp.int32)):
    c = wp.tid()
    base[c] = wp.where(z[c] <= sea, 1, 0)


@wp.kernel
def k_climate(p: wp.array(dtype=wp.float32), t: wp.array(dtype=wp.float32), z: wp.array(dtype=wp.float32),
              tz: wp.array(dtype=wp.float32), area: wp.array(dtype=wp.float32), base: wp.array(dtype=wp.int32),
              cool: wp.float32, lapse: wp.float32,
              runoff: wp.array(dtype=wp.float32), ice: wp.array(dtype=wp.float32), temp: wp.array(dtype=wp.float32)):
    """流出量と氷の収支。t は標高 tz のときの年平均気温。"""
    c = wp.tid()
    te = t[c] - cool - lapse * (z[c] - tz[c]) / 1000.0
    temp[c] = te
    # 蒸発散は Turc の式。流出 = 降水 - 蒸発散
    pm = p[c] * 1000.0
    l = 300.0 + 25.0 * te + 0.05 * te * te * te
    l = wp.max(l, 200.0)
    et = wp.min(pm / wp.sqrt(0.9 + (pm / l) * (pm / l)), pm)
    runoff[c] = wp.max(pm - et, 0.02 * pm) / 1000.0 * area[c]
    # 雪として積もる量 - 融ける量（年平均気温による簡単な積算暖度）
    snow = wp.clamp((2.0 - te) / 12.0, 0.0, 1.0)
    melt = 0.55 * wp.max(te + 7.0, 0.0)
    ice[c] = (p[c] * snow - melt) * area[c]
    if base[c] != 0:
        runoff[c] = 0.0
        ice[c] = 0.0


@wp.kernel
def k_iceflux(nb: wp.array2d(dtype=wp.int32), rec: wp.array(dtype=wp.int32), src: wp.array(dtype=wp.float32),
              a: wp.array(dtype=wp.float32), b: wp.array(dtype=wp.float32)):
    """氷の流量。融ける場所では減り、0より小さくはならない。"""
    c = wp.tid()
    s = src[c]
    for k in range(6):
        q = nb[c, k]
        if q >= 0 and rec[q] == c:
            s += a[q]
    b[c] = wp.max(s, 0.0)


@wp.kernel
def k_erodibility(q: wp.array(dtype=wp.float32), qi: wp.array(dtype=wp.float32), acc: wp.array(dtype=wp.float32),
                  area: wp.array(dtype=wp.float32), hard: wp.array(dtype=wp.float32), sed: wp.array(dtype=wp.float32),
                  temp: wp.array(dtype=wp.float32), dry: wp.array(dtype=wp.float32),
                  kr: wp.float32, kg: wp.float32, g: wp.float32, runoff: wp.array(dtype=wp.float32), vl: wp.float32,
                  kq: wp.array(dtype=wp.float32), ga: wp.array(dtype=wp.float32), gam: wp.array(dtype=wp.float32)):
    c = wp.tid()
    k = kr * hard[c] * wp.where(sed[c] > 30.0, 2.2, 1.0)            # 固まっていない堆積物は削れやすい
    # 河川と氷河: K_eff Q^m = Kf Qf^m + Kg Qi^m（Hergarten 2021 の有効侵食係数）
    f = 1000.0 * wp.sqrt(wp.max(q[c], 0.0))
    w = 1000.0 * wp.sqrt(wp.max(qi[c], 0.0))
    kq[c] = k * (f + kg * w)
    ga[c] = g * area[c] / wp.max(acc[c], area[c])
    # マスの中の支流: 流域が x^2 の川の勾配は E / (k sqrt(流出) x)。これを源流からマスの幅まで足すと対数になる。vl = 係数 × ln(幅/源流)
    gam[c] = vl / (k * (wp.sqrt(wp.max(runoff[c] / area[c], 1.0e-4)) + kg * wp.sqrt(wp.max(qi[c], 0.0) / wp.max(acc[c], area[c]))))


@wp.kernel
def k_water_level(z: wp.array(dtype=wp.float32), base: wp.array(dtype=wp.int32), sea: wp.float32,
                  zs: wp.array(dtype=wp.float32)):
    """海のマスは水面の高さにする（川も斜面の土も、海底ではなく海面へ向かう）。"""
    c = wp.tid()
    zs[c] = wp.where(base[c] != 0, sea, z[c])


@wp.kernel
def k_hill(z: wp.array(dtype=wp.float32), base: wp.array(dtype=wp.int32), pos: wp.array(dtype=wp.vec3),
           nb: wp.array2d(dtype=wp.int32), wid: wp.array2d(dtype=wp.float32), area: wp.array(dtype=wp.float32),
           diff: wp.float32, sc: wp.float32, dt: wp.float32, z1: wp.array(dtype=wp.float32)):
    """斜面: 匍匐と崩落。隣との移動量が対称なので、土砂の量は変わらない。"""
    c = wp.tid()
    s = 0.0
    for k in range(6):
        q = nb[c, k]
        if q < 0 or (base[c] != 0 and base[q] != 0):
            continue
        l = wp.length(pos[q] - pos[c])
        dz = z[q] - z[c]
        lm = l * R_M
        g = wp.abs(dz) / lm
        f = diff * dt * wid[c, k] / l * dz / (area[c] * R_M * R_M)
        lim = 0.14 * dz
        if wp.abs(f) > wp.abs(lim):
            f = lim
        if g > sc:                                    # 限界勾配を超えた分をくずす
            f += wp.sign(dz) * (wp.abs(dz) - sc * lm) * 0.10
        s += f
    z1[c] = z[c] + s


@wp.kernel
def k_coast(z: wp.array(dtype=wp.float32), base: wp.array(dtype=wp.int32), nb: wp.array2d(dtype=wp.int32),
            fetch: wp.array(dtype=wp.float32), hard: wp.array(dtype=wp.float32), sea: wp.float32,
            rate: wp.float32, dz: wp.array(dtype=wp.float32)):
    c = wp.tid()
    e = 0.0
    if base[c] == 0:
        n = 0.0
        for k in range(6):
            q = nb[c, k]
            if q >= 0 and base[q] != 0:
                n += fetch[q]
        if n > 0.0:
            h = z[c] - sea
            # 高い崖ほど崩す土砂が多いので、標高の下がり方は遅い
            e = rate * hard[c] * (n / 3.0) * 300.0 / (h + 300.0)
            e = wp.min(e, h + 15.0)
    dz[c] = dz[c] - e


@wp.kernel
def k_fetch(base: wp.array(dtype=wp.int32), nb: wp.array2d(dtype=wp.int32), a: wp.array(dtype=wp.float32),
            b: wp.array(dtype=wp.float32)):
    c = wp.tid()
    if base[c] == 0:
        b[c] = 0.0
        return
    s = a[c]
    for k in range(6):
        q = nb[c, k]
        if q >= 0:
            s += a[q]
    b[c] = s / 7.0


@wp.kernel
def k_wind0(p: wp.array(dtype=wp.float32), temp: wp.array(dtype=wp.float32), wind: wp.array(dtype=wp.vec3),
            base: wp.array(dtype=wp.int32), qi: wp.array(dtype=wp.float32), hard: wp.array(dtype=wp.float32),
            rate: wp.float32, e: wp.array(dtype=wp.float32)):
    """風が巻き上げる量。乾燥していて風が強いほど多い（風速の3乗）。"""
    c = wp.tid()
    e[c] = 0.0
    if base[c] == 0 and qi[c] <= 0.0:
        pet = 0.25 + 0.055 * wp.max(temp[c], 0.0)
        dry = wp.clamp(1.0 - p[c] / pet / 0.25, 0.0, 1.0)
        u = wp.min(wp.length(wind[c]) / 8.0, 1.8)
        e[c] = rate * dry * u * u * u * hard[c]


@wp.kernel
def k_dust(pos: wp.array(dtype=wp.vec3), nb: wp.array2d(dtype=wp.int32), wind: wp.array(dtype=wp.vec3),
           e: wp.array(dtype=wp.float32), p: wp.array(dtype=wp.float32), dx: wp.float32,
           a: wp.array(dtype=wp.float32), b: wp.array(dtype=wp.float32)):
    """砂とちりを風下へ1マスずつ運ぶ。雨の多い所ほど落ちやすい。"""
    c = wp.tid()
    s = e[c]
    for k in range(6):
        q = nb[c, k]
        if q < 0:
            continue
        # 風上の q から来る割合（6方向のうち風の向きに近い隣へ分ける）
        t = 0.0
        me = 0.0
        w = wp.normalize(wind[q] + wp.vec3(1.0e-6, 0.0, 0.0))
        for j in range(6):
            r = nb[q, j]
            if r >= 0:
                h = wp.max(wp.dot(wp.normalize(pos[r] - pos[q]), w), 0.0)
                h = h * h
                t += h
                if r == c:
                    me = h
        drop = wp.clamp(dx / (900.0 / (0.3 + 2.0 * p[q])), 0.0, 0.9)
        s += a[q] * (1.0 - drop) * me / wp.max(t, 1.0e-6)
    b[c] = s


@wp.kernel
def k_dust_sum(a: wp.array(dtype=wp.float32), e: wp.array(dtype=wp.float32), p: wp.array(dtype=wp.float32), dx: wp.float32,
               area: wp.array(dtype=wp.float32), tot: wp.array(dtype=wp.int64)):
    c = wp.tid()
    wp.atomic_add(tot, 0, wp.int64(e[c] * area[c] * 1.0e9))
    wp.atomic_add(tot, 1, wp.int64(a[c] * wp.clamp(dx / (900.0 / (0.3 + 2.0 * p[c])), 0.0, 0.9) * area[c] * 1.0e9))


@wp.kernel
def k_wind1(a: wp.array(dtype=wp.float32), e: wp.array(dtype=wp.float32), p: wp.array(dtype=wp.float32),
            dx: wp.float32, dt: wp.float32, base: wp.array(dtype=wp.int32), temp: wp.array(dtype=wp.float32),
            hard: wp.array(dtype=wp.float32), chem: wp.float32, dz: wp.array(dtype=wp.float32), mar: wp.array(dtype=wp.float32),
            area: wp.array(dtype=wp.float32), dis: wp.array(dtype=wp.float32), more: wp.float32):
    c = wp.tid()
    drop = wp.clamp(dx / (900.0 / (0.3 + 2.0 * p[c])), 0.0, 0.9)
    d = a[c] * drop * more
    dis[c] = 0.0
    if base[c] == 0:
        w = chem * hard[c] * wp.min(p[c], 3.0) * wp.exp(wp.clamp((temp[c] - 15.0) / 14.0, -3.0, 1.2))      # 化学的風化
        dis[c] = w * dt * area[c]
        dz[c] = dz[c] + (d - e[c] - w) * dt
    else:
        mar[c] = mar[c] + d * dt * area[c]


@wp.kernel
def k_coastdist(pos: wp.array(dtype=wp.vec3), nb: wp.array2d(dtype=wp.int32), a: wp.array(dtype=wp.float32),
                b: wp.array(dtype=wp.float32)):
    c = wp.tid()
    s = float(a[c])
    for k in range(6):
        q = nb[c, k]
        if q >= 0:
            s = wp.min(s, a[q] + wp.length(pos[q] - pos[c]) * R_KM)
    b[c] = s


PLAIN = 3.0                        # 埋まった海にできる平野の高さ m（自分で決めた値）


@wp.kernel
def k_marine(z: wp.array(dtype=wp.float32), base: wp.array(dtype=wp.int32), nb: wp.array2d(dtype=wp.int32),
             pos: wp.array(dtype=wp.vec3), area: wp.array(dtype=wp.float32), dist: wp.array(dtype=wp.float32),
             s0: wp.array(dtype=wp.float32), s1: wp.array(dtype=wp.float32), dep: wp.array(dtype=wp.float32),
             new: wp.array(dtype=wp.float32), to: wp.array(dtype=wp.int32), sea: wp.float32, slope: wp.float32,
             phi: wp.float32, fall: wp.float32, shut: wp.array(dtype=wp.int32)):
    """土砂を1マス先へ。置ける量だけ置いて、残りは低い方へ流す。

    dep は隣のマスも読むので、書く先は new に分ける（同じ配列に書くと、計算の順番で結果が変わる）。"""
    c = wp.tid()
    new[c] = dep[c]
    to[c] = -1
    s1[c] = 0.0
    s = s0[c]
    if s <= 0.0:
        return
    if base[c] == 0:
        new[c] = dep[c] + s / area[c]
        return
    h = z[c] + dep[c] * phi
    top = sea - 12.0 - slope * dist[c]                 # 大陸棚の面（波で均される深さ）
    if shut[c] >= 0:
        top = sea + PLAIN                              # 閉じた海は、海面の上まで埋まる
    room = wp.max(top - h, 0.0)
    b = int(-1)
    lo = float(1.0e9)
    for k in range(6):
        q = nb[c, k]
        if q >= 0 and base[q] != 0:
            e = z[q] + dep[q] * phi
            if e < lo:
                lo = e
                b = q
    if b < 0:                                          # 1マスだけの海（湖のようなもの）
        room = wp.max(sea - 2.0 - h, 0.0)
    elif lo >= h:                                      # くぼ地: まわりの高さまで埋めたら、あふれて隣へ
        room = wp.min(room, lo - h + 15.0)
    put = wp.min(s / area[c], room / phi)
    if h < sea - 1500.0:                               # 深海: 少しずつ落としながら遠くへ広がる
        put = wp.min(wp.min(put, s * fall / area[c]), 250.0)
    new[c] = dep[c] + put
    s1[c] = wp.max(s - put * area[c], 0.0)
    to[c] = b


@wp.kernel
def k_marine_move(nb: wp.array2d(dtype=wp.int32), to: wp.array(dtype=wp.int32), s1: wp.array(dtype=wp.float32),
                  s0: wp.array(dtype=wp.float32)):
    c = wp.tid()
    s = 0.0
    if to[c] < 0:
        s = s1[c]
    for k in range(6):
        q = nb[c, k]
        if q >= 0 and to[q] == c:
            s += s1[q]
    s0[c] = s


@wp.kernel
def k_dep_smooth(base: wp.array(dtype=wp.int32), nb: wp.array2d(dtype=wp.int32), area: wp.array(dtype=wp.float32),
                 a: wp.array(dtype=wp.float32), b: wp.array(dtype=wp.float32)):
    c = wp.tid()
    s = a[c]
    if base[c] != 0:
        for k in range(6):
            q = nb[c, k]
            if q >= 0 and base[q] != 0:
                s += (a[q] - a[c]) * 0.12
    b[c] = s


@wp.kernel
def k_carb(z: wp.array(dtype=wp.float32), base: wp.array(dtype=wp.int32), temp: wp.array(dtype=wp.float32),
           sea: wp.float32, rate: wp.float32, dt: wp.float32, lat: wp.array(dtype=wp.float32),
           dep: wp.array(dtype=wp.float32), phi: wp.float32):
    """暖かく浅い海の石灰岩と、深海にゆっくり積もる軟泥。"""
    c = wp.tid()
    if base[c] == 0:
        return
    d = sea - z[c]
    r = 0.0
    if d < 150.0:
        r = rate * wp.clamp((temp[c] - 17.0) / 6.0, 0.0, 1.0)
        r = wp.min(r * dt, wp.max(d - 6.0, 0.0) / phi) / dt
    r += 2.0e-6
    dep[c] = dep[c] + r * dt


@wp.kernel
def k_add(a: wp.array(dtype=wp.float32), b: wp.array(dtype=wp.float32), s: wp.float32):
    c = wp.tid()
    a[c] = a[c] + s * b[c]


@wp.kernel
def k_marine_src(qs: wp.array(dtype=wp.float32), base: wp.array(dtype=wp.int32), rec: wp.array(dtype=wp.int32),
                 lost: wp.array(dtype=wp.float32), area: wp.array(dtype=wp.float32), nb: wp.array2d(dtype=wp.int32),
                 mar: wp.array(dtype=wp.float32)):
    """海へ入る土砂: 河口の流量と、海岸で削れた分。"""
    c = wp.tid()
    if base[c] != 0:
        s = wp.max(qs[c], 0.0)
        for k in range(6):
            q = nb[c, k]
            if q >= 0 and base[q] == 0 and lost[q] > 0.0:
                n = 0.0
                for j in range(6):
                    r = nb[q, j]
                    if r >= 0 and base[r] != 0:
                        n += 1.0
                s += lost[q] * area[q] / n
        mar[c] = mar[c] + s


class Surface:
    def __init__(self, mesh: Mesh, par: SurfaceParams | None = None):
        self.m, self.par = mesh, par or SurfaceParams()
        self.flow = Flow(mesh)
        m = mesh
        self.base = m.zeros(wp.int32)
        self.area = self.flow.area_km2
        self.acc = None
        (self.runoff, self.ice, self.temp, self.q, self.qi, self.kq, self.ga, self.z1, self.z2, self.qs, self.dz,
         self.mar, self.dep, self.dep2, self.t0, self.t1, self.t2, self.gam, self.zs) = (m.zeros() for _ in range(19))
        self.to = m.zeros(wp.int32)
        self.room = m.zeros()
        self.lat = m.array(m.lat)
        self.budget = {}

    def _run(self, k, args):
        wp.launch(k, self.m.n, args, device=DEV)

    def step(self, z: wp.array, sea: float, dt: float, precip: wp.array, tmean: wp.array, tz: wp.array,
             wind: wp.array, hard: wp.array, sed: wp.array, phi=1.0, phi_sea=1.0, cool=0.0, lapse=5.5,
             ice_iters=60, marine_iters=80, wind_iters=24):
        """dt 年ぶんの侵食と堆積。戻り値 (陸の削剥の正負, 海の堆積): どちらも岩の厚さ m（正が増える）。

        phi, phi_sea: アイソスタシーの沈み込みを同時に計算するときの、標高の変わり方の割合。
        """
        P, m, fl = self.par, self.m, self.flow
        base = self.base
        self._run(k_prep, [z, sea, m.nb, base])
        drop_small(m, base, max(3, int(P.min_sea_km2 / (m.dx_km ** 2 * 0.866))))   # 内陸の低地は海ではなく盆地や湖
        zs = self.zs
        self._run(k_water_level, [z, base, sea, zs])
        fl.route(zs, base)
        self._run(k_climate, [precip, tmean, z, tz, self.area, base, cool, lapse, self.runoff, self.ice, self.temp])
        self.acc = fl.accumulate(self.area, self.acc)
        fl.accumulate(self.runoff, self.q)
        a, b = self.qi, self.t0
        a.zero_()
        for _ in range(ice_iters):
            self._run(k_iceflux, [m.nb, fl.rec, self.ice, a, b])
            a, b = b, a
        self.qi, self.t0 = a, b
        self._run(k_erodibility, [self.q, self.qi, self.acc, self.area, hard, sed, self.temp, self.temp, P.k_river,
                                  P.k_ice, P.g_dep, self.runoff, P.valley * max(np.log(m.dx_km / P.head_km), 0.0),
                                  self.kq, self.ga, self.gam])
        fl.erode(zs, self.kq, self.ga, self.gam, dt, phi, self.z1, self.qs)

        # 斜面
        dkm = m.dx_km
        a, b = self.z1, self.z2
        for _ in range(3):
            self._run(k_hill, [a, base, m.pos, m.nb, m.wid, m.area, P.diff * dkm * 40.0, P.s_crit, dt / 3 * phi, b])
            a, b = b, a
        self.z1, self.z2 = a, b
        wp.copy(self.dz, self.z1)
        self._run(k_add, [self.dz, zs, -1.0])
        s = 1.0 / phi
        self._run(k_scale, [self.dz, s])                    # 標高の変化 → 岩の厚さの変化

        # 風と化学的風化
        self.mar.zero_(), self.t2.zero_()
        self._run(k_wind0, [precip, self.temp, wind, base, self.qi, hard, P.wind, self.t2])
        a, b = self.t0, self.t1
        wp.copy(a, self.t2)
        for _ in range(wind_iters):
            self._run(k_dust, [m.pos, m.nb, wind, self.t2, precip, m.dx_km, a, b])
            a, b = b, a
        dis = b
        dust = wp.zeros(2, dtype=wp.int64, device=DEV)            # 遠くへ運ばれる途中の分も、同じ割合で積もらせる
        self._run(k_dust_sum, [a, self.t2, precip, m.dx_km, self.area, dust])
        up, down = dust.numpy()
        self._run(k_wind1, [a, self.t2, precip, m.dx_km, dt, base, self.temp, hard, P.chem, self.dz, self.mar, self.area, dis, float(up / down) if down > 0 else 1.0])

        # 海岸
        a, b = self.t1, self.t2
        self._run(k_one, [base, a])
        for _ in range(max(2, int(200 / m.dx_km))):
            self._run(k_fetch, [base, m.nb, a, b])
            a, b = b, a
        lost = b
        lost.zero_()
        self._run(k_coast, [z, base, m.nb, a, hard, sea, P.wave / (m.dx_km * 1000.0) * dt, lost])
        self._run(k_add, [self.dz, lost, 1.0])
        self._run(k_scale, [lost, -1.0])

        # 海の堆積
        self._run(k_marine_src, [self.qs, base, fl.rec, lost, self.area, m.nb, self.mar])
        a, b = self.t0, self.z2
        self._run(k_dist_init, [base, a])
        for _ in range(int(min(500 / m.dx_km, 70)) + 1):
            self._run(k_coastdist, [m.pos, m.nb, a, b])
            a, b = b, a
        dist, s1 = a, b
        self.dep.zero_()
        shut, seas = self.closed_seas()
        self._run(k_carb, [z, base, self.temp, sea, P.carbonate, dt, self.lat, self.dep, phi_sea])
        for _ in range(marine_iters):
            self._run(k_marine, [z, base, m.nb, m.pos, self.area, dist, self.mar, s1, self.dep, self.dep2, self.to, sea,
                                 P.shelf_slope, phi_sea, 1.0 - np.exp(-m.dx_km / P.fan_km), shut])
            self.dep, self.dep2 = self.dep2, self.dep
            self._run(k_marine_move, [m.nb, self.to, s1, self.mar])
        # まだ運ばれている途中の分は、海の中に薄く広げる。閉じた海の分はその中に積み、あふれた分だけを外洋へ出す
        tot, pond = wp.zeros(2, dtype=wp.int64, device=DEV), wp.zeros((max(seas, 1), 2), dtype=wp.float64, device=DEV)
        self._run(k_rest, [z, base, self.mar, self.area, sea, phi_sea, self.dep, tot, shut, self.room, pond])
        left, deep = tot.numpy() / 1024.0
        if seas:
            have, room = pond.numpy().T
            left += np.maximum(have - room, 0).sum()
            self._run(k_pond, [shut, self.room, wp.array(np.minimum(have / np.maximum(room, 1e-9), 1).astype(np.float32), dtype=wp.float32, device=DEV), self.dep])
        if deep > 0:
            self._run(k_blanket, [z, base, sea, float(left / deep), self.dep])
        a, b = self.dep, s1
        for _ in range(4):
            self._run(k_dep_smooth, [base, m.nb, self.area, a, b])
            a, b = b, a
        wp.copy(self.t1, a)
        return self.dz, self.t1

    def closed_seas(self):
        """外洋から切り離された海の番号（それ以外は -1）と、その数。"""
        m, base = self.m, self.base.numpy()
        lab = label(m, self.base).numpy()
        size = np.bincount(lab[base != 0], self.area.numpy()[base != 0], m.n)
        ids = np.flatnonzero((size > 0) & (size < self.par.closed_km2))
        ids = ids[ids != size.argmax()]
        no = np.full(m.n, -1, np.int32)
        no[ids] = np.arange(len(ids))
        return m.array(np.where(base != 0, no[lab], -1).astype(np.int32), wp.int32), len(ids)

    def denudation(self, dt):
        """陸の平均の削剥 mm/年 と、海へ出る土砂 km3/年。"""
        a = self.area.numpy().astype(np.float64)
        land = self.base.numpy() == 0
        v = -(self.dz.numpy() * a)[land].sum() / 1000 / dt
        return v / a[land].sum() * 1e6, v


@wp.kernel
def k_rest(z: wp.array(dtype=wp.float32), base: wp.array(dtype=wp.int32), mar: wp.array(dtype=wp.float32),
           area: wp.array(dtype=wp.float32), sea: wp.float32, phi: wp.float32, dep: wp.array(dtype=wp.float32),
           tot: wp.array(dtype=wp.int64), shut: wp.array(dtype=wp.int32), room: wp.array(dtype=wp.float32), pond: wp.array2d(dtype=wp.float64)):
    """まだ運ばれている途中の土砂。水面の下に収まる分だけ置き、残りは濁った水として沖へ出す。閉じた海では、海ごとに集計する（k_pond で中に積む）。"""
    c = wp.tid()
    if base[c] == 0:
        return
    if shut[c] >= 0:
        room[c] = wp.max(sea + PLAIN - z[c] - dep[c] * phi, 0.0) / phi
        wp.atomic_add(pond, shut[c], 0, wp.float64(mar[c]))
        wp.atomic_add(pond, shut[c], 1, wp.float64(room[c] * area[c]))
        return
    s = mar[c] / area[c]
    put = wp.min(s, wp.max(sea - 5.0 - z[c] - dep[c] * phi, 0.0) / phi)
    put = wp.min(put, 100.0)
    dep[c] = dep[c] + put
    wp.atomic_add(tot, 0, wp.int64((s - put) * area[c] * 1024.0))
    if z[c] < sea - 2000.0:
        wp.atomic_add(tot, 1, wp.int64(area[c] * 1024.0))


@wp.kernel
def k_pond(shut: wp.array(dtype=wp.int32), room: wp.array(dtype=wp.float32), share: wp.array(dtype=wp.float32), dep: wp.array(dtype=wp.float32)):
    """閉じた海に残った土砂を、深い所ほど厚く積む。"""
    c = wp.tid()
    if shut[c] >= 0:
        dep[c] = dep[c] + share[shut[c]] * room[c]


@wp.kernel
def k_blanket(z: wp.array(dtype=wp.float32), base: wp.array(dtype=wp.int32), sea: wp.float32, h: wp.float32,
              dep: wp.array(dtype=wp.float32)):
    c = wp.tid()
    if base[c] != 0 and z[c] < sea - 2000.0:
        dep[c] = dep[c] + h


@wp.kernel
def k_scale(a: wp.array(dtype=wp.float32), s: wp.float32):
    c = wp.tid()
    a[c] = a[c] * s


@wp.kernel
def k_one(base: wp.array(dtype=wp.int32), a: wp.array(dtype=wp.float32)):
    c = wp.tid()
    a[c] = wp.where(base[c] != 0, 1.0, 0.0)


@wp.kernel
def k_dist_init(base: wp.array(dtype=wp.int32), a: wp.array(dtype=wp.float32)):
    c = wp.tid()
    a[c] = wp.where(base[c] != 0, 1.0e6, 0.0)
