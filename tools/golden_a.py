"""大地の歴史（プレート、マントル、出来事）の C++ の計算を確かめるための見本を、Python の計算から取る。比べるのは native/test/test_tectonics.cpp など。

  PYTHONPATH=. python tools/golden_a.py                    # 全部。out/golden に、tect_ で始まる名前で書く
  PYTHONPATH=. python tools/golden_a.py step --f 64        # 1ステップの前と後の状態だけ
  PYTHONPATH=. python tools/golden_a.py long --seed 2      # 長い計算の統計（格子 f、侵食なし）
"""
from __future__ import annotations

import argparse
import json
from types import SimpleNamespace as N

import numpy as np
from golden import ROOT, save

from planet import mantle, peril, why
from planet.mesh import get_mesh
from planet.tectonics import FIELDS, NP, TectParams, Tectonics, fbm, sea_level

GRID = "plate kind btype prov hc sed age hard orog vn z".split()


def text(s):
    return np.frombuffer(s.encode(), np.uint8) if s else np.zeros(0, np.uint8)


def rng_state(g):
    """native/src/rng.h の Rng::load が読む形。"""
    s = g.bit_generator.state
    a, b, m = s["state"]["state"], s["state"]["inc"], 2 ** 64
    return np.array([a // m, a % m, b // m, b % m, s["has_uint32"], s["uinteger"]], np.uint64)


def state(T):
    """Tectonics の全部の状態。"""
    M = T.mantle
    d = {"p_" + k: getattr(T.p, k).numpy() for k in FIELDS} | {k: getattr(T, k).numpy() for k in GRID}
    d |= dict(drag_at=T.under.at, own=T.own.numpy(), slab=T.slab.numpy(), left=T.left.numpy(), tow=T.tow.numpy(), heat=T.heat, warm=T.warm, g_w=T.g_w.numpy(), g_pol=T.g_pol.numpy(), g_young=T.g_young.numpy())
    d |= {k: np.array(getattr(T, k)) for k in "w pol young since born size csize stat hot_pos hot_flux hot_age hot_life hot_head t step_no sea old_ocean ice_km3 share gather super tpw tpw_rate".split()}
    d |= dict(loss=T.loss if hasattr(T, "loss") else np.zeros((NP, NP), np.int32), rng=rng_state(T.rng), rng_lip=rng_state(T.rng_lip))
    d |= {"m_" + k: np.array(getattr(M, k)) for k in "R hot warm I I_slab I_hot lag".split()}
    d |= dict(m_fossil=np.zeros((0, 3)) if M.fossil is None else M.fossil.copy(), m_slab_t=np.array([t for t, _ in M.slab]), m_slab=np.array([w for _, w in M.slab]).reshape(-1, M.m.n),
              m_track_t=np.array([t for t, _ in M.track]), m_track=np.array([n for _, n in M.track]).reshape(-1, 3))
    d |= dict(pull_t=np.array([e[0] for e in T.pull_log]), pull=np.array([[a, b] for _, a, b in T.pull_log]).reshape(-1, 2, 3, 3))
    on, old = T.tpw_from is not None, T.tpw_old or (0.0, np.zeros((3, 3)), np.zeros((3, 3)))
    d |= dict(nrm=T.nrm.numpy(), ev_x=np.array([np.full(3, np.nan) if e["x"] is None else e["x"] for e in T.events], float).reshape(-1, 3), tp=np.array([on, T.tpw_from or 0, T.tpw_to, T.tpw_gap, next((i for i, e in enumerate(T.events) if e is T.tpw_ev), -1), old[0]], float),
              tp_old=np.array(old[1:]), tp_why=text(T.tpw_why))
    return d | dict(events=text(json.dumps(T.event_list(), ensure_ascii=False, default=float)))


def step(out, f, seed, **_):
    """1ステップの前と後。はじめ、沈んだ板がたまる前、出来事の多い時期。"""
    T = Tectonics(TectParams(f=f, seed=seed))
    save(out / f"tect_init_{f:03d}.gold", seed=seed, f=f, **state(T))
    for n in (3, 4, 40, 41, 120):                          # 4の倍数でマントルの流れを写し直し、5の倍数で飛び地を整理する
        while T.step_no < n:
            T.step()
        a = state(T)
        T.step()
        pair(out / f"tect_step_{f:03d}_{n:03d}.gold", a, state(T), T)


def pair(path, a, b, T):
    save(path, seed=T.par.seed, f=T.par.f, **{"in/" + k: v for k, v in a.items()}, **{"out/" + k: v for k, v in b.items()})


def event(out, f, seed, steps, **_):
    """出来事（分裂、合体、沈み込みの開始、超大陸、極移動、巨大噴火）や、プレートの数の変化が起きたステップの前と後。種類ごとに2つずつ。"""
    T, seen = Tectonics(TectParams(f=f, seed=seed)), {}
    for _ in range(steps):
        a, n, k = state(T), len(T.events), (T.size > 0).sum()
        say = [e["text"] for e in T.events]
        T.step()
        kinds = {e["kind"] for e in T.events[n:]} | ({"plates"} if (T.size > 0).sum() != k else set()) | ({"text"} if say != [e["text"] for e in T.events[:n]] else set())
        new = [q for q in kinds if seen.get(q, 0) < 2]
        if new:
            pair(out / f"tect_step_{f:03d}_s{seed}_{T.step_no:03d}.gold", a, state(T), T)
        for q in new:
            seen[q] = seen.get(q, 0) + 1
    print(seed, seen, {k: sum(e["kind"] == k for e in T.events) for k in {e["kind"] for e in T.events}}, flush=True)


def parts(out, **_):
    """マントルの式、球面調和関数、なめらかな乱れ、海面。"""
    g, d = np.random.default_rng(1), {}
    dep = np.linspace(0, 2891, 23)
    for i, (a, b, l) in enumerate(((10, 30, 2), (1, 1, 2), (10, 100, 3))):
        d[f"excite{i}"] = mantle.excitation(dep, a, b, l)
    d["dep"] = dep
    d["pull_d"], d["pull"] = mantle.traction(30.0)
    d["pol"], d["tor"] = mantle.resist(30.0, 4e20, 20)
    x = get_mesh(16).pos_np
    Y, _, G = mantle.slopes(x, 12)
    d |= dict(Y=Y, dY=G.transpose(0, 2, 1))
    m = get_mesh(32)
    plate = (m.pos_np @ g.normal(size=(3, 9))).argmax(1)
    D = mantle.PlateDrag(m, 30.0, 4e20, 3e15)
    d |= dict(plate=plate.astype(np.int32), drag_at=D.at, drag=D.matrix(plate, np.unique(plate)))
    M = mantle.Mantle()
    for t in range(200):                                   # 沈む場所が少しずつ動く
        c = np.array([np.cos(t / 40), np.sin(t / 40), 0.5]) + g.normal(0, 0.1, (30, 3))
        c /= np.linalg.norm(c, axis=1, keepdims=True)
        kg = g.uniform(0, 4e17, 30)
        d.setdefault("cells", []).append(c), d.setdefault("kg", []).append(kg)
        M.insulate(1.0, (M.x @ [0, 0.6, 0.8] > 0.5).astype(float))
        M.step(float(t), 1.0, c, kg)
    d |= dict(R=M.R, hot=M.hot, warm=M.warm, I=M.I, lag=M.lag, fossil=M.fossil, flow=M.pull(200.0), hang=M.hanging(200.0), shift=[M.shift(20, 180), M.moved(20, 180)], sea=M.sea_shift(), since=M.slabs_since(200.0, 150.0), path=M.path(50.0))
    from planet.debugview import mantle_fields
    d["fields"] = np.array(mantle_fields(N(mantle=M, t=200.0)))
    d["fbm"] = fbm(x, np.random.default_rng(5), 3.0, 4)
    z = (g.normal(-2500, 2500, get_mesh(64).n)).astype(np.float32)
    d |= dict(z=z, level=sea_level(z, get_mesh(64).area_np, 1.362e9))
    save(out / "tect_parts.gold", **d)


def words(out, **_):
    """理由の文と、宇宙からの出来事。"""
    g, s, a = np.random.default_rng(3), [], []
    ten = lambda: (lambda q: q + q.T)(g.normal(0, 1e-5, (3, 3)))
    for _ in range(300):
        v = g.uniform(0, 1, 8) ** 2
        s += [why.span(v[0] * 300), why.merge(900 + 4000 * v[1], 90 * v[2], 30 * v[3] - 3), why.rift(v[0], v[1], v[2], v[3], v[4], int(20 * v[5]), 14, 3 * v[6]), why.crack(v[0], v[1], v[2], int(20 * v[5]), 14, 3 * v[6]),
              why.trench(300 * v[0], v[1], 4 * v[2]), why.plume(v[0]), why.round2(1e5 * v[0] ** 3)]
        I = [ten() for _ in range(5)]
        s.append(why.pole((I[0], I[1]), (I[2], I[3]), I[4], 1e-5 * v[7]))
        e = [dict(co2=5000 * u[0] + 5, volcano=u[1] + 0.3, wear=u[2] + 0.3, polar=u[3], high=2000 * u[4], ice=u[5], pole=40 * u[6]) for u in g.uniform(0, 1, (2, 7))]
        s.append(why.climate(e[0], e[1]))
        a += [*v, *np.array(I).ravel(), *(x for q in e for x in q.values())]
    d = dict(args=np.array(a), text=text("\n".join(s)))
    L, sky = [], [[], []]
    x = np.linspace(0.01, 1, 40)
    d["curves"] = np.array([[peril.gas(6 * v), peril.airless(30 * v), peril.shiver(25 * v), peril.crater(40 * v), *(peril.strike(40 * v, r) for r in ("thick", "land", "sea")), peril.ozone_nova(150 * v), peril.ozone_burst(2000 * v), peril.scorch(v, 1.5)] for v in x])
    for seed in range(40):                                 # 向きだけで決まる、作りものの地面
        ev, P = [], peril.Perils(seed)
        pos = get_mesh(16).pos_np
        z, kind, sed = 100.0 * np.sin(5 * pos[:, 0]), (pos[:, 1] > 0).astype(int), np.where(pos[:, 2] > 0, 3.0, 0.5)

        class T:
            life, m, sea, t = N(total=1000.0), N(pos_np=pos), 0.0, 0.0
            ages = N(co2=300.0 + 200 * seed, frozen=seed % 7 == 6, probe=lambda c: np.log(c / (300.0 + 200 * seed)) * 5)

            def note(kind, text, x=None, t=None, **k):
                ev.append(dict(kind=kind, text=text, t=t, **k))
                return ev[-1]
        T.kind, T.z, T.sed = (N(numpy=lambda v=v: v) for v in (kind, z, sed))
        for t in range(2, 1001, 2):
            T.t = float(t)
            P.step(T, 2.0)
            if t % 50 == 0:
                e = T.note("lip", "噴火", t=T.t, why="")
                P.erupt(T, 0.5 + 5.0 * ((seed * 7 + t // 50) % 20) / 20, t % 150 != 0, e if t % 200 else None)
            lost, w = P.take()
            if lost:
                L.append(f"{lost:.6f} {w}")
        L += [f"{e['t']:.1f} {e['kind']} {e['text']} {e['why']} {e.get('luck', 0)} {e.get('size', 0)} {e.get('then', '')}" for e in ev]
        L.append(f"{P.jolt:.4f} {P.puff:.3f}")
    save(out / "tect_words.gold", **d, sky=text("\n".join(L)))


def long(out, f, seed, steps, **_):
    """侵食なしの長い計算の、10百万年ごとの統計。"""
    T, rows = Tectonics(TectParams(f=f, seed=seed)), []
    while T.step_no < steps:
        T.step()
        if T.step_no % 10 == 0:
            rows.append({k: float(v) for k, v in T.stats().items()} | dict(closure=T.closure()))
    ev = [e["kind"] for e in T.events]
    save(out / f"tect_long_{f:03d}_{seed:02d}.gold", names=text("\n".join(rows[0])), rows=np.array([list(r.values()) for r in rows]), events=text("\n".join(ev)))
    print(seed, {k: round(float(np.mean([r[k] for r in rows[len(rows) // 3:]])), 4) for k in rows[0]}, {k: ev.count(k) for k in sorted(set(ev))}, flush=True)


def whole(out, f, seed, **_):
    """侵食・気候・生き物・大災害も入れた計算の、はじめの8ステップ。Motion の回転と、tect.npz の中身も。"""
    from planet.engine import Motion
    from planet.pipeline import make_tectonics
    for total in (400.0, 1000.0):
        T = make_tectonics(f, seed, total, run_in=0.0)
        M, d = Motion(T), {}
        for i in range(8):
            T.step(), M.step()
            if i % 2:
                s, c = T.stats(), T.surface
                d |= {f"{i}/{k}": getattr(T, k).numpy() for k in GRID}
                d |= {f"{i}/names": text("\n".join(s)), f"{i}/stats": np.array([float(v) for v in s.values()]), f"{i}/events": text(json.dumps(T.event_list(), ensure_ascii=False, default=float)),
                      f"{i}/climate": np.array([c.rain, c.t0, c.zonal]), f"{i}/more": np.array([T.volcano, T.wear, T.ice_km3, T.perils.jolt, T.perils.puff])}
        T.save(ROOT / "out" / "tect_tmp.npz")
        q = M.take()
        save(out / f"tect_whole_{f:03d}_{seed}_{total:.0f}.gold", **d, **q, **{"npz/" + k: v for k, v in np.load(ROOT / "out" / "tect_tmp.npz").items() if k != "events"})


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("parts", nargs="*", default=[])
    p.add_argument("--f", type=int, default=64)
    p.add_argument("--seed", type=int, default=2)
    p.add_argument("--steps", type=int, default=400)
    a = p.parse_args()
    for k in a.parts or ["parts", "words", "step", "event", "whole", "long"]:
        dict(parts=parts, words=words, step=step, event=event, whole=whole, long=long)[k](ROOT / "out" / "golden", f=a.f, seed=a.seed, steps=a.steps)
