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
    """火山弧や削り取りを止めれば、大陸地殻の総量は変わらない（衝突、海溝の背後の縮み、分裂では、場所が移るだけ）。"""
    from planet.tectonics import Tectonics, TectParams
    T = Tectonics(TectParams(f=64, seed=2, arc_rate=0.0, eat=0.0, sink=0.0, keep_sed=0.0))     # 海底の土砂が大陸に付く分も止める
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



def test_earth_plates_move_like_the_real_ones():
    """今の地球のプレート、大陸、過去の海溝を入れると、実際の速さと向きに近い動きになる。"""
    from planet.earth_plates import EarthPlates
    E = EarthPlates()
    s = E.score(E.solve())
    assert s["match"] > 0.90 and s["miss"] < 0.42
    assert s["land"] == pytest.approx(s["land_real"], rel=0.25)
    assert s["sea"] == pytest.approx(s["sea_real"], rel=0.25)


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
