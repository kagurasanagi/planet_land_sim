"""C++ の計算を確かめるための見本（入る前と出た後の値）を、Python の計算から取る。

  uv run python tools/golden.py                  # out/golden に全部作る。続けて native/build/core_test.exe で比べる
  uv run python tools/golden.py rng graph        # 一部だけ
  uv run python tools/golden.py roads.year wars.month                                  # 国の歴史の関数。「部品.関数」の名前を書く（国そのものの関数は nations.関数）
  uv run python tools/golden.py history --years 300 --every 50                         # 始めから300年を通しで計算し、50年ごとの状態を比べる
  uv run python tools/golden.py roads.year way --world out/ソラネ --seed 5 --years 1500  # 計算ずみの世界の上で取る（遅い）

国の歴史の関数の見本は、入る前の状態の全部（planet/state.py の pack）と引数、出た後に変わった項目、戻り値。どの関数でも取れる。
C++ の側は native/test/test_nations.cpp のように Part を1行書くと、core_test 部品.関数 で比べられる。ファイルの中身は、名前、型、形、値の並び。
"""
from __future__ import annotations

import argparse
import contextlib
import inspect
import struct
import sys
import time
from pathlib import Path

import numpy as np

ROOT = Path(__file__).parent.parent
sys.path[:0] = [str(ROOT), str(ROOT / "tests")]
from planet import state as pack_state  # noqa: E402
from planet.armies import Host  # noqa: E402
from planet.state import TABLES, lengths, pack, rng as state, unpack  # noqa: E402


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


def near(out, **_):
    """近い点の組（scipy の cKDTree）。球の上のばらばらな点、岸のように並んだ点、同じ座標の多い格子。"""
    from scipy.spatial import cKDTree
    g, d = np.random.default_rng(9), {}
    for i in range(60):
        n = int(g.integers(1, 2500))
        p = g.normal(size=(n, 3))
        if i % 3 == 1:
            a = np.sort(g.uniform(0, 6, n))
            p = np.stack([np.cos(a), np.sin(a), 0.3 * np.sin(5 * a) + g.normal(0, 0.01, n)], 1)
        p /= np.linalg.norm(p, axis=1)[:, None]
        if i % 3 == 2:
            p = np.round(p * 12) / 12
        d |= {f"pos{i}": p, f"pair{i}": cKDTree(p).query_pairs(800 / 6371, output_type="ndarray").astype(np.int32)}
    save(out / "near_0.gold", **d)


def num(out, **_):
    """numpy の計算と、Python の set の並び。番号は native/test/test_parts.cpp の test_num とそろえる。"""
    from planet.exact import dot3, waves
    g, d = np.random.default_rng(5), {}
    for t in (np.float32, np.float64):
        k, x = t.__name__[5:], g.normal(0, 3, 4001).astype(t)
        a = np.abs(x)
        d |= {f"x{k}": x, f"exp{k}": np.exp(x), f"log{k}": np.log(a), f"sqrt{k}": np.sqrt(a), f"tanh{k}": np.tanh(x), f"sin{k}": np.sin(x), f"cos{k}": np.cos(x), f"acos{k}": np.arccos(np.clip(x, -1, 1))}
        d |= {f"pow{k}_{i}": a ** p for i, p in enumerate((0.5, 2, 0.6, 0.7, 1.5, 1.6))}
        d[f"some{k}"] = np.array([f(x[:n]) for n in (1, 2, 3, 7, 8, 9, 40, 127, 128, 129, 1000, 4001) for f in (np.sum, np.mean, np.median)])
        d[f"sort{k}"] = np.argsort(np.round(x), kind="stable")
    d["rint"] = np.round(np.arange(-20, 20) / 4)
    for n in (4, 5, 6, 7, 2810):
        d[f"B{n}"], d[f"v{n}"] = g.normal(size=(n, 24)), g.normal(size=24).astype(np.float32)
        d[f"waves{n}"] = waves(d[f"B{n}"], d[f"v{n}"])
    p = g.normal(size=(200, 3))
    d["pos"] = p / np.linalg.norm(p, axis=1)[:, None]
    d["dot"] = dot3(d["pos"][:, None], d["pos"]).ravel()
    sets = [g.integers(0, hi, n).tolist() for n in (1, 3, 5, 9, 20, 60, 300, 3000) for hi in (8, 40, 768, 100000) for _ in range(6)]
    d["set_in"], d["set_out"] = (np.array([x for v in q for x in (len(v), *v)]) for q in (sets, [list(set(v)) for v in sets]))
    save(out / "num_0.gold", **d)


# ---- 国の歴史 -----------------------------------------------------------------
SEATS = 256                                                                  # 小さな世界での、国の席の数。見本を小さくするため（同時にある国は多くて20あまり）
WAY = "nb pos rough SI SJ SD EI own occ alive y roads.q roads.eid roads.gain".split()


class Say:
    """引数や戻り値を、数の並びと文の並びにしたもの。一覧は長さを先に書き、None は NaN。"""
    def __init__(self, *v):
        self.num, self.text = [], []
        for x in v:
            self.put(x)

    def put(self, v):
        if v is None:
            self.num.append(float("nan"))
        elif isinstance(v, str):
            self.text.append(v)
        elif isinstance(v, np.ndarray) and v.ndim == 0 or np.isscalar(v):
            self.num.append(float(v))
        elif isinstance(v, Host):                                            # 軍は、番号1つの一覧
            self.put([v.id])
        elif isinstance(v, dict):
            self.num.append(float(len(v)))
            for k, x in v.items():
                self.put(k)
                self.put(x)
        else:
            v = list(v)
            self.num.append(float(len(v)))
            for x in v:
                self.put(x)

    def arrays(self, name):
        return {name: np.array(self.num, float), name + ".t": np.frombuffer("".join(t + "\0" for t in self.text).encode(), np.uint8)}


def returned(v):
    return Say() if v is None else Say(*v) if isinstance(v, tuple) and isinstance(v[0], str) else Say(v)


def changed(old, new):
    """変わった項目。行の一覧や辞書は、いくつかの配列に分かれているので、1つでも変われば全部を入れる。"""
    table = lambda k: next((t for t in TABLES if k.startswith(t + ".")), k)
    k = {k for k, v in new.items() if k not in old or old[k].dtype != v.dtype or old[k].shape != v.shape or old[k].tobytes() != v.tobytes()}
    whole = {table(x) for x in k}
    return {x: v for x, v in new.items() if table(x) in whole} | {x: np.zeros(0) for x in old.keys() - new.keys()}


class Watch:
    """「部品.関数」を、見本を取るものに差しかえる。back で元に戻す。"""

    def __init__(self, W, names, save_as, due):
        self.W, self.undo, self.busy, self.clock = W, [], False, {n: [0.0, 0, 0] for n in names}      # clock: 時間、呼ばれた回数、取った見本の数
        for n in names:
            part, _, f = n.rpartition(".")
            of = type(W if part == "nations" else getattr(W, dict(economy="eco").get(part, part)))
            self.undo.append((of, f, getattr(of, f)))
            setattr(of, f, self.wrap(n, getattr(of, f), save_as, due))

    def args(self, real, me, a, kw):
        b = inspect.signature(real).bind(me, *a, **kw)
        b.apply_defaults()
        return Say(*(x for k, v in list(b.arguments.items())[1:] for x in (v if b.signature.parameters[k].kind == inspect.Parameter.VAR_POSITIONAL else [v])))

    def wrap(self, name, real, save_as, due):
        W, clock = self.W, self.clock[name]

        def call(me, *a, **kw):
            if self.busy:                                                    # 見本を取っている関数の中から呼ばれた
                return real(me, *a, **kw)
            if not due(name):
                t = time.perf_counter()
                r = real(me, *a, **kw)
                clock[0] += time.perf_counter() - t
                clock[1] += 1
                return r
            since = lengths(W)
            self.busy = True
            try:
                old, said = pack(W, since), self.args(real, me, a, kw)
                r = real(me, *a, **kw)
                out = changed(old, pack(W, since))
            finally:
                self.busy = False
            save(save_as(name, clock[2]), **said.arrays("args"), **returned(r).arrays("ret"), **{"in/" + k: v for k, v in old.items()}, **{"out/" + k: v for k, v in out.items()})
            clock[2] += 1
            return r
        return call

    def back(self):
        for of, f, real in reversed(self.undo):
            setattr(of, f, real)
        for n, (t, k, m) in self.clock.items():
            print(f"  {n}: 見本 {m}、Python の時間は平均 {t / max(k, 1) * 1e3:.3f} ミリ秒（{k}回）")


def nations(out, parts, world="", seed=3, years=600, every=50, most=24, first=0, start=None):
    """歴史を計算しながら、関数の見本を取る。every 年ごとに2つの年で、1つの関数につき1年に2回まで。めったに呼ばれない関数（数年に1度より少ないもの）は、呼ばれるたびに、most 回まで取る。first 年より前は取らない。start: 途中の状態（pack を np.savez で保存したもの）。その次の年から、years 年まで続ける。"""
    from planet.armies import Armies
    from planet.nations import Nations
    given, init = {}, Nations.__init__

    def keep(self, L, farm, E, X, tree, seed, res=None, start=5000, risk=None, **kw):
        """Nations に渡したものを、C++ の begin（native/src/begin.cpp）の入力の形でも残す。"""
        from planet.season import guess
        T, P = L.season if getattr(L, "season", None) is not None else guess(L.m.pos_np)
        given.update({k: getattr(L, k) for k in "land crop biome walk relief elev wet sea_near q dens area landf".split()}, nb=L.m.nb_np, pos=L.m.pos_np, aet=L.bio[6], heat=L.bio[0], T=T, P=P,
                     farm=farm, E=E, X=X, par=tree[0], age=tree[1], tongue=tree[2], seed=[seed], start=[start], seats=[self.S], **({} if res is None else {"res": res}), **({} if risk is None else {"risk": risk[0], "shake": risk[1]}))
        init(self, L, farm, E, X, tree, seed, res, start, risk, **kw)
    Nations.__init__ = keep
    if world:
        sys.path.insert(0, str(ROOT / "tools"))
        from nations import load, prepare
        L, d = load(prepare(Path(world)))
        W = Nations(L, d["farm"], d["E"], d["X"], d["tree"], seed, d["res"], risk=d.get("risk"))
        pack_state.CHECK = False
    else:
        import test_people as T
        real, seats = T.toy, Nations.S

        def uneven(*a):
            """土地の険しさをばらつかせる。平らで対称な世界だと、同じ長さの道が2本できて、どちらを選ぶかが計算の順番で変わる。"""
            L, g = real(*a)
            L.walk = 1 + 3 * np.random.default_rng(seed).random(L.m.n)
            return L, g
        T.toy, Nations.S = uneven, SEATS
        g = np.random.default_rng(seed)
        n = uneven(32, seed)[0].m.n
        W, _ = T.world(seed, risk=(np.where(g.random(n) < 0.1, 0.02, 0.0), g.integers(1, 5, n).astype(np.int8)))
        T.toy, Nations.S = real, seats
        W.S = SEATS
    Nations.__init__ = init
    tag = (Path(world).name if world else "toy") + f"{seed}"
    if "begin" in parts:
        save(out / f"begin_{tag}.gold", **{"in/" + k: v for k, v in given.items()}, **{"out/" + k: v for k, v in pack(W).items()})
    whole = {}
    if start:
        with np.load(start) as z:
            unpack(W, dict(z))
        first = max(first, W.y + 1)
    way, asks, count = Armies.way, [], {}

    def due(name):
        if W.y < first:
            return False
        calls, got = watch.clock[name][1:]
        if W.y % every not in (1, every // 2):
            return calls + got < (W.y - first) / 4 and got < most
        count[name, W.y] = count.get((name, W.y), 0) + 1
        return count[name, W.y] <= 2

    def put_way():
        """同じ地図の上で探した道を、1つの見本にまとめる。"""
        for n, a in enumerate(asks):
            save(out / f"way_{tag}_{W.y:04d}_{n}.gold", **a["in"], gate=np.stack(a["gate"]), ask=np.array([[i, *x] for i, x in enumerate(a["ask"])], np.int64), path=np.array(a["path"], np.int32))
        asks.clear()

    def get_way(self, h, goal, back=False, most=900):
        p = way(self, h, goal, back, most)
        if W.y % every in (every - 1, every // 2):
            now = (W.own.tobytes(), W.occ.tobytes())
            if not asks or asks[-1]["now"] != now:                           # 占領などで地図が変わるたびに、組を分ける
                if len(asks) >= 5:
                    return p
                d = pack(W, lengths(W))
                asks.append({"now": now, "gate": [], "ask": [], "path": [], "in": {"in/" + k: d[k] for k in WAY}})
            a = asks[-1]
            a["gate"].append(self.gate(h, back))
            a["ask"].append((0, h.c, goal, len(p)))
            a["path"] += p
        return p

    watch = Watch(W, [n for n in parts if "." in n], lambda n, k: out / f"{n}@{tag}_{W.y:04d}_{k:03d}.gold", due)
    if "way" in parts:
        Armies.way = get_way
    try:
        for y in range(W.y + 1 if start else 0, years + 1):
            W.step(y)
            put_way()
            if "history" in parts and (y and y % every == 0 or y == years):
                whole |= {f"out/{y:04d}/{k}": v for k, v in pack(W).items()}
            if "state" in parts and y in ((years,) if start else (years // 10, years // 2, years)):
                save(out / f"state_{tag}_{y:04d}.gold", **{"in/" + k: v for k, v in pack(W).items()})
        if "nations.finish" in parts:
            W.finish(W.y)
        if whole:
            save(out / f"history_{tag}.gold", **{"in/" + k: v for k, v in given.items()}, **whole)
    finally:
        Armies.way = way
        print(f"{tag}: マス {W.K}、{years}年")
        watch.back()


# ---- GPU ---------------------------------------------------------------------
GPU = ("k_move", "k_bucket", "k_own", "k_overlap", "k_remove", "k_trap")


@contextlib.contextmanager
def record(out, tag, kernels, ready=lambda: True):
    """この中で呼ばれた Warp のカーネルの、入る前と出た後の配列と、かかった時間を、それぞれ1回だけ out/gpu_{tag}_{カーネル}.gold に書く。
    比べるのは core_test gpu。ほかの計算の見本も、with record(...): で包めば取れる"""
    import warp as wp
    real, seen = wp.launch, {}

    def flat(a, v):
        """引数を、配列と数に分ける。構造体の中の配列は「構造体の名前_中の名前」。"""
        if isinstance(v, wp.array):
            return {a.label: v}, []
        if hasattr(v, "_cls"):
            d = {k: getattr(v, k) for k in v._cls.vars}
            return {f"{a.label}_{k}": x for k, x in d.items() if isinstance(x, wp.array)}, [float(x) for x in d.values() if not isinstance(x, wp.array)]
        return {}, np.asarray(v, float).ravel().tolist()

    def launch(k, dim, inputs=(), outputs=(), **kw):
        name = k.func.__name__
        if name not in kernels or name in seen or not ready():
            return real(k, dim, inputs, outputs, **kw)
        arrays, nums = {}, []
        for var, v in zip(k.adj.args, [*inputs, *outputs]):
            x, y = flat(var, v)
            arrays.update(x)
            nums += y
        num = lambda a: a.numpy().copy()
        before = {n: num(a) for n, a in arrays.items()}
        real(k, dim, inputs, outputs, **kw)
        after = {n: num(a) for n, a in arrays.items()}
        wp.synchronize()
        ms = 1e9                                                         # core_test と同じ測り方
        for _ in range(8):
            t = time.perf_counter()
            for _ in range(30):
                real(k, dim, inputs, outputs, **kw)
            wp.synchronize()
            ms = min(ms, (time.perf_counter() - t) / 30 * 1e3)
        for n, a in arrays.items():
            a.assign(after[n])
        seen[name] = dim
        b = lambda s: np.frombuffer("\n".join(s).encode(), np.uint8)
        save(out / f"gpu_{tag}_{name}.gold", kernel=b([name]), names=b(arrays), nums=np.array(nums), n=np.array([int(np.prod(dim))]), ms=np.array([ms]), **{"in/" + n: v for n, v in before.items()}, **{"out/" + n: v for n, v in after.items()})
    wp.launch = launch
    try:
        yield seen
    finally:
        wp.launch = real
        print(f"GPU {tag}: {seen}", flush=True)


def gpu(out, f=64, steps=12, kernels=GPU, **_):
    """プレートの計算を動かし、最後の2ステップで、選んだカーネルの見本を取る。"""
    from planet.pipeline import make_tectonics
    T = make_tectonics(f, 2, float(steps), run_in=0)
    with record(out, f"{f:03d}", kernels, lambda: T.step_no >= steps - 2):
        for _ in range(steps):
            T.step()


def mesh(out, fs=(8, 64), **_):
    """格子の番号、座標、面積と、点を囲む三角形、細かい格子や粗い格子への写し。"""
    from planet.mesh import downsample, get_mesh, upsample
    rng = np.random.default_rng(0)
    for f in fs:
        m = get_mesh(f)
        pts = rng.normal(size=(200000, 3))
        pts = (pts / np.linalg.norm(pts, axis=1, keepdims=True)).astype(np.float32)
        tri, wt = m.locate(pts)
        a = np.sin(m.pos_np @ [3.0, 5.0, -2.0]).astype(np.float32)
        val = rng.normal(size=m.n).astype(np.float32)
        out.mkdir(parents=True, exist_ok=True)
        np.savez(out / f"mesh_{f:03d}.npz", f=f, pos=m.pos_np, nb=m.nb_np, area=m.area_np, wid=m.wid.numpy(), lat=m.lat, lon=m.lon, pts=pts, linear=(a[tri] * wt).sum(1), val=val, up=upsample(val, f, 2 * f), upn=upsample(val, f, 2 * f, nearest=True), down=downsample(val, f, f // 4))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("parts", nargs="*", default=[])
    p.add_argument("--out", type=Path, default=ROOT / "out" / "golden")
    p.add_argument("--world", default="")
    p.add_argument("--seed", type=int, default=3)
    p.add_argument("--years", type=int, default=600)
    p.add_argument("--every", type=int, default=50)
    p.add_argument("--most", type=int, default=24, help="めったに呼ばれない関数の、見本の数の上限")
    p.add_argument("--first", type=int, default=0, help="この年より前は、見本を取らない")
    p.add_argument("--from", dest="start", help="途中の状態のファイル（.npz）。その次の年から計算する")
    p.add_argument("--f", type=int, default=64, help="GPU の見本の、格子の細かさ")
    a = p.parse_args()
    parts = a.parts or ["rng", "graph", "near", "num", "begin", "state", "roads.year", "way", "mesh", "gpu"]
    for k, f in dict(rng=rng, graph=graph, near=near, num=num, mesh=mesh).items():
        if k in parts:
            f(a.out)
    if "gpu" in parts:
        gpu(a.out, a.f)
    if {"begin", "history", "state", "way"} & set(parts) or any("." in k for k in parts):
        nations(a.out, parts, a.world, a.seed, a.years, a.every, a.most, a.first, a.start)


if __name__ == "__main__":
    main()
