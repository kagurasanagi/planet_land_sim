"""街道（roads.py）: 造られ、手入れをやめると荒れ、税と行軍に効く。"""
import numpy as np
import pytest

from planet.nations import KINDS
from planet.roads import pack
from test_people import world


@pytest.fixture(scope="module")
def W():
    W, _ = world(3)
    for y in range(501):
        W.step(y)
        if y % 100 == 0:
            W.check()
    return W


def test_states_build_roads_from_the_capital(W):
    """街道は、国の中で都とつながっている。道のりは短くなるだけで、長くはならない。"""
    R = W.roads
    assert (R.level == 2).sum() > 20
    I, J, S = W.EI, W.EJ, W.S
    e = np.flatnonzero((R.level == 2) & R.keep & (W.own[I] == W.own[J]) & (W.own[I] >= 0) & (W.own[I] < S))
    assert len(e) > 10 and (R.ease[np.r_[I[e], J[e]]].min() < 0.9)
    assert R.ease.max() <= 1 + 1e-9 and R.ease.min() >= 1 - R.gain - 1e-9
    k = [e for e in W.events if KINDS[e[1]] == "街道"]
    assert all(e[5] >= 600 and e[2] >= 0 for e in k)


def test_roads_rot_without_a_state(W):
    """手入れをする国がなければ、荒れて、やがて消える。"""
    R = W.roads
    q, keep, own, level, log = R.q.copy(), R.keep.copy(), W.own.copy(), R.level.copy(), len(R.log)
    had = q > 0.9
    try:
        W.own[:] = -1
        R.keep[:] = False
        for y in range(80):                                            # 5で割れない年だけを使い、造り直させない
            R.year(1001 + 5 * y)
        assert (R.q[had] < q[had]).all() and (R.level[had] <= 1).all()
        for y in range(80):
            R.year(1001 + 5 * y)
        assert (R.q == 0).all() and not R.fast and (R.hub == 0).all()
    finally:
        R.q[:], R.keep[:], W.own[:], R.level = q, keep, own, level
        del R.log[log:]
        R.note(501)


def test_no_gain_when_roads_are_off():
    """効き目を0にすると、道のりも行軍も、道のないときと同じ。"""
    W, _ = world(3, road=0.0)
    for y in range(201):
        W.step(y)
    R = W.roads
    assert np.allclose(R.ease, 1) and set(R.fast.values()) <= {1.0}
    assert np.allclose(W.way[W.cs], W.dist[W.cs])


def test_roads_reach_the_app(W):
    """1年ごとの変化をたどると、最後の道になる。"""
    R, A = W.roads, pack(W)
    assert len(A["rd_at"]) == W.y + 3 and A["rd_at"][-1] == len(A["rd_edge"]) == len(A["rd_level"])
    assert A["rl_at"][-1] * 3 == A["rl_pos"].size and (np.diff(A["rl_at"]) >= 2).all()
    now = np.zeros(len(A["re_a"]), int)
    for e, v in zip(A["rd_edge"], A["rd_level"]):
        now[e] = v
    u = np.unique(np.concatenate([r[1] for r in R.log]))
    assert (now == R.level[u]).all() and (np.delete(R.level, u) == 0).all()
    assert (A["re_a"] == W.cell[W.EI[u]]).all() and (A["re_b"] == W.cell[W.EJ[u]]).all()
