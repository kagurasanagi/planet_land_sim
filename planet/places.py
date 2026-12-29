"""地形の区分けと名前: 大陸・島・山脈・砂漠・平原・森・湿原・氷原・海・湖・川。

名前はその土地の言語で付ける。住む人の言葉が替わると、名前も移り変わる（names.py の history）。
"""
from __future__ import annotations

import numpy as np
from scipy.sparse.csgraph import connected_components, dijkstra
from scipy.cluster.vq import kmeans2

from .mesh import R_KM
from .names import AVOID, STAY, label


def components(P, mask, least):
    """つながったかたまり（大きい順）。"""
    n, comp = connected_components(P._sub(mask), directed=False)
    size = np.bincount(comp[mask], minlength=n)
    return [np.flatnonzero((comp == k) & mask) for k in np.argsort(-size) if size[k] >= least]


def split(P, cells, most, rng):
    """大きすぎるかたまりを、まとまりごとに分ける。"""
    k = int(np.ceil(len(cells) / most))
    if k <= 1:
        return [cells]
    lab = kmeans2(P.L.m.pos_np[cells], k, minit="++", seed=rng)[1]
    return [cells[lab == i] for i in range(k) if (lab == i).sum() > 8]


class Places:
    def __init__(self, P):
        self.P, self.L, self.rng = P, P.L, P.rng
        self.out, self.used = [], set()
        self.fine = P.fine
        self.at = P.st.pos                                              # 人の住むマスの場所
        self.count = 0

    def center(self, cells, L=None):
        """かたまりの中で、真ん中に一番近いマス。"""
        x = (L or self.L).m.pos_np[cells]
        c = x.mean(0)
        return cells[np.argmax(x @ c)]

    def name(self, pos, head, suffix, stay=None):
        """一番近い、人の住む所の言葉で名づける。戻り値: 最後の名と、移り変わり（年前, 名, よみ, 意味, 言語, 起こり）。"""
        C, st = self.P.C, self.P.st
        k = int(np.argmax(self.at @ pos))
        g = C.N.rng(6, self.count)
        self.count += 1

        def make(t, g):
            for _ in range(12):
                n = C.N.feature(t, g, head, self.used)
                if label(n, suffix) not in AVOID:                          # 地球の有名な地名と同じにしない
                    break
            self.used.add(n.text)
            return n
        h = C.N.history(C.line(k), make, STAY.get(suffix, -1.8) if stay is None else stay, g)
        rows = [[int(st.start - y) if i else 99999, label(n, suffix), n.yomi, n.mean, int(n.lang), int(how)] for i, (y, n, how) in enumerate(h)]
        return h[-1][1], rows

    def add(self, kind, suffix, cells, head, area=None, **kw):
        L = self.L
        c = self.center(cells)
        x = L.m.pos_np[c]
        n, hist = self.name(x, head, suffix)
        # 名前の向き: かたまりの長い方向
        e = np.array([-x[1], x[0], 0.0])
        e /= np.linalg.norm(e) + 1e-9
        q = np.cross(x, e)
        d = L.m.pos_np[cells] - x
        u, v = d @ e, d @ q
        ang, wide = 0.0, 0.0
        if len(cells) > 5:
            ev, vec = np.linalg.eigh(np.cov(u, v))
            ang = float(np.rad2deg(np.arctan2(vec[1, 1], vec[0, 1])))
            ang = (ang + 90) % 180 - 90
            wide = float(np.sqrt(max(ev[1], 0) * 12) * R_KM)
            if ev[1] < 2.0 * ev[0]:
                ang = 0.0
        self.out.append(dict(kind=kind, name=n.roman, kana=hist[-1][1], hist=hist, lon=float(np.rad2deg(np.arctan2(x[1], x[0]))),
                             lat=float(np.rad2deg(np.arcsin(x[2]))), area=float(area if area is not None else L.area[cells].sum()),
                             angle=ang, length=wide, **kw))

    def land_features(self):
        P, L, rng, w = self.P, self.L, self.rng, self.P.w
        par = P.L.par
        # 大陸と島
        for c in components(P, L.land, 6)[:45]:
            a = L.area[c].sum()
            if a > 5e6:
                self.add("大陸", "大陸", c, "国", a)
            else:
                self.add("島", "島", c, "島", a)
        # 山脈
        top = np.full(L.m.n, -1e9, np.float32)
        np.maximum.at(top, par, np.where(w["sea"], -1e9, w["z"]).astype(np.float32))
        mt = L.land & ((L.relief > 260) | (L.elev > 1900))
        for c in components(P, mt, 14)[:60]:
            for s in split(P, c, 300, rng):
                k = s[np.argmax(top[s])]
                x = L.m.pos_np[k]
                self.add("山脈", "山脈", s, "山", height=float(top[k]), peak=self.name(x, "山", "山")[1][-1][1],
                         peak_lon=float(np.rad2deg(np.arctan2(x[1], x[0]))), peak_lat=float(np.rad2deg(np.arcsin(x[2]))))
        flat = L.land & ~mt
        for kind, bs, suf, head, least, most, cap in (("砂漠", (15, 16), "砂漠", "砂", 40, 1300, 24), ("平原", (12, 13), "平原", "野", 50, 900, 20),
                                                      ("平原", (3,), "平原", "野", 60, 900, 14), ("森", (1, 2, 4, 5, 6, 7, 8), "大森林", "森", 50, 700, 20),
                                                      ("凍土", (14, 17), "凍原", "氷", 60, 900, 8)):
            k = 0
            for c in components(P, flat & np.isin(L.biome, bs), least):
                for s in split(P, c, most, rng):
                    if k < cap:
                        self.add(kind, suf, s, head)
                        k += 1
        for c in components(P, L.land & (L.wet > 0.35), 7)[:30]:
            self.add("湿原", "湿原", c, "沼")
        for c in components(P, L.land & (L.ice > 0.5), 5)[:16]:
            self.add("氷原", "氷床" if len(c) > 60 else "氷原", c, "氷")

    def seas(self):
        """海を、岸からの距離の山ごとに分ける。広いものは洋、せまいものは海や湾。"""
        P, L = self.P, self.P.S
        m = L.m
        big = components_of(P, ~L.land, L)
        sea = np.zeros(m.n, bool)
        for c in big:
            if len(c) >= 12:
                sea[c] = True
        g = L.graph(np.where(sea, 1.0, np.inf))
        shore = np.flatnonzero(sea & (L.land[np.maximum(m.nb_np, 0)]).any(1))
        d = dijkstra(g, indices=shore, min_only=True)
        d[~sea | ~np.isfinite(d)] = -1
        seeds = []
        free = d.copy()
        while len(seeds) < 60:
            c = int(free.argmax())
            if free[c] < 230:
                break
            seeds.append(c)
            r = dijkstra(g, indices=c, limit=max(2.1 * d[c], 900))
            free[np.isfinite(r)] = -1
        # 深い所ほど通りやすくして、せまい海峡で境ができるようにする
        cost = np.where(sea, 1 + 2500 / (d + 200), np.inf)
        dist, _, src = dijkstra(L.graph(cost), indices=np.array(seeds), min_only=True, return_predecessors=True)
        for s in seeds:
            c = np.flatnonzero((src == s) & sea)
            if len(c) == 0:
                continue
            a = L.area[c].sum()
            keep, self.L = self.L, L
            closed = np.mean(d[c] < 350)
            self.add("洋" if a > 2.0e7 else "海", "洋" if a > 2.0e7 else "湾" if a < 7e5 and closed > .8 else "海", c, "海", a)
            o = self.out[-1]
            x = m.pos_np[s]                                              # 名前は一番広い所に置く
            o.update(lon=float(np.rad2deg(np.arctan2(x[1], x[0]))), lat=float(np.rad2deg(np.arcsin(x[2]))), angle=0.0)
            self.L = keep

    def lakes(self):
        m, w = self.fine, self.P.w
        from .label import label
        import warp as wp
        lk = w["lake"] > 0
        lab = label(m, m.array(lk.astype(np.int32), wp.int32)).numpy()
        ids = np.flatnonzero(lk)
        u, inv = np.unique(lab[ids], return_inverse=True)
        a = np.bincount(inv, m.area_np[ids]) * R_KM ** 2
        for k in np.argsort(-a)[:40]:
            c = ids[inv == k]
            if a[k] < 4000:
                break
            x = m.pos_np[c].mean(0)
            x = m.pos_np[c[np.argmax(m.pos_np[c] @ x)]]
            salt = bool(w["salt"][c].mean() > 0.5)
            n, hist = self.name(x, "湖", "塩湖" if salt else "湖", 0.8)
            self.out.append(dict(kind="湖", name=n.roman, kana=hist[-1][1], hist=hist, lon=float(np.rad2deg(np.arctan2(x[1], x[0]))),
                                 lat=float(np.rad2deg(np.arcsin(x[2]))), area=float(a[k]), depth=float(w["lake"][c].max()), angle=0.0, length=0.0))

    def rivers(self, most=70):
        """河口から、流域の広いほうへさかのぼって本流をたどる。"""
        m, w = self.fine, self.P.w
        q, rec, acc = w["q"], w["rec"], w["acc"]
        sea = w["sea"]
        act = np.flatnonzero(~sea & (q > 30))
        up = np.full(m.n, -1, np.int64)                                 # いちばん大きい支流
        o = act[np.argsort(q[act])]
        o = o[rec[o] != o]
        up[rec[o]] = o
        # 出口（内陸の盆地をふくむ）と、本流に合わさる大きな支流
        r = rec[act]
        mouth = act[sea[r] | (r == act) | (rec[r] == r)]
        trib = act[(up[r] != act) & ~sea[r] & (r != act) & (q[act] > 900)]
        cand = np.r_[mouth, trib]
        cand = cand[np.argsort(-q[cand])][:600]
        got = []
        for s in cand:
            path = [int(s)]
            while up[path[-1]] >= 0 and len(path) < 5000:
                path.append(int(up[path[-1]]))
            x = m.pos_np[path]
            km = float(np.linalg.norm(np.diff(x, axis=0), axis=1).sum() * R_KM) * 1.25       # 細かい蛇行の分
            got.append((km * float(q[s]) ** 0.35, km, path))
        got.sort(key=lambda t: -t[0])
        for _, km, path in got[:most]:
            if km < 350:
                continue
            land = [c for c in path if w["lake"][c] <= 0] or path
            c = land[int(len(land) * 0.35)]
            a, b = land[max(int(len(land) * 0.35) - 6, 0)], land[min(int(len(land) * 0.35) + 6, len(land) - 1)]
            n, hist = self.name(m.pos_np[c], "川", "川", STAY["大河"] if km > 2500 else 0.4 if km > 1200 else STAY["川"])
            dx = (m.lon[a] - m.lon[b] + np.pi) % (2 * np.pi) - np.pi
            ang = np.rad2deg(np.arctan2(m.lat[a] - m.lat[b], dx * np.cos(m.lat[c])))
            step = max(1, len(path) // 60)
            self.out.append(dict(kind="川", name=n.roman, kana=hist[-1][1], hist=hist, lon=float(np.rad2deg(m.lon[c])), lat=float(np.rad2deg(m.lat[c])),
                                 length=km, flow=float(q[path[0]]), basin=float(acc[path[0]]), angle=float((ang + 90) % 180 - 90),
                                 path=[[round(float(np.rad2deg(m.lon[i])), 2), round(float(np.rad2deg(m.lat[i])), 2)] for i in path[::step]]))

    def run(self):
        self.land_features()
        self.seas()
        self.lakes()
        self.rivers()
        return self.out


def components_of(P, mask, L):
    n, comp = connected_components(P._sub(mask, L), directed=False)
    size = np.bincount(comp[mask], minlength=n)
    return [np.flatnonzero((comp == k) & mask) for k in np.argsort(-size) if size[k] > 0]
