import numpy as np
import pytest

from planet.mantle import A, BULGE, C, MASS, MantleParams, Mantle, advance, excitation, rotation, tensor


def test_excitation_matches_theory():
    """地表と核の境では打ち消される。粘性がそろっていれば重い物は必ず極へ、下部マントルが硬いと、浅い所だけ赤道へ動かされる
    （Ricard et al. 1993: 入れ替わりは粘性の比が約30、深さ670km付近）。"""
    d = np.array([0, 300, 670, 1500, 2400, (A - C) / 1e3])
    for low in (1, 10, 30, 100):
        k = excitation(d, 1, low)
        assert abs(k[0]) < 1e-6 and abs(k[-1]) < 1e-6
        assert (np.abs(k) < 1.2).all()
    assert (excitation(d[1:-1], 1, 1) < 0).all() and (excitation(d[1:-1], 1, 10) < 0).all()
    k = excitation(d, 1, 100)
    assert k[1] > 0.2 and k[2] > 0.4 and k[4] < 0


def test_axis_follows_max_inertia():
    """赤道から45度の重い物は、自転軸から遠ざかる。速さは小さい角度の理論の指数と合う。"""
    x = np.array([[np.sqrt(.5), 0, np.sqrt(.5)]])
    I = tensor(x, np.array([1e-5 * MASS]))
    n = np.array([0, 0, 1.0])
    for _ in range(400):
        n = advance(n, I, 0.1, 0.03)
    assert abs(n @ x[0]) < 1e-3
    # 最大の向きのまわりの戻る速さ = (C3 - C1) / (ふくらみ × 時間)（Cambiotti 2011 式10）
    w, V = np.linalg.eigh(I)
    n = V[:, 2] + 1e-3 * V[:, 0]
    a = advance(n / np.linalg.norm(n), I, 1.0, 0.03) @ V[:, 0]
    assert a == pytest.approx(1e-3 * np.exp(-(w[2] - w[0]) / (BULGE * 0.03)), rel=1e-3)


def test_wander_turns_everything_together():
    """重い板を1か所に沈めると極が動く。R は回転のままで、マントルから見た軸と、いまの座標の z が対応する。"""
    P = Mantle(MantleParams(eta_low=1.0))             # 粘性がそろったマントルでは、板は極へ近づく
    q = np.array([[np.cos(0.6), 0, np.sin(0.6)]])
    lat = []
    for t in range(60):
        P.step(float(t), 1.0, (P.R @ np.tile(q, (4, 1)).T).T, np.full(4, 2e18))
        lat.append(np.degrees(np.arcsin((P.R @ q[0])[2])))
        assert np.allclose(P.R @ P.R.T, np.eye(3), atol=1e-9)
        assert np.allclose(P.R @ P.axis, [0, 0, 1], atol=1e-9)
    assert lat[-1] > lat[0] + 5
    assert P.moved(0, 60) >= P.shift(0, 60) - 1e-6
    still = Mantle(MantleParams(on=False))
    for t in range(5):
        assert np.allclose(still.step(float(t), 1.0, q, np.array([1e19])), np.eye(3))


def test_heat_builds_under_still_continents():
    """大陸の下の熱は、大きな大陸が長くとどまるほどたまる。マントルの場所にたまるので、大陸が去った所に残る。"""
    P = Mantle()
    big, small = ((P.x[:, 2] > np.cos(r / 6371)).astype(float) for r in (6000, 1200))
    pole = P.x[:, 2].argmax()
    for _ in range(200):
        P.insulate(1.0, big)
    hot = P.warm[pole]
    assert hot > 0.7 and P.warm[P.x[:, 2].argmin()] < 0.01
    P.insulate(50.0, np.zeros(P.m.n))                       # 大陸が去る
    assert 0.6 * hot < P.warm[pole] < hot
    Q = Mantle()
    for _ in range(200):
        Q.insulate(1.0, small)
    assert Q.warm[pole] < 0.5 * hot


def test_run_in_leaves_no_events():
    """慣らし期間の出来事は数えない。海の側が割れたり沈み込みが始まったりしても、大陸の割れやすさの時計は戻らない。"""
    from planet.tectonics import Tectonics, TectParams
    T = Tectonics(TectParams(f=32, seed=1, t_start=-20.0))
    T.note("lip", "慣らし中")
    assert not T.events and (T.born == -20).all()
    T.t = 100.0
    plate = T.plate.numpy()
    p = int(np.bincount(plate).argmax())
    side = np.zeros(T.m.n, bool)
    side[np.flatnonzero(plate == p)[::2]] = True
    q = T._split(plate, p, side)
    assert T.born[p] == T.born[q] == -20


def test_sea_shift_sign():
    """極から離れていく土地では海面が上がる（古い極の側は半径が小さいため）。平均は0。"""
    P = Mantle()
    P.step(0.0, 1.0, np.zeros((0, 3)), np.zeros(0))
    S = rotation([0, np.radians(20), 0])                   # 古い極を x の側へ倒す
    P.fossil = np.outer([0, 0, 1.0], [0, 0, 1.0])
    P.lag, P.R = P.fossil.copy(), S
    P.par.remnant = 1.0
    Q = P.sea_shift()
    f = lambda v: v @ Q @ v / (v @ v)
    old = S @ [0, 0, 1.0]
    assert abs(np.trace(Q)) < 1e-6
    assert f(old) > 0 and f(np.array([0, 0, 1.0])) < 0


def test_plates_do_not_notice_wander():
    """プレートとマントルを一緒に回しても、プレートどうしの動きと大陸の広さは変わらない。

    正二十面体の頂点のまわりに72度回すと、格子は自分自身に重なる。格子の目の影響が入らないので、回転の扱いの誤りだけを厳しく見られる。"""
    from planet.mesh import get_mesh
    from planet.tectonics import Tectonics, TectParams
    m = get_mesh(64)
    S = rotation(m.pos_np[np.flatnonzero((m.nb_np < 0).any(1))[3]] * np.deg2rad(72))
    a, b = (Tectonics(TectParams(f=64, seed=3)) for _ in range(2))
    a.mantle.par.on = b.mantle.par.on = False
    real = b.mantle.step

    def turned(*x):
        real(*x)
        b.mantle.R = S @ b.mantle.R
        return S

    for k in range(8):
        a.step()
        b.mantle.step = turned if k == 4 else real       # マントルの流れを写し直す回に合わせて回す
        b.step()
    sa, sb = a.stats(), b.stats()
    for name in ("vrms", "cont", "vol"):
        assert sb[name] == pytest.approx(sa[name], rel=1e-3), name


def test_wide_motion_meets_less_drag():
    """マントルの抵抗は、細かい動きほど大きい。粘性が一様で十分に細かい動きなら、平らな場所の理論値（2ηk と ηk）になる。"""
    from planet.mantle import resist
    pol, tor = resist(1.0, 1e21, 60)
    assert pol[60] == pytest.approx(2 * 1e21 * 60.5 / A, rel=0.03)
    assert tor[60] == pytest.approx(1e21 * 60.5 / A, rel=0.05)
    pol, tor = resist(30.0, 4e20, 20)
    assert (np.diff(pol[1:]) > 0).all() and (np.diff(tor[2:]) > 0).all()
    assert pol[2] < 0.5 * pol[10]


def test_plate_drag_is_a_real_resistance():
    """プレートの抵抗の行列は、対称で、必ず動きを止める向きに働き、置く場所を変えても強さが変わらない。面積あたりでは、大きいプレートほど小さい。"""
    from planet.mantle import PlateDrag
    from planet.mesh import get_mesh
    m = get_mesh(64)
    D = PlateDrag(m, 30.0, 4e20, 3e15)
    x, a = m.pos_np, m.area_np / m.area_np.sum()

    def plates(c, size):
        return (x @ (np.array(c) / np.linalg.norm(c)) > 1 - 2 * size).astype(int)

    per = []
    for size in (0.03, 0.20):
        r = []
        for c in ([0, 0, 1], [1, 2, -1], [-3, 1, 1]):
            p = plates(c, size)
            M = D.matrix(p, np.array([0, 1]))
            assert np.allclose(M, M.T) and np.linalg.eigvalsh(M).min() > -1e-6 * np.abs(M).max()
            r.append(np.linalg.eigvalsh(M[3:, 3:])[-1] / a[p == 1].sum())
        assert np.ptp(r) < 0.06 * np.mean(r)
        per.append(np.mean(r))
    assert per[1] < 0.8 * per[0]


def test_pull_of_deep_slabs_balances_their_weight():
    """深く沈んだ重さと、地表・核の境で支える力が釣り合う（次数1）。深い所の面積の縮みを数え忘れると合わない。"""
    from planet.mantle import A, C, G0, _prop, traction
    d, out = traction(30.0)
    full, vis = _prop(1, C, A, 1.0, 30.0), 1e21
    for i in (5, 15, 29):
        rs = max(A - d[i] * 1e3, C)
        up = _prop(1, rs, A, 1.0, 30.0) @ [0, 0, rs * G0 / vis * (A / rs) ** 2, 0]      # 地表の面積あたり 1 kg/m2
        slip, low = np.linalg.solve(full[:2, 1:3], -up[:2])
        top = (full[2, 1] * slip + full[2, 2] * low + up[2]) * vis / A
        assert top + 2 * out[1, i] - (C / A) ** 2 * low * vis / C == pytest.approx(G0, rel=1e-3)


def test_hanging_slabs_do_not_depend_on_how_they_are_recorded():
    """上部マントルにある板の重さは、1百万年ごとに記録しても5百万年ごとに記録しても同じ。古い板は数えない。"""
    M = Mantle()
    one = np.ones(M.m.n)
    out = []
    for step in (1.0, 5.0):
        M.slab = [(t, one * step) for t in np.arange(-40.0, 0.0, step)]
        out.append(M.hanging(0.0)[0])
    assert out[0] == pytest.approx(670 / M.par.v_slow, rel=1e-6) and out[1] == pytest.approx(out[0], rel=1e-6)
    M.slab = [(-5.0, one)]
    assert M.hanging(0.0) is None                              # 記録が足りない
