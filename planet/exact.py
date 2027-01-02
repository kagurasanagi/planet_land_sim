"""足し算の順を決めた計算。

行列の積（@）は、計算する順がCPUごとに違い、最後の桁が変わることがある。国の歴史は小さな差でも別の歴史になるので、ここの式で書く。C++（native/src/num.h）も同じ順で計算する。
"""
from __future__ import annotations


def total(v):
    """順に足す。Python の sum は、numpy の小数なら順に足し、ふつうの小数なら誤差を補うので、型で最後の桁が変わる。"""
    r = 0.0
    for x in v:
        r += x
    return r


def dot3(a, b):
    """最後の軸（3つ）の内積。a, b のどちらかが1本でもよい。"""
    return a[..., 0] * b[..., 0] + a[..., 1] * b[..., 1] + a[..., 2] * b[..., 2]


def waves(B, v):
    """B（行 × 24）と v（24）の積。4つずつ足してから、順に足す。

    行の数が4で割りきれないとき、最後の1〜3行だけ足す順が違う。0.3.0 までの行列の積と同じ歴史になるように、それに合わせている。
    """
    p = B * v
    r = _run(((p[:, 0::4] + p[:, 1::4]) + p[:, 2::4]) + p[:, 3::4])
    k, n = len(p) - len(p) % 4, len(p) % 4
    if n >= 2:
        r[k:k + 2] = _run(p[k:k + 2, 0::2]) + _run(p[k:k + 2, 1::2])
    if n % 2:
        a, b, c, d = (_run(p[-1:, i::4]) for i in range(4))
        r[-1:] = (a + c) + (b + d)
    return r


def _run(p):
    """行ごとに、左から順に足す。"""
    r = p[:, 0].copy()
    for i in range(1, p.shape[1]):
        r += p[:, i]
    return r
