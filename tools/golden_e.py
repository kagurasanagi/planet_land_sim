"""人の計算（planet/people.py, places.py, realms.py, roads.py の pack）の答えを、計算ずみの世界から取る。比べるのは core_test people（PLANET_WORLD にフォルダーを入れる）。

  python tools/golden_e.py フォルダー 出力.npz [--all]      # --all: 国の歴史から後も
"""
import sys
import time
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).parent.parent))
sort = np.argsort
np.argsort = lambda a, axis=-1, kind=None, **k: sort(a, axis, kind or "stable", **k)      # 同じ値の並び順を決めておく。numpy の既定の並べかえは、計算機によって順が変わる
from planet import people  # noqa: E402


rough, real = people.parents, people.cKDTree


def parents(f, fc):
    """2つのちょうど真ん中の点は、番号の小さいほうに決める（native/world/people.cpp と同じ）。"""
    a, b = people.get_mesh(f).pos_np, people.get_mesh(fc)
    was, people.cKDTree = people.cKDTree, real                  # rough の中では、もとの木を使う
    r = c = rough(f, fc).astype(np.int64)
    people.cKDTree = was
    dot = lambda q: a[:, 0] * b.pos_np[q, 0] + a[:, 1] * b.pos_np[q, 1] + a[:, 2] * b.pos_np[q, 2]
    best = dot(c)
    for k in range(6):
        q = b.nb_np[c, k]
        d = np.where(q >= 0, dot(q), -9)
        t = (d > best + 1e-14) | (d > best - 1e-14) & (q < r)
        r, best = np.where(t, q, r), np.where(t, np.maximum(best, d), best)
    return r.astype(np.int32)


people.parents = parents


class Tree:
    """2つの格子の点の対応。ちょうど真ん中の点は、どちらの近い点にもなるので、C++ と同じ決め方（parents）にする。"""

    def __init__(self, x):
        self.n = len(x)

    def query(self, x, workers=1):
        a, b = (people.FL, people.FS) if len(x) > self.n else (people.FS, people.FL)
        if a > b:
            return None, people.parents(a, b)
        return None, real(people.get_mesh(b).pos_np).query(x)[1]


def main():
    d, out = Path(sys.argv[1]), Path(sys.argv[2])
    import json

    from planet.setting import HERE, Setting, use
    use(Setting.of(json.loads((d / "setting.json").read_text(encoding="utf8"))))
    seed = HERE.number()
    w = dict(np.load(d / "world.npz"))
    t0 = time.time()
    say = lambda *a: print(f"[{time.time() - t0:5.0f}s]", *a, flush=True)
    P = people.People(w, seed, say, np.load(d / "tect.npz"), None, np.load(d / "climate.npz"))
    r = dict(seed=seed, crop=w["crop"], dens0=w["dens"].copy(), res=P.res, rate=P.risk[0], kind=P.risk[1], T=P.S.season[0], P=P.S.season[1])
    for n, L in (("L", P.L), ("S", P.S)):
        r |= {f"{n}_{k}": getattr(L, k) for k in "par landf elev relief wet lake ice crop dens bridge q biome land sea_near area walk bio".split()}
    make = people.Nations

    def nations(S, farm, E, X, *a, **k):                        # 国の計算に渡すもの
        r.update(in_farm=farm, in_E=E, in_X=X)
        return make(S, farm, E, X, *a, **k)
    people.Nations = nations
    for f in (P.disperse, P.farming, P.languages):
        t = time.time()
        f()
        say(f.__name__, round(time.time() - t, 1))
    r |= dict(arrive=P.arrive, pred=P.pred, origin=P.origin, farm=P.farm, farm_src=P.farm_src, centers=np.array(P.centers), lang=P.lang, node_parent=P.node_parent, node_age=P.node_age)
    if "--all" in sys.argv:
        people.cKDTree = Tree
        for f in (P.states, P.borders):
            t = time.time()
            f()
            say(f.__name__, round(time.time() - t, 1))
        st = P.st
        from planet.state import pack
        r |= {"w:" + k: v for k, v in pack(st).items()}         # 最後の状態。C++ の側は、ここから国境などを求める
        r |= dict(own=st.own, uid=st.uid, pop=st.pop_, N=st.eco.N, log_cell=st.log_cell, log_own=st.log_own, events=np.array([e[:5] for e in st.events]),
                  cell=P.cell, host=P.host, seats=P.seats, keep=P.keep, country=P.country, lang_fine=P.lang_fine, dens=P.w["dens"], pop_total=P.pop_total)
        np.savez(out, **r)
        try:
            P.cities()                                          # 名づけの前なので途中で止まるが、町を置く場所（P.site）は決まる
        except AttributeError:
            pass
        from planet import realms, roads
        uids = np.array(sorted(st.states))
        for k, v in (realms.history(st, P.keep, P.host, uids, people.FS) | roads.pack(st, P)).items():
            if k != "contact":
                r["t_" + k] = v
        r |= dict(site=P.site, uids=uids)
        say("領土と道")
    np.savez(out, **r)


main()
