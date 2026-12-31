"""目的の時代の自然環境（GPU）: 気候 → 氷床 → 植生 → 川と湖。

  氷床: 薄氷近似（SIA、Glen の流動則）で、降雪と融解が釣り合う厚さを求める
  植生: BIOME モデル（Prentice et al. 1992）。14の植物の型が、寒さ・暖かさ・乾きの限界で現れるかを調べ、
        一番優位な型の組み合わせで植生を決める。限界値は R パッケージ macroBiome の表と同じ
  水  : 1日ごとの土壌水分（Cramer & Prentice 1988 の方式）から流出量を求め、川と湖にする
"""
from __future__ import annotations

import numpy as np
import warp as wp

from .ages import greenhouse
from .climate import Climate, ClimateParams, here, to_mesh
from .flow import Flow
from .ice import D_MAX, LAPSE, SLIDE, SOFT, k_massbal, k_sia, k_sia_d, k_sum
from .label import drop_small
from .lakes import balance
from .mesh import DEV, R_KM, get_mesh
from .refine import Transfer, smooth

wp.set_module_options({"enable_backward": False})
R_M = R_KM * 1000.0

BIOMES = ["海", "熱帯雨林", "熱帯季節林", "サバンナ・熱帯乾燥林", "照葉樹林・暖温帯林", "温帯落葉樹林", "冷温帯混交林",
          "冷温帯針葉樹林", "タイガ", "寒冷混交林", "寒冷落葉樹林", "乾燥低木林", "暖かい草原", "冷涼な草原（ステップ）", "ツンドラ",
          "高温砂漠", "半砂漠", "極地砂漠", "氷床"]
# 寒い月tc(下,上) gdd0下 gdd5下 暖かい月tw下 水分(下,上) 優位順
PFT = np.array([
    [15.5, 1e9, 0, 0, -1e9, 0.80, 1e9, 1], [15.5, 1e9, 0, 0, -1e9, 0.45, 0.95, 1], [5.0, 1e9, 0, 0, -1e9, 0.65, 1e9, 2],
    [-15.0, 15.5, 0, 1200, -1e9, 0.65, 1e9, 3], [-19.0, 5.0, 0, 900, -1e9, 0.65, 1e9, 3],
    [-35.0, -2.0, 0, 350, -1e9, 0.75, 1e9, 3], [-1e9, 5.0, 0, 350, -1e9, 0.65, 1e9, 3],
    [5.0, 1e9, 0, 0, -1e9, 0.28, 1e9, 4], [-1e9, 1e9, 0, 0, 22.0, 0.18, 1e9, 5], [-1e9, 1e9, 0, 500, -1e9, 0.33, 1e9, 6],
    [-1e9, 1e9, 100, 0, -1e9, 0.33, 1e9, 6], [-1e9, 1e9, 0, 0, 22.0, 0.0, 1e9, 7], [-1e9, 1e9, 100, 0, -1e9, 0.0, 1e9, 8],
    [-1e9, 1e9, 0, 0, -1e9, 0.0, 1e9, 9]], np.float32)
# (優位順, 現れた型のビット) → 植生の番号
COMBO = {(1, 0b1): 1, (1, 0b11): 2, (1, 0b10): 3, (2, 0b100): 4, (3, 0b1011000): 5, (3, 0b1111000): 6,
         (3, 0b1110000): 7, (3, 0b1100000): 8, (3, 0b1010000): 9, (3, 0b1000000): 10, (4, 0b10000000): 11,
         (5, 1 << 8): 12, (6, (1 << 9) | (1 << 10)): 13, (6, 1 << 9): 13, (6, 1 << 10): 14, (7, 1 << 11): 15,
         (8, 1 << 12): 16, (9, 1 << 13): 17}


@wp.kernel
def k_biome(tsl: wp.array2d(dtype=wp.float32), pr: wp.array2d(dtype=wp.float32), z: wp.array(dtype=wp.float32),
            zref: wp.array(dtype=wp.float32), base: wp.array(dtype=wp.int32), ice: wp.array(dtype=wp.float32),
            pos: wp.array(dtype=wp.vec3), pft: wp.array2d(dtype=wp.float32), decl: wp.array(dtype=wp.float32),
            combo: wp.array2d(dtype=wp.int32),
            biome: wp.array(dtype=wp.int32), bio: wp.array2d(dtype=wp.float32), runoff: wp.array(dtype=wp.float32)):
    """bio: 0 年平均気温 1 年降水量mm 2 最寒月 3 最暖月 4 gdd5 5 gdd0 6 AET/PET 7 NPP 8 PET mm 9 雪の日数"""
    c = wp.tid()
    runoff[c] = 0.0
    if base[c] != 0:
        biome[c] = 0
        return
    sl = pos[c][2]
    cl = wp.sqrt(wp.max(1.0 - sl * sl, 1.0e-8))
    # 山はまわりより雨が多く、谷は少ない
    oro = wp.clamp(1.0 + (z[c] - zref[c]) / 2500.0, 0.6, 1.7)
    tc = float(1.0e9)
    tw = float(-1.0e9)
    tm = float(0.0)
    pm = float(0.0)
    w = float(75.0)
    snow = float(0.0)
    g0 = float(0.0)
    g5 = float(0.0)
    aet = float(0.0)
    pet = float(0.0)
    ro = float(0.0)
    sd = float(0.0)
    lap = LAPSE * z[c] / 1000.0
    for day in range(730):
        x = (wp.float32(day % 365) + 0.5) / 365.0 * 12.0 - 0.5
        if x < 0.0:
            x += 12.0
        i = wp.int32(x) % 12
        j = (i + 1) % 12
        f = x - wp.floor(x)
        t = tsl[i, c] * (1.0 - f) + tsl[j, c] * f - lap
        p = (pr[i, c] * (1.0 - f) + pr[j, c] * f) * oro
        dec = decl[day % 365]
        sd1 = wp.sin(dec)
        cd1 = wp.cos(dec)
        ch = wp.clamp(-sl * sd1 / (cl * cd1), -1.0, 1.0)
        ho = wp.acos(ch)
        q0 = 1361.0 / 3.14159265 * (ho * sl * sd1 + cl * cd1 * wp.sin(ho))        # 1日平均の日射 W/m2
        ni = 0.18 + 0.62 * wp.exp(-p / 6.0)                                        # 日照率（雨から推定）
        dl = ho / 3.14159265                                                        # 昼の割合
        rn = 0.83 * (0.25 + 0.5 * ni) * q0 - (0.2 + 0.8 * ni) * (107.0 - t) * wp.max(dl, 0.25)
        s = 2.503e6 * wp.exp(17.269 * t / (237.3 + t)) / ((237.3 + t) * (237.3 + t))
        e = wp.max(rn, 0.0) * s / (s + 66.0) * 86400.0 / 2.45e6                     # 可能蒸発散 mm/日
        rain = p
        if t < 0.0:
            snow += p
            rain = 0.0
        elif snow > 0.0:
            ml = wp.min(snow, 3.0 * t)
            snow -= ml
            rain += ml
        sup = w / 150.0 * 1.0 * 24.0 * wp.max(dl, 0.05)
        a = wp.min(e, sup)
        w = w + rain - a
        over = wp.max(w - 150.0, 0.0)
        w = wp.clamp(w - over, 0.0, 150.0)
        if day >= 365:
            tm += t / 365.0
            pm += p
            g0 += wp.max(t, 0.0)
            g5 += wp.max(t - 5.0, 0.0)
            aet += a
            pet += e
            ro += over
            if snow > 10.0:
                sd += 1.0
    for m in range(12):
        t = tsl[m, c] - lap
        tc = wp.min(tc, t)
        tw = wp.max(tw, t)
    al = wp.where(pet > 1.0, aet / wp.max(pet, 1.0), 1.0)
    npp = wp.min(3000.0 / (1.0 + wp.exp(1.315 - 0.119 * tm)), 3000.0 * (1.0 - wp.exp(-0.000664 * pm)))
    bio[0, c] = tm
    bio[1, c] = pm
    bio[2, c] = tc
    bio[3, c] = tw
    bio[4, c] = g5
    bio[5, c] = g0
    bio[6, c] = al
    bio[7, c] = npp * wp.clamp(al / 0.5, 0.0, 1.0)
    bio[8, c] = pet
    bio[9, c] = sd
    runoff[c] = ro + wp.where(snow > 400.0, 0.3 * pm, 0.0)
    if ice[c] > 20.0:
        biome[c] = 18
        bio[7, c] = 0.0
        runoff[c] = 0.5 * pm
        return
    best = int(99)
    bits = int(0)
    for k in range(14):
        ok = tc >= pft[k, 0] and tc < pft[k, 1] and g0 >= pft[k, 2] and g5 >= pft[k, 3] and tw >= pft[k, 4] and al >= pft[k, 5] and al < pft[k, 6]
        if ok:
            dom = wp.int32(pft[k, 7])
            if dom < best:
                best = dom
                bits = 0
            if dom == best:
                bits = bits | (1 << k)
    r = int(17)
    for k in range(combo.shape[0]):
        if combo[k, 0] == best and combo[k, 1] == bits:
            r = combo[k, 2]
    biome[c] = r


def declination(par: ClimateParams):
    day = np.arange(365) + 0.5
    return np.arcsin(np.sin(np.deg2rad(par.obliquity)) * np.sin(2 * np.pi * (day - 80) / 365)).astype(np.float32)


def monthly_climate(tr, z: wp.array, f: int, fc=128, par: ClimateParams | None = None):
    """月ごとの海面気温と降水量（格子 fc）。"""
    par = par or ClimateParams()
    zs = tr.down(z, f, 64).numpy()
    c64 = Climate(par)
    r = c64.run(zs, zs <= 0)
    zf = tr.down(z, f, fc).numpy()
    c = Climate(here(fc, star=True))
    fine = lambda A: np.stack([to_mesh(a.astype(np.float32), 64, fc) for a in A]).astype(np.float32)
    Tf = fine(r["T_sl"])
    q = c.moisture(Tf, (Tf - LAPSE * np.maximum(zf, 0) / 1000).astype(np.float32),
                   c.m.array(np.maximum(zf, 0).astype(np.float32)), c.m.array((zf <= 0).astype(np.int32), wp.int32),
                   days=4.0, avg=2.0, init=(fine(r["W"]), fine(r["soil"])))
    return dict(T_sl=Tf, P=q["P"].astype(np.float32), U=q["U"].astype(np.float32), slp=q["slp"], f=fc, psi=c64.psi)


def ice_sheet(bed: np.ndarray, clim: dict, f=256):
    """氷床の厚さ m（格子 f）。粗い格子から順に、合わせて約3万年進めて、釣り合いに近づける。"""
    h = None
    for g, years in ((f // 4, 25000.0), (f // 2, 6000.0), (f, 1200.0)):
        b = to_mesh(bed, f, g).astype(np.float32) if g != f else bed.astype(np.float32)
        h = _ice(b, clim, g, years, None if h is None else to_mesh(h, g // 2, g).astype(np.float32))
    return h


def ice_cover(m, tr, z: np.ndarray, h: np.ndarray, fh: int, f: int, rise=200.0) -> np.ndarray:
    """細かい格子（f）で氷に覆われる所。h: 格子 fh の氷の厚さ。広さは h の氷と同じにする。

    氷は低い谷に沿って下り、高い尾根は氷の上に出る。そこで氷の縁（約100kmの帯）では、まわりより低い所から順に覆う。
    rise: 高さの差が縁の帯の幅いっぱいに効く m（自分で決めた値）。"""
    g = get_mesh(fh)
    c = g.array((h > 10).astype(np.float32))
    old = (tr.up(c, fh, f).numpy() > 0.5) & (z > 0)
    if not old.any():
        return old
    near = tr.up(smooth(g, c, 3), fh, f).numpy()                         # 氷の内側で1、外側で0
    low = smooth(m, m.array(np.maximum(z, 0).astype(np.float32)), 24).numpy() - z
    i = np.flatnonzero((near > 0.02) & (z > 0))
    v = near[i] + np.clip(low[i] / rise, -0.45, 0.45)
    i = i[np.argsort(-v, kind="stable")]
    out = np.zeros(m.n, np.int32)
    out[i[:np.searchsorted(np.cumsum(m.area_np[i]), m.area_np[old].sum()) + 1]] = 1
    for fill in (False, True):                                           # 小さな切れはしと、小さな穴をなくす
        a = m.array(1 - out if fill else out, wp.int32)
        drop_small(m, a, 8)
        out = 1 - a.numpy() if fill else a.numpy()
    return (out > 0) & (z > 0)


def _ice(bed, clim, f, years, h0):
    m = get_mesh(f)
    gT, gP = (wp.array(np.stack([to_mesh(a, clim["f"], f) for a in clim[k]]), dtype=wp.float32, device=DEV) for k in ("T_sl", "P"))
    gb, land = m.array(bed), m.array((bed > 0).astype(np.int32), wp.int32)
    h, h1, d, b, s = (m.zeros() for _ in range(5))
    if h0 is not None:
        h.assign(h0)
    run = lambda k, a: wp.launch(k, m.n, a, device=DEV)
    dt = 0.10 * (m.dx * R_M) ** 2 / D_MAX
    peak, now = wp.zeros(1, dtype=wp.float32, device=DEV), wp.array([dt, D_MAX], dtype=wp.float32, device=DEV)
    with wp.ScopedCapture(device=DEV) as cap:
        run(k_sum, [gb, h, s])
        run(k_massbal, [gT, gP, s, land, b])
        for x, y in ((h, h1), (h1, h)) * 10:
            run(k_sia_d, [gb, x, 0.0, now, SOFT, SLIDE, m.pos, m.nb, d, peak])
            run(k_sia, [gb, x, 0.0, d, b, m.pos, m.nb, m.wid, m.area, now, y])
    for _ in range(int(years / (20 * dt)) + 1):
        wp.capture_launch(cap.graph)
    return h.numpy()


def vegetation(m, tr, clim, z: wp.array, zref: wp.array, base: wp.array, ice: wp.array, par: ClimateParams | None = None):
    par = par or ClimateParams()
    fc = clim["f"]
    up = lambda A: np.stack([to_mesh(a, fc, min(m.f, 256)) for a in A])
    f0 = min(m.f, 256)
    g = get_mesh(f0)

    def full(A):
        out = wp.zeros((12, m.n), dtype=wp.float32, device=DEV)
        for i, a in enumerate(up(A)):
            wp.copy(out[i], tr.up(g.array(a), f0, m.f))
        return out
    T, P = full(clim["T_sl"]), full(clim["P"])
    biome, runoff = m.zeros(wp.int32), m.zeros()
    bio = wp.zeros((10, m.n), dtype=wp.float32, device=DEV)
    combo = np.array([[a, b, v] for (a, b), v in COMBO.items()], np.int32)
    wp.launch(k_biome, m.n, [T, P, z, zref, base, ice, m.pos, wp.array(PFT, dtype=wp.float32, device=DEV),
                             wp.array(declination(par), dtype=wp.float32, device=DEV),
                             wp.array(combo, dtype=wp.int32, device=DEV), biome, bio, runoff], device=DEV)
    return biome, bio, runoff


def rivers_and_lakes(m, zs: np.ndarray, base: np.ndarray, runoff: np.ndarray, pet: np.ndarray, pmm: np.ndarray,
                     min_depth=3.0):
    """川の流量 m3/秒、湖の水深 m、塩湖の印、行き先。zs は氷を含む地表の高さ。"""
    fl = Flow(m)
    akm = fl.area_km2.numpy().astype(np.float64)
    z_g = m.array(np.where(base > 0, np.maximum(zs, 0), zs).astype(np.float32))      # 川は海底ではなく海面へ向かう
    src = m.array((runoff * akm * 1e3 / 3.156e7).astype(np.float32))          # mm/年・km2 → m3/s
    need = np.maximum(pet * 1.15 - pmm, 20.0) * akm * 1e3 / 3.156e7           # 湖になったとき蒸発で失う水 m3/s
    sea = base > 0
    fl.route(z_g, m.array(base.astype(np.int32), wp.int32), fill=False)
    ro = src.numpy().astype(np.float64)
    ends, full = balance(z_g.numpy(), sea, fl.rec.numpy(), m.nb.numpy(), np.where(sea, 0, ro), need, min_depth)
    bs = base.astype(np.int32).copy()
    bs[[c for c, _, _ in ends]] = 1                                          # 蒸発で水がなくなる盆地の底を、川の終点にする
    ro[full] -= need[full]                                                   # あふれる湖からも蒸発する
    fl.route(z_g, m.array(bs, wp.int32))
    q = np.maximum(fl.accumulate(m.array(ro.astype(np.float32))).numpy(), 0)
    depth = np.where(bs == 0, fl.zfill.numpy() - zs, 0)
    lake = np.where(depth > min_depth, depth, 0).astype(np.float32)
    salt = np.zeros(m.n, bool)
    # 閉じた湖: 蒸発と釣り合う面積になるまで、深い所から順に水を入れる
    for _, water, k in ends:
        k = k[np.cumsum(need[k]) <= water]
        if len(k):
            lake[k] = np.maximum(lake[k], zs[k].max() - zs[k] + 1.0)
            salt[k] = True
    big = m.array((lake > 0).astype(np.int32), wp.int32)
    drop_small(m, big, 2)
    ok = big.numpy() > 0
    lake[~ok] = 0
    return dict(q=q, lake=lake, salt=salt & ok, rec=fl.rec.numpy(), acc=fl.accumulate(fl.area_km2).numpy(),
                zfill=fl.zfill.numpy())


@wp.kernel
def k_wet(z: wp.array(dtype=wp.float32), q: wp.array(dtype=wp.float32), pos: wp.array(dtype=wp.vec3),
          nb: wp.array2d(dtype=wp.int32), wid: wp.array2d(dtype=wp.float32), out: wp.array(dtype=wp.float32)):
    """地形の湿りやすさ ln(幅あたりの流量 / 傾き)（Beven & Kirkby 1979）。"""
    c = wp.tid()
    s = 0.0
    n = 0.0
    for k in range(6):
        j = nb[c, k]
        if j >= 0:
            s += wp.abs(z[j] - z[c]) / (wp.length(pos[j] - pos[c]) * R_M)
            n += 1.0
    out[c] = wp.log(wp.max(q[c], 1.0e-3) / (wid[c, 0] * R_M) * 3.156e7 / (s / n + 3.0e-5))


def wetlands(m, z, biome, bio, h, share=0.06):
    """湿地。平らで水が集まり、乾きすぎない所を、陸の約6%（地球と同じくらい）になるまで選ぶ。"""
    w = m.zeros()
    wp.launch(k_wet, m.n, [m.array(np.maximum(h["zfill"], z).astype(np.float32)), m.array(h["q"].astype(np.float32)),
                           m.pos, m.nb, m.wid, w], device=DEV)
    w = smooth(m, w, 1).numpy()
    ok = (biome > 0) & (biome < 18) & (h["lake"] <= 0) & (bio[4] > 100) & (bio[6] > 0.30)
    w = w + 2.0 * np.minimum(bio[6], 1.0)
    land = (biome > 0)
    i = np.flatnonzero(ok)
    o = i[np.argsort(-w[i])]
    c = np.cumsum(m.area_np[o])
    out = np.zeros(m.n, np.int32)
    out[o[c < share * m.area_np[land].sum()]] = 1
    g = m.array(out, wp.int32)
    drop_small(m, g, 4)
    return g.numpy() > 0


def build_world(z: np.ndarray, f: int, say=print, co2=280.0) -> tuple[dict, dict]:
    """地形から、気候・氷床・植生・川・湖・湿地を求める。"""
    par = here(star=True)
    par.olr_a -= greenhouse(co2)
    m, tr = get_mesh(f), Transfer()
    gz = m.array(z.astype(np.float32))
    bed = tr.down(gz, f, 256).numpy()
    surf, h, dep = gz, None, None
    for it in range(2):
        clim = monthly_climate(tr, surf, f, par=par)
        say(f"気候 {it + 1}回目")
        h = ice_sheet(bed if dep is None else bed - dep, clim)
        dep = smooth(get_mesh(256), get_mesh(256).array(h * 0.91 / 3.3), 8).numpy()      # 氷の重みで地面が沈む
        say(f"氷床 {it + 1}回目: 面積 {(get_mesh(256).area_np * (h > 10)).sum() * R_KM ** 2 / 1e6:.1f} 百万km2、最大 {h.max():.0f}m")
        g = get_mesh(256)
        zz = m.array(z - tr.up(g.array(dep), 256, f).numpy())
        top = tr.up(smooth(g, g.array(np.where(h > 10, bed - dep + h, bed - dep)), 1), 256, f).numpy()
        gnd = zz.numpy()
        ice = np.where(ice_cover(m, tr, z, h, 256, f), np.maximum(top - gnd, 25.0), 0).astype(np.float32)
        surf = m.array(np.where(ice > 0, np.maximum(gnd + ice, 1.0), np.where(z > 0, np.maximum(gnd, z * 0.1), z)).astype(np.float32))
    base = m.array((z <= 0).astype(np.int32), wp.int32)
    drop_small(m, base, int(4e5 / (4 * np.pi * R_KM ** 2 / m.n)))
    biome, bio, runoff = vegetation(m, tr, clim, surf, smooth(m, surf, 12), base, m.array(ice))
    biome, bio, runoff, zs, base = (a.numpy() for a in (biome, bio, runoff, surf, base))
    say("植生")
    hy = rivers_and_lakes(m, zs, base, runoff, bio[8], bio[1])
    say(f"川と湖: 最大の流量 {hy['q'].max():.0f} m3/秒、湖 {(m.area_np * (hy['lake'] > 0)).sum() * R_KM ** 2 / 1e6:.2f} 百万km2")
    wet = wetlands(m, zs, biome, bio, hy)
    w = dict(f=f, z=zs, ice=ice, biome=biome.astype(np.uint8), bio=bio.astype(np.float32), runoff=runoff, wet=wet, sea=base > 0,
             q=hy["q"].astype(np.float32), lake=hy["lake"], salt=hy["salt"], rec=hy["rec"], acc=hy["acc"].astype(np.float32),
             zfill=hy["zfill"].astype(np.float32))
    return w, clim
