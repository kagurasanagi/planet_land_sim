"""あとで起こす出来事の一覧。

国ごとの計算は年の初めにまとめて行い、起きることが決まったものは、その年のうちのある月に起こす（Nations.later）。会戦のあとに起こすこと（Armies.after）も、ここの表を使う。
予定は「出来事の番号」と「引数（数だけ）」で持つ。関数そのものを持たないので、途中の状態を保存でき、C++ でも同じ表で書ける（native/src/acts.h）。

ACTS の1行: 名前、引数の種類（i 整数、f 小数、v 残り全部が整数の並び）、起こすこと（W, 年, 引数…）。並びの順が番号になる。
"""
from __future__ import annotations

ACTS = [
    # 国（nations.py）
    ("parliament", "i", lambda W, y, s: W.parliament(s, y)),
    ("turn", "ii", lambda W, y, s, k: W.turn(s, k, y)),
    ("move", "i", lambda W, y, s: W.move_capital(s, y, 0.7)),
    ("revolt", "i", lambda W, y, s: W.revolt(s, y)),
    ("collapse", "i", lambda W, y, s: W.collapse(s, y)),
    ("seize", "iiii", lambda W, y, i, j, a, b: W.seize(i, j, a, b)),
    # 暮らし、街道、君主
    ("famine", "if", lambda W, y, s, v: W.event(y, "飢饉", s, cell=W.cap[s], val=v)),
    ("bankrupt", "i", lambda W, y, s: W.event(y, "破綻", s, cell=W.cap[s], val=float(W.eco.coin[s]))),
    ("road", "iifii", lambda W, y, s, c, km, n, why: W.roads.opened(s, c, km, n, why, y)),
    ("end", "ii", lambda W, y, s, why: W.rulers.end(s, y, why)),
    ("law", "i", lambda W, y, s: W.event(y, "継承法", s, val=int(W.rulers.succ[s]))),
    # 外交（wars.py）
    ("tie", "iiifi", lambda W, y, s, l, k, x, what: W.wars.tie(s, l, k, x, what, y)),
    ("submit", "ii", lambda W, y, s, l: W.wars.submit(s, l, y)),
    ("part_ways", "ii", lambda W, y, a, b: W.wars.part_ways(a, b, y)),
    ("befriend", "ii", lambda W, y, a, b: W.wars.befriend(a, b, y)),
    ("coalition", "i", lambda W, y, h: W.wars.coalition(h, y)),
    ("aim", "iif", lambda W, y, a, d, r: W.wars.aim(a, d, y, r)),
    # 結びつき（unions.py）
    ("rise", "iii", lambda W, y, s, form, why: W.unions.rise(s, form, y, why)),
    ("grant", "i", lambda W, y, s: W.unions.grant(s, y)),
    ("unite", "ii", lambda W, y, s, l: W.unions.unite(s, l, y)),
    ("part", "ii", lambda W, y, s, l: W.unions.part(s, l, y)),
    ("secede", "ii", lambda W, y, s, i: W.unions.secede(s, i, y)),
    ("one", "i", lambda W, y, s: W.unions.one(s, y, "中央の力が強まり、州ごとの法と軍がなくなった")),
    ("join", "ii", lambda W, y, s, t: W.unions.join(s, t, y)),
    ("league", "iv", lambda W, y, why, *m: W.unions.league(list(m), why, y)),
    # 教皇（church.py）
    ("give", "ii", lambda W, y, k, o: W.church.give(k, o, y)),
    ("widen", "iii", lambda W, y, k, p, t: W.church.widen(k, p, t, y)),
    ("bless", "iiiif", lambda W, y, k, s, p, good, like: W.church.bless(k, s, p, good, like, y)),
    ("expel", "iiiii", lambda W, y, k, s, row, p, hit: W.church.expel(k, s, row, p, hit, y)),
    ("settle_war", "iiiii", lambda W, y, w, no, a, d, p: W.church.settle_war(w, no, a, d, p, y)),
    ("rival", "ii", lambda W, y, s, k: W.event(y, "対立教皇", s, cell=W.cap[s], val=k, size=90, hint="教皇の選挙で意見が割れ、強い国が別の教皇を立てた")),
    ("reunite", "iii", lambda W, y, s, c, k: W.event(y, "教皇の合一", s if s >= 0 and W.alive[s] else -1, cell=c, val=k, size=80, hint="各地の聖職者が集まり、教皇を1人に決め直した")),
    ("crusade", "iiv", lambda W, y, k, t, *m: W.church.march(k, list(m), t, y)),
    # 会戦のあと（armies.py）
    ("turned", "iiii", lambda W, y, s, lead, w, k: W.armies.turned(s, lead, w, k)),
    ("slain", "iiii", lambda W, y, s, u, row, k: W.armies.slain(s, u, row, k)),
    ("desert", "iii", lambda W, y, t, l, k: W.armies.desert(t, l, k)),
]
NUM = {a[0]: i for i, a in enumerate(ACTS)}
KINDS = [a[1] for a in ACTS]
RUN = [a[2] for a in ACTS]


def pack(name, args):
    """予定1つ: (番号, 引数)。引数は、表の種類どおりの Python の数にそろえる。"""
    n = NUM[name]
    k = KINDS[n]
    if k[-1] == "v":
        k = k[:-1] + "i" * (len(args) - len(k) + 1)
    if len(k) != len(args):
        raise TypeError(f"{name}: 引数は {KINDS[n]}、渡されたのは {len(args)}個")
    return n, tuple([float(v) if t == "f" else int(v) for t, v in zip(k, args)])


def run(W, y, act):
    RUN[act[0]](W, y, *act[1])
