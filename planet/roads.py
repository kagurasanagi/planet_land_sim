"""街道: 国が都と町を結ぶ道を造り、手入れをし、国が滅びると荒れる。

道は、となり合うマスの組（W.EI, W.EJ）ごとに、手入れの具合 q（0〜1）で持つ。0 は道がない。
  造る      5年ごとに、都から国の中の全部のマスへの一番早い道を求め、大きな町、遠い地方、交易の相手へ続く所から、国庫の余りで造る
  手入れ    毎年、使っている道に費用を払う。払えない国、内乱の国、国のない土地の道は、少しずつ荒れる。戦場になった所は早く荒れる
  効き目    税の集まりやすさ、治められる距離、兵の届く距離、行軍、補給、町の交易（それぞれの計算が、ここの値を読む）
道のない所の計算は、道を入れる前と同じになる（ease と hub と fast は、道があるときだけ1や0から動く）。

目安にした数字: 街道の密度は、ローマ帝国の幹線 約8万km（Dalgaard et al. 2022、ORBIS も約8万5千km）。領土を約500万km2とすると、1マス（約1.2万km2）あたり約200km。
費用、荒れる速さ、速くなる割合は、ここで決めた値（出典なし）。
"""
from __future__ import annotations

import numpy as np
from scipy.sparse import csr_matrix
from scipy.sparse.csgraph import dijkstra

from .mesh import R_KM

GAIN = 0.30                                                              # 手入れのよい道で、移動の時間が減る割合
PRICE = 12.0                                                             # 1kmを造る費用（石）。険しい所は、険しさの倍率をかける
KEEP = 0.03                                                              # 1年の手入れの費用（造る費用に対する割合）
ROT = 0.008                                                              # 手入れをしない道が、1年に荒れる量（約110年で消える）
GONE = 0.10                                                              # これより荒れたら、道でなくなる
GOOD, POOR = 0.55, 0.40                                                  # 街道とみなす、荒れた道とみなす境目（行き来のたびに変わらないよう、幅を持たせる）
LONG = 600                                                               # この長さ（km）から、街道が開いたことを年表に書く


class Roads:
    def __init__(self, W):
        self.W = W
        self.rng = np.random.default_rng([W.seed, 15])
        I, J = W.EI, W.EJ
        self.gain, self.share = W.par.get("road", GAIN), W.par.get("roadtax", 0.03)
        self.len = np.arccos(np.clip((W.pos[I] * W.pos[J]).sum(1), -1, 1)) * R_KM
        rough = 0.5 * (W.rough[I] + W.rough[J])
        self.time, self.cost = self.len * rough, PRICE * self.len * np.maximum(rough, 1)
        self.q, self.level = np.zeros(len(I)), np.zeros(len(I), np.int8)
        self.keep = np.zeros(len(I), bool)                               # 使っていて、手入れをする道
        self.eid = np.full(W.nb.shape, -1)                               # マスのとなりの並びごとの、道の番号
        for a, b in ((I, J), (J, I)):
            self.eid[a, (W.nb[a] == b[:, None]).argmax(1)] = np.arange(len(I))
        self.ease, self.of, self.made = np.ones(W.K), np.full(W.K, -1), np.zeros(W.K, int)      # 都からの道のりの短くなり方と、それを求めたときの国
        self.hub = np.zeros(W.K)                                         # マスを通る道の、一番よい具合
        self.fast = {}                                                   # マス×K+となり → 移動の時間の倍率（道のある所だけ）
        self.km = np.zeros(W.S)                                          # 国の中の街道の長さ
        self.work = {}                                                   # 国の席 → 造っている道 (席の使用回数, 行き先, 始めた年, 造った長さ)
        self.log, self.stat = [], []                                     # (年, 道の番号, 段階)。0 なし、1 荒れた道、2 街道

    # ---- ほかの計算が読む値 --------------------------------------------------
    def mine(self, s, c):
        """マス c が、いまの国 s の道のりとして計算ずみか。"""
        return (self.of[c] == s) & (self.made[c] == self.W.made[s])

    def cut(self, s, c):
        """国 s の都からマス c までの道のりの倍率。よその土地では、そこを通る道の具合から、おおまかに決める。"""
        return np.where(self.mine(s, c), self.ease[c], 1 - 0.5 * self.gain * self.hub[c])

    # ---- 1年 ------------------------------------------------------------
    def year(self, y):
        W, q, S = self.W, self.q, self.W.S
        I, J = W.EI, W.EJ
        e = np.flatnonzero(q > 0)
        if len(e):
            a, b = W.own[I[e]], W.own[J[e]]
            st = lambda o: (o >= 0) & (o < S)
            use = self.keep[e] * KEEP * self.cost[e] * 0.5
            need = np.bincount(np.where(st(a), a, 0), use * st(a), S) + np.bincount(np.where(st(b), b, 0), use * st(b), S)
            pay = np.minimum(0.25 * W.eco.gold / np.maximum(need, 1e-9), 1) * (W.civ == 0) * (W.eco.paid > 0.8) * W.alive
            self.spend(pay * need)
            care = 0.5 * (np.where(st(a), pay[a % S], 0) + np.where(st(b), pay[b % S], 0)) * self.keep[e]
            hurt = np.maximum(W.eco.dmg[I[e]], W.eco.dmg[J[e]])
            v = q[e] + 0.04 * care - ROT * (1 - care) - 0.03 * np.maximum(hurt - 0.15, 0)
            q[e] = np.where(v < GONE, 0, np.minimum(v, 1))
        if y % 5 == 0:
            self.plan(y)
        self.note(y)

    def spend(self, x):
        """国庫から払う。歳出にも数える。"""
        e = self.W.eco
        e.gold[:] = np.maximum(e.gold - x, 0)
        e.out += x

    def note(self, y):
        """段階の変わった道を記録し、ほかの計算が読む値を作り直す。"""
        W, q = self.W, self.q
        v = np.where(q <= 0, 0, np.where(q >= GOOD, 2, np.where(q < POOR, 1, np.maximum(self.level, 1)))).astype(np.int8)
        k = np.flatnonzero(v != self.level)
        if len(k):
            self.log.append((y, k.astype(np.int32), v[k]))
            self.level = v
        I, J, e = W.EI, W.EJ, np.flatnonzero(q > 0)
        self.hub[:] = 0
        np.maximum.at(self.hub, I[e], q[e])
        np.maximum.at(self.hub, J[e], q[e])
        self.links()
        e = np.flatnonzero(v == 2)
        self.km[:] = 0
        for c in (I[e], J[e]):
            o = W.own[c]
            k = (o >= 0) & (o < W.S)
            self.km += np.bincount(o[k], 0.5 * self.len[e][k], W.S)
        if y % 500 == 0:
            k = (W.own >= 0) & (W.own < W.S)
            self.stat.append((y, float(self.len[e].sum()), float(self.len[v == 1].sum()), float(self.km.sum() / max(W.area[k].sum(), 1) * 1000), float(np.average(np.where(k, self.ease, 1), weights=np.maximum(k * W.eco.N, 1e-9)))))

    def links(self):
        """行軍の道探しが読む、移動の時間の倍率の表を作る。"""
        K, e = self.W.K, np.flatnonzero(self.q > 0)
        i, j, f = self.W.EI[e].astype(np.int64), self.W.EJ[e].astype(np.int64), (1 - self.gain * self.q[e]).tolist()
        self.fast = dict(zip((i * K + j).tolist(), f))
        self.fast.update(zip((j * K + i).tolist(), f))

    # ---- 造る ------------------------------------------------------------
    def plan(self, y):
        """国ごとに、都からの一番早い道の木を求め、使う道を決め、余ったお金で道をのばす。"""
        W, S, K, q = self.W, self.W.S, self.W.K, self.q
        I, J, own = W.EI, W.EJ, W.own
        a, b = own[I], own[J]
        st = (a >= 0) & (a < S)
        e = np.flatnonzero(st & (a == b))
        caps = W.cap[W.alive]
        self.keep[:] = False
        self.of[:] = -1
        if not len(e) or not len(caps):
            return
        graph = lambda w: csr_matrix((w, (I[e], J[e])), shape=(K, K))
        D, up, _ = dijkstra(graph(self.time[e] * (1 - self.gain * q[e])), directed=False, indices=caps, min_only=True, return_predecessors=True)
        D0 = dijkstra(graph(self.time[e]), directed=False, indices=caps, min_only=True) if (q[e] > 0).any() else D
        c = np.flatnonzero(np.isfinite(D) & (own >= 0) & (own < S))
        self.ease[:] = 1
        self.ease[c] = np.where(D0[c] > 0, D[c] / np.maximum(D0[c], 1e-9), 1)
        self.of[c], self.made[c] = own[c], W.made[own[c]]
        k = c[up[c] >= 0]                                                 # 都でない、都と地続きのマス
        edge = np.full(K, -1)                                             # 都のほうへ向かう道の番号
        edge[k] = self.eid[k, (W.nb[k] == up[k][:, None]).argmax(1)]
        self.keep[edge[k]] = q[edge[k]] > 0
        # 交易の相手へ続く、国境をこえる道
        worth = W.eco.town + 0.01 * W.eco.N
        worth *= 1 + np.minimum(np.where(own < S, W.dist * W.rough / W.reach[np.minimum(np.maximum(own, 0), S - 1)], 0), 2)       # 遠い地方ほど、治めるために道がいる
        x = np.flatnonzero(st & (b >= 0) & (b < S) & (a != b))
        x = x[(W.wars.trd[a[x], b[x]] > 0.5) & np.isfinite(D[I[x]] + D[J[x]])]
        if len(x):
            key = np.minimum(a[x], b[x]).astype(np.int64) * S + np.maximum(a[x], b[x])
            o = np.lexsort((D[I[x]] + D[J[x]] + self.time[x] * (1 - self.gain * q[x]), key))
            x = x[o][np.unique(key[o], return_index=True)[1]]
            np.add.at(worth, I[x], 0.2 * W.eco.town[W.cap[b[x]]])
            np.add.at(worth, J[x], 0.2 * W.eco.town[W.cap[a[x]]])
            self.keep[x] = q[x] > 0
        # 使えるお金（5年ぶん）
        gold, rev = W.eco.gold, W.eco.rev
        can = W.alive & (W.civ == 0) & (W.hold >= 10) & (W.n >= 4) & (W.eco.paid > 0.9) & (gold > 0.5 * rev)
        purse = np.where(can, np.minimum(5 * self.share * rev * (0.25 + 0.75 * W.bur) * np.exp(0.15 * W.rulers.eff[:, 0]) * np.where(W.atwar, 0.5, 1), 0.4 * gold), 0)
        full = purse.copy()
        for s, w in list(self.work.items()):                              # 造りかけの道を先に仕上げる
            if W.made[s] != w[0] or not W.alive[s] or own[w[1]] != s or y - w[2] > 60:
                del self.work[s]
            else:
                worth[w[1]] *= 3
        root = np.where(up >= 0, up, np.arange(K))
        for _ in range(4):
            left = np.zeros(K)
            left[k] = self.cost[edge[k]] * (1 - q[edge[k]]) * (q[edge[k]] < 0.9)
            jump = root.copy()
            for _ in range(8):                                            # 都までの、まだ造っていない分の費用
                left, jump = left + left[jump], jump[jump]
            t = k[(left[k] > 0) & (purse[own[k]] > 0) & (worth[k] > 4000)]
            if not len(t):
                break
            o = np.lexsort((-worth[t] / (left[t] + 1500), own[t]))
            t = t[o][np.unique(own[t][o], return_index=True)[1]]
            for c in t.tolist():
                self.build(int(own[c]), c, up, edge, purse, y)
        for e_ in (x[(q[x] < 0.9)] if len(x) else ()):                       # 両側の国の道が国境に届いたら、つなぐ
            i, j = int(I[e_]), int(J[e_])
            s, t, v = int(own[i]), int(own[j]), 0.5 * self.cost[e_]
            if left[i] + left[j] <= 0 and purse[s] >= v and purse[t] >= v:
                purse[s] -= v
                purse[t] -= v
                q[e_], self.keep[e_] = 1, True
        self.spend(full - np.maximum(purse, 0))

    def build(self, s, c, up, edge, purse, y):
        """国 s が、都のほうから順に、マス c へ道をのばす。"""
        W, q = self.W, self.q
        w = self.work.get(s)
        if w is None or w[1] != c:
            w = self.work[s] = [int(W.made[s]), c, y, 0.0]
        path, i = [], c
        while up[i] >= 0:
            path.append(int(edge[i]))
            i = int(up[i])
        for e in path[::-1]:
            if q[e] >= 0.9:
                continue
            v = self.cost[e] * (1 - q[e])
            if purse[s] < v and self.rng.random() >= purse[s] / v:            # お金の足りない区間は、足りる割合だけ造れたことにする
                purse[s] = 0
                return
            purse[s] = max(purse[s] - v, 0)
            w[3] += self.len[e] * (q[e] < GOOD)
            q[e], self.keep[e] = 1, True
        del self.work[s]
        km = float(self.len[path].sum())
        if km >= LONG and w[3] >= 0.5 * km:
            far = W.dist[c] * W.rough[c] / max(float(W.reach[s]), 1)
            self.opened(s, c, y, km, y - w[2], 0 if far > 1 else 1 if self.trades(s, c) else 2)

    def opened(self, s, c, y, km, n, why):
        """長い街道が開いたことを、この年のうちに年表に書く。n: かかった年。"""
        why = ("遠い地方を治め、兵を送るため", "交易の相手の国へ続く道を開くため", "大きな町から税と荷を運ぶため")[why]
        self.W.later(s, lambda: self.W.event(y, "街道", s, cell=c, val=km, hint=why + (f"。{n}年かけて造った" if n else "。国庫に余りがあった")))

    def trades(self, s, c):
        o = self.W.own[self.W.nb[c][self.W.nb[c] >= 0]]
        o = o[(o >= 0) & (o < self.W.S) & (o != s)]
        return bool((self.W.wars.trd[s, o] > 0.5).any())

    # ---- まとめ -----------------------------------------------------------
    def report(self):
        return {"街道": {str(y): dict(街道万km=round(a / 1e4, 2), 荒れた道万km=round(b / 1e4, 2), 千km2あたりkm=round(d, 1), 道のりの倍率=round(r, 3)) for y, a, b, d, r in self.stat}}

    def check(self):
        W, a = self.W, self.W.alive
        assert ((self.q == 0) | (self.q >= GONE)).all() and (self.q <= 1).all() and ((self.level > 0) == (self.q > 0)).all()
        assert (self.ease <= 1 + 1e-9).all() and (self.ease >= 1 - self.gain - 1e-9).all() and (self.km[~a] == 0).all()


def trace(P, pairs):
    """道の通る所: となり合うマスの組ごとに、町から町へ、細かい地形（約7.5km）の上で一番楽な道を求める。戻り値: 組ごとの、点の並び（単位ベクトル）。

    表示のためだけに使う。歴史の計算は、マスどうしの距離と険しさだけで決まっている。谷、平地を選び、湖と海をさける。重みは、ここで決めた値。
    """
    w, m, st = P.w, P.fine, P.st
    x, nb, z = m.pos_np, m.nb_np, np.asarray(w["z"], np.float32)
    bad = np.where(w["sea"], 40.0, np.where(w["lake"] > 0, 20.0, np.where(w["q"] > 400, 1.5, 0.0))).astype(np.float32)
    o = np.argsort(P.cell, kind="stable")
    at = np.searchsorted(P.cell[o], np.arange(st.L.m.n + 1))
    loc, out = np.full(m.n, -1, np.int32), []
    for a, b in pairs.tolist():
        ends = [x[P.site[i]] if P.site[i] >= 0 else st.pos[i] for i in (a, b)]
        line = np.array(ends, float)
        if P.site[a] >= 0 and P.site[b] >= 0:
            c = np.concatenate([o[at[g]:at[g + 1]] for g in (int(st.cell[a]), int(st.cell[b]))])
            loc[c] = np.arange(len(c))
            q = np.where(nb[c] >= 0, loc[np.maximum(nb[c], 0)], -1)
            i, k = np.nonzero(q >= 0)
            j = q[i, k]
            v = 1 + np.abs(z[c[i]] - z[c[j]]) / 75 + 0.5 * (bad[c[i]] + bad[c[j]])
            s, t = int(loc[P.site[a]]), int(loc[P.site[b]])
            loc[c] = -1
            if s >= 0 and t >= 0:
                d, up = dijkstra(csr_matrix((v, (i, j)), shape=(len(c),) * 2), indices=s, return_predecessors=True)
                if np.isfinite(d[t]):
                    p = [t]
                    while p[-1] != s:
                        p.append(int(up[p[-1]]))
                    line = x[c[p[::-1]]].astype(float)
                    for _ in range(3):                                    # 格子のぎざぎざをならす
                        line[1:-1] = 0.25 * line[:-2] + 0.5 * line[1:-1] + 0.25 * line[2:]
                    line = line[np.unique(np.r_[np.arange(0, len(line) - 1, 2), len(line) - 1])]
        out.append(line / np.linalg.norm(line, axis=1, keepdims=True))
    return out


def pack(st, P=None):
    """アプリに渡す、道の移り変わり。1年ごとの変化 (道の番号, 段階) と、道の通る所。"""
    R = st.roads
    y, e, v = (np.concatenate([np.zeros(0, np.int64), *c]) for c in (zip(*((np.full(len(r[1]), r[0]), r[1], r[2]) for r in R.log)) if R.log else ((), (), ())))
    u, k = np.unique(e.astype(np.int64), return_inverse=True)
    pairs = np.stack([st.EI[u], st.EJ[u]], 1).astype(np.int64)
    L = trace(P, pairs) if P is not None else [st.pos[q] for q in pairs]
    assert len(u) < 65536
    z = np.zeros((0, 3))
    return dict(rd_at=np.searchsorted(y, np.arange(st.y + 3)).astype(np.uint32), rd_edge=k.astype(np.uint16), rd_level=v.astype(np.uint8),
                re_a=st.cell[pairs[:, 0]].astype(np.uint16), re_b=st.cell[pairs[:, 1]].astype(np.uint16),
                rl_at=np.cumsum([0] + [len(q) for q in L]).astype(np.uint32), rl_pos=np.round(np.concatenate([z, *L]) * 32767).astype(np.int16))
