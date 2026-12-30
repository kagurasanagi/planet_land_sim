import numpy as np
import pytest
import warp as wp

from planet.mesh import R_KM, get_mesh
from planet.tectonics import SIDES, TectParams, Tectonics


@pytest.mark.parametrize("f", [32, 64])
def test_boundary_forces_add_up_to_the_boundary_length(f):
    """マスの辺ごとに足した力の合計は、格子の細かさによらず、境界の長さに比例する。向きによる差は、格子のゆがみの分（6%）だけ。"""
    m, r = get_mesh(f), []
    for n in np.random.default_rng(0).normal(size=(12, 3)):
        n /= np.linalg.norm(n)
        up = m.pos_np @ n > 0                              # 大円で2つに分けたプレート
        c, k = np.nonzero((m.nb_np >= 0) & up[:, None] & ~up[np.maximum(m.nb_np, 0)])
        d = m.pos_np[m.nb_np[c, k]] - m.pos_np[c]
        d /= np.linalg.norm(d, axis=1)[:, None]
        r.append(-(d @ n).sum() / SIDES * m.dx / (2 * np.pi))
    assert np.mean(r) == pytest.approx(1, abs=0.02)
    assert np.abs(np.array(r) - 1).max() < 0.08


def test_continents_do_not_appear_from_nothing():
    """火山弧、削り取り、止まった裂け目の埋め立てを止めれば、大陸地殻の総量は変わらない（衝突、海溝の背後の縮み、分裂では、場所が移るだけ）。"""
    from planet.tectonics import Tectonics, TectParams
    T = Tectonics(TectParams(f=64, seed=2, arc_rate=0.0, eat=0.0, sink=0.0, keep_sed=0.0, fill=0.0))     # 海底の土砂が大陸に付く分も止める
    T.hot_flux[:] = 0

    def total():
        k = (T.p.plate.numpy() >= 0) & (T.p.kind.numpy() == 1)
        return float((T.p.hc.numpy() + T.p.sed.numpy())[k].sum(dtype=float)), int(k.sum())

    v0, n0 = total()
    while T.t < 60:
        T.step()
    v, n = total()
    assert v == pytest.approx(v0, rel=0.01)
    assert n < n0 * 1.02



def test_amount_of_continental_crust_is_that_of_the_earth():
    """初めの大陸の平均の厚さは crust_km。多すぎれば火山弧での生成が減って削り取りが増え、少なすぎればその逆になる。"""
    from planet.tectonics import Tectonics, TectParams
    for seed in (2, 5):
        T = Tectonics(TectParams(f=64, seed=seed))
        k = T.kind.numpy() == 1
        a = T.m.area_np[k]
        assert np.average((T.hc.numpy() + T.sed.numpy())[k], weights=a) == pytest.approx(T.par.crust_km, rel=0.01)
        assert a.sum() / T.m.area_np.sum() == pytest.approx(T.par.cont_frac, rel=0.03)


def test_continents_are_thin_at_the_edge_and_thick_inside():
    """初めの大陸は、地球と同じように縁が薄く奥が厚い。格子の細かさによらない。"""
    out = []
    for f in (64, 128):
        T = Tectonics(TectParams(f=f, seed=3))
        m, k = T.m, T.kind.numpy() == 1
        d = np.where(k, 1e9, 0.0)
        for _ in range(int(2000 / m.dx_km)):
            d = np.minimum(d, np.where(m.nb_np >= 0, d[m.nb_np], 1e9).min(1) + m.dx_km)
        h = T.hc.numpy() + T.sed.numpy()
        out.append([np.average(h[q], weights=m.area_np[q]) for q in (k & (d <= 225), k & (d > 500) & (d < 1000), k & (d > 1300))])
    for edge, mid, core in out:
        assert edge < 31 and edge + 5 < mid < core - 1
    assert np.allclose(out[0], out[1], atol=2.0)


def test_height_follows_crust_as_on_earth():
    """地殻の厚さから決まる標高が、厚いほど高く、地球の平均的な大陸（39km、うち堆積物1.6km）で約600m になる。"""
    from planet.tectonics import CRUST_HEIGHT, RHO_M, RHO_S
    h, z = CRUST_HEIGHT.T
    assert (np.diff(h) > 0).all() and (np.diff(z) > 0).all()
    assert np.interp(39 - 1.6, h, z) + (RHO_M - RHO_S) / RHO_M * 1600 == pytest.approx(600, abs=100)
    T = Tectonics(TectParams(f=32, seed=1))
    k = (T.kind.numpy() == 1) & (T.btype.numpy() != 1)
    up = T.z.numpy() - (np.interp(T.hc.numpy(), h, z) + (RHO_M - RHO_S) / RHO_M * 1000 * T.sed.numpy())
    dry = k & (T.z.numpy() > T.sea)
    assert dry.sum() > 100 and np.abs(up[dry]).max() < 60                       # 残りは、自転軸の動きによる海面のずれ


def test_earth_plates_move_like_the_real_ones():
    """今の地球のプレート、大陸、過去の海溝を入れると、実際の速さと向きに近い動きになる。"""
    from planet.earth_plates import EarthPlates
    E = EarthPlates()
    s = E.score(E.solve())
    assert s["match"] > 0.90 and s["miss"] < 0.42
    assert s["land"] == pytest.approx(s["land_real"], rel=0.25)
    assert s["sea"] == pytest.approx(s["sea_real"], rel=0.25)


def test_only_sunken_slabs_pull_plates():
    """沈み込める境目でも、その場所に板が沈んでいなければ引かれない。引く力の合計は、実際に沈んでいる板の重さを超えない。"""
    T = Tectonics(TectParams(f=32, seed=4))
    assert (T.hanging().numpy() == 1).all()                    # 計算の始め
    while T.t < 100:                                           # 沈み込みが一巡して落ち着くまで
        T.step()
    c, full = T.slab_edges()
    h = T.hanging().numpy()
    assert 0.2 < np.average(h[c], weights=full) < 1 and h.min() >= 0 and h.max() < 1 + 1e-5
    assert (h[c] * full).sum() < 1.1 * T.mantle.hanging(T.t).sum()
    T.mantle.slab = [(t - 60, w) for t, w in T.mantle.slab]     # すべての板が、深くへ落ちたあと
    assert np.abs(T.hanging().numpy()).max() == 0


def test_crust_smoothing_does_not_depend_on_grid():
    """地殻の凸凹のならされ方は、マスの大きさによらない。3億年で、幅の2乗が 2 × 拡散係数 × 時間 だけ増える（1方向あたり）。"""
    grew = []
    for f in (64, 128):
        T = Tectonics(TectParams(f=f, seed=1))
        m, a, b = T.m, T.m.zeros(), T.m.zeros()
        T.kind.fill_(1)
        x = np.arccos(np.clip(m.pos_np @ m.pos_np[1000], -1, 1)) * R_KM
        h = m.array((35 + 10 * np.exp(-(x / 500) ** 2 / 2)).astype(np.float32))
        width = lambda q: np.sqrt(((q - 35) * x ** 2 * m.area_np)[x < 4000].sum() / ((q - 35) * m.area_np)[x < 4000].sum() / 2)
        w0 = width(h.numpy())
        for _ in range(300):
            wp.copy(h, T.relax(h, a, b))
        grew.append(width(h.numpy()) ** 2 - w0 ** 2)
        assert abs(grew[-1] / (2 * T.par.smear * 300) - 1) < 0.15
    assert abs(grew[0] / grew[1] - 1) < 0.1


def test_ridge_push_matches_theory():
    """海嶺の押しは、海底の年齢の傾きに、マスの広さ（六角形なので 0.866 × 間隔²）をかけた大きさになる。"""
    from planet.tectonics import RHO_M, UNIT
    T = Tectonics(TectParams(f=64, seed=1))
    m, x = T.m, T.m.pos_np
    age = 50 + 30 * x[:, 2]
    nb = np.maximum(m.nb_np, 0)
    d = x[nb] - x[:, None]
    d -= x[:, None] * (d * x[:, None]).sum(2, keepdims=True)
    d /= np.maximum(np.linalg.norm(d, axis=2, keepdims=True), 1e-9)
    push = (d * (age[nb] - age[:, None])[:, :, None] * (m.nb_np >= 0)[:, :, None]).sum(1) / 3 * T.f_ridge
    cell = 4 * np.pi * (R_KM * 1e3) ** 2 / m.n
    want = 9.8 * RHO_M * 3e-5 * 1300 * 1.035e-6 * 3.156e13 * 30 / (R_KM * 1e3) * np.sqrt(1 - x[:, 2] ** 2) * cell / (UNIT * cell * 1e3 / 3.156e13)
    assert np.linalg.norm(push, axis=1).sum() == pytest.approx(want.sum(), rel=0.02)


def test_check_options_reach_the_model():
    """check.py --set の係数は、計算の用意のときに使われるものにも効く。"""
    from planet.pipeline import make_tectonics
    a, b = (make_tectonics(32, 1, 10.0, run_in=0, tune=o) for o in (None, dict(slab_c=0.26, friction=0.0, deep=0.1)))
    assert b.par.slab_c == 0.26 and b.rub == 0 and b.mantle.par.deep == 0.1 and a.rub > 0
    assert np.abs(a.w - b.w).max() > 0
    with pytest.raises(ValueError):
        make_tectonics(32, 1, 10.0, run_in=0, tune=dict(nothing=1.0))


def test_small_terranes_join_the_continent_they_hit():
    """海のプレートに乗った小さな大陸は、ぶつかった大陸に付く。離れていくとき、大きいとき、触れていないときは、そのまま。"""
    T = Tectonics(TectParams(f=32, seed=1))
    m, x = T.m, T.m.pos_np
    lon, lat = np.arctan2(x[:, 1], x[:, 0]) * R_KM, np.arcsin(x[:, 2]) * R_KM
    plate = np.where(lon > 0, 1, 0).astype(np.int32)                       # 東が大陸の側（1）、西が海の側（0）
    big = (lon > 0) & (lon < 5000) & (np.abs(lat) < 3000)

    def hit(half, gap=0.0, speed=50.0):
        piece = (lon <= -gap) & (lon > -gap - 2 * half) & (np.abs(lat) < half)
        T.kind.assign((big | piece).astype(np.int32))
        T.w[:] = 0
        T.w[0] = [0, 0, speed / R_KM]                                      # 海のプレートが東へ動く
        moved, p = T.dock(plate.copy())
        rest = ~piece
        assert (p[rest] == plate[rest]).all()
        return moved, piece, p
    moved, piece, p = hit(350)
    assert moved and (p[piece] == 1).all()
    for a in (dict(half=350, speed=-50.0), dict(half=1200), dict(half=350, gap=800.0)):
        moved, piece, p = hit(**a)
        assert not moved and (p[piece] == 0).all()
