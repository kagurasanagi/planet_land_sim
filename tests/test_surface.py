import numpy as np
import pytest
import warp as wp

from planet.mesh import get_mesh
from planet.surface import Surface, SurfaceParams
from test_flow import terrain


@pytest.mark.parametrize("temp", [20.0, -12.0])     # 暖かい世界と、氷河のある世界
def test_sediment_budget(temp):
    """溶けて消える分と石灰岩を除けば、陸で減った土砂はすべて海か低地に積もる。"""
    m = get_mesh(64)
    z = terrain(m, 5)
    z = np.where(z > 0, z, z * 4 - 50).astype(np.float32)
    s = Surface(m, SurfaceParams(chem=0.0, carbonate=0.0))
    full = lambda v: m.array(np.full(m.n, v, np.float32))
    wind = m.array(np.cross([0, 0, 6.0], m.pos_np).astype(np.float32), wp.vec3)
    dz, dep = s.step(m.array(z), 0.0, 2e5, full(0.1 if temp > 0 else 0.8), full(temp), full(0.0), wind, full(1.0), full(0.0))
    a = s.area.numpy().astype(np.float64)
    land = s.base.numpy() == 0
    dz, dep = dz.numpy(), dep.numpy()
    ooze = 2.0e-6 * 2e5
    lost = -(dz * a)[land].sum()
    sea = ((dep - ooze + dz) * a)[~land].sum()
    assert np.isfinite(dz).all() and np.isfinite(dep).all()
    assert lost > 0 and abs(lost - sea) / lost < 0.03
    assert dep.max() < 2500 and np.abs(dep[land]).max() < 1e-3
    if temp < 0:
        assert (s.qi.numpy() > 0).mean() > 0.2


@pytest.mark.parametrize("deep", [-250.0, -5.0])     # 土砂でほぼ埋まる海と、あふれる海
def test_closed_sea_keeps_its_sediment(deep):
    """外洋から切り離された海に入った土砂は、その海を埋める。外へ出るのは、海面より上へあふれた分だけ。"""
    from planet.mesh import R_KM
    m = get_mesh(64)
    d = np.arccos(np.clip(m.pos_np[:, 2], -1, 1)) * R_KM
    sea, inner = d < 500, d < 1800
    z = np.where(sea, deep, np.where(inner, 100 + d - 500, np.where(d < 2200, 1400 - 3 * (d - 1800), -4000.0))).astype(np.float32)
    s = Surface(m, SurfaceParams(chem=0.0, carbonate=0.0, wind=0.0, wave=0.0, min_sea_km2=0.0))
    full = lambda v: m.array(np.full(m.n, v, np.float32))
    dz, dep = s.step(m.array(z), 0.0, 5e5, full(1.0), full(15.0), m.array(z), m.zeros(wp.vec3), full(1.0), full(0.0), ice_iters=2, marine_iters=40, wind_iters=2)
    a, dz, dep = s.area.numpy().astype(np.float64), dz.numpy(), dep.numpy() - 2.0e-6 * 5e5
    to = s.flow.rec.numpy()
    to = np.where(to < 0, np.arange(m.n), to)
    for _ in range(12):
        to = to[to]                                    # 川の行き着く先
    into, kept = -(dz * a)[(d < 2200) & ~sea & sea[to]].sum(), ((dep + dz) * a)[sea].sum()
    lost, all_sea = -(dz * a)[(d < 2200) & ~sea].sum(), ((dep + dz) * a)[sea | (d >= 2200)].sum()
    assert into > 0 and all_sea == pytest.approx(lost, rel=0.03)
    assert (z + dep)[sea].max() < 10
    if deep < -100:
        assert kept == pytest.approx(into, rel=0.03)
    else:
        assert kept < 0.7 * into


def island(f, depth=-4000.0, U=3e-5, steps=0, dt=2e6, valley=None):
    """一様に隆起する丸い大陸。落ち着いたあとの平均の高さと、1ステップの陸の変化を返す。"""
    from planet.mesh import R_KM
    m = get_mesh(f)
    land = np.arccos(np.clip(m.pos_np[:, 2], -1, 1)) * R_KM < 2200
    rough = np.random.default_rng(2).uniform(0, 200, m.n)
    z = np.where(land, 200 + rough, depth).astype(np.float32)
    kw = {} if valley is None else dict(valley=valley)
    s = Surface(m, SurfaceParams(k_river=1e-6, wave=0.0, g_dep=0.0, chem=0.0, wind=0.0, s_crit=1e9, **kw))
    full = lambda v: m.array(np.full(m.n, v, np.float32))
    p, t, h, sd, wind = full(1.0), full(15.0), full(1.0), full(0.0), m.zeros(wp.vec3)
    for _ in range(steps + 1):
        dz, _ = s.step(m.array(z), 0.0, dt, p, t, m.array(z), wind, h, sd, ice_iters=2, marine_iters=2, wind_iters=2)
        d = dz.numpy()
        z = np.where(land, np.maximum(z + d + U * dt, 1.0), depth).astype(np.float32)
    return float(np.average(z[land], weights=m.area_np[land])), d[land]


def test_height_does_not_depend_on_grid():
    """同じ隆起と侵食の強さなら、格子を変えても陸の平均の高さは変わらない。マスより細かい谷を入れないと、粗いほど低くなる。"""
    h = [island(f, steps=45)[0] for f in (64, 128)]
    assert h[0] == pytest.approx(h[1], rel=0.06)
    h = [island(f, steps=45, valley=0.0)[0] for f in (64, 128)]
    assert h[0] < 0.92 * h[1]


def test_rivers_end_at_the_sea_surface():
    """陸の削れ方は、岸の先の海の深さによらない。"""
    a, b = island(64, -4000.0)[1], island(64, -100.0)[1]
    np.testing.assert_allclose(a, b, atol=1e-2)


def test_label_matches_scipy():
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components
    from planet.label import label
    m = get_mesh(64)
    v = (terrain(m, 9) > 0).astype(np.int32)
    lab = label(m, m.array(v, wp.int32)).numpy()
    a = np.repeat(np.arange(m.n), 6)
    b = m.nb_np.ravel()
    k = (b >= 0) & (v[a] == v[np.maximum(b, 0)])
    n, ref = connected_components(coo_matrix((np.ones(k.sum()), (a[k], b[k])), shape=(m.n, m.n)), directed=False)
    assert len(np.unique(lab)) == n == len(np.unique(lab * 1000000 + ref))


def test_waves_wear_the_same_volume_on_any_grid():
    """波が崩す土砂の量は、岸の長さで決まり、マスの大きさにはほとんどよらない。

    沖への開け方の数え方が違うので、4倍違う格子で1.5倍の差が残る（川の土砂の1%未満なので、高さには効かない）。"""
    out = []
    for f in (64, 128, 256):
        m = get_mesh(f)
        s = Surface(m, SurfaceParams(k_river=1e-15, wind=0.0, chem=0.0, diff=0.0, carbonate=0.0))
        z = m.array(np.where(m.lat > 0.6, 200.0, -3000.0).astype(np.float32))
        flat = lambda v: m.array(np.full(m.n, v, np.float32))
        s.step(z, 0.0, 1e4, flat(1.0), flat(15.0), flat(0.0), m.zeros(wp.vec3), flat(1.0), m.zeros())
        out.append(s.denudation(1e4)[1])
    assert min(out) > 0 and max(out) / min(out) < 1.7, out


@pytest.mark.xfail(strict=True, reason="山地の雨を観測に合わせてから、年45億トンで下限に届かない。侵食を強めると、生成した惑星の陸が低くなりすぎる（docs/モデル.md の「川の侵食の強さ」）")
def test_rivers_carry_as_much_as_on_earth():
    """今の地球の地形で、川が海へ運ぶ土砂が、過去5.4億年の平均（年50億トン）と氷河期の平均（年114億トン）の間に入る。Syvitski et al. 2022"""
    from planet.earth_plates import river_load
    assert 50 < river_load(128)["全体"] < 114


def test_rivers_of_asia_carry_the_most():
    """実際も、アジアの川が一番多く運ぶ。"""
    from planet.earth_plates import river_load
    q = river_load(128)
    assert max(q, key=lambda n: (n != "全体") * q[n]) == "アジア"
