"""大量絶滅の原因になる出来事（peril.py）。"""
from types import SimpleNamespace as N

import numpy as np
import pytest

from planet import peril
from planet.life import ANIMALS, Life, extinction
from planet.pipeline import earth_ages


@pytest.fixture(scope="module")
def earth():
    A = earth_ages(1000.0)
    d = np.load("data/earth_climate.npz")
    z, rain = d["z"].astype(float), d["rain"]
    A.calibrate(z, rain)
    A.at = (A.par.solar * 0.98, *A.zones(z))
    return A


def test_flood_basalts_warm_the_planet(earth):
    """噴火の二酸化炭素による一時的な温暖化が、地球の3つの噴火の記録に近い。調べるだけなので、気候の状態は変わらない。"""
    A, out = earth, {}
    keep = A.T.copy(), A.albedo
    for name, r, co2 in (("シベリア", 3.4, 426.0), ("中央大西洋", 2.8, 2000.0), ("デカン", 1.7, 600.0)):
        A.co2 = co2
        out[name] = A.probe(co2 + peril.gas(r))
    assert (A.T == keep[0]).all() and A.albedo == keep[1]
    assert peril.gas(3.4) == pytest.approx(2507 - 426, rel=0.01) and 7 < out["シベリア"] < 14
    assert 1.5 < (2000 + peril.gas(2.8)) / 2000 < 2.3
    assert 2 < out["デカン"] < 4
    assert peril.airless(out["シベリア"]) == pytest.approx(0.76, abs=0.05)
    assert [peril.rank(r)[:3] for r in (0.9, 1.7, 2.8, 3.4)] == ["", "デカン", "中央大", "シベリ"]
    assert extinction(1.7) >= Life.MASS > extinction(1.5)          # デカン級が、大量絶滅の境目


def test_how_much_dies():
    """消える割合は、原因が大きいほど増え、地球の実例に合う。小さい原因では何も起きない。"""
    d = np.linspace(5, 30, 60)
    for rock in peril.ROCK:
        e = [peril.strike(x, rock) for x in d]
        assert (np.diff(e) >= 0).all() and e[0] == 0 and e[-1] <= 0.6
    assert peril.strike(10, "thick") == pytest.approx(0.40, abs=0.02) and peril.strike(30, "land") < Life.MASS and peril.crater(11) == pytest.approx(180)
    assert peril.shiver(3) == 0 and peril.shiver(7) == pytest.approx(0.35) and 0.40 <= peril.shiver(10) <= 0.52
    assert peril.ozone_nova(20) == pytest.approx(0.62) and peril.scorch(peril.ozone_nova(50)) == 0 and peril.scorch(peril.ozone_burst(100)) == 0
    assert 0 < peril.scorch(peril.ozone_nova(20)) < Life.MASS


class Fake:
    """大陸の動かない、作りものの惑星。"""

    def __init__(self, seed, total=1000.0):
        g = np.random.default_rng(seed)
        x, k = g.normal(size=(500, 3)), g.random(500)
        self.ev, self.t, self.sea, self.life = [], 0.0, 0.0, N(total=total)
        self.m = N(pos_np=x / np.linalg.norm(x, axis=1)[:, None])
        a = np.where(k < 0.42, 1, 0), np.where(k < 0.14, 3.0, 0.5), np.where(k < 0.3, 100.0, -3000.0)
        self.kind, self.sed, self.z = (N(numpy=lambda v=v: v) for v in a)

    def note(self, kind, text, x=None, t=None, **k):
        self.ev.append(dict(kind=kind, text=text, t=t, **k))
        return self.ev[-1]

    def run(self, seed):
        P, got = peril.Perils(seed), []
        for t in range(2, int(self.life.total) + 1, 2):
            self.t = float(t)
            P.step(self, 2.0)
            got.append((t, *P.take()))
        return got


def test_how_often():
    """宇宙からの出来事の回数が、論文の値に合う。大量絶滅になるのは、そのうちわずか。"""
    n, count, deaths, some = 120, {}, 0, 0
    for s in range(n):
        T = Fake(s)
        for t, lost, why in T.run(s):
            assert lost == 0 or (t >= T.life.total - ANIMALS and why)
            deaths += lost >= Life.MASS
            some += 0.15 < lost < Life.MASS
        for e in T.ev:
            count[e["kind"]] = count.get(e["kind"], 0) + 1 / n
            assert 0 <= e["t"] <= 1000 and e["why"] and e["then"]
    assert 22 < count["impact"] < 30 and 6.5 < count["nova"] < 10.5 and 2 < count["burst"] < 4 and 3 < count["star"] < 5.5
    assert 0.03 < deaths / n < 0.6 and some / n < 3.5


def test_same_seed_same_sky():
    a, b, c = Fake(1), Fake(1), Fake(1)
    assert a.run(5) == b.run(5) and a.ev == b.ev
    c.run(6)
    assert c.ev != a.ev


def test_reasons_are_put_together():
    """同じ時期に重なった原因は、合わせて効き、理由の文に並ぶ。"""
    P = peril.Perils(0)
    P.hit(0.3, "噴火")
    P.hit(0.2, "衝突")
    P.hit(0.0, "なし")
    lost, why = P.take()
    assert lost == pytest.approx(0.44) and why == "噴火。衝突も重なった"
    assert P.take() == (0.0, "")


def test_life_waits_out_a_frozen_planet():
    """全球凍結の間は多様さが低いままで、とけてから戻る。"""
    L = Life(1000.0)
    for t in range(500, 640, 2):
        L.step(t, 2, 1.0)
    full = L.n
    L.step(640, 2, 1.0, lost=peril.FREEZE, frozen=True)
    for t in range(642, 660, 2):
        L.step(t, 2, 1.0, frozen=True)
    assert L.n < 0.3 * full
    for t in range(660, 740, 2):
        L.step(t, 2, 1.0)
    assert L.n > 0.9 * full


def test_perils_do_not_move_the_continents():
    """これらの出来事は、大陸の動きも、長期の気候も、その乱数も変えない（出来事の前後で、計算の値を全部比べる）。"""
    import warp as wp

    from planet.pipeline import make_tectonics
    T = make_tectonics(32, 3, 400.0, run_in=4.0)
    while T.t < 4:
        T.step()

    def values():
        out = {}
        for name, o in (("T", T), ("p", T.p), ("ages", T.ages), ("mantle", T.mantle)):
            for k, v in (vars(o) if hasattr(o, "__dict__") else {}).items():
                v = v.numpy() if isinstance(v, wp.array) else v
                if isinstance(v, (np.ndarray, float, int, bool)):
                    out[name, k] = np.array(v)
        for k in ("plate", "kind", "hc", "sed", "age"):
            out["p", k] = getattr(T.p, k).numpy()
        return out, repr(T.rng.bit_generator.state), repr(T.rng_lip.bit_generator.state)
    a = values()
    T.perils.comets = [3.0, 3.5]
    for t in (T.perils.impact, T.perils.nova, T.perils.burst, T.perils.visitor):
        t(T, 3.9)
    T.perils.step(T, 2.0)
    T.perils.erupt(T, 3.5, True, T.note("lip", "噴火"))
    b = values()
    assert {e["kind"] for e in T.events} >= {"impact", "nova", "burst", "star", "lip"} and T.perils.jolt != 0 and T.perils.puff > T.ages.co2
    assert len(a[0]) > 60 and a[1:] == b[1:]
    assert [k for k in a[0] if not np.array_equal(a[0][k], b[0][k], equal_nan=a[0][k].dtype.kind == "f")] == []
