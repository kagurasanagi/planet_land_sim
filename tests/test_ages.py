import numpy as np
import pytest

from planet.earth import ZONAL, bare_earth
from planet.life import ANIMALS, FORESTS, PLANTS, SEEDS, Life, extinction, green, surface_color
from planet.mesh import R_KM
from planet.pipeline import earth_ages


@pytest.fixture(scope="module")
def earth():
    A = earth_ages(1000.0)
    d = np.load("data/earth_climate.npz")
    return A, d["z"].astype(float), d["rain"]


def test_zonal_climate(earth):
    """緯度ごとの気温が、南極のまわりを除いて観測と合う。今の太陽と地形なら、二酸化炭素は 280ppm のまま。"""
    A, z, rain = earth
    A.calibrate(z, rain)
    A.co2 = 280.0
    la, T = ZONAL
    e = np.interp(np.sin(np.radians(la)), A.x, A.T) - T
    assert np.abs(e[la > -50]).max() < 2.0
    A.step(1000.0, 5.0, z, rain)
    assert A.co2 == pytest.approx(280, rel=0.1)


@pytest.mark.parametrize("observed", [True, False])          # 気温に、観測の値を使う場合と、このモデルの値を使う場合
def test_earth_ice(earth, observed):
    """氷を取り除いた地球から始めて、今の氷（約1570万km2、2900万km3）と最寒期の海面（約-125〜-134m）が再現される。"""
    A, z, rain = earth
    A.calibrate(z, rain)
    if observed:
        A.T = np.interp(np.degrees(np.arcsin(A.x)), *ZONAL)
    A.h_cold[:], A.fall, A.co2 = 0, 0.0, 280.0
    bed = bare_earth(z, A.m)
    for _ in range(8):
        A.ice_step(bed, rain)
    A.look()
    assert 12e6 < A.ice_frac * 4 * np.pi * R_KM ** 2 < 21e6
    assert 24e6 < A.v_warm < 35e6
    assert A.chill == pytest.approx(A.GLACIAL, rel=0.05)      # 冷え方が、氷床の広さとつじつまが合う
    assert 105 < A.drop(A.m.area_np, z <= 0) < 150


def test_ice_needs_snow(earth):
    """寒くても雪が降らなければ氷は育たない。全球凍結しても、海の水が氷に吸い尽くされることはない。"""
    A, z, rain = earth
    A.T = np.full_like(A.x, -40.0)
    A.h_warm[:], A.h_cold[:], A.fall = 0, 0, 0.0
    A.ice_step(z, 0 * rain)
    assert A.v_warm == A.v_cold == 0
    for _ in range(20):
        A.ice_step(z, rain)
    assert 5e7 < A.v_warm < 6e8                              # 海水は 1.36e9 km3


def test_faint_sun_needs_more_co2(earth):
    """太陽が暗い時代は、風化が弱まって二酸化炭素がたまり、寒さをやわらげる（Walker et al. 1981）。"""
    A, z, rain = earth
    A.calibrate(z, rain)
    A.co2 = 300.0
    for _ in range(6):
        A.step(0.0, 2.0, z, rain)
    assert A.solar(0) == pytest.approx(1361 / 1.0875, rel=0.01) and A.co2 > 700 and not A.frozen


def test_snowball_remembers(earth):
    """同じ二酸化炭素でも、凍った状態から始めれば凍ったまま、暖かい状態から始めれば溶けたまま。"""
    A, z, _ = earth
    out = []
    for T0 in (-40.0, 25.0):
        A.T = np.full_like(A.x, T0)
        A.solve(1251.0, 1000.0, *A.zones(z), n=300)
        out.append((A.T < -2).all())
    assert out == [True, False]


def test_plants_follow_the_dates():
    """植物の上陸より前は岩だけ。種子植物が出てから乾いた内陸も緑になる。"""
    T, P, z = np.array([25.0, 18.0]), np.array([2.0, 0.45]), np.array([100.0, 500.0])
    assert (green(T, P, z, PLANTS + 1) == 0).all()
    early, forest, now = (green(T, P, z, a) for a in (FORESTS + 1, SEEDS + 1, 0))
    assert 0 < early[0] < forest[0] <= now[0] and forest[1] < 0.5 * now[1]
    c = surface_color(np.array([100.0, 100.0, -4000.0]), np.array([20.0, -30.0, 10.0]), np.ones(3), np.array([False, True, False]), 0)
    assert c.dtype == np.uint8 and c[0, 1] > c[0, 0] and c[1].min() > 200 and c[2, 2] > c[2, 0]


def test_green_follows_dryness():
    """寒い森とツンドラは、雨が少なくても緑。同じ雨でも暑い土地は砂漠になる。極地には植物がない。"""
    T, P, z = np.array([0.0, -6.0, 26.0, 26.0, -20.0]), np.array([0.4, 0.25, 0.1, 1.2, 0.2]), np.full(5, 200.0)
    g = green(T, P, z, 0)
    assert g[0] > 0.9 and g[1] > 0.9 and g[2] < 0.1 and g[3] > 0.9 and g[4] == 0


def test_plants_spread_gradually():
    """緑は、上陸から1億年以上かけて少しずつ広がる。100万年で急に変わる所はない。湿った低地が先で、乾いた土地と高地が後になる。"""
    T, P, z = np.full(4, 22.0), np.array([2.0, 0.9, 0.4, 2.0]), np.array([50.0, 300.0, 300.0, 2500.0])
    g = np.array([green(T, P, z, a) for a in np.arange(PLANTS + 5, 299, -1.0)])
    d = np.diff(g, axis=0)
    assert (d > -1e-9).all() and d.max() < 0.04 and (g[-1] > 0.4).all()
    half = (g > g[-1] / 2).argmax(0)
    assert half[0] < half[1] < half[2] and half[0] < half[3]


def test_milestones_of_life():
    """生き物の節目は、決まった時刻に1回ずつ知らせる。短い歴史では、はじめから過ぎていることになる。"""
    L, got = Life(1000.0), []
    for t in np.arange(-150, 1000, 3.0):
        new = L.news(t)
        got += new
        assert all(t - 3 < a <= t for a, _, _ in new)
    assert [a for a, _, _ in got] == [1000 - a for a in (ANIMALS, PLANTS, FORESTS, SEEDS)] and all(why for _, _, why in got)
    assert all(a < 0 for a, _, _ in Life(300.0).news(0.0))


def test_albedo_follows_the_continents(earth):
    """陸は海より明るいので、低緯度に集まると冷え、広いほど冷える。植物のない裸地は明るい。地球の今の地形では、何も変わらない。"""
    A, z, rain = earth
    A.calibrate(z, rain)
    assert 14 < A.earth < 16
    assert 0.28 < A.albedo < 0.31 and A.albedo_bare < A.albedo
    s, share = np.abs(A.m.pos_np), A.m.area_np / A.m.area_np.sum()

    def solve(order, part, ago=0.0):
        k = np.zeros(A.m.n, bool)
        o = np.argsort(order)
        k[o[:np.searchsorted(np.cumsum(share[o]), part)]] = True
        z = np.where(k, 300.0, -3000.0)
        A.T = 28.0 - 46.0 * A.x ** 2
        for _ in range(2):
            A.shade(z, rain, ago)
            A.solve(A.par.solar, 280.0, *A.zones(z), n=200)
        return A.albedo_bare, float(A.T.mean())

    tropic, pole, wide, rock = solve(s[:, 2], 0.3), solve(-s[:, 2], 0.3), solve(s[:, 2], 0.4), solve(s[:, 2], 0.3, 600.0)
    assert tropic[0] > pole[0] + 0.003 and tropic[1] < pole[1] - 0.5
    assert wide[0] > tropic[0] and wide[1] < tropic[1]
    assert rock[0] > tropic[0] and rock[1] < tropic[1]
    A.calibrate(z, rain)


def test_diversity():
    """動物は決まった年代より後に現れ、上限へ近づき、噴火で減って、また戻る。"""
    L = Life(1000.0)
    assert L.step(1000 - ANIMALS - 10, 2, 1.0) == 0
    for t in range(500, 700, 2):
        L.step(t, 2, 1.0)
    full = L.n
    assert 0.9 < full < 1.05
    assert L.step(700, 2, 1.0, lost=0.6) < 0.5 * full
    for t in range(702, 760, 2):
        L.step(t, 2, 1.0)
    assert L.n > 0.9 * full
    assert extinction(0) == pytest.approx(0.0473) and extinction(4.0) > 0.8


def test_no_glacial_ice_in_a_hothouse(earth):
    """二酸化炭素が濃く暖かい時代には、氷期になっても氷床はほとんど育たない。"""
    A, z, rain = earth
    A.calibrate(z, rain)
    A.co2, A.h_cold[:], A.fall = 4000.0, 0, 0.0
    A.solve(A.par.solar, A.co2, *A.zones(z), n=200)
    for _ in range(4):
        A.ice_step(bare_earth(z, A.m), rain)
    assert A.T.mean() > 22 and A.drop(A.m.area_np, z <= 0) < 25
