"""つながった領域に番号を付ける（GPU）。隣で同じ値のマスを1つの領域とみなす。"""
from __future__ import annotations

import warp as wp

from .mesh import DEV, Mesh

wp.set_module_options({"enable_backward": False})


@wp.kernel
def k_init(lab: wp.array(dtype=wp.int32)):
    c = wp.tid()
    lab[c] = c


@wp.kernel
def k_hook(v: wp.array(dtype=wp.int32), nb: wp.array2d(dtype=wp.int32), lab: wp.array(dtype=wp.int32),
           new: wp.array(dtype=wp.int32), more: wp.array(dtype=wp.int32)):
    c = wp.tid()
    m = int(lab[c])
    for k in range(6):
        q = nb[c, k]
        if q >= 0 and v[q] == v[c]:
            m = wp.min(m, lab[q])
    if m < lab[c]:
        wp.atomic_min(new, lab[c], m)
        wp.atomic_min(new, c, m)
        more[0] = 1


@wp.kernel
def k_jump(a: wp.array(dtype=wp.int32), b: wp.array(dtype=wp.int32)):
    c = wp.tid()
    b[c] = a[a[c]]


@wp.kernel
def k_count(lab: wp.array(dtype=wp.int32), n: wp.array(dtype=wp.int32)):
    wp.atomic_add(n, lab[wp.tid()], 1)


@wp.kernel
def k_big(lab: wp.array(dtype=wp.int32), n: wp.array(dtype=wp.int32), small: wp.int32,
          v: wp.array(dtype=wp.int32)):
    c = wp.tid()
    if n[lab[c]] < small:
        v[c] = 0


def label(m: Mesh, v: wp.array, tmp=None):
    """各マスに、その領域で一番小さいマスの番号を付ける。"""
    a, b = tmp or (m.zeros(wp.int32), m.zeros(wp.int32))
    more = wp.zeros(1, dtype=wp.int32, device=DEV)
    wp.launch(k_init, m.n, [a], device=DEV)
    while True:
        more.zero_()
        wp.copy(b, a)
        wp.launch(k_hook, m.n, [v, m.nb, a, b, more], device=DEV)
        if more.numpy()[0] == 0:
            return a
        for _ in range(4):
            wp.launch(k_jump, m.n, [b, a], device=DEV)
            a, b = b, a
        a, b = b, a


def drop_small(m: Mesh, v: wp.array, cells: int):
    """値1の領域のうち、cells より小さいものを0にする。"""
    lab = label(m, v)
    n = m.zeros(wp.int32)
    wp.launch(k_count, m.n, [lab, n], device=DEV)
    wp.launch(k_big, m.n, [lab, n, cells, v], device=DEV)
