"""人類の拡散・農耕・言語・国・都市。自然環境が決まったあとに計算する（自然には影響しない）。

  1. 土地の評価 : 通りにくさ（山・砂漠・氷・密林・湿地・海）、農耕の向き、養える人口
  2. 人類の拡散 : 6万年前に1か所から、一番早い道で広がる。氷期の陸の橋も使う。海を渡るのは後の時代
  3. 農耕       : 何か所かで独立に始まり、気候の似た土地へ速く広がる
  4. 言語       : 空き地を埋めながら枝分かれする（Gavin et al. 2017）。ここで作るのは、5000年前の地図
  5. 国と民族   : 5000年前から1年ずつ（nations.py）。言語の広がり・分岐・交替も、この中で起こる
  6. 名づけ     : 歴史が決まった後で、言語・民族・国・君主・町に名を付ける（chronicle.py）
  7. 国境と都市 : 細かい格子の上で、通りにくい所（尾根・大河・海）が境になるように広げる
"""
from __future__ import annotations

import heapq
import time

import numpy as np
import warp as wp
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components, dijkstra
from scipy.spatial import cKDTree

from .mesh import DEV, R_KM, get_mesh, nearest_cell
from .economy import resources
from .nations import Nations
from .quake import hazard

wp.set_module_options({"enable_backward": False})
FL, FS = 128, 64                       # 言語の格子（約60km）と、国の格子（約120km。論文のマスは100km）
#               海 雨林 季節林 サバ 照葉 落葉 混交 針葉 タイガ 寒混 寒落 低木 暖草 冷草 ツンド 砂漠 半砂 極砂 氷
WALK = np.array([0, 2.6, 2.0, 1.15, 1.5, 1.4, 1.5, 1.6, 1.9, 1.8, 2.0, 1.2, 1.0, 1.0, 2.2, 3.6, 2.2, 8.0, 40.0])
GRASS = (12, 13)


def parents(f: int, fc: int) -> np.ndarray:
    """細かい格子の点ごとに、一番近い粗い格子の点。"""
    a, b = get_mesh(f), get_mesh(fc)
    s, sid = b._seeds
    out = a.zeros(wp.int32)
    tri = cKDTree(s.numpy()).query(a.pos_np, workers=4)[1]
    st = a.array(sid.numpy()[tri].astype(np.int32), wp.int32)
    wp.launch(k_parent, a.n, [a.pos, st, b.pos, b.nb, out], device=DEV)
    return out.numpy()


@wp.kernel
def k_parent(p: wp.array(dtype=wp.vec3), start: wp.array(dtype=wp.int32), pos: wp.array(dtype=wp.vec3),
              nb: wp.array2d(dtype=wp.int32), out: wp.array(dtype=wp.int32)):
    i = wp.tid()
    out[i] = nearest_cell(p[i], start[i], pos, nb)


SAIL = 3.0                                              # 船で広がる速さ km/年。ラピタの人々は年7〜9kmほど（約4500kmを500〜600年。Kirch & Hunt 1988）。それより控えめに、自分で決めた値


class Land:
    """粗い格子にまとめた土地の情報。"""

    def __init__(self, w: dict, fc: int):
        f = int(w["f"])
        self.f, self.m = fc, get_mesh(fc)
        m = self.m
        self.par = p = parents(f, fc)
        n = np.bincount(p, minlength=m.n).astype(float)
        mean = lambda v: np.bincount(p, v, m.n) / np.maximum(n, 1)
        self.landf = mean(~w["sea"])
        land = ~w["sea"]
        nl = np.maximum(np.bincount(p, land, m.n), 1)
        lm = lambda v: np.bincount(p, np.where(land, v, 0), m.n) / nl
        z = w["z"]
        self.elev = lm(z)
        self.relief = np.sqrt(np.maximum(lm(z.astype(float) ** 2) - self.elev ** 2, 0))
        self.bio = np.stack([lm(b) for b in w["bio"]])
        self.wet, self.lake, self.ice = lm(w["wet"]), lm(w["lake"] > 0), lm(w["ice"] > 0)
        self.crop, self.dens = lm(w["crop"]), lm(w["dens"])
        self.drop = float(w.get("drop", 120.0))                       # 氷期に海面が下がる深さ m
        self.bridge = mean(z > -self.drop)                           # そのときの陸の割合（陸の橋）
        self.q = np.zeros(m.n, np.float32)
        np.maximum.at(self.q, p[land], np.where(w["lake"] > 0, 0, w["q"])[land])
        cnt = np.zeros((m.n, 19), np.int32)
        np.add.at(cnt, (p[land], w["biome"][land]), 1)
        cnt[:, 0] = 0
        self.biome = cnt.argmax(1)
        self.land = (self.landf > 0.35) & (cnt.sum(1) > 0)
        self.sea_near = (~self.land)[np.maximum(m.nb_np, 0)].any(1) & self.land
        self.area = m.area_np * R_KM ** 2
        # 1kmあたりの通りにくさ（草原=1）
        c = WALK[self.biome] * (1 + self.relief / 300) + 2.5 * self.wet + 1.5 * self.lake + 25 * self.ice
        c = np.where((self.q > 400) & (self.biome > 0), np.minimum(c, 1.0 + self.relief / 300), c)       # 川ぞいは通りやすい
        self.walk = np.where(self.sea_near, 0.9, 1.0) * c

    def graph(self, cost, extra=None):
        """隣どうしの移動の手間（km 相当）のグラフ。"""
        m = self.m
        i = np.repeat(np.arange(m.n), 6)
        j = m.nb_np.ravel()
        k = j >= 0
        i, j = i[k], j[k]
        d = np.linalg.norm(m.pos_np[i] - m.pos_np[j], axis=1) * R_KM
        w = d * 0.5 * (cost[i] + cost[j])
        if extra is not None:
            w = w * extra(i, j)
        ok = np.isfinite(w)
        return coo_matrix((w[ok], (i[ok], j[ok])), shape=(m.n, m.n)).tocsr()


def monthly(clim, L: Land):
    """国の格子での、月ごとの気温（℃）と降水量（mm/日）。(12か月 × マス) が2つ。1月が0番。"""
    p = parents(int(clim["f"]), L.f)
    n = np.maximum(np.bincount(p, minlength=L.m.n), 1)
    mean = lambda a: np.stack([np.bincount(p, v, L.m.n) / n for v in a]).astype(np.float32)
    return mean(clim["T_sl"]) - 6.0 * np.maximum(L.elev, 0) / 1000, mean(clim["P"])


def suitability(w: dict):
    """細かい格子での、農耕の向き（0〜1）と、人口密度（人/km2、産業化より前）。"""
    b = w["bio"]
    z = w["z"]
    m = get_mesh(int(w["f"]))
    s = np.zeros(m.n, np.float32)
    for k in range(6):
        q = np.where(m.nb_np[:, k] >= 0, m.nb_np[:, k], np.arange(m.n))
        s += np.abs(z[q] - z) / 6
    ramp = lambda v, a, c: np.clip((v - a) / (c - a), 0, 1)
    heat = ramp(b[4], 700, 2200)
    water = ramp(b[6], 0.22, 0.6)
    river = np.zeros(m.n, np.float32)
    big = w["q"] > 250
    river[big] = np.clip(np.log10(w["q"][big] / 250) + 0.5, 0, 1)
    for _ in range(2):                                              # 川のとなりのマスまで水を引ける
        r = river.copy()
        for k in range(6):
            q = m.nb_np[:, k]
            r = np.maximum(r, np.where(q >= 0, river[q] * 0.6, 0))
        river = r
    water = np.maximum(water, river * 0.95)
    leach = 1 - 0.55 * ramp(b[6], 0.9, 0.99) * ramp(b[0], 20, 24)       # 熱帯雨林の土はやせている
    crop = heat * water * np.exp(-s / 160) * leach * np.where(w["wet"], 0.45, 1.0) * np.where(z > 3500, 0.2, 1.0)
    crop = np.where((w["biome"] == 0) | (w["biome"] == 18) | (w["lake"] > 0), 0, crop).astype(np.float32)
    grass = np.isin(w["biome"], (3, 11, 12, 13, 16))
    wild = 0.02 + 0.10 * b[7] / 1000
    dens = np.where(w["biome"] == 0, 0, 10 * crop ** 1.2 + 0.4 * grass + wild) * (w["biome"] != 18) * (w["lake"] <= 0)
    return crop, dens.astype(np.float32)


# ======================================================================
# 言語の区域
def partition(cells, order, pop, cap, L: Land, rng, pred=None):
    """空き地を埋めて区域に分ける。戻り値: 区域の番号（-1=対象外）、親の区域、始まりの年代の順番に使った値。

    order の小さいマスから始め、cap() で決めた人口に達するまで、通りやすい隣のマスへ広がる。
    次の区域は、もう埋まった所のとなりの空き地から始まり、となりの区域の娘になる。
    """
    m, nb = L.m, L.m.nb_np
    lab = -np.ones(m.n, np.int32)
    mask = np.zeros(m.n, bool)
    mask[cells] = True
    parent, start = [], []
    for s in cells[np.argsort(order[cells], kind="stable")]:
        if lab[s] >= 0:
            continue
        k = len(parent)
        near = [lab[q] for q in nb[s] if q >= 0 and lab[q] >= 0]
        if near:
            pa = near[0]
        else:
            pa, c = -1, s
            for _ in range(400 if pred is not None else 0):       # 海を渡ってきた場合は、来た道をさかのぼる
                c = pred[c]
                if c < 0:
                    break
                if lab[c] >= 0:
                    pa = lab[c]
                    break
        parent.append(pa)
        start.append(order[s])
        left = cap()
        heap = [(0.0, int(s))]
        while heap and left > 0:
            d, c = heapq.heappop(heap)
            if lab[c] >= 0:
                continue
            lab[c] = k
            left -= pop[c]
            for q in nb[c]:
                if q >= 0 and mask[q] and lab[q] < 0:
                    heapq.heappush(heap, (d + L.walk[c] + L.walk[q] + 0.3 * rng.random(), int(q)))
    return lab, np.array(parent), np.array(start)


def merge_small(lab, parent, L, least):
    """小さすぎる区域を、となりの区域に入れる（島は残す）。"""
    nb = L.m.nb_np
    size = np.bincount(lab[lab >= 0], minlength=len(parent))
    for k in np.argsort(size):
        if size[k] == 0 or size[k] >= least:
            continue
        c = np.flatnonzero(lab == k)
        q = nb[c].ravel()
        q = q[q >= 0]
        t = lab[q]
        t = t[(t >= 0) & (t != k)]
        if len(t):
            j = np.bincount(t).argmax()
            lab[c] = j
            size[j] += size[k]
            size[k] = 0
    return lab


@wp.kernel
def k_uneven(pos: wp.array(dtype=wp.vec3), seed: wp.uint32, out: wp.array(dtype=wp.float32)):
    """400km から 25km までの、むらのある値（およそ -1〜1）。"""
    c = wp.tid()
    s, a, f, v = wp.rand_init(int(seed)), 1.0, 6371.0 / 400.0, 0.0
    for _ in range(5):
        v += a * wp.noise(s, pos[c] * f + wp.vec3(float(_) * 7.7, 3.1, 1.7))
        f *= 2.0
        a *= 0.75
    out[c] = v


def realms(w, S: Land, ok, cost, seed: int):
    """国の格子のマスを、地形にそった形の領域にする。戻り値: 細かい格子の点ごとの、属するマス（-1=なし）と、そこまでの手間。

    マスの中で人の一番集まる所から、通りやすい順に広げる。となりの領域とは、尾根・大河・荒れ地など、行きにくい所でぶつかる。
    """
    m = get_mesh(int(w["f"]))
    land = ~w["sea"] & (w["biome"] != 18)
    par = S.par
    u = m.zeros()
    wp.launch(k_uneven, m.n, [m.pos, wp.uint32(seed), u], device=DEV)
    u = u.numpy()
    c = np.flatnonzero(land & ok[par])
    score = np.log(w["dens"][c] + 0.02) + 1.2 * u[c]
    o = c[np.lexsort((score, par[c]))]
    core = o[np.r_[par[o][1:] != par[o][:-1], True]] if len(o) else o             # マスごとに、点の一番高い所
    rng = np.random.default_rng(seed)
    late = rng.uniform(0, 40, len(core)).astype(np.float32)                       # 広がり始めの差
    l, d = spread(w, core, par[core], cost * np.exp(1.3 * u), iters=50, d_seed=late)
    return l, d


# ======================================================================
# 細かい格子で境をひく
@wp.kernel
def k_spread(cost: wp.array(dtype=wp.float32), z: wp.array(dtype=wp.float32), pos: wp.array(dtype=wp.vec3),
             nb: wp.array2d(dtype=wp.int32), d0: wp.array(dtype=wp.float32), l0: wp.array(dtype=wp.int32),
             d1: wp.array(dtype=wp.float32), l1: wp.array(dtype=wp.int32)):
    c = wp.tid()
    d = d0[c]
    l = l0[c]
    for k in range(6):
        q = nb[c, k]
        if q >= 0 and d0[q] < 1.0e8:
            up = wp.abs(z[c] - z[q]) / 120.0
            t = d0[q] + (0.5 * (cost[c] + cost[q]) + up) * wp.length(pos[c] - pos[q]) * 6371.0
            if t < d - 1.0e-3:
                d = t
                l = l0[q]
    d1[c] = d
    l1[c] = l


def spread(w, seeds, labels, cost, iters=60, d_seed=None):
    """種のマスから、手間の少ない順に広げて番号をぬる。戻り値: 番号, 手間（km相当）。"""
    m = get_mesh(int(w["f"]))
    d, l = np.full(m.n, 1e9, np.float32), np.full(m.n, -1, np.int32)
    d[seeds] = 0 if d_seed is None else d_seed
    l[seeds] = labels
    d0, l0, d1, l1 = m.array(d), m.array(l, wp.int32), m.zeros(), m.zeros(wp.int32)
    gc, gz = m.array(cost.astype(np.float32)), m.array(np.maximum(w["z"], 0).astype(np.float32))
    for _ in range(iters):
        for a, b, x, y in ((d0, l0, d1, l1), (d1, l1, d0, l0)):
            wp.launch(k_spread, m.n, [gc, gz, m.pos, m.nb, a, b, x, y], device=DEV)
    return l0.numpy(), d0.numpy()


# ======================================================================
class People:
    """人の歴史をまとめて計算する。"""

    def __init__(self, w: dict, seed: int, say=print, geology=None, tick=None, climate=None):
        """geology: 地質の図（tect.npz）。資源の場所に使う。なければ起伏から代わりを作る。climate: 月ごとの気候（climate.npz）。作柄と行軍の季節に使う。tick(y): 国の計算の途中の呼び出し。"""
        self.w, self.say, self.seed, self.tick = w, say, seed % 2 ** 31, tick
        self.rng = np.random.default_rng(seed * 1000 + 17)
        w["crop"], w["dens"] = suitability(w)
        self.f, self.fine = int(w["f"]), get_mesh(int(w["f"]))
        self.L, self.S = Land(w, FL), Land(w, FS)
        self.res = resources(geology, self.S, self.seed) if geology is not None else None
        self.risk = hazard(geology, self.S) if geology is not None else None
        self.S.season = monthly(climate, self.S) if climate is not None else None
        self.pop_total = float((w["dens"] * self.fine.area_np).sum() * R_KM ** 2)
        say(f"土地の評価。農耕に向く陸 {(self.fine.area_np * (w['crop'] > .2)).sum() / self.fine.area_np[~w['sea']].sum():.0%}、人口 {self.pop_total / 1e6:.0f} 百万人")

    # ---- 1. 拡散 --------------------------------------------------------
    def disperse(self):
        L, rng = self.L, self.rng
        # 出発点: 一番大きい陸のサバンナ
        n, comp = connected_components(self._sub(L.land), directed=False)
        big = np.bincount(comp[L.land], L.area[L.land], n).argmax()
        s = np.where((comp == big) & np.isin(L.biome, (3, 12, 11)) & L.land, L.bio[7] * (1 - L.wet) * np.exp(-L.relief / 400), 0)
        top = np.flatnonzero(s >= np.quantile(s[s > 0], 0.9))
        self.origin = o = int(rng.choice(top))
        coast = self._near(L.land, 2)                                   # 岸から約120km以内の海
        sea = np.where(L.bridge > 0.4, 1.6, np.where(coast, 14.0, 90.0))
        cost = np.where(L.land, L.walk, sea)
        d1, pred = dijkstra(L.graph(cost), indices=o, return_predecessors=True)
        t = 60000 - d1 / 1.8                                             # 草原で年に1.8km。山や砂漠では何分の1かになる
        # 5000年前から、船で遠い島へ
        known = L.land & (t > 5000)
        cost2 = np.where(L.land, L.walk * SAIL / 1.8, 1.0)             # 陸では、はじめと同じ速さ
        d2, pred2, src = dijkstra(L.graph(cost2), indices=np.flatnonzero(known), min_only=True, return_predecessors=True)
        t2 = 5000 - d2 / SAIL
        late = L.land & ~known
        self.pred = np.where(known, pred, pred2)
        self.arrive = np.where(known, t, np.where(late, t2, -1))
        self.arrive[~L.land | (L.ice > 0.6) | (self.arrive < 100)] = -1
        self.say(f"人類の拡散: 無人の陸 {L.area[L.land & (self.arrive < 0)].sum() / L.area[L.land].sum():.0%}、"
                 f"船で広がった陸 {L.area[late & (self.arrive > 0)].sum() / 1e6:.1f} 百万km2")

    def _sub(self, mask, L=None):
        m = (L or self.L).m
        i = np.repeat(np.arange(m.n), 6)
        j = m.nb_np.ravel()
        k = (j >= 0) & mask[i] & mask[np.maximum(j, 0)]
        return coo_matrix((np.ones(k.sum()), (i[k], j[k])), shape=(m.n, m.n)).tocsr()

    def _near(self, mask, r, L=None):
        nb = (L or self.L).m.nb_np
        x = mask.copy()
        for _ in range(r):
            x = x | (x[np.maximum(nb, 0)] & (nb >= 0)).any(1)
        return x

    # ---- 2. 農耕 --------------------------------------------------------
    def farming(self, centers=9):
        L, rng, m = self.L, self.rng, self.L.m
        ok = L.land & (self.arrive > 9000)
        season = np.exp(-((L.bio[6] - 0.55) / 0.22) ** 2)               # 乾季のある土地に、種の大きい草が多い
        s = np.where(ok, season * np.clip(L.bio[4] / 4000, 0, 1) * L.crop * (0.6 + 0.4 * np.clip(L.relief / 150, 0, 1))
                     * (1 + 0.5 * np.clip(L.q / 1500, 0, 1)), 0)
        s = s * np.exp(rng.normal(0, 0.35, m.n))
        self.centers = []
        t = np.full(m.n, -1.0)
        src = -np.ones(m.n, int)
        temp = L.bio[0]
        cost = np.where(L.land, L.walk * (0.8 + 2.5 * (1 - np.clip(L.crop / 0.4, 0, 1))), np.where(self._near(L.land, 3), 2.0, 12.0))
        g = L.graph(cost, lambda i, j: 1 + np.abs(temp[i] - temp[j]) / 1.5)   # 気候が変わると作物を作りかえる時間がかかる
        bp = 10500.0
        for k in range(centers):
            c = int(s.argmax())
            if s[c] <= 0:
                break
            self.centers.append((c, bp))
            far = np.arccos(np.clip(m.pos_np @ m.pos_np[c], -1, 1)) * R_KM
            s = np.where(far < 3500, 0, s)
            d = dijkstra(g, indices=c)
            a = bp - d / 1.6                                            # 向いた土地で年に1.6km
            b = a > t
            t[b], src[b] = a[b], k
            bp -= rng.uniform(300, 1000)
        # 5000年前から、農耕民が作物と家畜を船で運ぶ。海の向こうの陸では、着いた岸からまた歩いて広がる
        old = np.flatnonzero(L.land & (L.crop > 0.06) & (self.arrive > 0) & (t > 150))
        if len(old):
            year = L.graph(np.where(L.land, cost / 1.6, 1 / SAIL), lambda i, j: np.where(L.land[i] & L.land[j], 1 + np.abs(temp[i] - temp[j]) / 1.5, 1.0)).tocoo()
            wait = 5000 - np.minimum(t[old], 5000) + 1e-3                # その土地が農耕を始めるまで待つ。全部の土地へ、1つの出発点から線を引いて解く
            d, pred = dijkstra(coo_matrix((np.r_[year.data, wait], (np.r_[year.row, np.full(len(old), m.n)], np.r_[year.col, old])), shape=(m.n + 1, m.n + 1)).tocsr(), indices=m.n, return_predecessors=True)
            for c in np.argsort(d[:-1]):                                 # 近い順に、どの起源の作物かを受けつぐ
                if np.isfinite(d[c]) and pred[c] != m.n and 5000 - d[c] > t[c]:
                    t[c], src[c] = 5000 - d[c], src[pred[c]]
        self.farm = np.where(L.land & (L.crop > 0.06) & (self.arrive > 0), np.minimum(t, self.arrive), -1)     # 人より先には着かない
        self.farm[self.farm < 150] = -1
        self.farm_src = np.where(self.farm > 0, src, -1)
        self.say(f"農耕の起源 {len(self.centers)} か所。農耕民の土地 {L.area[self.farm > 0].sum() / L.area[L.land].sum():.0%}")

    # ---- 3. 言語の区域 --------------------------------------------------
    def languages(self):
        L, rng, m = self.L, self.rng, self.L.m
        self.node_parent, self.node_age = [], []

        def node(p, age):
            self.node_parent.append(int(p))
            self.node_age.append(float(age))
            return len(self.node_age) - 1

        lang = -np.ones(m.n, int)
        pop = 0.35 + 1.3 * L.bio[7] / 1500
        cells = np.flatnonzero(self.arrive > 0)
        order = -self.arrive
        fam, _, _ = partition(cells, order, pop, lambda: rng.lognormal(np.log(1300), 0.8), L, rng, self.pred)
        fam = merge_small(fam, np.arange(fam.max() + 1), L, 60)

        def fill(region, root, age, order, cap):
            """1つの語族の土地を言語に分け、系統樹に加える。"""
            lab, par, st = partition(region, order, pop, lambda: rng.lognormal(np.log(cap), 0.75), L, rng, None)
            lab = merge_small(lab, par, L, 6)
            r = np.argsort(np.argsort(st)) / max(len(st), 1)
            ids = []
            for k in range(len(par)):
                p = ids[par[k]] if par[k] >= 0 else root
                ids.append(node(p, min(5000 + (age - 5000) * (1 - r[k]), self.node_age[p])))
            lang[region] = np.array(ids)[lab[region]]

        # 5000年前の言語の地図を作る。それより後の広がり・分岐・交替は、国の計算（folk.py）の中で1年ずつ起こる
        for k in range(fam.max() + 1):
            reg = np.flatnonzero(fam == k)
            if len(reg):
                a = max(min(rng.uniform(5500, 10500), self.arrive[reg].max()), 5100)
                fill(reg, node(-1, a), a, order, 80)
        # 農耕民の語族が広がる。向いた土地ほど置きかわりやすい。残りは農耕だけを取り入れて元の言葉を保つ
        noise = self._noise(6)
        for k, (c, bp) in enumerate(self.centers):
            reach = np.where(self.farm_src == k, bp - self.farm, 1e9)
            take = (self.farm >= 5000) & (reach < 5500 * rng.uniform(0.6, 1.2)) & (L.crop > 0.18 + 0.10 * noise) & (reach / 9000 + 0.25 * noise < 0.62)
            n, comp = connected_components(self._sub(take), directed=False)
            take &= (comp == comp[c]) | (np.bincount(comp, minlength=n)[comp] > 40)
            reg = np.flatnonzero(take)
            if len(reg) > 30:
                a = max(min(bp, 8500), 5100)
                fill(reg, node(-1, a), a, -self.farm, 95)
        self.lang = lang
        self.node = node
        self.say(f"国ができる前の言語 {len(np.unique(lang[lang >= 0]))}")

    def _noise(self, n):
        """なめらかな乱数（平均0、標準偏差1）。"""
        m = self.L.m
        x = self.rng.normal(size=m.n)
        nb = np.where(m.nb_np >= 0, m.nb_np, np.arange(m.n)[:, None])
        for _ in range(n):
            x = (x + x[nb].sum(1)) / 7
        return (x - x.mean()) / x.std()

    # ---- 4. 国 ----------------------------------------------------------
    def states(self):
        S, L = self.S, self.L
        sub = self._coarse_ids()
        farm = self.farm[sub]
        nb = L.m.nb_np
        for k in range(6):                                              # 細かい格子の1マスだけで決めないように、まわりも見る
            q = nb[sub, k]
            farm = np.maximum(farm, np.where(q >= 0, self.farm[np.maximum(q, 0)], -1))
        # 言語の格子（約60km）を、国の格子（約120km）の「民族の割合」に直す。はじめは、言語1つが民族1つ
        par = cKDTree(S.m.pos_np).query(L.m.pos_np, workers=4)[1]
        u, e = np.unique(self.lang, return_inverse=True)
        e, u = e - (u[0] < 0), u[u >= 0]
        k = np.flatnonzero(e >= 0)
        key, n = np.unique(par[k] * len(u) + e[k], return_counts=True)
        o = np.lexsort((-n, key // len(u)))
        c, r = key[o] // len(u), key[o] % len(u)
        rank = np.arange(len(c)) - np.searchsorted(c, c)
        E, X = np.full((S.m.n, 4), -1), np.zeros((S.m.n, 4))
        q = rank < 4
        E[c[q], rank[q]], X[c[q], rank[q]] = r[q], n[o][q]
        k = np.flatnonzero((E[:, 0] < 0) & S.land & (self.lang[sub] >= 0))
        E[k, 0], X[k, 0] = np.searchsorted(u, self.lang[sub][k]), 1
        self.st = st = Nations(S, farm, E, X, (self.node_parent, self.node_age, u), self.seed, self.res, risk=self.risk).run(self.say, tick=self.tick)
        n = np.sort(st.n[st.alive])[::-1]
        self.say(f"国 {len(n)}、都市国家 {(st.own >= st.S).sum()}。大きい順の面積（百万km2）: {np.round(n[:8] * S.area.mean() / 1e6, 2)}")

    def _coarse_ids(self):
        return cKDTree(self.L.m.pos_np).query(self.S.m.pos_np, workers=4)[1]

    # ---- 5. 国境 --------------------------------------------------------
    def borders(self):
        """細かい格子に、国・民族・言語の境を引く。同じマスの形を、国の歴史の表示にも使う。"""
        w, S, st, m = self.w, self.S, self.st, self.fine
        sea = w["sea"]
        cost = WALK[w["biome"]] + 2.5 * w["wet"] + np.where(w["q"] > 1500, 10.0, np.where(w["q"] > 400, 3.0, 0)) + 5.0 * (w["lake"] > 0)
        cost = np.where(sea, 6.0, cost)
        live, ruled = np.zeros(S.m.n, bool), np.zeros(S.m.n, bool)
        live[st.cell] = True
        ruled[np.unique(st.log_cell[st.log_own >= 0])] = True                   # 一度でも、国か都市国家のあった土地
        l, d = realms(w, S, live, cost, self.seed)
        self.cell = np.where((d < 700) & ~sea & (w["biome"] != 18), l, -1).astype(np.int32)
        # 国のない土地（荒れ地や高い山）も、国のある土地のすぐとなりなら、その国の領土として塗る
        l, d = realms(w, S, ruled, cost, self.seed)
        k = np.flatnonzero((self.cell >= 0) & (d < 420))
        k = k[~ruled[self.cell[k]]]
        key, n = np.unique(self.cell[k].astype(np.int64) * S.m.n + l[k], return_counts=True)
        o = np.lexsort((n, key // S.m.n))
        size = np.bincount(self.cell[self.cell >= 0], minlength=S.m.n)
        self.host = np.where(ruled, np.arange(S.m.n), -1)                       # マス → 領土を決めるマス
        self.host[key[o] // S.m.n] = np.where(n[o] > 0.35 * size[key[o] // S.m.n], key[o] % S.m.n, -1)
        k = np.flatnonzero(~ruled[st.cell])                                    # 国の計算と同じ決め方にそろえる（armies.py の land）
        h = np.where(st.host[k] >= 0, st.cell[np.maximum(st.host[k], 0)], -1)
        self.host[st.cell[k]] = np.where((h >= 0) & ruled[h], h, -1)
        # 国の番号をつけ直す（マス2つ以上を国とする）
        a = np.flatnonzero(st.alive & (st.n >= 2) & (st.pop_ > 60000))
        a = a[np.argsort(-st.pop_[a], kind="stable")]
        self.seats, self.keep = a, st.uid[a]
        self.n_country = len(a)
        new = np.full(st.S + 1, -1)
        new[a] = np.arange(len(a))
        lab = np.full(S.m.n + 1, -1)
        lab[st.cell] = np.where((st.own >= 0) & (st.own < st.S), new[np.minimum(st.own, st.S)], -1)
        host = np.where(self.cell >= 0, self.host[np.maximum(self.cell, 0)], -1)
        self.country = np.where(host >= 0, lab[host], -1).astype(np.int32)
        tongue = np.full(S.m.n, -1)
        tongue[st.cell] = st.folk.tongue[st.folk.dom]
        self.lang_fine = np.where(self.cell >= 0, tongue[np.maximum(self.cell, 0)], -1).astype(np.int32)
        # 人口を、国の計算の結果に合わせる
        a = m.area_np * R_KM ** 2
        c = np.where(self.cell >= 0, self.cell, S.m.n)
        dens = np.where(sea, 0, w["dens"] + 0.01)
        k = np.zeros(S.m.n + 1)
        k[st.cell] = st.eco.N
        w["dens"] = (dens * (k / np.maximum(np.bincount(c, dens * a, S.m.n + 1), 1))[c]).astype(np.float32)
        self.pop_total = float(st.eco.N.sum())
        self.cpop = st.pop_[self.seats]

    # ---- 6. 都市 --------------------------------------------------------
    def cities(self):
        w, m, st = self.w, self.fine, self.st
        sea, q, nb = w["sea"], w["q"], m.nb_np
        any_nb = lambda x: (x[np.maximum(nb, 0)] & (nb >= 0)).any(1)
        land = ~sea & (w["biome"] != 18) & (w["lake"] <= 0)
        coast, lake = any_nb(sea) & land, any_nb(w["lake"] > 0) & land
        lq = np.clip(np.log10(np.maximum(q, 1) / 50), 0, 3)
        rough = np.abs(w["z"][np.maximum(nb, 0)] - w["z"][:, None]).mean(1)
        s = 0.55 * lq + 0.7 * coast + 0.9 * (coast & (q > 200)) + 0.35 * lake - 0.8 * w["wet"] - rough / 250 - np.maximum(w["z"], 0) / 2500 + 0.3 * np.log(w["dens"] + 0.05)
        k = np.flatnonzero(land & (self.cell >= 0))
        c = self.cell[k]
        o = k[np.lexsort((s[k], c))]
        last = np.r_[self.cell[o][1:] != self.cell[o][:-1], True]
        site = np.full(st.K, -1)                                                # マスごとに、町を置く場所
        site[st.back[self.cell[o][last]]] = o[last]
        self.site = site
        town, own = st.eco.town, np.where(st.own < st.S, st.own, -1)
        lab = np.full(st.S + 1, -1)
        lab[self.seats] = np.arange(len(self.seats))
        x = m.pos_np
        out, taken, count = [], [], {}

        def put(i, cap):
            p = int(site[i])
            taken.append(x[p])
            co = int(lab[own[i]]) if own[i] >= 0 else -1
            count[co] = count.get(co, 0) + 1
            n = self.C.town_at(i, self.C.end)
            kind = "港町" if coast[p] else "川の町" if q[p] > 200 else "湖の町" if lake[p] else "山の町" if w["z"][p] > 900 else "平野の町"
            out.append(dict(cell=p, at=int(st.cell[i]), country=co, capital=cap, pop=float(max(town[i], 800 + 0.01 * st.eco.N[i])), lang=int(st.folk.tongue[st.folk.dom[i]]), kind=kind, name=n.roman, kana=n.text, yomi=n.yomi, mean=n.mean))
        for t in self.seats:
            if site[st.cap[t]] >= 0:
                put(int(st.cap[t]), True)
        caps = set(st.cap[self.seats].tolist())
        for i in np.argsort(-town, kind="stable")[:4000]:
            co = int(lab[own[i]]) if own[i] >= 0 else -1
            most = 160 if co < 0 else int(np.clip(round(1.3 * (self.cpop[co] / 1e6) ** 0.62) + 1, 1, 26))
            if i in caps or site[i] < 0 or st.own[i] < 0 or count.get(co, 0) >= most or np.linalg.norm(np.array(taken) - x[site[i]], axis=1).min() * R_KM < 130:
                continue
            put(int(i), False)
        self.city = sorted(out, key=lambda o: -o["pop"])
        self.say(f"都市 {len(out)}。最大 {self.city[0]['kana']} {self.city[0]['pop'] / 1e4:.0f} 万人")

    # ---- 7. 国のまとめ ----------------------------------------------------
    def countries_now(self):
        from .chronicle import SUFFIX
        st, C, m = self.st, self.C, self.fine
        a = m.area_np * R_KM ** 2
        co = self.country
        area = np.bincount(co[co >= 0], a[co >= 0], self.n_country)
        cap = {o["country"]: o for o in self.city if o["capital"]}
        self.countries = []
        for i, s in enumerate(self.seats):
            o, u = cap.get(i), int(st.uid[s])
            if o is None or area[i] <= 0:
                self.countries.append(None)
                continue
            c = st.cells_of(s)
            e = np.bincount(st.folk.tongue[np.maximum(st.folk.E[c], 0)].ravel(), (st.folk.X[c] * st.eco.N[c][:, None]).ravel())
            top = [int(t) for t in np.argsort(-e)[:3] if e[t] > 0.02 * e.sum()]
            n, r = C.name_at(u, C.end), C.ruler_at(u, C.end)
            self.countries.append(dict(id=i, uid=u, name=n.roman, kana=n.text, yomi=n.yomi, mean=n.mean, kind=SUFFIX[int(st.form[s])], area=float(area[i]), pop=float(st.pop_[s]), capital=o["kana"], cap_cell=o["cell"],
                                       founded=float(st.start - st.states[u][0]), langs=[C.tongues[t].name for t in top], folk=C.fname[int(st.rul[s])].text if st.rul[s] >= 0 else "",
                                       ruler=f"{C.title(r)} {C.rname[r][0]}" if r >= 0 else ""))

    def run(self):
        from .chronicle import Chronicle
        for f in (self.disperse, self.farming, self.languages, self.states, "名づけ", self.borders, self.cities, self.countries_now):
            t = time.time()
            if f == "名づけ":
                self.C = Chronicle(self.st, self.seed, self.say)
            else:
                f()
            self.say(f"  （{f if f == '名づけ' else f.__name__} {time.time() - t:.1f}秒）")
        return self
