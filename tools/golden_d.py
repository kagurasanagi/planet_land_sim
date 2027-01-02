"""名前と年表の見本を、Python の計算から取る。比べるのは native/test/test_chronicle.cpp。

  uv run python tools/golden_d.py                          # 小さな世界3つを、名の付け方の4通りで。続けて core_test chronicle match tables
  uv run python tools/golden_d.py --world out/ソラネ --seed 5   # 計算ずみの地形の上の、5000年の歴史で（tools/nations.py の nations_in.pkl を使う）
  uv run python tools/golden_d.py --world out/ソラネ --seed 5 --naming 1 --people 0   # 1通りだけ
"""
from __future__ import annotations

import argparse
import json
import time
from pathlib import Path

from golden import ROOT, save

import numpy as np
from planet import native, state
from planet.chronicle import Chronicle
from planet.mesh import get_mesh
from planet.names import STAY, label
from planet.setting import HERE

HEADS = list(zip("山砂海川湖氷森沼国島野", "山脈 砂漠 海 川 湖 氷床 森 湿原 高原 島 平原".split()))      # 地形の名の主な語と、後ろに付ける語


def run(W):
    """C++ で計算し、終わった状態を返す。"""
    h = native.History(W)
    for y in range(W.start + 1):
        h.step(y)
    h.finish(W.start)
    d = h.state()
    state.unpack(W, d)
    W.close()
    return d


def name(n):
    return f"{n.text}|{n.yomi}|{n.mean}|{n.roman}|{n.mod}|{n.head}|{n.lang}"


def dump(W, seed):
    """年表の全部の名前を、1行ずつの文にしたものと、アプリに渡す配列。"""
    t = time.time()
    C = Chronicle(W, seed, lambda *a: None)
    made = time.time() - t
    t = time.time()
    order = sorted(C.sname, key=lambda u: (u % 7, u))[: len(C.sname) * 9 // 10]      # 番号の並びがばらばらで、番号の付かない国もある場合
    meta, A = C.pack(np.array(order))
    packed = time.time() - t
    used, place = set(), []
    for i in range(0, W.K, 5):                                                       # 地形の名。places.py と同じ呼び方
        head, suffix = HEADS[i // 5 % len(HEADS)]

        def make(t, g):
            n = C.N.feature(t, g, head, used)
            used.add(n.text)
            return n
        place += [f"{i}|{y}|{how}|{label(n, suffix)}|{name(n)}" for y, n, how in C.N.history(C.line(i), make, STAY.get(suffix, -1.8), C.N.rng(6, i))]
    R = W.rulers.reign
    text = dict(
        mix=mix(C),
        tongues=[f"{k}|{x.name}|{x.family}|{x.seat}|{x.kind}|{' '.join(x.rules)}|{' '.join(f'{c}={w}' for c, w in x.words.items())}|{' '.join(f'{c}={w}' for c, w in sorted((x.kanji or {}).items()))}" for k, x in C.tongues.items()],
        family=[f"{k}|{v}" for k, v in sorted(C.family.items())],
        folk=[name(n) for n in C.fname],
        creed=[f"{a}|{b}|{p}" for (a, b), p in zip(C.creed, C.pope)],
        state=[f"{u}|{y}|{name(n)}" for u, h in sorted(C.sname.items()) for y, n in h],
        ruler=[f"{a}|{b}|{C.read(i)}|{C.title(i)}|{C.ruler_at(R[i][0], R[i][2])}" for i, (a, b) in enumerate(C.rname)],
        courtier=[f"{a}|{b}|{C.read(i, True)}|{C.officer(i)}" for i, (a, b) in enumerate(C.oname)],
        battle=C.bname,
        town=[f"{k}|{y}|{how}|{name(n)}" for k in range(W.K) for y, n, how in C.town(k)],
        place=place,
        meta=[json.dumps(meta, ensure_ascii=False)],
    )
    assert not any("\n" in x for v in text.values() for x in v)
    print(f"  名の付け方 {HERE.naming}、人名 {HERE.people}: 名づけ {made:.2f} 秒、まとめ {packed:.2f} 秒、{sum(map(len, text.values()))} 行")
    return dict({f"text/{k}": np.frombuffer("\n".join(v).encode(), np.uint8) for k, v in text.items()}, **{f"A/{k}": v for k, v in A.items()},
                par=C.tree.par, root=C.tree.root, age=C.tree.age, speak=C.speak, order=np.array(order, np.int64), seed=np.array([seed]), how=np.array([HERE.naming, HERE.people]), sec=np.array([made, packed]))


def mix(C):
    """名づけの関数を、でたらめな言語の移り変わりで呼ぶ。歴史の中ではめったに通らない所も確かめるため。"""
    N, ts, r, used, old = C.N, list(C.tongues), [], set(), []
    for i in range(3000):
        g = N.rng(90, i)
        a, b = (C.tongues[ts[int(g.integers(len(ts)))]] for _ in range(2))
        line = [(q * 100, ts[int(g.integers(len(ts)))], g.random(), g.random()) for q in range(4)]
        kind = "港川山野"[int(g.integers(4))]
        h = N.history(line, lambda t, g: N.town(t, g, kind, used), 2 * g.random() - 1, g)
        used.add(h[0][1].text)
        folk = N.folk(b, g, used)
        kin = [old[int(g.integers(len(old)))] for _ in range(int(g.integers(3)))] if old else []
        land = N.land(b, g, folk, h[-1][1], used, set(), kin, {folk.text}, {kin[0].text: ["東:ひがし", "西:にし"]} if kin and g.random() < 0.5 else {})
        old.append(land)
        r += [f"{y}|{how}|{name(n)}" for y, n, how in h] + [name(folk), name(land), "|".join((*N.person(b, g), *N.person(b, g, True), *N.faith(a, g, i % 2)))]
    return r


def tables(out):
    """使わない名の一覧。見本の世界では、たまたま当たらない語もあるので、中身を直に比べる。"""
    from planet import names, samurai
    save(out / "tables_0.gold", **{k: np.frombuffer("\n".join(sorted(getattr(m, k))).encode(), np.uint8) for m, ks in ((names, "AVOID SECTS FAMOUS"), (samurai, "CLANS GIVEN REAL")) for k in ks.split()})


def match(out):
    """scipy の linear_sum_assignment。費用の同じ組があるときの選び方も、そろえる。"""
    from scipy.optimize import linear_sum_assignment
    g, d = np.random.default_rng(3), {}
    for i in range(300):
        n, m = (int(x) for x in g.integers(1, 30, 2))
        c = g.random((n, m))
        if i % 3:
            c = np.floor(c * (3 if i % 3 == 1 else 40))                              # 費用の同じ組が多い
        d |= {f"cost{i}": c, f"pair{i}": np.stack(linear_sum_assignment(c), 1).astype(np.int64)}
    save(out / "match_0.gold", **d)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--out", type=Path, default=ROOT / "out" / "golden")
    a.add_argument("--world", type=Path)
    a.add_argument("--seed", type=int, default=5)
    a.add_argument("--naming", type=int)
    a.add_argument("--people", type=int)
    o = a.parse_args()
    if o.world:
        import pickle
        from types import SimpleNamespace
        from planet.nations import Nations
        d = pickle.loads((o.world / "nations_in.pkl").read_bytes())
        L = SimpleNamespace(m=get_mesh(d["f"]), f=d["f"], season=d.get("season"), **d["L"])
        worlds = [("big", o.seed, L, Nations(L, d["farm"], d["E"], d["X"], d["tree"], o.seed, d["res"], risk=d.get("risk")))]
    else:
        from test_people import world
        match(o.out)
        tables(o.out)
        worlds = [(f"{s}{'m' * hill}", s, L, W) for s, hill in ((1, 0), (2, 1), (7, 0)) for W, L in [world(s, bool(hill))]]
    for tag, seed, L, W in worlds:
        t, d = time.time(), run(W)
        print(f"{tag}: 歴史 {time.time() - t:.1f} 秒、国 {len(W.states)}、君主 {len(W.rulers.reign)}、家臣 {len(W.court.people)}、出来事 {len(W.events)}")
        land = {"pos": L.m.pos_np, "relief": L.relief, "elev": L.elev, "land": np.asarray(L.land, np.uint8)}
        save(o.out / f"chronicle_{tag}.gold", **{f"in/{k}": v for k, v in d.items()}, **{f"land/{k}": np.asarray(v, v.dtype if k == "land" else float) for k, v in land.items()})
        for n in (0, 1) if o.naming is None else (o.naming,):
            for p in (0, 1) if o.people is None else (o.people,):
                HERE.naming, HERE.people = n, p
                save(o.out / f"names_{tag}_{n}{p}.gold", **dump(W, seed))


if __name__ == "__main__":
    main()
