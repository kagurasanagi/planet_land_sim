import numpy as np
import warp as wp

from planet.climate import ClimateParams
from planet.mesh import DEV, R_KM, get_mesh
from planet.world import BIOMES, COMBO, PFT, _ice, declination, k_biome, rivers_and_lakes


def biome_of(lat, tmean, amp, rain):
    """緯度・年平均気温・年較差の半分・雨（mm/日）が一様な惑星で、その緯度の植生を調べる。"""
    m = get_mesh(16)
    mon = np.cos(2 * np.pi * (np.arange(12) - 6.5) / 12)[:, None]
    T = (tmean + amp * mon * np.sign(m.lat + 1e-9)).astype(np.float32)
    P = np.full((12, m.n), rain, np.float32)
    b, ro, bio = m.zeros(wp.int32), m.zeros(), wp.zeros((10, m.n), dtype=wp.float32, device=DEV)
    combo = np.array([[a, c, v] for (a, c), v in COMBO.items()], np.int32)
    wp.launch(k_biome, m.n, [wp.array(T, dtype=wp.float32, device=DEV), wp.array(P, dtype=wp.float32, device=DEV), m.zeros(), m.zeros(),
                             m.zeros(wp.int32), m.zeros(), m.pos, wp.array(PFT, dtype=wp.float32, device=DEV),
                             wp.array(declination(ClimateParams()), dtype=wp.float32, device=DEV), wp.array(combo, dtype=wp.int32, device=DEV), b, bio, ro],
              device=DEV)
    c = np.argmin(np.abs(np.rad2deg(m.lat) - lat))
    return BIOMES[b.numpy()[c]]


def test_biomes_match_known_climates():
    assert biome_of(0, 26, 1, 8.0) == "熱帯雨林"                       # アマゾン
    assert biome_of(23, 23, 9, 0.05) == "高温砂漠"                      # サハラ
    assert biome_of(50, 9, 9, 2.2) in ("温帯落葉樹林", "冷温帯混交林")          # 中央ヨーロッパ
    assert biome_of(62, -4, 19, 1.6) in ("タイガ", "寒冷落葉樹林")           # シベリア
    assert biome_of(72, -12, 15, 0.8) == "ツンドラ"
    assert biome_of(84, -25, 14, 0.3) == "極地砂漠"


def test_every_possible_combination_has_a_biome():
    """寒さ・暖かさ・乾きのどんな組み合わせでも、植生が決まる。"""
    seen = {(p, bits) for p, bits in COMBO}
    for tc in np.arange(-60, 30, 2.5):
        for dt in (0, 5, 10, 20, 30, 45):
            tw = tc + dt
            t = (tc + tw) / 2 + dt / 2 * np.cos(2 * np.pi * np.arange(365) / 365)
            g0, g5 = np.maximum(t, 0).sum(), np.maximum(t - 5, 0).sum()
            for al in np.arange(0, 1.01, 0.04):
                ok = [k for k, p in enumerate(PFT) if p[0] <= tc < p[1] and g0 >= p[2] and g5 >= p[3] and tw >= p[4] and p[5] <= al < p[6]]
                best = min(PFT[k, 7] for k in ok)
                assert (int(best), sum(1 << k for k in ok if PFT[k, 7] == best)) in seen, (tc, tw, al)


def test_rivers_conserve_water():
    m = get_mesh(64)
    rng = np.random.default_rng(0)
    z = (900 * np.cos(m.lat * 3) + 300 * np.sin(m.lon * 4) + rng.normal(0, 60, m.n)).astype(np.float32)
    base = (z <= 0).astype(np.int32)
    ro = np.where(base == 0, 300.0, 0).astype(np.float32)
    h = rivers_and_lakes(m, z, base, ro, np.full(m.n, 1.0), np.full(m.n, 500.0))     # 蒸発しない → 湖は全部あふれる
    r = h["rec"]
    land = base == 0
    out = land & (base[r] == 1) & (r != np.arange(m.n))
    total = (ro * m.area_np).sum() * R_KM ** 2 * 1e3 / 3.156e7
    assert abs(h["q"][out].sum() / total - 1) < 0.01


def test_ice_sheet_reaches_balance(monkeypatch):
    """極に丸い陸を置く。釣り合った氷床の厚さが、解析解（Vialov 1958、丸い氷床）に合うことを確かめる。

    解析解は底のすべりを含まないので、ここではすべりを止めて比べる。"""
    from planet import world
    monkeypatch.setattr(world, "SLIDE", 0.0)
    m = get_mesh(64)
    f = 64
    bed = np.where(m.lat > 1.15, 300.0, -500.0).astype(np.float32)
    T = np.tile(8 - 40 * np.sin(np.maximum(m.lat, 0)) ** 8, (12, 1)).astype(np.float32)
    clim = dict(T_sl=T, P=np.full((12, m.n), 1.0, np.float32), f=f)
    a, b = (_ice(bed, clim, f, y, None) for y in (30000.0, 36000.0))
    L = (np.pi / 2 - 1.15) * R_KM * 1000                              # 氷床の半径 m
    acc = 0.365 / 0.91                                                # 降雪 m/年（氷）
    H = 2 ** (3 / 8) * (acc / 2 / (world.SOFT * 3.0e-5)) ** (1 / 8) * L ** 0.5
    assert abs(b.max() / H - 1) < 0.08
    assert (b[bed < 0] == 0).all()
    assert abs(b.sum() / a.sum() - 1) < 0.05
