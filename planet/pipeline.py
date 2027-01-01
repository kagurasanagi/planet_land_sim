"""全体の流れ。"""
from __future__ import annotations

import json
import time
from pathlib import Path

import numpy as np
import warp as wp

from .ages import ICE_TO_WATER, Ages
from .climate import Climate, ClimateParams, coarse_annual, here, to_mesh
from .life import ANIMALS, Life
from .mesh import DEV
from .peril import FREEZE, Perils, shiver
from .setting import HERE
from .why import EARTH, angle, climate, round2
from .surface import Surface, SurfaceParams
from .mantle import MantleParams
from .tectonics import RHO_C, RHO_M, RHO_S, RHO_W, Tectonics, TectParams, k_apply_surface, k_axpy

wp.set_module_options({"enable_backward": False})


@wp.kernel
def k_split(dz: wp.array(dtype=wp.float32), dep: wp.array(dtype=wp.float32), sed: wp.array(dtype=wp.float32),
            dsed: wp.array(dtype=wp.float32), dbase: wp.array(dtype=wp.float32)):
    """標高の変化を堆積物（km）と基盤（km）に分ける。削るときは堆積物から。"""
    c = wp.tid()
    d = (dz[c] + dep[c]) / 1000.0
    if d >= 0.0:
        dsed[c] = d
        dbase[c] = 0.0
    else:
        s = wp.min(-d, sed[c])
        dsed[c] = -s
        dbase[c] = d + s


@wp.kernel
def k_hardness(hard: wp.array(dtype=wp.float32), orogt: wp.array(dtype=wp.float32), own: wp.array(dtype=wp.int32), sed: wp.array(dtype=wp.float32), h: wp.array(dtype=wp.float32),
               sm: wp.array(dtype=wp.float32)):
    c = wp.tid()
    # 長く安定した大陸（楯状地）は、風化しやすい岩が失われて硬い岩だけが残っている
    h[c] = hard[c] * (0.22 + 0.9 * wp.exp(-orogt[own[c]] / 90.0))
    sm[c] = sed[c] * 1000.0


@wp.kernel
def k_level(nb: wp.array2d(dtype=wp.int32), kind: wp.array(dtype=wp.int32), a: wp.array(dtype=wp.float32),
            rate: wp.float32, b: wp.array(dtype=wp.float32)):
    c = wp.tid()
    s = a[c]
    if kind[c] == 1:
        for k in range(6):
            q = nb[c, k]
            if q >= 0 and kind[q] == 1:
                s += (a[q] - a[c]) * rate
    b[c] = s


RUN_IN = 150.0                # 慣らし期間 百万年（沈んだ板がマントルの底に届くまでの時間）
DENUDATION = 0.054            # 陸の侵食の速さ mm/年。地球の今の値（川が海へ運ぶ土砂 8km3/年 ÷ 陸の面積）で、岩の風化の基準にする
PLATE_AREA = 3.5e6            # 境界で縮む面積 km2/Myr。地球の今の値（Bird 2003 の公開データを集計）で、二酸化炭素の出る量の基準にする


class CoarseSurface:
    """地殻変動の時代の侵食。気候は数百万年ごとに簡易版で更新する。"""

    def __init__(self, T: Tectonics, every=6.0):
        self.s = Surface(T.m, SurfaceParams(k_river=SurfaceParams.k_river * HERE.erosion, min_sea_km2=0.0))    # 小さな水域にも土砂を積もらせる
        self.clim = Climate(here(64))
        self.every, self.last, self.axis, self.done = every, -1e9, None, False
        self.log = []                                          # この2000万年の気候の条件（出来事の理由を書くため）
        m = T.m
        self.h, self.sm, self.dsed, self.dbase = (m.zeros() for _ in range(4))

    def climate(self, T):
        m, f, fc = T.m, T.par.f, self.clim.m.f
        z = T.z.numpy() - T.sea
        zc = to_mesh(z, f, fc)
        ts, p, u = coarse_annual(self.clim, zc, zc <= 0)
        self.p = m.array(np.maximum(to_mesh(p, fc, f), 0.01).astype(np.float32))
        self.t = m.array(to_mesh(ts, fc, f).astype(np.float32))
        self.tz = m.array(to_mesh(np.maximum(zc, 0), fc, f).astype(np.float32) + np.float32(T.sea))
        self.u = m.array(to_mesh(u.astype(np.float32), fc, f), wp.vec3)
        self.rain = p.astype(np.float64)                      # 平均気温15℃のときの雨 m/年（格子 fc）
        # 海面での気温と、その緯度ごとの平均（時代ごとの寒暖を足して使う）
        self.t0 = ts.astype(np.float64) + 6.0 * np.maximum(zc, 0) / 1000
        lat = np.sin(self.clim.m.lat)
        k = np.minimum(((lat + 1) * 45).astype(int), 89)
        mid = (np.arange(90) + 0.5) / 45 - 1
        n = np.bincount(k, minlength=90)
        self.zonal = np.interp(lat, mid[n > 0], (np.bincount(k, self.t0, 90)[n > 0] / n[n > 0]))
        self.last, self.axis = T.t, T.mantle.axis

    def history(self, T, dt):
        """太陽・二酸化炭素・氷の歴史と、生き物の多様さを進める。"""
        m, fc = T.m, self.clim.m.f
        zs = T.z.numpy() - T.sea
        zc = to_mesh(zs, T.par.f, fc)
        g, was = T.ages, (T.ages.frozen, T.ages.house)
        # 火山の盛んさ: 沈み込む海底の面積
        sub = T.closure() / PLATE_AREA
        T.volcano += (np.clip(sub, 0.3, 3) - T.volcano) * min(1.0, dt / 10)
        # 陸の侵食の速さ: 前の回の侵食の計算から
        if self.done:
            T.wear += (np.clip(self.s.denudation(dt * 1e6)[0] / DENUDATION, 0.05, 5) - T.wear) * min(1.0, dt / 10)
        g.step(T.t, dt, zc, self.rain, T.volcano, T.wear)
        T.ice_km3 = float(g.v_warm) * ICE_TO_WATER
        polar = (np.abs(np.sin(self.clim.m.lat)) > 0.866)
        dry = polar & (zc > 0)
        now = dict(t=T.t, co2=g.co2, volcano=T.volcano, wear=T.wear, polar=float(dry.sum() / polar.sum()), high=float(zc[dry].mean()) if dry.any() else 0.0,
                   ice=g.ice_frac, axis=T.mantle.axis, pole=0.0, mean=g.mean)
        self.log = [e for e in self.log if e["t"] > T.t - 20] + [now]
        now["pole"] = angle(self.log[0]["axis"], now["axis"])
        D, alive = T.perils, T.life.total - T.t <= ANIMALS
        if g.frozen != was[0]:
            e = T.note("snow", "全球凍結" if g.frozen else "全球凍結の終了",
                   why=f"寒くなって氷が広がり、日光をはね返してさらに冷える悪循環で赤道まで凍った（二酸化炭素 約{round2(g.co2)}ppm）" if g.frozen else
                   f"凍った間も火山の二酸化炭素がたまり続け、約{round2(g.co2)}ppmに達して氷がとけた")
            if e and g.frozen:
                e["then"] = "海が赤道まで厚い氷におおわれた" + (f"。海の動物の属の約{FREEZE:.0%}が消失し、とけるまで回復しない" if alive else "")
                D.hit(FREEZE if alive else 0.0, "赤道まで凍った全球凍結")
        g.house = g.ice_frac > (0.003 if was[1] else 0.008)     # 間氷期にも氷床が残る時代
        if g.house != was[1] and not (g.frozen or was[0]):
            old = dict(self.log[0], ice=0.0 if g.house else 1.0)
            e = T.note("ice", "氷河時代の開始" if g.house else "氷河時代の終了", why=climate(now, old))
            if e and g.house:                                   # 急に冷えた幅: この600万年に下がった分と、はじめての氷期の分
                cool = max(q["mean"] for q in self.log if q["t"] >= T.t - 6.5) - g.mean + g.chill
                dead = shiver(cool) if alive else 0.0
                e["then"] = D.then(f"はじめての氷期で、気温が約{cool:.0f}℃下がり、海面が約{g.fall:.0f}m下がった", dead, alive)
                D.hit(dead, f"氷河時代の始まりの急な寒さ（約{cool:.0f}℃）と、浅い海の縮小")
        shelf = float(m.area_np[(zs > -200) & (zs <= 0)].sum() / m.area_np.sum()) / 0.053
        for t, text, story in T.life.news(T.t):
            T.note("life", text, t=t, why=story, luck=EARTH)
        for r, land, e in T.vents:
            D.erupt(T, r, land, e)
        T.vents = []
        D.step(T, dt)
        lost, story = D.take()
        T.life.step(T.t, dt, shelf, lost, g.frozen)
        if lost >= Life.MASS and T.life.n > 0:
            T.note("death", f"大量絶滅（海の動物の属の約{lost:.0%}が消失、推定）", why=story)

    def __call__(self, T: Tectonics, dt: float):
        m = T.m
        # 極移動で3度以上傾いたら、6百万年を待たずに気候を計算し直す
        if T.t - self.last >= self.every or T.mantle.axis @ self.axis < np.cos(np.deg2rad(3.0)):
            self.climate(T)
        self.history(T, dt)
        n = m.n
        wp.launch(k_hardness, n, [T.hard, T.p.orogt, T.own, T.sed, self.h, self.sm], device=DEV)
        phi = (RHO_M - RHO_C) / RHO_M                        # 削った分の86%は浮き上がりで戻る
        phi_sea = (RHO_M - RHO_S) / (RHO_M - RHO_W)
        dz, dep = self.s.step(T.z, T.sea, dt * 1e6, self.p, self.t, self.tz, self.u, self.h, self.sm, phi, phi_sea,
                              ice_iters=24, marine_iters=max(8, int(4000 / m.dx_km)), wind_iters=max(8, int(1000 / m.dx_km)))
        wp.launch(k_split, n, [dz, dep, T.sed, self.dsed, self.dbase], device=DEV)
        a, b = self.s.t0, self.s.t1
        wp.copy(a, T.sed)
        for _ in range(2):                                    # 低地の堆積物は川の蛇行や氾濫でならされる
            wp.launch(k_level, n, [m.nb, T.kind, a, 0.03 * min(1.0, (30.0 / m.dx_km) ** 2), b], device=DEV)   # 約20km2/百万年
            a, b = b, a
        wp.launch(k_axpy, n, [self.dsed, a, T.sed], device=DEV)
        wp.launch(k_apply_surface, T.cap, [T.p, self.dsed, self.dbase], device=DEV)
        self.done = True
        T.resample()
        T.update_elevation()


def earth_ages(total) -> Ages:
    """二酸化炭素の収支を、地球の今の地形で 280ppm になるように合わせてから、はじめの時代の気候を解く。"""
    p = Path(__file__).parent.parent / "data" / "earth_climate.npz"
    A = Ages(total=total)
    if not p.exists():
        from .earth import earth_topo
        z = earth_topo(64).astype(np.float64)
        np.savez(p, z=z, rain=coarse_annual(Climate(ClimateParams(f=64)), z, z <= 0)[1])
    d = np.load(p)
    A.calibrate(d["z"], d["rain"])
    A.par = here(star=True)                                    # 調整は地球の値で行い、ここからこの惑星の値にする
    return A


def make_tectonics(f: int, seed: int, total: float, run_in=RUN_IN, watch=None, tune=None, begin=None) -> Tectonics:
    """計算を用意する。適当に置いた大陸とプレートから始めるので、マントルに沈んだ板が行きわたるまで慣らしてから、時刻0とする。

    watch(T): 慣らしの1ステップごとの呼び出し（途中経過の表示用）。begin(T): 動き出す前の呼び出し。tune: 係数の名前と値（check.py で試すとき）。"""
    P = TectParams(f=f, seed=seed, t_total=total, t_start=-run_in, n_plates=HERE.plates, cont_frac=HERE.continents, n_hotspots=HERE.hotspots,
                   water_km3=TectParams.water_km3 * HERE.water, mantle=MantleParams(eta_low=HERE.stiff))
    tune = dict(tune or {})
    for o in (P, P.mantle):                                # 用意のときに使う係数もあるので、先に入れる
        for k in [k for k in tune if hasattr(o, k)]:
            setattr(o, k, type(getattr(o, k))(tune.pop(k)))
    T = Tectonics(P)
    T.surface, T.life, T.perils, T.volcano, T.wear = CoarseSurface(T), Life(total), Perils(seed), 1.0, 1.0
    T.ages = earth_ages(total)
    for k, v in tune.items():
        if not hasattr(T.surface.s.par, k):
            raise ValueError(f"係数 {k} はありません")
        setattr(T.surface.s.par, k, v)
    T.surface.climate(T)
    T.ages.settle(T.t, to_mesh(T.z.numpy() - T.sea, f, 64), T.surface.rain)
    if begin:
        begin(T)
    while T.t < 0:
        T.step()
        if watch:
            watch(T)
    return T


def run_tectonics(out: Path, f: int, seed: int, total: float, frame_every=5):
    """地殻変動の計算。最後の状態を tect.npz に、途中の絵を history/ に残す。"""
    from . import debugview as dv
    out.mkdir(parents=True, exist_ok=True)
    (out / "history").mkdir(exist_ok=True)
    T = make_tectonics(f, seed, total)
    log, t0 = [], time.time()
    while T.t < total:
        T.step()
        if T.step_no % frame_every == 0:
            dv.tect(T, 1024)["living"].convert("RGB").save(out / "history" / f"{int(T.t):05d}.jpg", quality=88)
        if T.step_no % 20 == 0:
            d = T.stats()
            d["denudation_km3"] = T.surface.s.denudation(T.par.dt * T.par.erosion_every * 1e6)[1]
            d["wall"] = time.time() - t0
            log.append(d)
            print(" ".join(f"{k}={v:.3g}" for k, v in d.items()), flush=True)
            (out / "tect_log.json").write_text(json.dumps(log))
        if T.step_no % 200 == 0:
            T.save(out / "tect.npz")
    T.save(out / "tect.npz")
    return T


def _say(t0):
    return lambda *a: print(f"[{time.time() - t0:5.0f}s]", *a, flush=True)


def run_terrain(out: Path, seed: int, f_end=1024, land=0.31, on_frame=None):
    """最後の時代の地形を細かくする → terrain.npz"""
    from .refine import refine
    d = dict(np.load(out / "tect.npz"))
    r = refine(d, seed, f_end, land, on_frame=on_frame)
    np.savez(out / "terrain.npz", f=r.f, z=r.z.numpy(), sed=r.sed.numpy(), hard=r.hard.numpy(), up=r.up.numpy(),
             water_km3=r.water(), drop=r.drop, co2=float(d.get("co2", 280.0)))


def run_world(out: Path):
    """気候・氷床・植生・川・湖・湿地 → world.npz, climate.npz"""
    from .world import build_world
    d = np.load(out / "terrain.npz")
    w, c = build_world(d["z"], int(d["f"]), _say(time.time()), float(d["co2"]) if "co2" in d else 280.0)
    np.savez(out / "world.npz", drop=float(d["drop"]) if "drop" in d else 120.0, **w)
    np.savez(out / "climate.npz", **c)


def run_people(out: Path, seed: int, tick=None):
    """人類の拡散・農耕・言語・国・都市・地名 → people.npz, people.json（最後の状態）と story.npz, story.json（5000年の歴史）"""
    from .people import FS, People
    from .places import Places
    from .realms import history
    from .roads import pack as roads
    w = dict(np.load(out / "world.npz"))
    say = _say(time.time())
    P = People(w, seed, say, np.load(out / "tect.npz") if (out / "tect.npz").exists() else None, tick,
               np.load(out / "climate.npz") if (out / "climate.npz").exists() else None).run()
    feats = Places(P).run()
    say(f"地名 {len(feats)}")
    m = P.fine
    deg = lambda c: dict(lon=round(float(np.rad2deg(m.lon[c])), 3), lat=round(float(np.rad2deg(m.lat[c])), 3))
    C, st, langs = P.C, P.st, {}
    R = history(st, P.keep, P.host, np.array(sorted(C.sname)), FS)
    story, arrays = C.pack(R["order"])
    arrays |= roads(st, P)
    say(f"街道 {len(arrays['re_a'])}区間")
    fams = {int(C.tree.root[t]): story["families"][x["family"]] for t, x in zip(sorted(C.tongues), story["tongues"])}
    last = st.folk.tongue[st.folk.dom]
    area = np.bincount(last, st.area, len(C.tree.par))
    for l in np.unique(last).tolist():
        g, r = C.tongues[l], int(C.tree.root[l])
        langs[l] = dict(name=g.name, kana=g.name, kind=g.kind, seat=g.seat, family=r, family_kana=fams[r], age=round(float(C.tree.age[r])), branched=round(float(C.tree.age[l])),
                        parent=int(C.tree.par[l]), speakers=float(C.speak[l]), area=float(area[l]), rules=g.rules[:4], words={k: g.words[k].replace("'", "") for k in "山 川 海 国 水 日 星 人 王 火".split() if k in g.words})
    js = dict(countries=[c and {**c, **deg(c["cap_cell"])} for c in P.countries], cities=[{**o, **deg(o["cell"]), "lang": langs[o["lang"]]["kana"]} for o in P.city],
              languages=langs, features=feats, population=P.pop_total,
              origin=dict(zip(("lon", "lat"), (float(np.rad2deg(P.L.m.lon[P.origin])), float(np.rad2deg(P.L.m.lat[P.origin]))))),
              farming=[dict(lon=float(np.rad2deg(P.L.m.lon[c])), lat=float(np.rad2deg(P.L.m.lat[c])), bp=round(b)) for c, b in P.centers])
    (out / "people.json").write_text(json.dumps(js, ensure_ascii=False, default=float), encoding="utf8")
    np.savez(out / "people.npz", country=P.country, lang=P.lang_fine, crop=w["crop"], dens=w["dens"], arrive=P.arrive, farm=P.farm,
             snaps=snapshots(st), cell=P.cell, keep=P.keep)
    (out / "story.json").write_text(json.dumps(dict(story, world=[[round(float(v), 4) for v in r] for r in st.eco.world]), ensure_ascii=False, default=float), encoding="utf8")
    np.savez_compressed(out / "story.npz", spot=spots(P), **{f"hist_{k}": v for k, v in R.items() if k not in ("contact", "order")}, **arrays)
    say(f"歴史: 国 {len(R['order'])}、君主 {len(arrays['rg_state'])}、出来事 {len(arrays['ev_y'])}")


def spots(P):
    """全球のマスごとに、町を置く場所の向き（単位ベクトルの32767倍）。町のないマスは、マスの中心。"""
    st = P.st
    x = st.L.m.pos_np.copy()
    k = np.flatnonzero(P.site >= 0)
    x[st.cell[k]] = P.fine.pos_np[P.site[k]]
    return np.round(x * 32767).astype(np.int16)


def snapshots(st, every=100):
    """100年ごとの、国の番号の図（確かめ用の絵に使う）。"""
    row, out = np.full(st.L.m.n, -1, np.int32), []
    for y in range(st.start + 1):
        a, b = st.log_at[y], st.log_at[y + 1]
        row[st.log_cell[a:b]] = st.log_own[a:b]
        if y % every == 0:
            out.append(row.copy())
    return np.stack(out)


def run_map(out: Path):
    """地図の画像と、ブラウザで見る地図 → atlas/"""
    from .atlas import run_atlas
    from .viewer import write_viewer
    say = _say(time.time())
    A, pc, pl = run_atlas(out, say)
    p = write_viewer(A, pc, pl)
    say(f"できあがり: {p}（{p.stat().st_size / 1e6:.0f} MB）")
