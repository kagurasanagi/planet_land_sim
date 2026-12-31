"""湖の水の釣り合い。どのくぼ地が水で満ちてあふれ、どこで蒸発して川が終わるかを、1回で求める。

くぼ地どうしが、峠を越えてつながる順に木を作る。流れ込む水が、満ちた湖の蒸発より多ければ、残りが峠を越えて隣へあふれる。
隣も満ちれば、2つは合わさって1つの大きなくぼ地になる。
木の作り方は Fill-Spill-Merge（Barnes, Callaghan & Wickert 2021）の考え方による。水の体積の代わりに、流れ込みと蒸発の釣り合いを解く。
"""
from __future__ import annotations

import sys

import numpy as np

SEA = -1


def balance(z: np.ndarray, sea: np.ndarray, rec: np.ndarray, nb: np.ndarray, src: np.ndarray, need: np.ndarray, min_depth=3.0, min_cells=4):
    """z: 標高、sea: 海なら True、rec: 一番急に下るとなり（くぼ地の底では自分）、src: 湧く水 m3/s、need: 湖になると蒸発で失う水 m3/s。

    返り値: 川の終わる盆地 [(底のマス, 流れ込む水, 湖になりうるマス（低い順）)]、あふれる湖のマス。
    min_depth より浅いくぼ地と、min_cells より小さいくぼ地は、蒸発を無視して素通りさせる。"""
    n = len(z)
    root = rec.copy()
    while True:
        r = root[root]
        if (r == root).all():
            break
        root = r
    pit = np.flatnonzero((rec == np.arange(n)) & ~sea)
    k = len(pit)
    if k == 0:
        return [], np.zeros(0, np.int64)
    leaf = np.full(n, SEA, np.int64)
    leaf[pit] = np.arange(k)
    leaf = leaf[root]                                          # マス → くぼ地（海へ流れるなら SEA）
    # くぼ地どうしの峠（低い順）
    E = []
    for j in range(nb.shape[1]):
        q = nb[:, j]
        i = np.flatnonzero((q >= 0) & (leaf != leaf[q]) & (np.arange(n) < q))
        a, b = leaf[i], leaf[q[i]]
        E.append((np.minimum(a, b), np.maximum(a, b), np.maximum(z[i], z[q[i]]).astype(np.float64), i * 6 + j))
    a, b, e, w = (np.concatenate(x) for x in zip(*E))
    o = np.lexsort((w, e))                                     # 同じ高さのときの順番は、川の道すじ（flow.py の k_saddle）とそろえる
    a, b, e = a[o], b[o], e[o]
    _, u = np.unique((a + 1) * (k + 1) + b, return_index=True)
    u.sort()
    N = 2 * k
    spill, goal = np.full(N, np.inf), np.full(N, SEA, np.int64)       # あふれる高さと、あふれた水が入る隣のくぼ地
    up, kids = np.full(N, -1, np.int64), {}
    dsu, top, wet = list(range(k + 1)), list(range(k)) + [SEA], []           # k 番は海

    def find(x):
        while dsu[x] != x:
            dsu[x] = dsu[dsu[x]]
            x = dsu[x]
        return x

    new = k
    for x, y, h in zip(a[u].tolist(), b[u].tolist(), e[u].tolist()):
        A, B = find(x % (k + 1)), find(y)                      # SEA (-1) は k 番になる
        if A == B:
            continue
        S = find(k)
        if B == S:
            x, y, A, B = y, x, B, A
        if A == S:                                             # 海へつながった組に、y の組があふれる
            spill[top[B]], goal[top[B]] = h, x
            wet.append(top[B])
            dsu[B] = A
            continue
        s, t = top[A], top[B]
        spill[s] = spill[t] = h
        goal[s], goal[t] = y, x
        up[s] = up[t] = new
        kids[new] = (s, t)
        dsu[B] = A
        top[A] = new
        new += 1
    ends_at_sea = set(wet)
    N = new
    spill, goal, up = spill[:N], goal[:N].tolist(), up[:N]
    # 木の葉を、同じ枝のものが続くように並べる
    lo, hi, pos = np.zeros(N, np.int64), np.zeros(N, np.int64), 0
    tops = np.flatnonzero(up < 0).tolist()
    for t in tops:
        stack = [(t, False)]
        while stack:
            d, done = stack.pop()
            if d < k:
                lo[d], hi[d], pos = pos, pos + 1, pos + 1
            elif done:
                lo[d], hi[d] = lo[kids[d][0]], hi[kids[d][1]]
            else:
                stack += [(d, True), (kids[d][1], False), (kids[d][0], False)]
    # マスごとに、水につかる一番小さい枝を探す（あふれる高さは、上の枝ほど高い）
    anc = [np.where(up < 0, np.arange(N), up)]
    while (anc[-1] != anc[-1][anc[-1]]).any():
        anc.append(anc[-1][anc[-1]])
    c = np.flatnonzero(leaf >= 0)
    c = c[z[c] < spill[anc[-1][leaf[c]]] - min_depth]
    at = leaf[c].copy()
    for t in reversed(anc):
        j = t[at]
        at = np.where(spill[j] - min_depth <= z[c], j, at)
    at = np.where(spill[at] - min_depth <= z[c], anc[0][at], at)
    cap, num = np.bincount(at, need[c], N), np.bincount(at, minlength=N)
    for d in range(k, N):
        for t in kids[d]:
            cap[d] += cap[t]
            num[d] += num[t]
    cap[num < min_cells] = 0.0
    cap = cap.tolist()
    W = np.r_[np.bincount(leaf[leaf >= 0], src[leaf >= 0], k), np.zeros(N - k)].tolist()
    above = up.tolist()

    def even(s, t):
        """隣どうしの s と t。s だけが満ちていれば、残りを t へあふれさせる。"""
        if W[s] > cap[s] and W[s] + W[t] < cap[s] + cap[t]:
            x, W[s] = W[s] - cap[s], cap[s]
            pour(goal[s], x, t)

    def pour(d, water, stop):
        """くぼ地 d に水を足し、枝 stop まで釣り合わせる。"""
        W[d] += water
        while d != stop:
            p = above[d]
            s = kids[p][0] if kids[p][1] == d else kids[p][1]
            even(d, s)
            W[p] += water                                      # 下の枝には、すでにあふれた分も残っているので、合計し直さない
            d = p

    sys.setrecursionlimit(max(sys.getrecursionlimit(), 4 * N + 1000))        # 深さは木の高さまで
    # 海から遠い組から順に、葉から上へ
    full = []
    order = [t for t in tops if t not in ends_at_sea] + wet[::-1]
    out = []
    for t in order:
        nodes, stack = [], [t]
        while stack:
            d = stack.pop()
            nodes.append(d)
            if d >= k:
                stack += kids[d]
        for d in sorted(x for x in nodes if x >= k):
            l, r = kids[d]
            even(l, r)
            even(r, l)
            W[d] = W[l] + W[r]
        if W[t] >= cap[t] and t in ends_at_sea:
            if goal[t] != SEA:
                W[goal[t]] += W[t] - cap[t]
            full.append(t)
            continue
        stack = [t]
        while stack:
            d = stack.pop()
            if W[d] >= cap[d] and d != t:
                full.append(d)
            elif d < k or W[d] >= sum(cap[s] for s in kids[d]):    # 2つとも満ちて、合わさっている
                out.append(d)
            else:
                stack += kids[d]
    o = np.argsort(lo[leaf[c]], kind="stable")
    c = c[o]
    key = lo[leaf[c]]

    def cells(d):
        i = c[np.searchsorted(key, lo[d]):np.searchsorted(key, hi[d])]
        return i[z[i] < spill[d] - min_depth]

    ends = []
    for d in out:
        i = cells(d)
        i = i[np.argsort(z[i], kind="stable")] if len(i) else pit[[d]] if d < k else pit[:0]
        if len(i) == 0:                                        # 海のない世界の、浅いくぼ地だけ
            continue
        ends.append((int(i[0]), W[d], i))
    full = [cells(d) for d in full if cap[d] > 0]
    return ends, np.concatenate(full) if full else np.zeros(0, np.int64)
