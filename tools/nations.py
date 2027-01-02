"""国家の歴史だけを、計算ずみの地形の上で計算し直して、目標の範囲と比べる。

  uv run python tools/nations.py out/ソラネ 5 9 21                    # 調整用の種。種ごとに別のプロセスで同時に計算する
  uv run python tools/nations.py out/モカ星 31 32 33 --save out/判定   # 判定。記録を残す
  uv run python tools/nations.py out/ソラネ 5 --years 1500 --time      # 途中まで。どこに時間がかかったかも出す

人の広がりから言語の区域までは1度だけ計算し、フォルダーの nations_in.pkl に置く（消せば作り直す）。目標の範囲は docs/モデル.md の「国家の歴史の較正」。
"""
from __future__ import annotations

import argparse
import json
import os
import pickle
import sys
import time
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
from types import SimpleNamespace

for k in ("OMP_NUM_THREADS", "OPENBLAS_NUM_THREADS", "MKL_NUM_THREADS"):
    os.environ.setdefault(k, "1")
sys.path.insert(0, str(Path(__file__).parent.parent))
import numpy as np  # noqa: E402

GOAL = dict(寿命の平均=(180, 260), 寿命の中央値=(100, 170), 寿命のばらつき=(0.8, 1.1), 在位の平均=(12, 17), 戦争の長さ=(2.5, 5))
BIG = 40                                                               # 大きな国: 約50万km²
KEEP = ("land", "crop", "biome", "walk", "relief", "elev", "wet", "sea_near", "q", "dens", "area", "landf", "bio", "lake", "ice")


def prepare(out: Path) -> Path:
    """国の計算への入力を作る。"""
    p = out / "nations_in.pkl"
    if p.exists():
        return p
    from planet import people
    from planet.setting import Setting, use
    js = out / "setting.json"
    seed = 1
    if js.exists():
        seed = use(Setting.of(json.loads(js.read_text(encoding="utf8")))).number()
    got = {}

    class Catch(Exception):
        pass

    def stop(S, farm, E, X, tree, seed, res=None, risk=None, **k):
        got.update(f=S.f, L={k: np.asarray(getattr(S, k)) for k in KEEP if hasattr(S, k)}, farm=farm, E=E, X=X, tree=tree, res=res, risk=risk, season=getattr(S, "season", None))
        raise Catch
    real, people.Nations = people.Nations, stop
    try:
        P = people.People(dict(np.load(out / "world.npz")), seed, lambda *a: print(*a, flush=True), np.load(out / "tect.npz"), climate=np.load(out / "climate.npz"))
        for f in (P.disperse, P.farming, P.languages, P.states):
            f()
    except Catch:
        pass
    finally:
        people.Nations = real
    p.write_bytes(pickle.dumps(got, protocol=4))
    return p


def load(p: Path):
    from planet.mesh import get_mesh
    d = pickle.loads(p.read_bytes())
    return SimpleNamespace(m=get_mesh(d["f"]), f=d["f"], season=d.get("season"), **d["L"]), d


def life(series, least=BIG):
    """大きな国ごとの、最大の半分以上の広さを保った年数（10年ごとの記録から）。"""
    s = series[series[:, 0] % 10 == 0]
    u, k = np.unique(s[:, 1], return_inverse=True)
    top = np.zeros(len(u))
    np.maximum.at(top, k, s[:, 2])
    n = np.bincount(k, s[:, 2] >= top[k] / 2, len(u)) * 10
    return n[top >= least]


def measure(W) -> dict:
    from planet.forms import EMPIRE, FORMS
    from planet.wars import CB
    v = life(W.series)
    R = np.array([[r[2], r[3], r[13]] for r in W.rulers.reign])
    k = (R[:, 1] >= 0) & (R[:, 2] != 5)
    w = np.array([(x[2], x[3], x[5]) for x in W.wars.wlog], float).reshape(-1, 3)
    out = dict(寿命の平均=v.mean(), 寿命の中央値=np.median(v), 寿命のばらつき=v.std() / v.mean(), 在位の平均=(R[k, 1] - R[k, 0]).mean(), 戦争の長さ=(w[:, 1] - w[:, 0]).mean(), 大きな国=len(v), 戦争=len(w),
               始めた側の勝ち=(w[:, 2] >= 0.2).mean(), 守った側の勝ち=(w[:, 2] <= -0.2).mean(), 国=int((W.alive & (W.n >= 5)).sum()), 最大の国=int(W.n.max()), 人口百万=W.eco.N.sum() / 1e6, 最大都市万=W.eco.town.max() / 1e4)
    # 政体ごとの、数・広さ・寿命
    form, last = {}, W.y
    for u, y, f in W.forms_log:
        form.setdefault(u, []).append((y, f))
    n = np.zeros((len(FORMS), 3))
    for u, rows in form.items():
        a, b, *_, top = W.states[u]
        f = rows[-1][1]
        if top >= 3:
            n[f] += 1, top, (b if b >= 0 else last) - a
    out["政体"] = {FORMS[i]: [int(c), round(t / max(c, 1), 1), round(z / max(c, 1))] for i, (c, t, z) in enumerate(n)}
    emp = []
    for y in range(1500, last + 1, 500):
        emp.append(sum(1 for u, rows in form.items() if W.states[u][0] <= y and (W.states[u][1] < 0 or W.states[u][1] > y) and [f for t, f in rows if t <= y][-1] == EMPIRE))
    out["帝国の数"] = emp
    out["戦争の目的"] = {k: int(c) for k, c in zip(CB, np.bincount([x[4] for x in W.wars.wlog], minlength=len(CB)))}
    return out


def one(a):
    p, seed, years, save, par = a
    from planet.nations import KINDS, Nations
    L, d = load(p)
    t = time.time()
    W = Nations(L, d["farm"], d["E"], d["X"], d["tree"], seed, d["res"], risk=d.get("risk"), **par)
    W.run(None, years)
    r = measure(W)
    r["出来事"] = {KINDS[i]: int(c) for i, c in enumerate(np.bincount([e[1] for e in W.events], minlength=len(KINDS)))}
    if hasattr(W, "report"):
        r.update(W.report())
    r["秒"], r["内訳"] = round(time.time() - t), {k: round(v, 1) for k, v in sorted(W.time.items(), key=lambda x: -x[1])}
    if save:
        save.mkdir(parents=True, exist_ok=True)
        (save / f"{seed}.json").write_text(json.dumps(r, ensure_ascii=False, indent=1, default=float), encoding="utf8")
    return seed, r


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("out", type=Path)
    a.add_argument("seeds", type=int, nargs="+")
    a.add_argument("--years", type=int)
    a.add_argument("--save", type=Path)
    a.add_argument("--time", action="store_true")
    a.add_argument("--jobs", type=int, default=3)
    a.add_argument("--set", nargs="*", default=[], metavar="係数=値")
    o = a.parse_args()
    p, par = prepare(o.out), {k: float(v) for k, v in (s.split("=") for s in o.set)}
    with ProcessPoolExecutor(min(o.jobs, len(o.seeds))) as ex:
        res = dict(ex.map(one, [(p, s, o.years and o.years + 1, o.save, par) for s in o.seeds]))
    for k in res[o.seeds[0]]:
        if k == "内訳" and not o.time:
            continue
        v = [res[s][k] for s in o.seeds]
        lo, hi = GOAL.get(k, (None, None))
        f = [f"{x:.4g}" + ("" if lo is None or lo <= x <= hi else " ×") if isinstance(x, (int, float, np.number)) else json.dumps(x, ensure_ascii=False, default=float) for x in v]
        print(f"{k}" + (f"（目標 {lo}〜{hi}）" if lo is not None else "") + ": " + ("\n    " if isinstance(v[0], dict) else " / ").join([""] * isinstance(v[0], dict) + f))


if __name__ == "__main__":
    main()
