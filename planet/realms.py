"""国の移り変わりを、地図で見られる形に整える（計算の結果そのものは変えない）。

  - 国の計算は1年ごとに進む。その1歩ごとの持ち主を並べる
  - 5年続かなかった持ち主の変化は、争いのうちとみなして動かさない。もとの国が滅びていれば、すぐ動かす。軍を出したことのある国が関わる変化も、軍がどこの国の土地にいるか分かるように、すぐ動かす
  - 小さな国（都市国家）は、最後の状態になるまで領土を出さない
  - 国ごとに一つの色を決め、続いているあいだ変えない。一度でも境を接した国どうしは、なるべく違う色にする
"""
from __future__ import annotations

import numpy as np

from .mesh import R_KM, get_mesh

HOLD = 5                               # この歩数（年）続いた変化だけを採る
RISE, FALL = 5, 3                      # この数のマス（約6万km²）に届いたら領土を出し、これを下回ったら消す


def replay(at, cell, own):
    """1歩ごとの持ち主の表（歩数 × マス）と、マスの番号、持ち主の番号の一覧。表の値は 0=国なし、1〜=一覧の番号＋1。"""
    cells, k = np.unique(cell, return_inverse=True)
    ids, o = np.unique(own, return_inverse=True)
    none = int(ids[0] == -1)
    ids, o = ids[none:], (o + 1 - none).astype(np.uint16)
    assert len(ids) < 65535
    H = np.empty((len(at) - 1, len(cells)), np.uint16)
    row = np.zeros(len(cells), np.uint16)
    for t in range(len(H)):
        row[k[at[t]:at[t + 1]]] = o[at[t]:at[t + 1]]
        H[t] = row
    return H, cells, ids


def settle(H: np.ndarray, sure=None) -> np.ndarray:
    """すぐ元に戻った変化を取りのぞく。変化の時期は、続いた変化の始まりに合わせる。sure: 変化をすぐ採る国（表の値 → 真偽）。"""
    sure = np.zeros(65536, bool) if sure is None else sure
    D = np.empty_like(H)
    D[0] = now = H[0].copy()
    none = np.uint16(65535)
    cand, n = np.full(H.shape[1], none), np.zeros(H.shape[1], np.int16)
    for t in range(1, len(H)):
        h = H[t]
        n = np.where(h == now, 0, np.where(h == cand, n + 1, 1))
        cand = np.where(h == now, none, h)
        D[t] = now
        k = np.flatnonzero(n >= HOLD)
        if len(k):
            now[k] = h[k]
            D[t - HOLD + 1:t + 1, k] = h[k]
            n[k], cand[k] = 0, none
        live = np.zeros(65536, bool)
        live[h] = True
        k = np.flatnonzero((~live[now] | sure[now] | sure[h]) & (now != h))      # 滅びた国の名と色を、残さない
        if len(k):
            now[k] = D[t, k] = h[k]
            n[k], cand[k] = 0, none
    D[-1] = H[-1]
    return D


def oklab(L, C, h):
    """OKLCh → sRGB（0〜1）と OKLab。"""
    a, b = C * np.cos(h), C * np.sin(h)
    l, m, s = (L + 0.3963377774 * a + 0.2158037573 * b) ** 3, (L - 0.1055613458 * a - 0.0638541728 * b) ** 3, (L - 0.0894841775 * a - 1.2914855480 * b) ** 3
    v = np.stack([4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s, -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s, -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s], -1)
    v = np.clip(v, 0, 1)
    return np.where(v < 0.0031308, 12.92 * v, 1.055 * v ** (1 / 2.4) - 0.055), np.stack([L, a, b], -1)


def colors(contact: dict, weight: np.ndarray, span=None) -> np.ndarray:
    """国ごとの色。広く長く続いた国から順に、境を接した国と一番違う色を選ぶ。span=(始まり, 終わり) があれば、同じ時代の国の色も散らばらせる。"""
    h, L = np.meshgrid(np.arange(30) / 30 * 2 * np.pi, np.array([0.54, 0.66, 0.78, 0.86]), indexing="ij")
    h, L = h.ravel() + (L.ravel() * 7), L.ravel()
    C = np.where(L > 0.8, 0.10, np.where(L > 0.7, 0.13, 0.145))
    rgb, lab = oklab(L, C, h)
    far = np.linalg.norm(lab[:, None] - lab[None], axis=2)
    pick, used = np.full(len(weight), -1), np.zeros(len(L))
    like = np.exp(-(far / 0.10) ** 2)                                      # 色どうしの近さ
    for i in np.argsort(-weight, kind="stable"):
        near = [pick[j] for j in contact.get(i, ()) if pick[j] >= 0]
        if span is not None:
            same = np.bincount(pick[(pick >= 0) & (span[0] <= span[1][i]) & (span[1] >= span[0][i])], minlength=len(L))
            used = like @ same
            used = used * (5 / max(used.max(), 1))
        s = np.minimum(far[near].min(0), 0.30) if near else np.full(len(L), 0.30)
        pick[i] = k = int((s - 0.02 * used).argmax())
        if span is None:
            used = (used + np.exp(-(far[k] / 0.06) ** 2)) * 0.97          # 似た色ばかりにならないように
    return np.round(rgb[pick] * 255).astype(np.uint8)


def history(st, keep, host, uids, f: int) -> dict:
    """アプリに渡す形にする。

    st: 国の計算の結果（log_at, log_cell, log_own を持つもの）。keep: 最後まで残った国。host: マス → 領土を決めるマス（-1=なし）。
    uids: 番号を付ける国の一覧。戻り値の番号は、keep が 1〜、uids の残りがその次。都市国家には番号がない。
    """
    H, cells, ids = replay(st.log_at, st.log_cell, st.log_own)
    sure = np.zeros(65536, bool)
    sure[1:len(ids) + 1] = np.isin(ids, [h[1] for h in st.armies.hosts])      # 軍を出したことのある国
    D = settle(H, sure)
    del H
    m, T, G = get_mesh(f), len(D), len(ids)
    back = np.full(m.n + 1, -1)
    back[cells] = np.arange(len(cells))
    nb = np.where(m.nb_np[cells] >= 0, back[m.nb_np[cells]], len(cells))
    nb[nb < 0] = len(cells)
    order = np.r_[keep, np.setdiff1d(uids, keep)].astype(np.int64)
    new = np.zeros(G + 1, np.uint16)                                       # 一覧の番号 → アプリの番号
    q = np.searchsorted(ids, order)
    q = np.minimum(q, G - 1)
    hit = ids[q] == order
    new[q[hit] + 1] = np.flatnonzero(hit) + 1
    last_ok = np.zeros(G + 1, bool)
    last_ok[q[:len(keep)] + 1] = True
    shown = np.zeros(G + 1, bool)
    states, cities, top = np.zeros(T, np.uint16), np.zeros(T, np.uint16), np.zeros(T, np.float32)
    area = m.area_np[cells] * R_KM ** 2
    for t in range(T):
        d = D[t]
        n = np.bincount(d, minlength=G + 1)
        n[0] = 0
        shown = last_ok if t == T - 1 else ((n >= RISE) | (shown & (n >= FALL))) & (new > 0)
        states[t], cities[t] = shown.sum(), ((n > 0) & ~shown).sum()
        a = np.bincount(d, area, G + 1)
        top[t] = a[1:].max(initial=0)
        s = np.where(shown[d], new[d], 0).astype(np.uint16)
        if t < T - 1:                                                   # 大きな国に囲まれた都市国家は、穴に見えないように周りの色にする
            r = np.r_[s, np.uint16(0)][nb]
            k = (s == 0) & (d > 0) & (r[:, 0] > 0) & (r == r[:, :1]).all(1)
            s[k] = r[k, 0]
        D[t] = s
    # 境を接したことのある国の組
    pairs, L = [], len(order)
    for t in np.unique(np.r_[np.arange(0, T, 20), T - 1]):
        a, b = np.repeat(D[t], 6).astype(np.int64), np.r_[D[t], np.uint16(0)][nb].ravel()
        k = (a > 0) & (b > a)
        pairs.append(np.unique(a[k] * 65536 + b[k]))
        p = D[max(t - 20, 0)].astype(np.int64)                              # 同じ土地を続けて治めた国どうしも、違う色にする
        q = D[t].astype(np.int64)
        k = (p > 0) & (q > 0) & (p != q)
        pairs.append(np.unique(np.minimum(p, q)[k] * 65536 + np.maximum(p, q)[k]))
    for t in range(1, T):                                                   # 短いあいだだけの国も、まわりの国、前の持ち主と違う色にする
        k = np.flatnonzero(D[t] != D[t - 1])
        d = np.r_[D[t], np.uint16(0)].astype(np.int64)
        a, b = np.repeat(d[k], 7), np.c_[d[nb[k]], D[t - 1][k]].ravel()
        q = (a > 0) & (b > 0) & (a != b)
        pairs.append(np.unique(np.minimum(a, b)[q] * 65536 + np.maximum(a, b)[q]))
    pairs = np.unique(np.concatenate(pairs))
    contact = {}
    for a, b in zip((pairs // 65536).tolist(), (pairs % 65536).tolist()):
        contact.setdefault(a, []).append(b)
        contact.setdefault(b, []).append(a)
    w, span = np.zeros(L + 1), (np.full(L + 1, T), np.full(L + 1, -1))
    for t in range(0, T, 5):
        n = np.bincount(D[t], minlength=L + 1)
        w += n
        span[0][(n > 0) & (span[0] == T)] = t
        span[1][n > 0] = t
    w[0] = -1
    rgb = colors(contact, w, span)
    rgb[0] = 0
    # 国のない土地のうち、となりの国の領土として塗るマス
    more = np.flatnonzero((host >= 0) & (host != np.arange(len(host))))
    more = more[back[host[more]] >= 0]
    src = np.r_[np.arange(len(cells)), back[host[more]]]
    full = np.r_[cells, more]
    last, at, cell, own, mon = np.zeros(len(full), np.uint16), [0], [], [], []
    when = np.zeros(len(cells) + 1, np.uint8)                               # その年の、持ち主が変わった月
    place = np.searchsorted(cells, st.log_cell)
    for t in range(T):
        d = D[t][src]
        when[:] = 0
        when[place[st.log_at[t]:st.log_at[t + 1]]] = st.log_mon[st.log_at[t]:st.log_at[t + 1]]
        k = np.flatnonzero(d != last)
        cell.append(full[k])
        own.append(d[k])
        mon.append(when[src[k]])
        at.append(at[-1] + len(k))
        last = d
    return dict(at=np.array(at, np.uint32), cell=np.concatenate(cell).astype(np.uint16), own=np.concatenate(own).astype(np.uint16), mon=np.concatenate(mon).astype(np.uint8), rgb=rgb,
                states=states, cities=cities, top=np.round(top / 1e4).astype(np.uint16), contact=contact, order=order)
