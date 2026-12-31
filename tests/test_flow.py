import heapq

import numpy as np
import pytest
import warp as wp

from planet.flow import Flow
from planet.mesh import get_mesh


def terrain(m, seed):
    r = np.random.default_rng(seed)
    z = np.zeros(m.n)
    for k in range(1, 40):
        d = r.normal(size=3)
        z += np.sin(m.pos_np @ d * (2 + k) + r.uniform(0, 6)) / (1 + 0.15 * k)
    return (z * 500 + r.uniform(0, 80, m.n)).astype(np.float32)


def flood(m, z, base):
    """正解用の素朴な計算（優先度付き待ち行列）。"""
    out = np.full(m.n, np.inf)
    h = [(z[c], c) for c in np.flatnonzero(base)]
    for v, c in h:
        out[c] = v
    heapq.heapify(h)
    while h:
        v, c = heapq.heappop(h)
        for q in m.nb_np[c]:
            if q >= 0 and out[q] == np.inf:
                out[q] = max(v, z[q])
                heapq.heappush(h, (out[q], q))
    return out


@pytest.mark.parametrize("seed", [0, 1, 2])
def test_routing_matches_priority_flood(seed):
    m = get_mesh(32)
    z = terrain(m, seed)
    base = (z < np.quantile(z, 0.6 if seed else 0.02)).astype(np.int32)
    fl = Flow(m).route(m.array(z), m.array(base, wp.int32))
    rec = fl.rec.numpy()
    r = rec.copy()
    for _ in range(20):
        r = r[r]
    assert base[r].all()                                       # 必ず海へ着く
    assert all(rec[c] == c or rec[c] in m.nb_np[c] for c in range(m.n))
    np.testing.assert_allclose(fl.zfill.numpy()[base == 0], flood(m, z, base)[base == 0], rtol=1e-5)


def test_accumulate_and_solve():
    m = get_mesh(32)
    z = terrain(m, 3)
    base = (z < np.median(z)).astype(np.int32)
    fl = Flow(m).route(m.array(z), m.array(base, wp.int32))
    rec = fl.rec.numpy()
    v = np.random.default_rng(0).uniform(0, 5, m.n).astype(np.float32)
    # 上流から順に足す素朴な計算
    depth = np.zeros(m.n, int)
    r = np.arange(m.n)
    for _ in range(m.n):
        nr = rec[r]
        if (nr == r).all():
            break
        depth += nr != r
        r = nr
    acc = v.astype(np.float64).copy()
    for c in np.argsort(-depth, kind="stable"):
        if rec[c] != c:
            acc[rec[c]] += acc[c]
    np.testing.assert_allclose(fl.accumulate(m.array(v)).numpy(), acc, rtol=1e-4, atol=1e-5)  # 固定小数点の刻みは 2^-20
    a = z.copy()
    b = np.where(rec == np.arange(m.n), 0, 0.7).astype(np.float32)
    out = m.zeros()
    fl.solve(m.array(a), m.array(b), out)
    h = a.astype(np.float64)
    for c in np.argsort(depth, kind="stable"):
        if rec[c] != c:
            h[c] = a[c] + b[c] * h[rec[c]]
    np.testing.assert_allclose(out.numpy(), h, rtol=2e-3, atol=0.05)


def test_erosion_conserves_mass():
    m = get_mesh(64)
    z = terrain(m, 5)
    base = (z < np.median(z)).astype(np.int32)
    fl = Flow(m)
    z0 = m.array(z)
    fl.route(z0, m.array(base, wp.int32))
    acc = fl.accumulate(fl.area_km2)
    kq = m.array(1e-6 * np.sqrt(acc.numpy() * 1e6))
    ga = m.array(fl.area_km2.numpy() / acc.numpy())
    z1, qs = m.zeros(), m.zeros()
    gam = m.array(np.full(m.n, 2e5, np.float32))
    fl.erode(z0, kq, ga, gam, 1e5, 1.0, z1, qs)
    a = fl.area_km2.numpy().astype(np.float64)
    lost = ((z - z1.numpy()) * a)[base == 0].sum()
    sea = qs.numpy()[base == 1].astype(np.float64).sum()
    assert lost > 0 and abs(lost - sea) / lost < 1e-3
    assert (z1.numpy()[base == 0] < z[base == 0]).mean() > 0.5


@pytest.mark.parametrize("deep", [600.0, 4.0])      # 埋まりきらない深い湖と、すぐ埋まる浅い湖
def test_lake_fills_over_its_whole_floor(deep):
    """山に囲まれた湖。入った土砂の95%が、川の通り道だけでなく、湖の底全体に積もる。浅い湖は水面まで埋まり、残りは海へ出る。"""
    m = get_mesh(64)
    d = np.arccos(np.clip(m.pos_np[:, 2], -1, 1)) * 6371
    rough = np.random.default_rng(1).uniform(0, 20, m.n)
    z = np.where(d < 1500, 300 - deep, np.where(d < 3000, 300 + (d - 1500) + rough, np.where(d < 4500, 1800 - 1.2 * (d - 3000) + rough, -100.0)))
    z[(d >= 1500) & (d < 4500) & (np.abs(m.lon) < 0.08)] = 300.0       # 湖の出口になる谷
    z = z.astype(np.float32)
    base = (d >= 4500).astype(np.int32)
    fl = Flow(m)
    z0 = m.array(z)
    fl.route(z0, m.array(base, wp.int32))
    acc = fl.accumulate(fl.area_km2)
    z1, qs = m.zeros(), m.zeros()
    fl.erode(z0, m.array(1e-6 * np.sqrt(acc.numpy() * 1e6)), m.zeros(), m.array(np.full(m.n, 2e5, np.float32)), 2e5, 1.0, z1, qs)
    a, dz = fl.area_km2.numpy().astype(np.float64), z1.numpy().astype(np.float64) - z
    lake, rec, q = d < 1500, fl.rec.numpy(), qs.numpy().astype(np.float64)
    into, kept = q[~lake & lake[rec] & (base == 0)].sum(), (dz * a)[lake].sum()
    assert into > 0
    if deep > 100:
        assert kept == pytest.approx(0.95 * into, rel=0.02)
        assert dz[lake].min() > 0.9 * dz[lake].max() > 0
    else:
        assert (z + dz)[lake] == pytest.approx(300.0, abs=0.01)
        assert kept < 0.9 * into
    out = q[base == 1].sum()
    assert out == pytest.approx(-(dz * a)[base == 0].sum(), rel=1e-3)
    assert q[base == 1].min() > -1e-3 * out
