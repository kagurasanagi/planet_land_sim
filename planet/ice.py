"""氷床（GPU）。薄氷近似（SIA、Glen の流動則）で、降る雪と融ける量から厚さを求める。

  world.py : 目的の時代の氷床。月ごとの気候を使い、細かい格子で釣り合いを求める
  ages.py  : 地質時代ごとの氷の量。粗い格子で、間氷期の氷と、9万年かけて寒くなる氷期に育つ氷を求める
"""
from __future__ import annotations

import numpy as np
import warp as wp

from .mesh import DEV, R_KM, get_mesh

wp.set_module_options({"enable_backward": False})
R_M = R_KM * 1000.0
LAPSE = 6.0                            # 高さによる気温の下がり方 ℃/km
D_MAX = 4.0e8                          # 氷の広がりやすさの上限 m2/年（計算を安定させるため）
SOFT = 5.0                             # 氷の流れやすさの倍率（薄氷近似の氷床モデルで、観測の厚さに合わせるために普通に使われる値は 1〜6）
SLIDE = 0.8                            # 底のすべりの係数（地球の今の氷の量に合わせた）
SINK = 0.91 / 3.3                      # 氷の重みで地面が沈む割合（氷の厚さ1mあたり）


@wp.func
def month(t: wp.float32, p: wp.float32):
    """1か月の収支 m（水）。t: 月平均気温、p: その月の降水 m。降雪 - 積算暖度による融解。"""
    x = t / 4.5                        # 月平均が0℃近くでも、暑い日には融ける（日々のばらつき σ=4.5℃）
    warm = wp.max(0.399 * wp.exp(-0.5 * x * x) + x * 0.5 * (1.0 + wp.tanh(1.17 * x)), 0.0)
    return p * wp.clamp((3.0 - t) / 5.0, 0.0, 1.0) - 0.0065 * 30.4 * 4.5 * warm


@wp.kernel
def k_massbal(tsl: wp.array2d(dtype=wp.float32), pr: wp.array2d(dtype=wp.float32), s: wp.array(dtype=wp.float32),
              land: wp.array(dtype=wp.int32), b: wp.array(dtype=wp.float32)):
    """年間の収支 m/年（氷）。pr は mm/日。"""
    c = wp.tid()
    a = 0.0
    for m in range(12):
        a += month(tsl[m, c] - LAPSE * wp.max(s[c], 0.0) / 1000.0, pr[m, c] * 0.0304)
    b[c] = wp.where(land[c] != 0, a / 0.91, -20.0)


@wp.kernel
def k_massbal_year(t: wp.array(dtype=wp.float32), amp: wp.array(dtype=wp.float32), p: wp.array(dtype=wp.float32),
                   cool: wp.array(dtype=wp.float32), now: wp.array(dtype=wp.float32),
                   bed: wp.array(dtype=wp.float32), h: wp.array(dtype=wp.float32), sink: wp.float32,
                   b: wp.array(dtype=wp.float32)):
    """同じ収支を、年平均気温 t（海面）と季節の振れ幅 amp、年降水量 p m から求める。

    now: [時間の幅, 広がりやすさの上限, 寒くなった割合 0〜1, そのとき減る雨の割合, 海面]。海面より低い所の氷は海へ流れ出す。"""
    c = wp.tid()
    r = now[2]
    wet = (1.0 - now[3] * r) / 12.0
    s = wp.max(bed[c] + (1.0 - sink) * h[c], 0.0)
    a = 0.0
    for m in range(12):
        a += month(t[c] - cool[c] * r + amp[c] * wp.cos((wp.float32(m) + 0.5) * wp.pi / 6.0) - LAPSE * s / 1000.0, p[c] * wet)
    b[c] = wp.where(bed[c] > now[4], a / 0.91, -20.0)


@wp.kernel
def k_sum(a: wp.array(dtype=wp.float32), b: wp.array(dtype=wp.float32), o: wp.array(dtype=wp.float32)):
    c = wp.tid()
    o[c] = a[c] + b[c]


@wp.kernel
def k_sia_d(bed: wp.array(dtype=wp.float32), h: wp.array(dtype=wp.float32), sink: wp.float32, now: wp.array(dtype=wp.float32), soft: wp.float32, slide: wp.float32,
            pos: wp.array(dtype=wp.vec3), nb: wp.array2d(dtype=wp.int32), d: wp.array(dtype=wp.float32),
            peak: wp.array(dtype=wp.float32)):
    """氷の広がりやすさ（変形 H^5 S^2 とすべり H^4 S^2。すべりは Weertman の3乗則）。sink: 重みで地面が沈む割合。now[1]: 上限。"""
    c = wp.tid()
    up = 1.0 - sink
    s = bed[c] + up * h[c]
    g2 = 0.0
    n = 0.0
    for k in range(6):
        q = nb[c, k]
        if q >= 0:
            e = (bed[q] + up * h[q] - s) / (wp.length(pos[q] - pos[c]) * R_M)
            g2 += e * e
            n += 1.0
    hh = h[c]
    v = (soft * 3.0e-5 * hh + slide) * hh * hh * hh * hh * (2.0 * g2 / n)
    wp.atomic_max(peak, 0, v)
    d[c] = wp.min(v, now[1])


@wp.kernel
def k_sia(bed: wp.array(dtype=wp.float32), h: wp.array(dtype=wp.float32), sink: wp.float32, d: wp.array(dtype=wp.float32),
          b: wp.array(dtype=wp.float32), pos: wp.array(dtype=wp.vec3), nb: wp.array2d(dtype=wp.int32),
          wid: wp.array2d(dtype=wp.float32), area: wp.array(dtype=wp.float32), now: wp.array(dtype=wp.float32),
          h1: wp.array(dtype=wp.float32)):
    c = wp.tid()
    up = 1.0 - sink
    s = bed[c] + up * h[c]
    f = 0.0
    for k in range(6):
        q = nb[c, k]
        if q >= 0:
            sq = bed[q] + up * h[q]
            dd = wp.where(sq > s, d[q], d[c])                # 上流側の値を使う（氷のない所から流れ出さない）
            dd = 0.5 * (dd + 0.5 * (d[q] + d[c]))
            if (sq > s and h[q] <= 0.0) or (sq <= s and h[c] <= 0.0):
                dd = 0.0
            f += dd * (sq - s) * wid[c, k] / wp.length(pos[q] - pos[c])
    h1[c] = wp.max(h[c] + now[0] * (f / (area[c] * R_M * R_M) + b[c]), 0.0)


class CoarseIce:
    """粗い格子の氷床。気候が年平均と季節の振れ幅で与えられるときに使う。"""
    BLOCK = 40                                          # 収支を求め直すまでに進める回数

    def __init__(self, f=32):
        m = self.m = get_mesh(f)
        self.h, self.h1, self.d, self.b, self.bed, self.t, self.amp, self.p, self.cool = (m.zeros() for _ in range(9))
        self.peak, self.now = wp.zeros(1, dtype=wp.float32, device=DEV), wp.zeros(5, dtype=wp.float32, device=DEV)
        self.km2 = m.area_np / m.area_np.sum() * 4 * np.pi * R_KM ** 2
        run = lambda k, a: wp.launch(k, m.n, a, device=DEV)
        wp.load_module(device=DEV)
        with wp.ScopedCapture(device=DEV) as cap:       # くり返しをまとめてGPUに置く
            run(k_massbal_year, [self.t, self.amp, self.p, self.cool, self.now, self.bed, self.h, SINK, self.b])
            self.peak.zero_()
            for x, y in ((self.h, self.h1), (self.h1, self.h)) * (self.BLOCK // 2):
                run(k_sia_d, [self.bed, x, SINK, self.now, SOFT, SLIDE, m.pos, m.nb, self.d, self.peak])
                run(k_sia, [self.bed, x, SINK, self.d, self.b, m.pos, m.nb, m.wid, m.area, self.now, y])
        self.graph = cap.graph

    def grow(self, h0, bed, t, amp, p, years, sea=0.0, cool=None, dry=0.0):
        """h0 から years 年進めた厚さ m（氷の重みで沈んだ分も入れる）。

        cool: 終わりまでに下がる気温 ℃（場所ごと。はじめの9割の間に少しずつ下がる）。dry: そのとき減る雨の割合。"""
        for a, v in ((self.h, h0), (self.bed, bed), (self.t, t), (self.amp, amp), (self.p, p), (self.cool, 0 * t if cool is None else cool)):
            a.assign(np.asarray(v, np.float32))
        wide, at, was, D = (self.m.dx * R_M) ** 2, 0.0, None, 1e7
        while at < years:
            # 広がりやすさに合わせて時間の幅を決める。一番急な縁だけは、計算が安定する上限で頭打ちになる
            dt = min(float(np.clip(0.15 * wide / D, 2.0, 200.0)), (years - at) / self.BLOCK + 1e-3)
            r = 0.0 if cool is None else min((at + 0.5 * self.BLOCK * dt) / (0.9 * years), 1.0)
            self.now.assign(np.array([dt, 0.10 * wide / dt, r, dry, sea], np.float32))
            wp.capture_launch(self.graph)
            at += self.BLOCK * dt
            D = max(float(self.peak.numpy()[0]), 1e5)
            if cool is None and (was is None or at - was[0] > 3000.0):      # 量が変わらなくなったら終わる
                v = float((self.h.numpy() * self.km2).sum()) / 1000
                if was is not None and abs(v - was[1]) < 0.002 * max(v, 1e4) * (at - was[0]) / 3000.0:
                    break
                was = (at, v)
        return self.h.numpy()
