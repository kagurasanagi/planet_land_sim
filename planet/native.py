"""計算の一部を C++（native/）に差しかえる。Python をなくすまでの、確かめのための道具。

  use(["roads", "way"])   その部品だけを C++ で計算する（pytest では --native=roads,way）
差しかえた部品も、Python の配列と乱数の状態をそのまま使う。だから、ほかの部品は Python のままで動き、答えを比べられる。
C++ の側の配列の表は native/src/fields.h。部品が増えたら、使う配列の名前を下に足す。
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
        for name, res, *args in (("new", p, i8, i8, i8, i8), ("free", None, p), ("bind", i4, p, C.c_char_p, C.c_char_p, i8, p), ("number", i4, p, C.c_char_p, f8),
                                 ("roads_year", None, p, p, p, i8), ("roads_out", i8, p, C.c_char_p, C.POINTER(p)), ("sea_links", None, p), ("way", i4, p, p, i4, i4, i4, i4, p),
                                 ("shortest", None, i8, i8, p, p, p, i8, p, p, p), ("components", i4, i8, i8, p, p, p)):
            f = getattr(L, "core_" + name)
            f.restype, f.argtypes = res, args
        _lib = L
    return _lib


# 差しかえた部品が使う配列
WAY = "nb pos rough SI SJ SD own occ roads.q roads.eid".split()
ROADS = WAY + """EI EJ cap alive made civ hold n atwar dist reach bur area eco.dmg eco.N eco.town eco.gold eco.out eco.paid eco.rev wars.trd rulers.eff
    roads.len roads.time roads.cost roads.level roads.keep roads.ease roads.of roads.made roads.hub roads.km""".split()


class Core:
    """Nations（W）1つに対応する、C++ の状態。"""

    def __init__(self, W):
        self.W, self.L = W, lib()
        self.at = C.c_void_p(self.L.core_new(W.K, W.S, len(W.EI), len(W.SI)))
        self.held = {}
        self.bind(WAY)
        self.numbers("roads.gain", "roads.share")
        self.L.core_sea_links(self.at)

    def bind(self, paths):
        """配列をつなぐ。Python の側で作り直されたものだけを、つなぎ直す。"""
        for p in paths:
            a = attrgetter(p)(self.W)
            if a is self.held.get(p):
                continue
            if not a.flags.c_contiguous or not self.L.core_bind(self.at, p.encode(), a.dtype.str[1:].encode(), a.size, a.ctypes.data):
                raise TypeError(f"{p}: {a.dtype} {a.shape} は、native/src/fields.h と違う")
            self.held[p] = a                                             # C++ が使うあいだ、消えないように持っておく

    def numbers(self, *paths):
        for p in paths:
            if not self.L.core_number(self.at, p.encode(), float(attrgetter(p)(self.W))):
                raise KeyError(p)

    def out(self, name, width):
        p = C.c_void_p()
        n = self.L.core_roads_out(self.at, name.encode(), C.byref(p))
        return np.frombuffer(C.string_at(p, n * 8), float).reshape(-1, width) if n else np.zeros((0, width))

    def __del__(self):
        if getattr(self, "at", None):
            self.L.core_free(self.at)


def core(W) -> Core:
    if not hasattr(W, "_core"):
        W._core = Core(W)
    return W._core


def _roads():
    from . import acts, roads, state

    def year(self, y):
        W, c = self.W, core(self.W)
        c.bind(ROADS)
        c.numbers("y")
        own, whole = state.rng(self.rng), state.rng(W.rng)
        c.L.core_roads_year(c.at, own.ctypes.data, whole.ctypes.data, y)
        state.load(self.rng, own)
        state.load(W.rng, whole)
        g = c.out("log", 2)
        if len(g):
            self.log.append((y, g[:, 0].astype(np.int32), g[:, 1].astype(np.int8)))
        self.stat += [(int(r[0]), *r[1:].tolist()) for r in c.out("stat", 5)]
        for m, s, cell, km, n, why in c.out("open", 6).tolist():
            W.agenda[int(m)].append((int(s), int(W.made[int(s)]), *acts.pack("road", (s, cell, km, n, why))))
        self.links()
    roads.Roads.year = year


def _way():
    from . import armies

    def way(self, h, goal, most=900):
        W, c = self.W, core(self.W)
        c.bind(WAY)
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
