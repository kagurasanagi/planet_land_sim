"""地震: プレートの境目の近くで起きるか。回数と被害は、決めたとおりか。"""
import types

import numpy as np

from planet.mesh import R_KM, get_mesh
from planet.nations import KIND
from planet.quake import LEAST, hazard
from test_people import world


def two_plates(btype, f=32, mm=50.0):
    """東西の2枚のプレートが、x=0 の面で接する。全部が陸。北半球の境目は mm mm/年で押しあう。"""
    m = get_mesh(f)
    x = m.pos_np
    D = dict(f=f, c_plate=(x[:, 0] > 0).astype(int), w=np.array([[0, 0, mm / R_KM], [0, 0, 0.0]]), c_btype=np.full(m.n, btype), c_kind=np.ones(m.n, int))
    return D, types.SimpleNamespace(m=m, f=f, land=np.ones(m.n, bool)), x


def test_quakes_follow_the_plate_boundary():
    D, L, x = two_plates(1)
    rate, kind = hazard(D, L)
    far = np.abs(np.arcsin(x[:, 0])) * R_KM
    assert rate[far < 250].sum() > 0.7 * rate.sum()
    assert rate[far > 700].sum() == 0
    assert set(kind[rate > 0]) == {1}
    # 境目の長さ4万km、速さの平均は 50×2/π mm/年。M7以上は1kmと1mm/年あたり年3.3e-6回、M6.5以上はその3.2倍
    want = 2 * np.pi * R_KM * 50 * 2 / np.pi * 3.3e-6 * 10 ** (7 - LEAST)
    assert 0.8 * want < rate.sum() < 1.5 * want


def test_still_or_spreading_boundaries_shake_less():
    push = hazard(*two_plates(1)[:2])[0].sum()
    assert hazard(*two_plates(5)[:2])[0].sum() < push
    assert hazard(*two_plates(1, mm=5.0)[:2])[0].sum() < 0.2 * push


def test_big_quake_kills_and_empties_the_treasury():
    W, _ = world(3)
    for y in range(200):
        W.step(y)
    s = int(np.argmax(np.where(W.alive, W.pop_, 0)))
    c = int(W.cap[s])
    W.quake.kind[:] = 2
    W.eco.gold[s] = 10.0
    N, calm, n = W.eco.N.copy(), float(W.unrest[s]), len(W.events)
    W.quake.strike(200, c, 7.0, 1.0, 1.0, 3)
    small = (N - W.eco.N).sum()
    assert 0 < small < 0.05 * N[c] and W.eco.N[c] < N[c]
    N = W.eco.N.copy()
    W.quake.strike(200, c, 8.5, 2.0, 1.0, 3)
    assert (N - W.eco.N).sum() > 3 * small
    assert (W.eco.N > 0).all() and W.eco.gold[s] < 10 and W.unrest[s] > calm
    new = [e for e in W.events[n:] if e[1] == KIND["地震"]]
    assert new and "マグニチュード8.5" in W.whys[-1][0]


def test_no_boundary_no_quake():
    W, _ = world(3)
    for y in range(50):
        W.step(y)
    assert W.quake.sum[-1] == 0 and not [e for e in W.events if e[1] == KIND["地震"]]
