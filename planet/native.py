"""計算の一部を C++（native/）に差しかえる。Python をなくすまでの、確かめのための道具。

  use(["roads", "way"])   その部品だけを C++ で計算する（pytest では --native=roads,way）
差しかえた部品も、Python の配列と乱数の状態をそのまま使う。だから、ほかの部品は Python のままで動き、答えを比べられる。
C++ が読み書きする配列の表は native/src/state.h の FIELDS。ここでは、その表を C++ から受け取ってつなぐ。
"""
from __future__ import annotations

import ctypes as C
from operator import attrgetter
from pathlib import Path

import numpy as np

DLL = Path(__file__).parent.parent / "native" / "build" / "core.dll"
_lib = None


def lib():
    global _lib
    if _lib is None:
        if not DLL.exists():
            raise FileNotFoundError(f"{DLL} がありません。native\\build.bat でビルドしてください")
        L, p, i8, i4, f8 = C.CDLL(str(DLL)), C.c_void_p, C.c_int64, C.c_int, C.c_double
        for name, res, *args in (("new", p, i8, i8, i8, i8), ("free", None, p), ("fields", C.c_char_p, p), ("bind", None, p, i4, p), ("number", i4, p, C.c_char_p, f8),
                                 ("out", i8, p, C.c_char_p, C.POINTER(p)), ("clear", None, p), ("roads_year", None, p, p, i8), ("sea_links", None, p), ("way", i4, p, p, i4, i4, i4, i4, p),
                                 ("shortest", None, i8, i8, p, p, p, i8, p, p, p), ("components", i4, i8, i8, p, p, p)):
            f = getattr(L, "core_" + name)
            f.restype, f.argtypes = res, args
        _lib = L
    return _lib


class Core:
    """Nations（W）1つに対応する、C++ の状態。"""

    def __init__(self, W):
        self.W, self.L = W, lib()
        self.at = C.c_void_p(self.L.core_new(W.K, W.S, len(W.EI), len(W.SI)))
        rows = [r.split() for r in self.L.core_fields(self.at).decode().splitlines()]
        self.fields = {p: (i, np.dtype(t if t != "b1" else "?"), int(n), attrgetter(p)) for i, (p, t, n) in enumerate(rows)}
        self.held = {}
        self.bind()
        self.numbers("roads.gain", "roads.share")
        self.L.core_sea_links(self.at)

    def bind(self, *paths):
        """配列をつなぐ。Python の側で作り直されたものだけを、つなぎ直す。"""
        for p in paths or self.fields:
            i, t, n, get = self.fields[p]
            a = get(self.W)
            if a is self.held.get(p):
                continue
            if a.dtype != t or a.size != n or not a.flags.c_contiguous:
                raise TypeError(f"{p}: {a.dtype} {a.shape} は、state.h の {t} {n}個と違う")
            self.held[p] = a                                             # C++ が使うあいだ、消えないように持っておく
            self.L.core_bind(self.at, i, a.ctypes.data)

    def numbers(self, *paths):
        for p in paths:
            if not self.L.core_number(self.at, p.encode(), float(attrgetter(p)(self.W))):
                raise KeyError(p)

    def out(self, name, t, width):
        p = C.c_void_p()
        n = self.L.core_out(self.at, name.encode(), C.byref(p))
        if n < 0:
            raise KeyError(name)
        return np.frombuffer(C.string_at(p, n * 8), t).reshape(-1, width) if n else np.zeros((0, width), t)

    def __del__(self):
        if getattr(self, "at", None):
            self.L.core_free(self.at)


def core(W) -> Core:
    if not hasattr(W, "_core"):
        W._core = Core(W)
    return W._core


def _roads():
    from . import roads

    def year(self, y):
        W, c = self.W, core(self.W)
        c.bind()
        c.numbers("y")
        c.L.core_clear(c.at)
        c.L.core_roads_year(c.at, self.rng.bit_generator.ctypes.bit_generator, y)
        g = c.out("road_log", np.int64, 3)
        if len(g):
            self.log.append((y, g[:, 1].astype(np.int32), g[:, 2].astype(np.int8)))
        self.stat += [(int(r[0]), *r[1:].tolist()) for r in c.out("road_stat", float, 5)]
        for s, cell, km, n, why in c.out("road_open", float, 5).tolist():
            self.opened(int(s), int(cell), y, km, int(n), int(why))
        self.links()
    roads.Roads.year = year


def _way():
    from . import armies

    def way(self, h, goal, most=900):
        W, c = self.W, core(self.W)
        c.bind("own", "occ", "roads.q")
        c.numbers("y")
        out = np.empty(W.K, np.int32)
        side = W.wars.side[h.w]
        n = c.L.core_way(c.at, side.ctypes.data, h.side, h.c, goal, most, out.ctypes.data)
        return out[:n].tolist()
    armies.Armies.way = way


PARTS = dict(roads=_roads, way=_way)


def use(names):
    for n in names:
        PARTS[n]()
