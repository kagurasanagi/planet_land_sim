"""球面の三角格子（正二十面体を細分したもの）。

頂点 = 地図の1マス。10枚のひし形（それぞれ f×f 個）と両極の2点で並べる。
f は2のべき乗。f を2倍にすると、粗い格子の頂点は細かい格子にそのまま残る。

  f=64: 41k点 約120km / 128: 164k 60km / 256: 655k 30km / 512: 2.6M 15km / 1024: 10.5M 7.5km
"""
from __future__ import annotations

import functools

import numpy as np
import warp as wp

R_KM = 6371.0
DEV = "cuda:0"


def _corners():
    lat = np.arctan(0.5)
    up = np.array([[np.cos(lat) * np.cos(a), np.cos(lat) * np.sin(a), np.sin(lat)]
                   for a in np.deg2rad(72.0 * np.arange(5))])
    lo = np.array([[np.cos(lat) * np.cos(a), np.cos(lat) * np.sin(a), -np.sin(lat)]
                   for a in np.deg2rad(72.0 * np.arange(5) + 36.0)])
    n, s = np.array([0, 0, 1.0]), np.array([0, 0, -1.0])
    out = []
    for k in range(5):  # 上のひし形: A=北極 B=U_k C=U_k+1 D=L_k
        out.append((n, up[k], up[(k + 1) % 5], lo[k]))
    for k in range(5):  # 下のひし形: A=U_k+1 B=L_k C=L_k+1 D=南極
        out.append((up[(k + 1) % 5], lo[k], lo[(k + 1) % 5], s))
    return out


def _mid(a, b):
    m = a + b
    return m / np.linalg.norm(m, axis=-1, keepdims=True)


def _diamond_points(f):
    """(10, f+1, f+1, 3) の座標。中点の細分をくり返す。"""
    grids = []
    for A, B, C, D in _corners():
        g = np.zeros((2, 2, 3))
        g[0, 0], g[1, 0], g[0, 1], g[1, 1] = A, B, C, D
        n = 1
        while n < f:
            h = np.zeros((2 * n + 1, 2 * n + 1, 3))
            h[::2, ::2] = g
            h[1::2, ::2] = _mid(g[:-1, :], g[1:, :])
            h[::2, 1::2] = _mid(g[:, :-1], g[:, 1:])
            h[1::2, 1::2] = _mid(g[1:, :-1], g[:-1, 1:])
            g, n = h, 2 * n
        grids.append(g)
    return grids


def vid(d, i, j, f):
    """ひし形 d の (i, j)、0<=i,j<=f を通し番号にする（配列可）。"""
    d, i, j = np.broadcast_arrays(np.asarray(d, np.int64), np.asarray(i, np.int64), np.asarray(j, np.int64))
    own = lambda dd, ii, jj: dd * f * f + (ii - 1) * f + jj
    north, south = 10 * f * f, 10 * f * f + 1
    up = d < 5
    k = d % 5
    kn = (k + 1) % 5
    r = own(d, i, j)                                   # 自分が持つ点
    e = up & (j == f)
    r = np.where(e, own(5 + k, i, 0), r)               # 上 j=f -> 下k (i,0)
    e = up & (i == 0)
    r = np.where(e, own(kn, j, 0), r)                  # 上 i=0 -> 上k+1 (j,0)
    r = np.where(up & (i == 0) & (j == 0), north, r)
    e = ~up & (j == f)
    r = np.where(e, own(5 + kn, f, i), r)              # 下 j=f -> 下k+1 (f,i)
    e = ~up & (i == 0)
    r = np.where(e, own(kn, f, j), r)                  # 下 i=0 -> 上k+1 (f,j)
    r = np.where(~up & (i == 0) & (j == f), own(5 + kn, f, 0), r)
    r = np.where(~up & (i == f) & (j == f), south, r)
    return r


def _triangles(f, sel_i, sel_j):
    """選んだ升目の三角形の頂点番号（反時計回り）。"""
    d = np.arange(10)[:, None]
    i, j = sel_i[None, :], sel_j[None, :]
    a, b = vid(d, i, j, f), vid(d, i + 1, j, f)
    c, e = vid(d, i, j + 1, f), vid(d, i + 1, j + 1, f)
    return np.concatenate([np.stack([a, b, c], -1).reshape(-1, 3), np.stack([b, e, c], -1).reshape(-1, 3)])


def _build(f):
    n = 10 * f * f + 2
    grids = _diamond_points(f)
    pos = np.zeros((n, 3))
    for d in range(10):
        pos[d * f * f:(d + 1) * f * f] = grids[d][1:, :-1].reshape(-1, 3)
    pos[n - 2], pos[n - 1] = (0, 0, 1), (0, 0, -1)

    # 内側は番号の足し算、ふちは三角形を集めて隣を求める
    nb = np.full((n, 6), -1, np.int32)
    ii, jj = np.meshgrid(np.arange(1, f + 1), np.arange(f), indexing="ij")
    offs = [(1, 0), (0, 1), (-1, 1), (-1, 0), (0, -1), (1, -1)]
    base = (ii - 1) * f + jj
    inner = (ii > 1) & (ii < f) & (jj > 0) & (jj < f - 1)
    for d in range(10):
        blk = nb[d * f * f:(d + 1) * f * f]
        for k, (di, dj) in enumerate(offs):
            col = (d * f * f + base + di * f + dj).ravel()
            blk[:, k] = np.where(inner.ravel(), col, -1)
    done = np.zeros(n, bool)
    for d in range(10):
        done[d * f * f:(d + 1) * f * f] = inner.ravel()
    ci, cj = np.meshgrid(np.arange(f), np.arange(f), indexing="ij")
    near = np.minimum(np.minimum(ci, cj), np.minimum(f - 1 - ci, f - 1 - cj)) <= 2
    tri = _triangles(f, ci[near], cj[near])
    a = np.concatenate([tri[:, 0], tri[:, 1], tri[:, 2]])
    b = np.concatenate([tri[:, 1], tri[:, 2], tri[:, 0]])
    keep = ~done[a]
    a, b = a[keep], b[keep]
    pa, pb = pos[a], pos[b]
    ref = np.where(np.abs(pa[:, 2:3]) < 0.9, [[0, 0, 1.0]], [[1.0, 0, 0]])
    ex = np.cross(ref, pa)
    ey = np.cross(pa, ex)
    ang = np.arctan2((pb * ey).sum(1), (pb * ex).sum(1))
    o = np.lexsort((ang, a))
    a, b = a[o], b[o]
    first = np.r_[True, a[1:] != a[:-1]]
    start = np.maximum.accumulate(np.where(first, np.arange(len(a)), 0))
    nb[a, np.arange(len(a)) - start] = b
    return pos, nb


wp.set_module_options({"enable_backward": False})


@wp.func
def circumcenter(a: wp.vec3d, b: wp.vec3d, c: wp.vec3d):
    return wp.normalize(wp.cross(b - a, c - a))


@wp.kernel
def _metrics(pos: wp.array(dtype=wp.vec3d), nb: wp.array2d(dtype=wp.int32),
             area: wp.array(dtype=wp.float32), wid: wp.array2d(dtype=wp.float32)):
    c = wp.tid()
    p = pos[c]
    m = int(6)
    if nb[c, 5] < 0:
        m = 5
    s = wp.float64(0.0)
    for k in range(m):
        q0 = pos[nb[c, (k + m - 1) % m]]
        q1 = pos[nb[c, k]]
        q2 = pos[nb[c, (k + 1) % m]]
        c0 = circumcenter(p, q0, q1)
        c1 = circumcenter(p, q1, q2)
        wid[c, k] = wp.float32(wp.length(c1 - c0))
        s += wp.float64(0.5) * wp.length(wp.cross(c0 - p, c1 - p))
    area[c] = wp.float32(s)


@wp.func
def nearest_cell(p: wp.vec3, start: wp.int32, pos: wp.array(dtype=wp.vec3), nb: wp.array2d(dtype=wp.int32)):
    """隣へたどって一番近い頂点を探す。"""
    c = int(start)
    best = wp.dot(p, pos[c])
    for _ in range(4096):
        nxt = int(c)
        for k in range(6):
            q = nb[c, k]
            if q >= 0:
                d = wp.dot(p, pos[q])
                if d > best:
                    best = d
                    nxt = q
        if nxt == c:
            break
        c = nxt
    return c


@wp.kernel
def _locate(p: wp.array(dtype=wp.vec3), seeds: wp.array(dtype=wp.vec3), seed_id: wp.array(dtype=wp.int32),
            pos: wp.array(dtype=wp.vec3), nb: wp.array2d(dtype=wp.int32),
            tri: wp.array2d(dtype=wp.int32), wt: wp.array(dtype=wp.vec3)):
    t = wp.tid()
    x = p[t]
    b = int(0)
    bd = float(-2.0)
    for s in range(seeds.shape[0]):
        d = wp.dot(x, seeds[s])
        if d > bd:
            bd = d
            b = s
    c = nearest_cell(x, seed_id[b], pos, nb)
    m = int(6)
    if nb[c, 5] < 0:
        m = 5
    tri[t, 0] = c
    tri[t, 1] = c
    tri[t, 2] = c
    wt[t] = wp.vec3(1.0, 0.0, 0.0)
    best = float(-1.0e9)
    # 桁落ちを避けるため、c からの差で面積を計算する
    o = pos[c]
    r = x - o
    for k in range(m):
        i1 = nb[c, k]
        i2 = nb[c, (k + 1) % m]
        e1 = pos[i1] - o
        e2 = pos[i2] - o
        nn = wp.cross(e1, e2)
        den = wp.dot(nn, nn)
        w1 = wp.dot(wp.cross(r, e2), nn) / den
        w2 = wp.dot(wp.cross(e1, r), nn) / den
        w0 = 1.0 - w1 - w2
        lo = wp.min(w0, wp.min(w1, w2))
        if lo > best:
            best = lo
            tri[t, 1] = i1
            tri[t, 2] = i2
            w0 = wp.max(w0, 0.0)
            w1 = wp.max(w1, 0.0)
            w2 = wp.max(w2, 0.0)
            wt[t] = wp.vec3(w0, w1, w2) / (w0 + w1 + w2)


class Mesh:
    """GPU上の配列（単位球）と、よく使う量。"""

    def __init__(self, f: int):
        pos, nb = _build(f)
        self.f, self.n = f, len(pos)
        self.pos_np = pos
        self.nb_np = nb
        self.pos = wp.array(pos.astype(np.float32), dtype=wp.vec3, device=DEV)
        self.nb = wp.array(nb, dtype=wp.int32, device=DEV)
        self.area = wp.zeros(self.n, dtype=wp.float32, device=DEV)      # 立体角
        self.wid = wp.zeros((self.n, 6), dtype=wp.float32, device=DEV)  # 隣との境の長さ（単位球）
        p64 = wp.array(pos, dtype=wp.vec3d, device=DEV)
        wp.launch(_metrics, self.n, [p64, self.nb, self.area, self.wid], device=DEV)
        self.area_np = self.area.numpy()
        self.dx = float(np.sqrt(4 * np.pi / self.n * 2 / np.sqrt(3)))   # 平均の間隔（ラジアン）
        self.dx_km = self.dx * R_KM
        self.lat = np.arcsin(np.clip(pos[:, 2], -1, 1)).astype(np.float32)
        self.lon = np.arctan2(pos[:, 1], pos[:, 0]).astype(np.float32)

    def zeros(self, dtype=wp.float32):
        return wp.zeros(self.n, dtype=dtype, device=DEV)

    def array(self, a, dtype=wp.float32):
        return wp.array(np.ascontiguousarray(a), dtype=dtype, device=DEV)

    @functools.cached_property
    def _seeds(self):
        g = min(16, self.f)
        s = self.f // g
        i, j = np.meshgrid(np.arange(1, g + 1), np.arange(g), indexing="ij")
        ids = np.concatenate([d * self.f ** 2 + ((i * s - 1) * self.f + j * s).ravel() for d in range(10)]
                             + [[self.n - 2, self.n - 1]]).astype(np.int32)
        return (wp.array(self.pos_np[ids].astype(np.float32), dtype=wp.vec3, device=DEV),
                wp.array(ids, dtype=wp.int32, device=DEV))

    def locate(self, pts: np.ndarray):
        """任意の点（N,3）を囲む三角形と重み。"""
        n = len(pts)
        tri = wp.zeros((n, 3), dtype=wp.int32, device=DEV)
        wt = wp.zeros(n, dtype=wp.vec3, device=DEV)
        p = wp.array(np.ascontiguousarray(pts, np.float32), dtype=wp.vec3, device=DEV)
        s, sid = self._seeds
        wp.launch(_locate, n, [p, s, sid, self.pos, self.nb, tri, wt], device=DEV)
        return tri.numpy(), wt.numpy()


@functools.lru_cache(maxsize=8)
def get_mesh(f: int) -> Mesh:
    return Mesh(f)


@functools.lru_cache(maxsize=4)
def _fine_table(f):
    """格子 f から 2f への対応表。細かい点ごとに、もとになる粗い2点。"""
    g = 2 * f
    n = 10 * g * g + 2
    par = np.zeros((n, 2), np.int64)
    i, j = np.meshgrid(np.arange(1, g + 1), np.arange(g), indexing="ij")
    i, j = i.ravel(), j.ravel()
    oi, oj = i & 1, j & 1
    # 奇数・奇数は斜めの辺 (i+1,j)-(i,j+1) の中点
    ai = np.where((oi == 1) & (oj == 1), (i + 1) // 2, i // 2)
    aj = j // 2
    bi = np.where((oi == 1) & (oj == 0), (i + 1) // 2, i // 2)
    bj = np.where(oj == 1, (j + 1) // 2, j // 2)
    for d in range(10):
        s = slice(d * g * g, (d + 1) * g * g)
        par[s, 0] = vid(d, ai, aj, f)
        par[s, 1] = vid(d, bi, bj, f)
    par[n - 2], par[n - 1] = 10 * f * f, 10 * f * f + 1
    return par.astype(np.int32)


def upsample(a: np.ndarray, f: int, f2: int, nearest=False) -> np.ndarray:
    """格子 f の値を f2 (>f) へ補間する。nearest は番号など混ぜられない値用。"""
    while f < f2:
        par = _fine_table(f)
        a = a[par[:, 0]] if nearest else (0.5 * (a[par[:, 0]] + a[par[:, 1]])).astype(a.dtype)
        f *= 2
    return a


def downsample(a: np.ndarray, f: int, f2: int, mean=True) -> np.ndarray:
    """格子 f の値を f2 (<f) へ。mean のときは周りの点も合わせて平均する。"""
    while f > f2:
        h = f // 2
        n = 10 * h * h + 2
        i, j = np.meshgrid(np.arange(1, h + 1), np.arange(h), indexing="ij")
        ids = np.concatenate([d * f * f + ((2 * i - 1) * f + 2 * j).ravel() for d in range(10)]
                             + [[10 * f * f, 10 * f * f + 1]])
        assert len(ids) == n
        if mean:
            nb = get_mesh(f).nb_np[ids]
            here = nb >= 0  # 十二面体の頂点だけ、となりが5つ
            v = np.where(here.reshape(here.shape + (1,) * (a.ndim - 1)), a[nb], a[ids][:, None])
            a = ((a[ids] + 0.5 * v.sum(1)) / 4.0).astype(a.dtype)
        else:
            a = a[ids]
        f = h
    return a


def lonlat_points(w: int, h: int) -> np.ndarray:
    """正距円筒図の画素の中心を単位球の点にする。"""
    lon = (np.arange(w) + 0.5) / w * 2 * np.pi - np.pi
    lat = np.pi / 2 - (np.arange(h) + 0.5) / h * np.pi
    lon, lat = np.meshgrid(lon, lat)
    return np.stack([np.cos(lat) * np.cos(lon), np.cos(lat) * np.sin(lon), np.sin(lat)], -1).reshape(-1, 3)


class Raster:
    """格子の値を地図画像に写す変換。"""

    def __init__(self, mesh: Mesh, pts: np.ndarray, shape):
        self.shape = shape
        self.tri, self.wt = mesh.locate(pts)
        self.near = self.tri[np.arange(len(self.tri)), self.wt.argmax(1)]

    def linear(self, a):
        return (a[self.tri] * self.wt).sum(1).reshape(self.shape)

    def nearest(self, a):
        return np.take(a, self.near).reshape(self.shape)
