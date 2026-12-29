import numpy as np
import pytest

from planet.mesh import Raster, downsample, get_mesh, lonlat_points, upsample


@pytest.mark.parametrize("f", [8, 64])
def test_topology(f):
    m = get_mesh(f)
    nb = m.nb_np
    assert m.n == 10 * f * f + 2
    assert (nb < 0).sum() == 12                       # 五角形は12個だけ
    assert (nb[:, :5] >= 0).all()
    pairs = {(a, b) for a in range(m.n) for b in nb[a] if b >= 0} if f == 8 else None
    if pairs:
        assert all((b, a) in pairs for a, b in pairs)  # 隣どうしは相互
    d = np.linalg.norm(m.pos_np[:, None] - m.pos_np[nb], axis=2)[nb >= 0] / m.dx
    assert 0.8 < d.min() and d.max() < 1.25


def test_neighbours_are_ccw():
    m = get_mesh(16)
    for c in range(0, m.n, 37):
        q = [k for k in m.nb_np[c] if k >= 0]
        for a, b in zip(q, q[1:] + q[:1]):
            assert np.dot(m.pos_np[c], np.cross(m.pos_np[a], m.pos_np[b])) > 0


def test_area():
    m = get_mesh(64)
    assert abs(m.area_np.sum() / (4 * np.pi) - 1) < 2e-3
    assert m.area_np.max() / m.area_np.min() < 2.0


def test_resample_and_raster():
    m, g = get_mesh(32), get_mesh(64)
    fn = lambda p: p[:, 2] + 0.5 * p[:, 0] * p[:, 1]
    a = fn(m.pos_np).astype(np.float32)
    up = upsample(a, 32, 64)
    assert np.abs(up - fn(g.pos_np)).max() < 2e-3
    assert np.abs(downsample(up, 64, 32) - a).max() < 3e-3
    v = np.stack([a, 2 * a, -a], 1)  # 風のように向きをもつ値も、成分ごとに同じ結果になる
    assert np.allclose(downsample(v, 32, 16), np.stack([downsample(c, 32, 16) for c in v.T], 1), atol=1e-6)
    pts = lonlat_points(128, 64)
    r = Raster(g, pts, (64, 128))
    assert np.abs(r.linear(fn(g.pos_np)) - fn(pts).reshape(64, 128)).max() < 2e-3
