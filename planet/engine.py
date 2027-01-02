"""単独アプリ（app/）のための計算役。計算しながら、結果を1つのファイル（.planet）に書き足していく。

  uv run python -m planet.engine out/p1.planet --name アオバ --seed 7   # 大地の歴史から人と国まで計算する
  uv run python -m planet.engine out/s1.planet --from out/s1_v2     # 計算ずみのフォルダーを、アプリで見られる形にする

アプリがこのプログラムを裏で起動し、書きかけのファイルを読みながら表示する。通信はしない。
標準入力の1行目に初期設定（JSON、setting.py の項目）を、そのあと pause / resume / quit を書くと、止める・続ける・やめる。

ファイルの形: 先頭8文字 "PLANET01" のあとに、かたまりが並ぶ。かたまりは
  名前4文字、JSONの長さ u32、データの長さ u64、JSON（utf-8）、データ
JSON の arrays に、データの中の配列の名前・型・数・場所がある。配列は差分（d）と上下バイトの分離（s）をしてから zlib で縮めてある。
"""
from __future__ import annotations

import argparse
import json
import queue
import struct
import sys
import threading
import time
import traceback
import zlib
from concurrent.futures import ThreadPoolExecutor
from dataclasses import asdict
from pathlib import Path

import numpy as np

from .setting import HERE, Setting, use

MAGIC = b"PLANET01"
Z_STEP = 2.0                                                   # 標高の刻み m


class Stop(Exception):
    """やめるように言われた。"""


def pack(a: np.ndarray, delta: bool) -> tuple[bytes, int]:
    a = np.ascontiguousarray(a).ravel()
    if delta:
        a = np.diff(a, prepend=a.dtype.type(0))               # 整数は桁あふれしても、足し戻せば元に戻る
    b = a.view(np.uint8).reshape(-1, a.itemsize)
    return zlib.compress(b.T.tobytes() if a.itemsize > 1 else b.tobytes(), 1), len(a)


class Writer:
    """かたまりをファイルに書く。縮める作業は別スレッドで行い、計算を待たせない。"""

    def __init__(self, path: Path):
        path.parent.mkdir(parents=True, exist_ok=True)
        self.f = open(path, "wb")
        self.f.write(MAGIC)
        self.f.flush()
        self.pool = ThreadPoolExecutor(3)
        self.q: queue.Queue = queue.Queue(6)
        self.err = None
        self.th = threading.Thread(target=self._work, daemon=True)
        self.th.start()

    def add(self, tag: str, meta: dict, **arrays):
        """arrays: 名前 = 配列、または (配列, 差分をとるか)。"""
        if self.err:
            raise self.err
        jobs = []
        for k, v in arrays.items():
            a, d = v if isinstance(v, tuple) else (v, v.dtype.kind in "iu")
            assert a.dtype.kind in "iu" or not d
            jobs.append((k, a.dtype.str[1:], int(d), self.pool.submit(pack, a, d)))
        self.q.put((tag, meta, jobs))

    def _work(self):
        while (job := self.q.get()) is not None:
            try:
                tag, meta, jobs = job
                info, at, data = [], 0, []
                for k, t, d, r in jobs:
                    b, n = r.result()
                    info.append(dict(name=k, type=t, n=n, at=at, size=len(b), d=d))
                    data.append(b)
                    at += len(b)
                js = json.dumps(dict(meta, arrays=info), ensure_ascii=False, default=float).encode()
                self.f.write(b"".join([tag.encode(), struct.pack("<IQ", len(js), at), js, *data]))
                self.f.flush()
            except Exception as e:
                self.err = e
                return

    def close(self):
        self.q.put(None)
        self.th.join()
        self.f.close()
        if self.err:
            raise self.err


# ---- 立方体の6面の画素（Direct3D のキューブマップと同じ向き） ----------------
def cube_points(n: int, face: int) -> np.ndarray:
    u, v = np.meshgrid((np.arange(n) + 0.5) / n * 2 - 1, (np.arange(n) + 0.5) / n * 2 - 1)
    o = np.ones_like(u)
    p = np.stack([(o, -v, -u), (-o, -v, u), (u, o, v), (u, -o, -v), (u, -v, o), (-u, -v, -o)][face], -1).reshape(-1, 3)
    return p / np.linalg.norm(p, axis=1, keepdims=True)


class Cube:
    """格子 f の値を、1面 n×n の立方体の画像へ写す。"""
    _made: dict = {}

    def __init__(self, f, n):
        from .mesh import get_mesh
        m = get_mesh(f)
        self.n, tri, wt = n, [], []
        for k in range(6):
            a, b = m.locate(cube_points(n, k))
            tri.append(a), wt.append(b)
        self.tri, self.wt = np.concatenate(tri), np.concatenate(wt)
        self.near = self.tri[np.arange(len(self.tri)), self.wt.argmax(1)]

    @classmethod
    def get(cls, f, n):
        if (f, n) not in cls._made:
            cls._made[f, n] = cls(f, n)
        return cls._made[f, n]

    def linear(self, a):
        a = a.astype(np.float32)
        t, w = self.tri, self.wt
        return a[t[:, 0]] * w[:, 0] + a[t[:, 1]] * w[:, 1] + a[t[:, 2]] * w[:, 2]

    def nearest(self, a):
        return a[self.near]


def u8(a, k=1.0):
    return np.clip(np.rint(np.nan_to_num(a) * k), 0, 255).astype(np.uint8)


def height(z):
    return np.clip(np.rint(z / Z_STEP), -32000, 32000).astype(np.int16)


def rain8(p):
    """年降水量 m を、少ない所ほど細かく刻む。"""
    return u8(np.sqrt(np.clip(p, 0, 6.5)) * 100)


def temp16(t):
    return np.clip(np.rint(t * 100), -32000, 32000).astype(np.int16)


def quat(R):
    """回転行列 → 四元数 (x, y, z, w)。"""
    q = np.array([R[2, 1] - R[1, 2], R[0, 2] - R[2, 0], R[1, 0] - R[0, 1], 1 + np.trace(R)])
    if q[3] < 1e-6:
        i = int(np.argmax(np.diag(R)))
        v = R[:, i] + np.eye(3)[i]
        q = np.r_[v / np.linalg.norm(v), 0.0]
    return q / np.linalg.norm(q)


class Motion:
    """記録したコマの間に、それぞれのプレートがどれだけ回ったか。アプリはこれを使い、コマの間もなめらかに動かす。"""

    def __init__(self, T):
        from .mantle import rotation
        from .tectonics import NP
        self.T, self.NP, self.rot = T, NP, rotation
        self.R = None
        self.plate = T.plate.numpy()
        self.sum = np.tile(np.eye(3), (NP, 1, 1))              # はじめからの回転の合計（細かい模様をプレートに固定するため）
        self.mark()
        real = T._carry_events

        def carry(S, dt):                                      # 動かした直後に呼ばれる。このときの w が、動かすのに使った速度
            self.R = np.stack([S @ rotation(b * dt) for b in T.w])
            real(S, dt)
        T._carry_events = carry

    def mark(self):
        self.new = np.tile(np.eye(3), (self.NP, 1, 1))         # いまの番号ごとの、前のコマからの回転
        self.old = self.new.copy()                             # 前のコマの番号ごとの回転
        self.cur = np.arange(self.NP)

    def step(self):
        NP = self.NP
        p = self.T.plate.numpy()
        tab = np.bincount(self.plate * NP + p, minlength=NP * NP).reshape(NP, NP).astype(float)
        tab[np.arange(NP), np.arange(NP)] *= 4                 # 同じ番号が残っていれば、それを同じプレートとみなす
        frm = np.where(tab.sum(0) > 0, tab.argmax(0), np.arange(NP))
        to = np.where(tab.sum(1) > 0, tab.argmax(1), np.arange(NP))
        self.new = self.R[frm] @ self.new[frm]
        self.sum = self.R[frm] @ self.sum[frm]
        self.old = self.R[self.cur] @ self.old
        self.cur = to[self.cur]
        self.plate = p

    def take(self):
        q = lambda a: np.array([quat(r) for r in a], np.float32).ravel()
        r = dict(rot_new=q(self.new), rot_old=q(self.old), rot_sum=q(self.sum))
        self.mark()
        return r


CUBE_T, CUBE_C, CUBE_W = 512, 128, 2048                        # 立方体の1面の画素数: 大地の歴史、気候、できあがった世界


class Engine:
    def __init__(self, path: Path):
        self.w = Writer(path)
        self.paused = False
        self.quit = False
        self.ev_n = None

    # ---- 命令 -----------------------------------------------------------
    def listen(self):
        """標準入力の命令を待つ。読み取りで待ち続けると、Windows ではほかの部品（DLL）の読み込みまで止まるので、届いているときだけ読む。"""
        import ctypes
        import msvcrt
        import os
        k32 = ctypes.windll.kernel32
        h, n = ctypes.c_void_p(msvcrt.get_osfhandle(0)), ctypes.c_ulong()

        def loop():
            buf = b""
            while k32.PeekNamedPipe(h, None, 0, None, ctypes.byref(n), None):
                if not n.value:
                    time.sleep(0.05)
                    continue
                buf += os.read(0, n.value)
                *lines, buf = buf.split(b"\n")
                for c in (l.decode("utf8", "replace").strip() for l in lines):
                    if c in ("pause", "resume"):
                        self.paused = c == "pause"
                    elif c == "quit":
                        self.quit = True
                        return
            self.quit = True                                   # アプリが閉じると標準入力も閉じる
        threading.Thread(target=loop, daemon=True).start()

    def check(self):
        while self.paused and not self.quit:
            time.sleep(0.05)
        if self.quit:
            raise Stop

    def note(self, text):
        self.w.add("NOTE", dict(text=text))

    def grid(self, f, n):
        """格子から立方体への対応表。アプリはこれを使い、GPUで格子の値を絵に写す。"""
        c = Cube.get(f, n)
        o = np.argsort(-c.wt, 1)
        t, w = np.take_along_axis(c.tri, o, 1), np.take_along_axis(c.wt, o, 1)          # 1つ目が一番近い点
        self.w.add("GRID", dict(f=f, cube=n, cells=10 * f * f + 2), a=t[:, 0], b=t[:, 1], c=t[:, 2],
                   wa=np.rint(w[:, 0] * 65535).astype(np.uint16), wb=np.rint(np.clip(w[:, 1], 0, 1) * 65535).astype(np.uint16))

    def tick(self, y):
        """国の計算の途中で呼ばれる。中止・一時停止の命令を見て、進みを知らせる。"""
        self.check()
        if y % 100 == 0:
            self.note(f"国家の興亡を計算中… {5000 - y}年前")

    # ---- 第1章 大地 -----------------------------------------------------
    def frame(self, T, mot):
        from .debugview import mantle_fields
        from .mesh import get_mesh
        g, s = T.ages, T.surface
        z = T.z.numpy() - T.sea
        kind = T.kind.numpy()
        hc = T.hc.numpy() + T.sed.numpy()
        x = np.sin(g.m.lat)
        sl = s.t0 + (np.interp(x, g.x, g.T) - s.zonal)
        rain = s.rain * np.clip(1 + 0.025 * (g.mean - 15), 0.05, 2)
        a, b, h = mantle_fields(T)
        ev = T.event_list()
        st = {k: (round(v, 5) if isinstance(v, float) else v) for k, v in T.stats().items()}
        p = T.mantle.path(60.0)[::3]
        st["path"] = np.round(np.degrees(np.c_[np.arctan2(p[:, 1], p[:, 0]), np.arcsin(np.clip(p[:, 2], -1, 1))]), 1).ravel().tolist()
        st["marks"] = [v for e in ev if "lon" in e and T.t - e["t"] < 60 for v in (e["id"], e["lon"], e["lat"])]
        T.perils.jolt = T.perils.puff = 0.0                       # 次の記録までの、一番大きい変化を測り直す
        if (now := [(e["text"], e.get("then")) for e in ev]) != self.ev_n:      # 増えたか、続いていた極移動が終わった
            self.ev_n = now
            self.w.add("EVNT", dict(events=[{k: v for k, v in e.items() if k in ("id", "t", "kind", "text", "lon", "lat", "why", "luck", "then", "rate", "size")} for e in ev]))
        assert g.m.f == get_mesh(64).f
        self.w.add("FRAM", dict(st, ago=T.par.t_total - T.t), z=height(z), plate=(T.plate.numpy().astype(np.uint8), False),
                   kind=((kind + 2 * T.btype.numpy()).astype(np.uint8), False), age=u8(T.age.numpy()), crust=u8(hc, 3.0),
                   prov=(T.prov.numpy().astype(np.uint8), False), temp=temp16(sl), rain=rain8(rain),
                   slab=u8(a, 255), deep=u8(b, 255), hot=u8(h, 255), **{k: (v, False) for k, v in mot.take().items()})

    def tectonics(self, f, seed, total, every):
        """慣らし期間（時刻が負）も記録する。はじめの大陸がどう動き出したかを見られるように。"""
        from .pipeline import make_tectonics
        mot = None

        def begin(T):
            nonlocal mot
            self.grid(f, CUBE_T if f >= 256 else 2 * f)
            self.grid(64, CUBE_C)
            mot = Motion(T)
            self.frame(T, mot)

        def warm_up(T):
            self.check()
            if int(T.t) % 5 == 0:
                self.note("プレートの沈み込みを計算中…" if T.t < 0 else "")
            mot.step()
            if T.step_no % every == 0:
                self.frame(T, mot)
        self.note("計算を準備中…")
        T = make_tectonics(f, seed, total, watch=warm_up, begin=begin)
        self.note("")
        while T.t < total:
            self.check()
            T.step()
            mot.step()
            if T.step_no % every == 0 or T.t >= total:                 # 最後のコマは必ず残す
                self.frame(T, mot)
        return T

    # ---- 第2章 氷期 -----------------------------------------------------
    def ice_frame(self, r, label, cool, sea):
        self.check()
        n, c = min(1024, r.f * 2), 256
        C, K = Cube.get(r.f, n), Cube.get(r.f, c)
        z = r.z.numpy()
        s2 = np.sin(np.arcsin(np.clip(np.concatenate([cube_points(c, k)[:, 2] for k in range(6)]), -1, 1))) ** 2
        t = K.linear(r.t.numpy() + 6.0 * r.tz.numpy() / 1000) - cool * (0.55 + 1.35 * s2)          # 海面の高さでの気温
        land = r.land_at(sea)
        rows = [["陸地", f"{land:.1%}"], ["海面", f"現在比 −{-sea:.0f} m" if sea < 0 else "現在と同じ"]]
        self.w.add("FINE", dict(label=label, sea=sea, cool=cool, cube=n, cubec=c, rows=rows), z=height(C.linear(z) - sea), temp=temp16(t), rain=rain8(K.linear(r.p.numpy())))

    # ---- 第3章とできあがった世界 ----------------------------------------
    def world(self, out: Path):
        from .atlas import AGE, PASTEL, color_graph, fill_gaps
        from .mesh import get_mesh
        from .people import FS
        W, P, K, D = (np.load(out / f"{n}.npz") for n in ("world", "people", "climate", "tect"))
        js = json.loads((out / "people.json").read_text(encoding="utf8"))
        f, n = int(W["f"]), CUBE_W if int(W["f"]) >= 1024 else 2 * int(W["f"])
        m, C = get_mesh(f), Cube.get(f, n)
        self.note("世界地図を仕上げ中…")
        z, sea, ice, lake = W["z"].astype(np.float32), W["sea"], W["ice"], W["lake"]
        fc = int(K["f"])
        c = 512
        G = Cube.get(fc, c)
        arrive = P["arrive"].astype(np.float32)
        ma = get_mesh(128)
        ok, v = arrive > 0, np.maximum(arrive, 0)
        for _ in range(4):                                     # 海岸の外側まで値をのばして、色のにじみを防ぐ
            q = np.where(ma.nb_np >= 0, np.where(ok[ma.nb_np], v[ma.nb_np], 0), 0).sum(1)
            k = np.where(ma.nb_np >= 0, ok[ma.nb_np], False).sum(1)
            new = ~ok & (k > 0)
            v[new] = q[new] / k[new]
            ok |= new

        def names(a):
            """番号の図。海のマスの番号のない所は、となりの番号で埋めておく（海岸線のすき間を防ぐ）。"""
            a = a.astype(np.int32).copy()
            a[(a < 0) & sea] = -2
            for _ in range(3):
                gap = np.flatnonzero(a == -2)
                q = np.where(m.nb_np[gap] >= 0, a[m.nb_np[gap]], -2).max(1)
                a[gap] = np.where(q >= 0, q, -2)
            return C.nearest(np.where(a < 0, 0, a + 1).astype(np.uint16))
        lang = P["lang"]
        keys = np.array(sorted(int(k) for k in js["languages"]))
        li = np.where(lang >= 0, np.searchsorted(keys, np.maximum(lang, 0)), -1)
        country = P["country"]
        R = None
        if (out / "story.npz").exists():                      # 国の移り変わり。同じ国は、最後の地図でも同じ色
            R = dict(np.load(out / "story.npz"))
            ccol = R["hist_rgb"][1:len(P["keep"]) + 1]
        else:
            ccol = PASTEL[color_graph(country, m.nb_np, int(country.max()) + 1)]
        fam = np.array([js["languages"][str(k)]["family"] for k in keys])
        plate = np.unique(D["c_plate"], return_inverse=True)[1].astype(np.int32)
        fp = int(D["f"])
        pcol = PASTEL[color_graph(plate, get_mesh(fp).nb_np, int(plate.max()) + 1)]
        # 川: 中点から中点へ、流れの向きに少しずつ太くなる線分
        q, rec = W["q"], W["rec"]
        ids = np.flatnonzero((q > 120.0) & ~sea & (ice <= 0))
        ids = ids[rec[ids] != ids]
        nx = rec[ids]
        x = m.pos_np.astype(np.float32)
        mid = lambda a, b: (x[a] + x[b]) / np.linalg.norm(x[a] + x[b], axis=1, keepdims=True)
        nn = rec[nx]
        end = sea[nx] | (nn == nx)
        far = np.where(end[:, None], x[nx], mid(nx, nn))
        riv = np.concatenate([mid(ids, nx), x[nx], far, q[ids][:, None].astype(np.float32)], 1).astype(np.float32)
        riv = riv[np.argsort(-riv[:, 9])]
        center = self._centers(m, country, int(country.max()) + 1)
        for a, k in zip(js["countries"], center):
            if a:
                a["x"], a["y"] = round(float(np.rad2deg(m.lon[k])), 2), round(float(np.rad2deg(m.lat[k])), 2)
                a["langs"] = "、".join(a.get("langs", [])[:3])
        L = [js["languages"][str(k)] for k in keys]
        meta = dict(cube=n, cubec=c, drop=float(W["drop"]), population=js["population"],
                    countries=[a and {k: a[k] for k in ("kana", "yomi", "mean", "kind", "area", "pop", "capital", "founded", "langs", "folk", "ruler", "x", "y") if k in a} for a in js["countries"]],
                    cities=[{k: a[k] for k in ("kana", "yomi", "mean", "kind", "pop", "capital", "country", "lang", "at", "lon", "lat") if k in a} for a in js["cities"]],
                    langs=[dict(kana=l["kana"], family=l["family_kana"], speakers=l["speakers"], age=l["age"]) for l in L],
                    features=[{k: (round(a[k], 3) if isinstance(a[k], float) else a[k]) for k in ("kind", "kana", "yomi", "mean", "lon", "lat", "area", "angle", "flow", "length", "hist") if k in a} for a in js["features"]],
                    origin=js["origin"], farming=js["farming"], rivers=len(riv),
                    seacells=float(sea.mean()))
        # 湖は水面の高さが底より上なので、標高はそのまま、湖の印を別に持つ
        self.w.add("WRLD", meta, z=height(C.linear(z)), sea=u8(C.linear(sea), 255), ice=u8(C.linear(ice > 0), 255), lake=u8(C.linear((lake > 0) & ~sea), 255),
                   salt=u8(G_near(C, W["salt"]), 255), wet=u8(C.linear(W["wet"] & ~sea & (lake <= 0)), 255), biome=(C.nearest(W["biome"]), False),
                   country=(names(country), False), lang=(names(li), False), plate=((Cube.get(fp, n).nearest(plate) + 1).astype(np.uint16), False),
                   dens=u8(np.sqrt(np.clip(C.linear(P["dens"]), 0, None)) * 50), temp=temp16(G.linear(K["T_sl"].mean(0))), rain=rain8(G.linear(K["P"].mean(0) * 0.365)),
                   arrive=u8(np.sqrt(Cube.get(128, c).linear(v)) * 1.0), ccol=(ccol, False), fam=fam.astype(np.uint16), pcol=(pcol, False), rivers=(riv, False))
        if R:
            story = json.loads((out / "story.json").read_text(encoding="utf8"))
            self.w.add("HIST", dict(steps=len(R["hist_states"]), dt=1, start=story["start"], cells=get_mesh(FS).n, cube=n),
                       map=(names(P["cell"]), False), **{k: (R["hist_" + k], False) for k in ("at", "cell", "own", "mon", "rgb", "states", "cities", "top") if "hist_" + k in R})
            self.w.add("STOR", story, spot=(R.pop("spot"), False),
                       **{k: (v, k not in ("text", "fk_rgb", "fm_rgb")) for k, v in R.items() if not k.startswith("hist_")})
        self.note("")

    @staticmethod
    def _centers(m, ids, n):
        """国の名前を置く場所（重心に一番近い、その国のマス）。"""
        x, k = m.pos_np, np.flatnonzero(ids >= 0)
        c = np.stack([np.bincount(ids[k], x[k, i], n) for i in range(3)], 1)
        c /= np.linalg.norm(c, axis=1, keepdims=True) + 1e-12
        s = (x[k] * c[ids[k]]).sum(1)
        o = np.lexsort((-s, ids[k]))
        u, first = np.unique(ids[k][o], return_index=True)
        r = np.zeros(n, int)
        r[u] = k[o][first]
        return r

    # ---- 全体 -----------------------------------------------------------
    def run(self, o):
        from . import pipeline as pl
        seed = HERE.number()
        self.w.add("META", dict(version=2, number=seed, f=o.f, fine=o.fine, zstep=Z_STEP, run_in=pl.RUN_IN, **asdict(HERE)))
        # 計算は何十分も続く。途中でプログラムが更新されても止まらないよう、後の章で使うものも、ここで全部読みこむ
        from . import atlas, chronicle, debugview, earth, folk, native, people, places, quake, realms, refine, roads, season, state, unions, church, world  # noqa: F401
        if o.source:
            self.world(o.source)
        else:
            T = self.tectonics(o.f, seed, HERE.total, o.every)
            if not o.no_story:
                out = o.out or Path(o.file).with_suffix("")
                out.mkdir(parents=True, exist_ok=True)
                T.save(out / "tect.npz")
                (out / "setting.json").write_text(json.dumps(asdict(HERE), ensure_ascii=False, indent=1), encoding="utf8")
                self.note("氷河期と細かい地形を計算中…")
                pl.run_terrain(out, seed, o.fine, on_frame=self.ice_frame)
                for text, f in (("気候と川を計算中…", lambda: pl.run_world(out)), ("人類の拡散と国家の形成を計算中…", lambda: pl.run_people(out, seed, self.tick))):
                    self.check()
                    self.note(text)
                    f()
                self.world(out)
        self.w.add("DONE", {})


def first_line() -> str:
    """標準入力の1行目。続きの命令を読みすぎないよう、1文字ずつ読む。"""
    import os
    b = b""
    while (c := os.read(0, 1)) not in (b"", b"\n"):
        b += c
    return b.decode("utf8")


def G_near(C, a):
    return C.nearest(a.astype(np.uint8))


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("file", type=Path, help="書き出すファイル（.planet）")
    a.add_argument("--name", default="", help="惑星の名前")
    a.add_argument("--seed", default="", help="好きな文字や数字。名前と合わせて乱数を決める")
    a.add_argument("--set", nargs="*", default=[], metavar="項目=値", help="そのほかの初期設定（setting.py の項目）")
    a.add_argument("--f", type=int, default=256, help="大地の歴史の格子（256=約30km、128=約60km）")
    a.add_argument("--fine", type=int, default=1024, help="目的の時代の格子（1024=約7.5km）")
    a.add_argument("--total", type=float, default=1000, help="大地の歴史の長さ（百万年）")
    a.add_argument("--every", type=int, default=2, help="何ステップごとに記録するか")
    a.add_argument("--no-story", action="store_true", help="大地の歴史だけで止める")
    a.add_argument("--from", dest="source", type=Path, help="計算ずみのフォルダーから作る")
    a.add_argument("--out", type=Path, help="途中の結果を置くフォルダー（既定はファイルと同じ名前）")
    a.add_argument("--stdin", action="store_true", help="標準入力から命令を受ける（アプリが使う）")
    o = a.parse_args()
    d = dict(name=o.name, seed=o.seed, total=o.total) | dict(s.split("=", 1) for s in o.set)
    if o.stdin:                                                # アプリからは、名前に何が入っていてもよいように標準入力で受ける
        d |= (js := json.loads(first_line()))
        o.f, o.fine, o.every = (int(js.get(k, getattr(o, k))) for k in ("f", "fine", "every"))
    if o.source and (p := o.source / "setting.json").exists():
        d = json.loads(p.read_text(encoding="utf8"))
    use(Setting.of(d))
    E = Engine(o.file)
    if o.stdin:
        E.listen()
    code = 0
    try:
        E.run(o)
    except Stop:
        pass
    except Exception as e:
        traceback.print_exc()
        E.w.add("FAIL", dict(text=f"エラーで止まりました: {e}"))
        code = 1
    E.w.close()
    return code


if __name__ == "__main__":
    sys.exit(main())
