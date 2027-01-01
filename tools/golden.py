"""C++ の計算を確かめるための見本（入る前と出た後の値）を、Python の計算から取る。

  uv run python tools/golden.py                  # out/golden に全部作る。続けて native/build/core_test.exe で比べる
  uv run python tools/golden.py rng graph        # 一部だけ
  uv run python tools/golden.py roads way --world out/ソラネ --seed 5 --years 1500     # 計算ずみの世界の上で取る（遅い）

見本は native/test/gold.cpp が読む。中身は、名前、型、形、値の並び。
"""
from __future__ import annotations

import argparse
import struct
import sys
import time
from operator import attrgetter
from pathlib import Path

import numpy as np

ROOT = Path(__file__).parent.parent
sys.path[:0] = [str(ROOT), str(ROOT / "tests")]


def save(p: Path, **arrays):
    s = lambda t: struct.pack("<q", len(t.encode())) + t.encode()
    b = [s("GOLD1"), struct.pack("<q", len(arrays))]
    for k, a in arrays.items():
        a = np.asarray(a)
        a = np.ascontiguousarray(a).reshape(a.shape)
        raw = a.tobytes()
        b += [s(k), s(a.dtype.str[1:]), struct.pack(f"<q{a.ndim}q", a.ndim, *a.shape), struct.pack("<q", len(raw)), raw]
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_bytes(b"".join(b))


def state(g):
    """乱数の状態。Rng::save と同じ並び。"""
    s, m = g.bit_generator.state, (1 << 64) - 1
    v, i = s["state"]["state"], s["state"]["inc"]
    return np.array([v >> 64, v & m, i >> 64, i & m, s["has_uint32"], s["uinteger"]], np.uint64)


# ---- 部品 ------------------------------------------------------------------
def rng(out, **_):
    """いろいろな引き方を、でたらめな順に混ぜて引く。番号は native/test/test_parts.cpp の draw とそろえる。"""
    for k, seed in enumerate([[0], [7], [3, 15], [2**32 + 5, 21, 4], [1, 2, 3, 4, 5, 6], [123456789012]]):
        g, t = np.random.default_rng(seed), np.random.default_rng(1000 + k)
        ops, pool, ans = [], [], []
        for turn in range(3000):
            o, n = int(t.integers(16)), int(t.integers(1, 9))
            a = b = 0.0
            p = np.zeros(0)
            if o in (10, 12, 15):
                p = t.random(int(t.integers(9, 40))) ** 3 + 1e-6
                p /= p.sum()
            if o == 0: r = g.random(n)
            elif o == 1:
                a = float(t.integers(-50, 50))
                b = a + float(t.choice([1, 2, 6, 12, 1000, 2**32, 2**32 + 1, 2**40]))
                r = g.integers(int(a), int(b), n) if turn % 2 else [g.integers(int(a), int(b)) for _ in range(n)]
            elif o == 2: a, b = t.normal(), t.random() + .1; r = g.normal(a, b, n)
            elif o == 3: a = t.normal(); b = a + t.random() * 9; r = g.uniform(a, b, n)
            elif o == 4: a = float(t.choice([0, .3, 3, 9.9, 10, 40, 900])); r = g.poisson(a, n)
            elif o == 5: a, b = float(t.choice([.05, .3, 1, 2, 7.5])), t.random() + .1; r = g.gamma(a, b, n)
            elif o == 6: a, b = t.normal(), t.random(); r = g.lognormal(a, b, n)
            elif o == 7: a, b = float(t.choice([0, 1, 12, 200, 1280])), float(t.choice([5e-5, 6e-4, .1, .5, .97])); r = g.binomial(int(a), b, n)
            elif o == 8: a = t.random() * 30; r = g.exponential(a, n)
            elif o == 9: a = float(t.choice([.9, .5, .25, .01])); r = g.geometric(a, n)
            elif o == 10: r = g.choice(len(p), n, p=p)
            elif o == 11:
                a = float(t.choice([8, 30, 500, 10001, 20000])) if turn % 50 == 0 else float(t.integers(8, 60))
                n = int(a) // 9 if turn % 50 == 0 else n
                r = g.choice(int(a), n, replace=False)
            elif o == 12: r = g.choice(len(p), n, replace=False, p=p)
            elif o == 13: r = g.permutation(n)
            elif o == 14: p = t.random(n) * 3 + .1; r = g.dirichlet(p)
            else: r = [g.choice(len(p), p=p)]
            ops.append([o, a, b, n, len(pool), len(p), len(ans), len(r)])
            pool += p.tolist()
            ans += np.asarray(r, float).tolist()
        save(out / f"rng_{k}.gold", seed=np.array(seed, np.uint64), op=np.array(ops, float), pool=np.array(pool + [0.0]), out=np.array(ans), state=state(g))


def graph(out, **_):
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components, dijkstra
    for k, (n, m) in enumerate([(30, 40), (2000, 5000), (20000, 60000)]):
        g = np.random.default_rng(k)
        e = np.unique(np.sort(g.integers(0, n, (m, 2)), 1), axis=0)
        e = e[e[:, 0] < e[:, 1]].astype(np.int32)
        w = g.uniform(1, 200, len(e))
        s = g.choice(n, 1 + n // 300, replace=False)
        M = coo_matrix((w, (e[:, 0], e[:, 1])), shape=(n, n)).tocsr()
        d, up, _ = dijkstra(M, directed=False, indices=s, min_only=True, return_predecessors=True)
        c, label = connected_components(M, directed=False)
        save(out / f"graph_{k}.gold", a=e[:, 0], b=e[:, 1], w=w, **{"from": s.astype(np.int64)}, d=d, up=np.where(up < 0, -1, up).astype(np.int32), parts=np.array([c]), label=label.astype(np.int32))


# ---- 国の歴史 -----------------------------------------------------------------
def snap(W, head):
    from planet.native import core
    return {head + p: get(W).copy() for p, (_, _, _, get) in core(W).fields.items()}


def sizes(W):
    return np.array([W.K, W.S, len(W.EI), len(W.SI)])


def nations(out, parts, world="", seed=3, years=600, every=50):
    """歴史を計算しながら、街道の1年と、軍の道探しの見本を取る。"""
    from planet.armies import Armies
    from planet.roads import Roads
    if world:
        sys.path.insert(0, str(ROOT / "tools"))
        from nations import load, prepare
        from planet.nations import Nations
        L, d = load(prepare(Path(world)))
        W = Nations(L, d["farm"], d["E"], d["X"], d["tree"], seed, d["res"])
    else:
        import test_people as T
        real = T.toy

        def uneven(*a):
            """土地の険しさをばらつかせる。平らで対称な世界だと、同じ長さの道が2本できて、どちらを選ぶかが計算の順番で変わる。"""
            L, g = real(*a)
            L.walk = 1 + 3 * np.random.default_rng(seed).random(L.m.n)
            return L, g
        T.toy = uneven
        W, _ = T.world(seed)
        T.toy = real
    tag, K = (Path(world).name if world else "toy") + f"{seed}", W.K
    nums = lambda: {"num/y": np.array([float(W.y)]), "num/roads.gain": np.array([W.roads.gain]), "num/roads.share": np.array([W.roads.share]), "sizes": sizes(W)}
    job = lambda R: np.array([[s, *w] for s, w in sorted(R.work.items())], float).reshape(-1, 5)
    year, way = Roads.year, Armies.way
    asks, clock = [], dict(roads=0.0, way=0.0, ways=0)

    def put_way():
        """同じ地図の上で探した道を、1つの見本にまとめる。"""
        for n, a in enumerate(asks):
            save(out / f"way_{tag}_{W.y:04d}_{n}.gold", **a["in"], side=np.stack(a["side"]), ask=np.array([[i, *x] for i, x in enumerate(a["ask"])], np.int64), path=np.array(a["path"], np.int32))
        asks.clear()

    def get_way(self, h, goal, most=900):
        t = time.perf_counter()
        p = way(self, h, goal, most)
        clock["way"] += time.perf_counter() - t
        clock["ways"] += 1
        if W.y % every in (every - 1, every // 2):
            now = (W.own.tobytes(), W.occ.tobytes())
            if not asks or asks[-1]["now"] != now:                       # 占領などで地図が変わるたびに、組を分ける
                if len(asks) >= 5:
                    return p
                asks.append(dict(now=now, side=[], ask=[], path=[], **{"in": {**{k: v for k, v in snap(W, "in/").items() if k[3:] in ("nb", "pos", "rough", "SI", "SJ", "SD", "own", "occ", "roads.q", "roads.eid")}, **nums()}}))
            a = asks[-1]
            a["side"].append(W.wars.side[h.w].copy())
            a["ask"].append((h.side, h.c, goal, len(p)))
            a["path"] += p
        return p

    def get_year(self, y):
        take = y % every in (0, 3, every // 2)
        if take:
            d = {**snap(W, "in/"), **nums(), "in/rng": state(self.rng), "in/work": job(self)}
            old = {p: d["in/" + p] for p in (x[3:] for x in d if x.startswith("in/") and x[3:] not in ("rng", "work"))}
            n, m, opened = len(self.log), len(self.stat), []
            real = self.opened
            self.opened = lambda s, c, y, km, n, why: (opened.append([s, c, km, n, why]), real(s, c, y, km, n, why))
        t = time.perf_counter()
        year(self, y)
        clock["roads"] += time.perf_counter() - t
        if take:
            del self.opened
            new = {k: v for k, v in snap(W, "out/").items()}
            log = [np.stack([np.full(len(e), t), e, v], 1) for t, e, v in self.log[n:]]
            save(out / f"roads_{tag}_{y:04d}.gold", **d, **{k: v for k, v in new.items() if k[4:].startswith("roads.") or not np.array_equal(v, old[k[4:]])}, **{"out/rng": state(self.rng), "out/work": job(self)},
                 **{"out/log": np.concatenate([np.zeros((0, 3), np.int64), *log]), "out/stat": np.array(self.stat[m:], float).reshape(-1, 5), "out/open": np.array(opened, float).reshape(-1, 5)})

    if "roads" in parts:
        Roads.year = get_year
    if "way" in parts:
        Armies.way = get_way
    try:
        for y in range(years + 1):
            W.step(y)
            put_way()
    finally:
        Roads.year, Armies.way = year, way
    print(f"{tag}: マス {K}、{years}年。Python の時間: 街道 {clock['roads'] / (years + 1) * 1e3:.2f} ミリ秒/年、道探し {clock['way'] / max(clock['ways'], 1) * 1e3:.3f} ミリ秒/回（{clock['ways']}回）")


# ---- GPU ---------------------------------------------------------------------
GPU = ("k_move", "k_bucket", "k_own", "k_overlap", "k_remove", "k_trap")


def gpu(out, f=64, steps=12, kernels=GPU, **_):
    """プレートの計算を動かし、最後の2ステップで、選んだカーネルの入る前と出た後の配列と、Warp での時間を取る。"""
    import warp as wp
    from planet.pipeline import make_tectonics
    T = make_tectonics(f, 2, float(steps), run_in=0)
    real, seen = wp.launch, {}

    def flat(a, v):
        """引数を、配列と数に分ける。構造体の中の配列は「構造体の名前_中の名前」。"""
        if isinstance(v, wp.array):
            return {a.label: v}, []
        if hasattr(v, "_cls"):
            return {f"{a.label}_{k}": getattr(v, k) for k in v._cls.vars}, []
        return {}, np.asarray(v, float).ravel().tolist()

    def launch(k, dim, inputs=(), *a, **kw):
        name = k.func.__name__
        if T.step_no < steps - 2 or name not in kernels or name in seen:
            return real(k, dim, inputs, *a, **kw)
        arrays, nums = {}, []
        for var, v in zip(k.adj.args, inputs):
            x, y = flat(var, v)
            arrays.update(x)
            nums += y
        num = lambda a: a.numpy().copy()
        before = {n: num(a) for n, a in arrays.items()}
        real(k, dim, inputs, *a, **kw)
        after = {n: num(a) for n, a in arrays.items()}
        wp.synchronize()
        ms = 1e9                                                         # core_test と同じ測り方
        for _ in range(8):
            t = time.perf_counter()
            for _ in range(30):
                real(k, dim, inputs, *a, **kw)
            wp.synchronize()
            ms = min(ms, (time.perf_counter() - t) / 30 * 1e3)
        for n, a in arrays.items():
            a.assign(after[n])
        seen[name] = dim
        b = lambda s: np.frombuffer("\n".join(s).encode(), np.uint8)
        save(out / f"gpu_{f:03d}_{name}.gold", kernel=b([name]), names=b(arrays), nums=np.array(nums), n=np.array([dim]), ms=np.array([ms]), **{"in/" + n: v for n, v in before.items()}, **{"out/" + n: v for n, v in after.items()})
    wp.launch = launch
    try:
        for _ in range(steps):
            T.step()
    finally:
        wp.launch = real
    print(f"GPU f={f}: {seen}")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("parts", nargs="*", default=[])
    p.add_argument("--out", type=Path, default=ROOT / "out" / "golden")
    p.add_argument("--world", default="")
    p.add_argument("--seed", type=int, default=3)
    p.add_argument("--years", type=int, default=600)
    p.add_argument("--every", type=int, default=50)
    p.add_argument("--f", type=int, default=64, help="GPU の見本の、格子の細かさ")
    a = p.parse_args()
    parts = a.parts or ["rng", "graph", "roads", "way", "gpu"]
    for k, f in dict(rng=rng, graph=graph).items():
        if k in parts:
            f(a.out)
    if "gpu" in parts:
        gpu(a.out, a.f)
    if {"roads", "way"} & set(parts):
        nations(a.out, parts, a.world, a.seed, a.years, a.every)


if __name__ == "__main__":
    main()
