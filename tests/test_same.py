"""設定が同じなら、同じ惑星になるか。"""
import ast
from pathlib import Path

import numpy as np

from planet.pipeline import make_tectonics
from planet.tectonics import FIELDS

SAFE = {"k_tag"}                                               # 印を付けるだけで、どの順番でも同じ結果になる


def names(e):
    return {n.id for n in ast.walk(e) if isinstance(n, ast.Name)}


def racy(fn: ast.FunctionDef):
    """GPUのカーネルで、同じ配列の「自分の番地へ書く」と「ほかの番地を読む」が同居している配列。"""
    tid = {n.id for a in ast.walk(fn) if isinstance(a, ast.Assign) and isinstance(a.value, ast.Call) and ast.unparse(a.value.func) == "wp.tid" for t in a.targets for n in ast.walk(t) if isinstance(n, ast.Name)}
    wrote, read = {}, {}
    for n in ast.walk(fn):
        if isinstance(n, ast.Subscript) and isinstance(n.value, (ast.Name, ast.Attribute)):
            (wrote if isinstance(n.ctx, ast.Store) else read).setdefault(ast.unparse(n.value), []).append(n.slice)
    return [k for k, w in wrote.items() if any(names(s) & tid for s in w) and any(ast.unparse(s) not in {ast.unparse(x) for x in w} for s in read.get(k, []))]


def test_no_kernel_reads_neighbours_it_overwrites():
    """隣のマスを読みながら同じ配列に書くと、GPUの計算の順番で結果が変わる。"""
    bad = []
    for f in Path("planet").glob("*.py"):
        for fn in ast.walk(ast.parse(f.read_text(encoding="utf8"))):
            if isinstance(fn, ast.FunctionDef) and any("kernel" in ast.unparse(d) for d in fn.decorator_list) and fn.name not in SAFE:
                bad += [f"{f.name}:{fn.name}:{k}" for k in racy(fn)]
    assert not bad, bad


def test_race_finder_finds_one():
    src = "@wp.kernel\ndef k(a, nb):\n    c = wp.tid()\n    q = nb[c, 0]\n    a[c] = a[c] + a[q]\n"
    assert racy(ast.parse(src).body[0]) == ["a"]
    assert racy(ast.parse(src.replace("a[c] = a[c]", "b[c] = a[c]")).body[0]) == []


def test_same_seed_gives_exactly_the_same_planet():
    def run():
        T = make_tectonics(32, 3, 1000.0, run_in=10.0)
        while T.t < 6:
            T.step()
        return {k: getattr(T.p, k).numpy().copy() for k in FIELDS} | dict(z=T.z.numpy().copy(), sea=T.sea, co2=T.ages.co2, rng=T.rng.random())
    a, b = run(), run()
    bad = [k for k in a if not np.array_equal(a[k], b[k])]
    assert not bad, bad
