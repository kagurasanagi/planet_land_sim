"""国の歴史の状態を、名前のついた配列だけにして出し入れする。

  d = pack(W)         途中の状態を、名前 → numpy の配列、にする（文字列は UTF-8 の並び）
  unpack(W, d)        同じ入力から作った Nations（W）を、その状態にする。続きを計算すると、同じ歴史になる
C++ への受け渡しと、C++ の答え合わせの見本（tools/golden.py）に使う。C++ 側の同じ表は native/src/state.h。

配列と数は、部品（W, W.eco, …）の持ちものから自動で集める。一覧や辞書の形は、下の TABLES に書く。ここに書いていない形のものが増えると、pack がエラーにする。
1行の中の種類: i 整数、b 真偽、f 小数（Python の float）、d 小数（numpy の float64。32ビットの配列とかけたときの丸めが f と違う）、x 小数（f と d のどちらも入る）、s 文字列
"""
from __future__ import annotations

from operator import attrgetter

import numpy as np

PARTS = ("", "eco", "folk", "court", "rulers", "wars", "faith", "roads", "armies", "unions", "church", "cause", "season", "quake")
# ほかの値から作り直せるもの、入力、ほかの部品
SKIP = {"L", "time", "clocks", "_core", "season", "eco", "folk", "court", "rulers", "wars", "faith", "roads", "armies", "unions", "church", "cause", "quake",
        "folk.gmap", "folk.belts", "roads.fast", "wars.armies", "armies.P3", "armies.nb", "armies.rough", "armies.speed", "armies.sea"}


class Vec:
    """数の一覧。"""
    def __init__(s, kind): s.kind = kind
    def put(s, v, n, d): d[n] = column(s.kind, v, n)
    def get(s, d, n): return values(s.kind, d[n])


class Rows:
    """決まった個数の数の行の一覧。row: 行が書きかえられるなら list。"""
    def __init__(s, kind, row=tuple): s.kind, s.row = kind, row
    def put(s, v, n, d): d[n] = matrix(s.kind, v, n)
    def get(s, d, n): return rows(s.kind, d[n], s.row)


class Logs:
    """行ごとに長さの違う配列を持つ一覧。kind: 先頭の数、types: 続く配列の型。名前.n に数と長さ、名前.0 からに、つないだ配列。"""
    def __init__(s, kind, *types, only=False): s.kind, s.types, s.only = kind, types, only
    def put(s, v, n, d):
        v = [(r,) for r in v] if s.only else v
        k = len(s.kind)
        d[n + ".n"] = matrix(s.kind + "i", [(*r[:k], len(r[k])) for r in v], n)
        for i, t in enumerate(s.types):
            a = [r[k + i] for r in v]
            assert all(q.dtype == t for q in a), (n, i, t)
            d[f"{n}.{i}"] = np.concatenate(a) if a else np.zeros(0, t)
    def get(s, d, n):
        q = rows(s.kind + "i", d[n + ".n"], tuple)
        at = np.cumsum([0] + [r[-1] for r in q]).tolist()
        r = [(*h[:-1], *(d[f"{n}.{i}"][a:b].copy() for i in range(len(s.types)))) for h, a, b in zip(q, at, at[1:])]
        return [x[0] for x in r] if s.only else r


class Map:
    """辞書。入れた順を保つ。"""
    def __init__(s, key, val, row=None): s.key, s.val, s.row = key, val, row
    def put(s, v, n, d):
        one = len(s.key) == 1
        d[n] = matrix(s.key + s.val, [((k,) if one else k) + (tuple(x) if s.row else (x,)) for k, x in v.items()], n)
    def get(s, d, n):
        k = len(s.key)
        return {(r[0] if k == 1 else r[:k]): s.row(r[k:]) if s.row else r[k] for r in rows(s.key + s.val, d[n], tuple)}


class Structs:
    """項目の決まった記録。項目ごとに1つの配列にする。形: 数は1文字、"I" 整数の一覧、"A" int64 の配列、"IF" (整数, 小数) の一覧、"II" 整数2つの一覧。"""
    def __init__(self, **fields): self.fields = fields
    def cols(s, v, n, d):
        for f, t in s.fields.items():
            a = [r[f] for r in v]
            if len(t) == 1 and t not in "IA":
                d[f"{n}.{f}"] = column(t, a, f"{n}.{f}")
            else:
                d[f"{n}.{f}.n"] = np.array([len(x) for x in a], np.int64)
                d[f"{n}.{f}"] = matrix({"IF": "ix", "II": "ii"}[t], [q for x in a for q in x], f"{n}.{f}") if len(t) == 2 else np.array([int(q) for x in a for q in x], np.int64)
    def back(s, d, n):
        c = {}
        for f, t in s.fields.items():
            a = d[f"{n}.{f}"]
            if len(t) == 1 and t not in "IA":
                c[f] = values(t, a)
                continue
            at = np.cumsum(np.r_[0, d[f"{n}.{f}.n"]]).tolist()
            a = a.copy() if t == "A" else a.tolist() if t == "I" else rows("if" if t == "IF" else "ii", a, list if t == "IF" else tuple)
            c[f] = [a[i:j] for i, j in zip(at, at[1:])]
        return [dict(zip(c, r)) for r in zip(*c.values())]


class Records(Structs):
    """記録の一覧。"""
    put, get = Structs.cols, Structs.back


class Table(Structs):
    """番号 → 記録、の辞書。"""
    def put(s, v, n, d):
        d[n + ".key"] = column("i", list(v), n)
        s.cols(list(v.values()), n, d)
    def get(s, d, n): return dict(zip(values("i", d[n + ".key"]), s.back(d, n)))


class Maybe(Structs):
    """1つの記録か None。"""
    def put(s, v, n, d): s.cols([] if v is None else [v], n, d)
    def get(s, d, n): return (s.back(d, n) or [None])[0]


class Text:
    """(文, 数) の一覧。"""
    def put(s, v, n, d):
        b = [t.encode() for t, _ in v]
        d[n + ".n"] = np.array([(len(t), k) for t, (_, k) in zip(b, v)], np.int64).reshape(-1, 2)
        d[n] = np.frombuffer(b"".join(b), np.uint8)
    def get(s, d, n):
        b, r, i = d[n].tobytes(), [], 0
        for m, k in d[n + ".n"].tolist():
            r.append((b[i:i + m].decode(), k))
            i += m
        return r


class Counts:
    """文字列 → 回数。"""
    def put(s, v, n, d): Text().put(list(v.items()), n, d)
    def get(s, d, n): return dict(Text().get(d, n))


class Months:
    """月ごとの一覧。月を行の先頭の列にする。args: 最後に、長さの違う引数（番号と数）がつく。"""
    def __init__(s, kind, args=False): s.kind, s.args = kind, args
    def put(s, v, n, d):
        d[n] = matrix("i" + s.kind, [(m, *(r[:-1] if s.args else r)) for m, q in enumerate(v) for r in q], n)
        if s.args:
            a = [r[-1] for q in v for r in q]
            d[n + ".n"], d[n + ".args"] = np.array([len(x) for x in a], np.int64), np.array([x for y in a for x in y], float)
    def get(s, d, n):
        out, q = [[] for _ in range(12)], rows("i" + s.kind, d[n], tuple)
        a = args(d, n, [r[-1] for r in q]) if s.args else None
        for i, r in enumerate(q):
            out[r[0]].append((*r[1:], a[i]) if s.args else r[1:])
        return out


class Acts:
    """起こすことの一覧（acts.py の番号と引数）。"""
    def put(s, v, n, d):
        d[n], d[n + ".n"] = np.array([k for k, _ in v], np.int64), np.array([len(a) for _, a in v], np.int64)
        d[n + ".args"] = np.array([x for _, a in v for x in a], float)
    def get(s, d, n): return list(zip(d[n].tolist(), args(d, n, d[n].tolist())))


class Hosts:
    """戦争の番号 → [攻めた側の軍, 守った側の軍]。軍ごとの記録を、順に並べる。"""
    of = Records(id="i", s="i", w="i", side="i", c="i", men="x", full="x", gen="i", gid="i", king="i", mor="x", tired="x", sup="x", mode="i", path="I", aim="i", prog="x", allies="IF", rest="i", left="x", seen="I", last="i", wary="x", ring="x", cut="i")
    def put(s, v, n, d):
        d[n + ".key"] = column("i", list(v), n)
        s.of.put([{f: (getattr(h, f) or ()) if f == "seen" else getattr(h, f) for f in s.of.fields} for q in v.values() for side in q for h in side], n, d)
    def get(s, d, n):
        from .armies import Host
        out = {w: [[], []] for w in d[n + ".key"].tolist()}
        for r in s.of.get(d, n):
            h = Host(r["id"], r["s"], r["w"], r["side"], r["c"], r["men"])
            for f, x in r.items():
                setattr(h, f, (tuple(x) if x else None) if f == "seen" else x)
            out[h.w][h.side - 1].append(h)
        return out


class Pairs:
    """番号 → (整数の一覧, 整数の一覧)。"""
    of = Table(a="I", b="I")
    def put(s, v, n, d): s.of.put({k: dict(a=a, b=b) for k, (a, b) in v.items()}, n, d)
    def get(s, d, n): return {k: (r["a"], r["b"]) for k, r in s.of.get(d, n).items()}


class Arrays:
    """名前 → 配列。"""
    def put(s, v, n, d): d.update({f"{n}.{k}": a.copy() for k, a in v.items()})
    def get(s, d, n): return {k[len(n) + 1:]: a.copy() for k, a in d.items() if k.startswith(n + ".")}


class Found:
    """発明の (年, マス) か None。なければ -1。"""
    def put(s, v, n, d): d[n] = np.array([(-1, -1) if r is None else r for r in v], np.int64)
    def get(s, d, n): return [None if r[0] < 0 else tuple(r) for r in d[n].tolist()]


class Par:
    """調整できる数。名前 → 小数。"""
    def put(s, v, n, d): d.update({f"{n}.{k}": np.float64(x) for k, x in v.items()})
    def get(s, d, n): return {k[len(n) + 1:]: float(a) for k, a in d.items() if k.startswith(n + ".")}


class Flags:
    """名前の集まり。入っているものを True にする。"""
    def put(s, v, n, d): d.update({f"{n}.{k}": np.asarray(True) for k in v})
    def get(s, d, n): return {k[len(n) + 1:] for k in d if k.startswith(n + ".")}


I4, F4 = np.int32, np.float32
TABLES = {
    "par": Par(), "on": Flags(), "free": Vec("i"), "events": Rows("iiiiifi"), "whys": Text(), "evm": Vec("i"), "states": Map("i", "iiiiii", list), "agenda": Months("iii", args=True), "causes": Counts(),
    "forms_log": Rows("iii"), "caps_log": Rows("iii"), "log": Logs("", I4, I4, np.uint8), "held_log": Logs("i", np.uint16, I4), "series": Logs("", F4, only=True), "pop_log": Logs("", F4, only=True),
    "eco.found": Found(), "eco.when": Vec("f"), "eco.world": Rows("ixxiif"),
    "eco.plague": Maybe(big="b", m0="d", y="i", c="i", dead="f", all="d", left="i"),
    "folk.par_": Vec("i"), "folk.age_": Vec("x"), "folk.log": Logs("i", I4, I4, I4, F4, F4),
    "court.people": Rows("i" * 20, list), "court.houses": Rows("iiii"), "rulers.reign": Rows("i" * 20, list), "rulers.dynasty": Rows("iiiii"),
    "wars.id": Table(no="i", big="b", bs="x", A="I", B="I", y="f", cb="i", hw="x", goal="A", V="f", VA="f", VB="f", za="f", zd="f", ea="x", ed="x", ua="i", ud="i", na="i", nd="i"),
    "wars.free": Vec("i"), "wars.soon": Months("iiii"), "wars.odds": Map("ii", "f"), "wars.pay": Rows("iiiixi"), "wars.wlog": Rows("iiffixiiiib"), "wars.pacts": Rows("iiiff"), "wars.open": Map("iii", "f"),
    "wars.plot": Table(d="i", ua="i", ud="i", cb="i", y="f", due="f", known="b", king="f"), "wars.claim": Map("ii", "f"),
    "faith.log": Logs("i", I4, np.int16), "faith.slog": Rows("iii"),
    "roads.work": Map("i", "iiix", list), "roads.log": Logs("i", I4, np.int8), "roads.stat": Rows("iffff"),
    "armies.at": Hosts(), "armies.mine": Pairs(), "armies.hosts": Rows("iiiii", list), "armies.track": Rows("iiiiiii"), "armies.taken": Rows("iiiixi", list), "armies.after": Acts(), "armies.guards": Logs("i", I4, np.uint16),
    "armies.battles": Records(**{k: "i" for k in "war t cell kind sky land a b na nb la lb ga gb ka kb win da db turn ca cb oa ob".split()}, steps="II", calm="b"),
    "unions.units": Rows("i" * 8, list), "unions.log": Logs("i", I4, I4), "unions.heir": Map("ii", "i"), "unions.freed": Rows("iii"),
    "church.ban": Map("ii", "i"), "church.log": Rows("iiiii", list), "cause.b": Arrays(),
}
# 書き足すだけで、計算では読み返さない記録。見本では、その回に増えた行だけを持つ（名前.base に、前からある行の数）
LOGS = ("events", "whys", "evm", "forms_log", "caps_log", "log", "held_log", "series", "pop_log", "eco.world", "folk.log", "wars.wlog", "wars.pacts", "faith.log", "roads.log", "roads.stat",
        "armies.track", "armies.guards", "unions.log")
NONE = {"wars.pairs", "wars.grow"}                                           # まだ決まっていないあいだ None の配列


# ---- 数の並び ----------------------------------------------------------------
CHECK = True                                                                 # 1つずつ種類を確かめる。長い歴史では遅いので、見本を取るときは切れる
OK = dict(i=(int, np.integer), b=(bool, np.bool_), f=(float,), d=(np.float64,), x=(float, int))      # np.float64 は float でもある


def check(kind, v, name):
    if not isinstance(v, OK[kind]) or kind == "f" and isinstance(v, np.float64) or kind == "i" and isinstance(v, bool):
        raise TypeError(f"{name}: 種類 {kind} に {type(v).__name__} の {v!r}")


def column(kind, v, name):
    for x in v if CHECK else ():
        check(kind, x, name)
    return np.array(v, dict(i=np.int64, b=bool).get(kind, np.float64))


def values(kind, a):
    return [np.float64(x) for x in a.tolist()] if kind == "d" else a.tolist()


def matrix(kind, v, name):
    """行の一覧を、2次元の配列にする。小数が1つでもあれば、全部を小数で持つ。"""
    for r in v if CHECK else ():
        if len(r) != len(kind):
            raise TypeError(f"{name}: 1行は {len(kind)}個のはずが {len(r)}個")
        for k, x in zip(kind, r):
            check(k, x, name)
    return np.array(v, np.int64 if set(kind) <= {"i", "b"} else np.float64).reshape(-1, len(kind))


def rows(kind, a, row):
    if a.dtype == np.int64 and "b" not in kind:
        return [row(r) for r in a.tolist()]
    to = [dict(i=int, b=bool, d=np.float64).get(k, float) for k in kind]
    return [row(f(x) for f, x in zip(to, r)) for r in a.tolist()]


def args(d, n, ops):
    """予定の引数。整数か小数かは、acts.py の表で決まる。"""
    from . import acts
    out, v, i = [], d[n + ".args"].tolist(), 0
    for op, m in zip(ops, d[n + ".n"].tolist()):
        out.append(acts.pack(acts.ACTS[op][0], v[i:i + m])[1])
        i += m
    return out


# ---- 全体 -------------------------------------------------------------------
def lengths(W):
    """記録の、いまの行の数。この年の出来事は、年の終わりに並べ直すので、年の初めから数える。"""
    n = {k: len(attrgetter(k)(W)) for k in LOGS}
    return n | dict.fromkeys(("events", "whys", "evm"), W.ev_at)


def pack(W, since=None):
    """since: 記録を、この行（lengths の値）から後だけにする。"""
    d = {}
    for p in PARTS:
        o = getattr(W, p) if p else W
        for k, v in vars(o).items():
            n = f"{p}.{k}" if p else k
            if n in SKIP or k == "W":
                continue
            if n in TABLES:
                if since and n in since:
                    d[n + ".base"], v = np.asarray(since[n]), v[since[n]:]
                TABLES[n].put(v, n, d)
            elif isinstance(v, np.ndarray):
                d[n] = v.copy()
            elif isinstance(v, np.random.Generator):
                d[n] = rng(v)
            elif isinstance(v, (bool, int, float, np.generic)):
                d[n] = np.asarray(v)
            elif v is not None or n not in NONE:
                raise TypeError(f"{n}: {type(v).__name__} の形が state.py の表にない")
    d["S"] = np.asarray(W.S)
    return d


def unpack(W, d):
    for p in PARTS:
        o = getattr(W, p) if p else W
        for n, t in TABLES.items():
            if (n.rpartition(".")[0]) == p:
                setattr(o, n.rpartition(".")[2], t.get(d, n))
    of = {p: getattr(W, p) if p else W for p in PARTS}
    for n, a in d.items():
        p, _, k = n.rpartition(".")
        if p not in of or n in TABLES:
            continue
        if k == "rng":
            load(of[p].rng, a)
        else:
            setattr(of[p], k, a.copy() if a.ndim else a.item())
    for n in NONE - d.keys():
        setattr(of[n.rpartition(".")[0]], n.rpartition(".")[2], None)
    W.roads.links()
    return W


def rng(g):
    """乱数の状態。C++ の Rng::save と同じ並び。"""
    s, m = g.bit_generator.state, (1 << 64) - 1
    v, i = s["state"]["state"], s["state"]["inc"]
    return np.array([v >> 64, v & m, i >> 64, i & m, s["has_uint32"], s["uinteger"]], np.uint64)


def load(g, a):
    v = [int(x) for x in a]
    g.bit_generator.state = dict(bit_generator="PCG64", state=dict(state=v[0] << 64 | v[1], inc=v[2] << 64 | v[3]), has_uint32=v[4], uinteger=v[5])
