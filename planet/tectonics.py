"""プレートテクトニクス（GPU）。

地殻を「粒子」の集まりで持ち、プレートごとに剛体として回す。粒子の値は移動で混ざらないので、
何億年動かしても大陸の形や厚さがぼやけない。格子は、粒子を写し取って隣どうしの関係を調べるのに使う。

1ステップの流れ
  1. トルクの釣り合いからプレートの回転を求める（Clennett et al. 2023。スラブの引き、海嶺の押し、マントルの抵抗）
  2. 粒子を動かし、重なった所は沈み込みか衝突、すき間には新しい海洋地殻を作る
  3. 火山弧、造山、ホットスポット、地殻の流動で厚さを変える
  4. アイソスタシーで標高を決め、海水量を一定にして海面を求める
  5. 侵食と堆積（surface.py）
  ときどき: 分裂、合体、沈み込みの開始（Cortial et al. 2019 の考え方を広げたもの）
長さは km、時間は百万年（Myr）、速さは km/Myr（= mm/年）。
"""
from __future__ import annotations

import json
from dataclasses import dataclass, field

import numpy as np
import warp as wp

from . import why
from .label import label as connected
from .peril import rank
from .mesh import DEV, R_KM, Mesh, downsample, get_mesh, nearest_cell, upsample
from .mantle import Mantle, MantleParams, PlateDrag, rotation

wp.set_module_options({"enable_backward": False})

NP = 64        # プレート番号の上限
KB = 6         # 1マスに入る粒子の上限
FX = float(2 ** 24)
NEW = 255
UNIT = 3e15    # 力の単位を決める抵抗 Pa s/m。1マスにこの抵抗がかかって 1 km/Myr で動くときの力を1とする
SIDES = 3.0 ** 0.5         # 境界に沿ったマスの辺の向きを足し合わせると、境界の長さ ÷ マスの幅 の√3倍になる
EDGES = 2.2                # 境界に沿ったマスの辺の数 ÷（境界の長さ ÷ マスの幅）。向きによる差をならした値
HEAD_KM, OUT_FRAC = 260.0, 1 / 3        # 巨大噴火の半径 km と、マグマのうち地表に出る割合（自分で決めた値）
# 超大陸とみなす条件: 一番大きい大陸が、大陸全体に占める割合（今の地球は 0.73）
SUPER_ON, SUPER_OFF = 0.85, 0.60
RHO_M, RHO_C, RHO_O, RHO_S, RHO_W = 3300.0, 2830.0, 2950.0, 2400.0, 1030.0


@dataclass
class TectParams:
    f: int = 256
    seed: int = 1
    t_total: float = 1000.0          # Myr
    t_start: float = 0.0             # 計算を始める時刻。負にすると、0までは慣らし期間になる（出来事に数えない）
    dt: float = 1.0
    n_plates: int = 14               # 目標の枚数（大・中のプレート）
    cont_frac: float = 0.40          # 大陸地殻の面積（大陸棚を含む。地球は約40%）
    crust_km: float = 34.3           # 大陸地殻の平均の厚さ km（堆積物を含む）。地球の体積 72億km3 ÷ 広さ 2.10億km2（Cogley 1984、要旨と表の引用だけ確認）
    water_km3: float = 1.362e9       # 海水と、氷床になっている水の合計（地球と同じ）
    slab_c: float = 0.18             # スラブの重さのうち、プレートを引く割合（今の地球のプレートの速さ・向き・縮む面積に合わせた。Clennett 2023 は 0.2-0.25）
    suction: float = 0.25            # 上側プレートが海溝へ引かれる力（スラブの引きに対する比）
    friction: float = 1.2e12         # 境界のこすれ合い N/m（62 km/Myr のとき。沈み込み帯の面の摩擦 7〜15 MPa × 幅100〜150km。Lamb 2006）
    collide: float = 8e12            # 大陸の衝突の抵抗 N/m（45 km/Myr、両側の地殻の厚さの和が 105km のとき。インドとチベットの見積もり 7〜10e12）
    vmax: float = 200.0              # 速さの上限 km/Myr。計算の安全のためで、ふだんは届かない（地球で一番速かったインドは約180）
    arc_rate: float = 0.55           # 火山弧の厚さの増え方 km/Myr（収束 50 km/Myr のとき。海溝1kmあたり73km3/Myr にあたる）
    orogen_km: float = 150.0         # 衝突で縮む幅の目安 km（標準偏差）。力は山脈の外の内陸まで届く
    squeeze: float = 0.35            # 海溝の背後の大陸が縮む速さの、中立の線を超えた分に対する比（縮んでいる所の中央値 6.3 km/Myr に合わせた）
    back_km: float = 230.0           # 縮んで厚くなる所の幅
    eat: float = 35.0                # 海溝で大陸の縁が削り取られる量。海溝1kmあたり km3/Myr（収束 50 km/Myr のとき）
    keep_sed: float = 0.50           # 沈み込む海底の堆積物のうち、上側のプレートに付け加わる割合
    start: float = 0.25              # 大陸の縁で沈み込みが始まるとき、はじめにぶら下がっている板の量（いっぱいに沈んだ板に対する比。自分で決めた値）
    sink: float = 0.30               # 大陸どうしの衝突で、縮んだ地殻のうちマントルへ沈んで失われる割合（ヒマラヤ、ザグロスなどで3割以上。Zhu et al. 2024）
    crust_flow: float = 55.0         # これより厚い地殻は下部が流れて広がる km（アルプスやザグロスの 50〜55km は保たれ、チベットは高原になる）
    smear: float = 10.0              # 地殻の厚さの凸凹がならされる速さ km2/Myr（3億年で約80kmの幅。大西洋の縁は約2億年たっても薄いままなので、小さくした）
    breakup: float = 10.0            # 大陸の地殻がこの厚さ km まで薄く伸びたら、割れて海底ができ始める（縁の外側の厚さ。EGU2017-3899）
    rift_km: float = 80.0            # 大陸が割れるとき、引き伸ばされて薄くなる幅 km（標準偏差。自分で決めた値）
    insulate: float = 0.35           # 大陸の下にこもった熱の、割れやすさへの効き方（底の熱い塊を1として）
    rift_cold: float = 0.08          # 底に熱のない大陸の割れやすさ（熱が十分なときは 2〜4）
    fill: float = 0.8                # 大陸の中で止まった裂け目が、マグマと土砂で埋まる速さ km/Myr（自分で決めた値）
    n_hotspots: int = 36
    erosion_every: int = 2           # 何ステップごとに侵食を計算するか
    mantle: MantleParams = field(default_factory=MantleParams)      # マントル（真の極移動、大陸を引き寄せる流れ）


@wp.struct
class Parts:
    pos: wp.array(dtype=wp.vec3)
    cell: wp.array(dtype=wp.int32)
    plate: wp.array(dtype=wp.int32)      # -1 は空き
    kind: wp.array(dtype=wp.int32)       # 0 海洋 1 大陸
    hc: wp.array(dtype=wp.float32)       # 地殻の厚さ km（堆積物を除く）
    sed: wp.array(dtype=wp.float32)      # 堆積物 km
    age: wp.array(dtype=wp.float32)      # 海洋地殻の年齢 Myr
    orog: wp.array(dtype=wp.float32)     # 最近の造山の強さ km/Myr（移動平均）
    orogt: wp.array(dtype=wp.float32)    # 最後の造山からの時間 Myr
    hard: wp.array(dtype=wp.float32)     # 侵食されやすさの倍率
    fdir: wp.array(dtype=wp.vec3)        # しゅう曲の軸の向き（海では海嶺の向き）
    prov: wp.array(dtype=wp.int32)       # 大陸の出身。0 海、1〜 はじめの大陸のかけら、NEW 後からできた大陸地殻


FIELDS = dict(pos=wp.vec3, cell=wp.int32, plate=wp.int32, kind=wp.int32, hc=wp.float32, sed=wp.float32,
              age=wp.float32, orog=wp.float32, orogt=wp.float32, hard=wp.float32, fdir=wp.vec3, prov=wp.int32)


@wp.func
def tangent(v: wp.vec3, r: wp.vec3):
    return v - r * wp.dot(v, r)


@wp.kernel
def k_move(p: Parts, w: wp.array(dtype=wp.vec3), dt: wp.float32, pos: wp.array(dtype=wp.vec3),
           nb: wp.array2d(dtype=wp.int32), tpw: wp.mat33):
    """プレートごとに回し、そのあと全体を極移動の分だけ回す。"""
    i = wp.tid()
    q = p.plate[i]
    if q < 0:
        return
    om = w[q]
    s = wp.length(om)
    if s > 1.0e-9:
        r = wp.quat_from_axis_angle(om / s, s * dt)
        p.pos[i] = wp.normalize(wp.quat_rotate(r, p.pos[i]))
        p.fdir[i] = wp.quat_rotate(r, p.fdir[i])
    p.pos[i] = wp.normalize(tpw @ p.pos[i])
    p.fdir[i] = tpw @ p.fdir[i]
    p.cell[i] = nearest_cell(p.pos[i], p.cell[i], pos, nb)
    p.age[i] = p.age[i] + dt
    p.orogt[i] = p.orogt[i] + dt


@wp.kernel
def k_bucket(p: Parts, cnt: wp.array(dtype=wp.int32), bucket: wp.array2d(dtype=wp.int32)):
    i = wp.tid()
    if p.plate[i] < 0:
        return
    c = p.cell[i]
    s = wp.atomic_add(cnt, c, 1)
    if s < KB:
        bucket[c, s] = i


@wp.kernel
def k_own(p: Parts, pos: wp.array(dtype=wp.vec3), nb: wp.array2d(dtype=wp.int32), cnt: wp.array(dtype=wp.int32),
          bucket: wp.array2d(dtype=wp.int32), own: wp.array(dtype=wp.int32), dist: wp.array(dtype=wp.float32)):
    """一番近い粒子。周りにいなければ -1。"""
    c = wp.tid()
    best = float(1.0e9)
    b = int(-1)
    for k in range(7):
        q = c
        if k < 6:
            q = nb[c, k]
        if q < 0:
            continue
        for s in range(wp.min(cnt[q], KB)):
            i = bucket[q, s]
            d = wp.length(p.pos[i] - pos[c])
            if d < best or (d == best and i < b):
                best = d
                b = i
    own[c] = b
    dist[c] = best


@wp.kernel
def k_spread(p: Parts, pos: wp.array(dtype=wp.vec3), nb: wp.array2d(dtype=wp.int32),
             a: wp.array(dtype=wp.int32), b: wp.array(dtype=wp.int32), dist: wp.array(dtype=wp.float32),
             left: wp.array(dtype=wp.int32)):
    """粒子のないマスに、隣が見つけた粒子を伝える。"""
    c = wp.tid()
    b[c] = a[c]
    if a[c] >= 0:
        return
    best = float(1.0e9)
    r = int(-1)
    for k in range(6):
        q = nb[c, k]
        if q >= 0 and a[q] >= 0:
            d = wp.length(p.pos[a[q]] - pos[c])
            if d < best or (d == best and a[q] < r):
                best = d
                r = a[q]
    b[c] = r
    dist[c] = best
    if r < 0:
        left[0] = 1


@wp.func
def beats(p: Parts, j: wp.int32, i: wp.int32, pol: wp.array2d(dtype=wp.int32)):
    """重なったとき j が上に残るなら True。"""
    if p.kind[i] != p.kind[j]:
        return p.kind[j] == 1
    s = pol[p.plate[i], p.plate[j]]
    if s != 0:
        return s > 0
    return p.plate[i] > p.plate[j]


@wp.kernel
def k_overlap(p: Parts, nb: wp.array2d(dtype=wp.int32), cnt: wp.array(dtype=wp.int32),
              bucket: wp.array2d(dtype=wp.int32), pol: wp.array2d(dtype=wp.int32), rov: wp.float32,
              lose: wp.array(dtype=wp.int32)):
    """lose[i] = 自分を負かした粒子の番号+1。"""
    i = wp.tid()
    lose[i] = 0
    a = p.plate[i]
    if a < 0:
        return
    c = p.cell[i]
    best = float(rov)
    r = int(-1)
    for k in range(7):
        q = c
        if k < 6:
            q = nb[c, k]
        if q < 0:
            continue
        for s in range(wp.min(cnt[q], KB)):
            j = bucket[q, s]
            if p.plate[j] != a:
                d = wp.length(p.pos[i] - p.pos[j])
                if (d < best or (d == best and j < r)) and beats(p, j, i, pol):      # 同じ距離なら番号で決める（一覧の並び順は毎回変わる）
                    best = d
                    r = j
    lose[i] = r + 1


@wp.kernel
def k_remove(p: Parts, lose: wp.array(dtype=wp.int32), coll: wp.array(dtype=wp.int64),
             accr: wp.array(dtype=wp.int64), loss: wp.array2d(dtype=wp.int32), lostv: wp.array(dtype=wp.int64),
             slab: wp.array(dtype=wp.int64), keep: wp.float32, sink: wp.float32):
    i = wp.tid()
    if lose[i] == 0:
        return
    j = lose[i] - 1
    a = p.plate[i]
    b = p.plate[j]
    wp.atomic_add(loss, a, b, 1)
    c = p.cell[i]
    if p.kind[i] == 1:
        if p.kind[j] == 1:                                 # 大陸どうし: 一部は沈み、残りは相手を厚くする
            wp.atomic_add(coll, c, wp.int64(FX * ((1.0 - sink) * p.hc[i] + p.sed[i])))
        else:                                              # 起こらない（海洋は大陸に負ける）
            wp.atomic_add(accr, c, wp.int64(FX * p.hc[i]))
    else:
        # 沈み込む堆積物の一部と、厚い海台・島弧は上側に付け加わる
        v = keep * p.sed[i] + 0.6 * wp.max(p.hc[i] - 9.0, 0.0)
        wp.atomic_add(accr, c, wp.int64(FX * v))
        wp.atomic_add(lostv, 0, wp.int64(FX * (1.0 - keep) * p.sed[i]))
        wp.atomic_add(slab, c, wp.int64(FX * wp.sqrt(wp.clamp(p.age[i], 0.0, 80.0))))     # 冷えて重くなった分


@wp.kernel
def k_kill(p: Parts, lose: wp.array(dtype=wp.int32)):
    i = wp.tid()
    if lose[i] != 0:
        p.plate[i] = -1


@wp.kernel
def k_dead(p: Parts, f: wp.array(dtype=wp.int32)):
    i = wp.tid()
    f[i] = wp.where(p.plate[i] < 0, 1, 0)


@wp.kernel
def k_list(f: wp.array(dtype=wp.int32), s: wp.array(dtype=wp.int32), out: wp.array(dtype=wp.int32)):
    i = wp.tid()
    if f[i] != 0:
        out[s[i]] = i


@wp.kernel
def k_gap(p: Parts, own: wp.array(dtype=wp.int32), dist: wp.array(dtype=wp.float32), rnew: wp.float32,
          f: wp.array(dtype=wp.int32)):
    c = wp.tid()
    f[c] = wp.where(dist[c] > rnew, 1, 0)


@wp.kernel
def k_create(p: Parts, pos: wp.array(dtype=wp.vec3), nb: wp.array2d(dtype=wp.int32), own: wp.array(dtype=wp.int32),
             w: wp.array(dtype=wp.vec3), gap: wp.array(dtype=wp.int32), slot: wp.array(dtype=wp.int32),
             free: wp.array(dtype=wp.int32), dt: wp.float32, breakup: wp.float32, thin: wp.array(dtype=wp.int64)):
    """すき間に新しい粒子を置く。大陸地殻は無から増やさない。

    離れる境界: 新しい海洋地殻（割れ始めた大陸なら、両側から引き伸ばされた薄い地殻）
    近づく境界: 削られた大陸の縁なら、海のプレートが入ってくる。大陸どうしなら、じきに閉じるので埋めない
    プレートの内側: 隣と同じ地殻。大陸なら、同じ体積をまわりから減らす"""
    c = wp.tid()
    if gap[c] == 0:
        return
    x = pos[c]
    o = int(own[c])
    a = int(p.plate[o])
    b = int(-1)
    ob = int(-1)
    sea = int(-1)
    # 2つ先まで見て、別のプレート（と、そのうち海のもの）があるか調べる
    for k in range(6):
        q = nb[c, k]
        if q < 0:
            continue
        if b < 0 and p.plate[own[q]] != a:
            b = p.plate[own[q]]
            ob = own[q]
        if sea < 0 and p.plate[own[q]] != a and p.kind[own[q]] == 0:
            sea = own[q]
        for m in range(6):
            r = nb[q, m]
            if r < 0 or p.plate[own[r]] == a:
                continue
            if b < 0:
                b = p.plate[own[r]]
                ob = own[r]
            if sea < 0 and p.kind[own[r]] == 0:
                sea = own[r]
    s = free[slot[c]]
    ridge = int(0)
    fd = p.fdir[o]
    if b >= 0:
        v = wp.cross(w[a] - w[b], x)
        n = tangent(p.pos[o] - p.pos[ob], x)
        if wp.dot(v, n) > 0.0:
            ridge = 1
            fd = wp.normalize(wp.cross(n, x) + wp.vec3(1.0e-9, 0.0, 0.0))
        elif p.kind[o] == 1:
            if sea < 0:
                return
            o = sea
            a = p.plate[o]
            fd = p.fdir[o]
    p.pos[s] = x
    p.cell[s] = c
    p.plate[s] = a
    p.fdir[s] = fd
    p.orogt[s] = p.orogt[o]
    p.hard[s] = p.hard[o]
    p.orog[s] = 0.0
    if ridge == 1:
        if p.kind[o] == 1 and p.kind[ob] == 1 and p.hc[o] > breakup and p.hc[ob] > breakup:
            # 裂け始めた大陸: すき間も大陸のまま。その分の地殻は、両側の広い幅が引き伸ばされて薄くなって出す
            h = 0.5 * (p.hc[o] + p.hc[ob])
            p.kind[s] = 1
            p.prov[s] = p.prov[o]
            p.hc[s] = h
            p.sed[s] = 0.0
            p.age[s] = 0.0
            wp.atomic_add(thin, p.cell[o], wp.int64(FX * h * 0.5))
            wp.atomic_add(thin, p.cell[ob], wp.int64(FX * h * 0.5))
        else:
            p.kind[s] = 0
            p.prov[s] = 0
            p.hc[s] = 7.0
            p.sed[s] = 0.0
            p.age[s] = 0.5 * dt
            p.hard[s] = 1.0
    else:
        p.kind[s] = p.kind[o]
        p.prov[s] = p.prov[o]
        p.hc[s] = p.hc[o]
        p.sed[s] = 0.0
        p.age[s] = p.age[o]
        if p.kind[o] == 1:
            wp.atomic_add(thin, p.cell[o], wp.int64(FX * p.hc[s]))


@wp.kernel
def k_sample(p: Parts, own: wp.array(dtype=wp.int32), plate: wp.array(dtype=wp.int32), kind: wp.array(dtype=wp.int32),
             hc: wp.array(dtype=wp.float32), sed: wp.array(dtype=wp.float32), age: wp.array(dtype=wp.float32),
             hard: wp.array(dtype=wp.float32), orog: wp.array(dtype=wp.float32), prov: wp.array(dtype=wp.int32)):
    c = wp.tid()
    i = own[c]
    prov[c] = p.prov[i]
    plate[c] = p.plate[i]
    kind[c] = p.kind[i]
    hc[c] = p.hc[i]
    sed[c] = p.sed[i]
    age[c] = p.age[i]
    hard[c] = p.hard[i]
    orog[c] = p.orog[i]


@wp.func
def plate_depth(a: wp.float32):
    """海の深さ m（Clennett et al. 2023 式2 の冷却モデル）。"""
    if a < 81.0:
        return 2600.0 + 345.0 * wp.sqrt(wp.max(a, 0.0))
    return 6586.0 - 3200.0 * wp.exp(-a / 62.8)


@wp.kernel
def k_boundary(pos: wp.array(dtype=wp.vec3), nb: wp.array2d(dtype=wp.int32), plate: wp.array(dtype=wp.int32),
               kind: wp.array(dtype=wp.int32), age: wp.array(dtype=wp.float32), w: wp.array(dtype=wp.vec3),
               pol: wp.array2d(dtype=wp.int32),
               btype: wp.array(dtype=wp.int32), vn: wp.array(dtype=wp.float32), nrm: wp.array(dtype=wp.vec3)):
    """境界の種類: 1 沈み込む側 2 上側 3 大陸衝突 4 離れる 5 すれ違い。vn は近づく速さ km/Myr。"""
    c = wp.tid()
    a = plate[c]
    x = pos[c]
    n = wp.vec3(0.0, 0.0, 0.0)
    v = float(0.0)
    m = float(0.0)
    sub = float(0.0)
    up = float(0.0)
    col = float(0.0)
    for k in range(6):
        q = nb[c, k]
        if q < 0 or plate[q] == a:
            continue
        b = plate[q]
        d = wp.normalize(tangent(pos[q] - x, x))
        s = wp.dot(wp.cross(w[a] - w[b], x), d) * R_KM
        v += s
        m += 1.0
        n += d
        if kind[c] == 1 and kind[q] == 1:
            col += 1.0
        elif kind[c] != kind[q]:
            if kind[c] == 0:
                sub += 1.0
            else:
                up += 1.0
        else:
            t = pol[a, b]
            if t > 0 or (t == 0 and a > b):
                sub += 1.0
            else:
                up += 1.0
    btype[c] = 0
    vn[c] = 0.0
    nrm[c] = wp.vec3(0.0, 0.0, 0.0)
    if m == 0.0:
        return
    v = v / m
    vn[c] = v
    nrm[c] = wp.normalize(n + wp.vec3(1.0e-12, 0.0, 0.0))
    if v < -4.0:
        btype[c] = 4
    elif v < 4.0:
        btype[c] = 5
    elif col >= sub and col >= up:
        btype[c] = 3
    elif sub >= up:
        btype[c] = 1
    else:
        btype[c] = 2


@wp.func
def add3(t: wp.array2d(dtype=wp.int64), i: wp.int32, o: wp.int32, v: wp.vec3):
    wp.atomic_add(t, i, o, wp.int64(FX * v[0]))
    wp.atomic_add(t, i, o + 1, wp.int64(FX * v[1]))
    wp.atomic_add(t, i, o + 2, wp.int64(FX * v[2]))


@wp.func
def add_drag(t: wp.array2d(dtype=wp.int64), i: wp.int32, o: wp.int32, r: wp.vec3, k: wp.float32):
    """k (I - r r^T) の上三角。"""
    wp.atomic_add(t, i, o, wp.int64(FX * k * (1.0 - r[0] * r[0])))
    wp.atomic_add(t, i, o + 1, wp.int64(FX * k * (1.0 - r[1] * r[1])))
    wp.atomic_add(t, i, o + 2, wp.int64(FX * k * (1.0 - r[2] * r[2])))
    wp.atomic_add(t, i, o + 3, wp.int64(-FX * k * r[0] * r[1]))
    wp.atomic_add(t, i, o + 4, wp.int64(-FX * k * r[0] * r[2]))
    wp.atomic_add(t, i, o + 5, wp.int64(-FX * k * r[1] * r[2]))


@wp.kernel
def k_torque(pos: wp.array(dtype=wp.vec3), nb: wp.array2d(dtype=wp.int32), area: wp.array(dtype=wp.float32),
             plate: wp.array(dtype=wp.int32), kind: wp.array(dtype=wp.int32), age: wp.array(dtype=wp.float32),
             hc: wp.array(dtype=wp.float32), pol: wp.array2d(dtype=wp.int32), w: wp.array(dtype=wp.vec3),
             mean_area: wp.float32, dx: wp.float32, sp: wp.float32, rp: wp.float32,
             suction: wp.float32, fric: wp.float32, jam: wp.float32, young: wp.array2d(dtype=wp.float32), hang: wp.array(dtype=wp.float32), tow: wp.array(dtype=wp.vec3),
             t: wp.array2d(dtype=wp.int64), pair: wp.array2d(dtype=wp.int64), stat: wp.array2d(dtype=wp.int32)):
    """プレートを動かすトルクと、境界のこすれ合い。力の単位は UNIT。t: [トルク3, 広さ, 大陸の広さ]。"""
    c = wp.tid()
    a = plate[c]
    x = pos[c]
    ar = area[c] / mean_area
    wp.atomic_add(t, a, 3, wp.int64(FX * ar))
    if kind[c] == 1:
        wp.atomic_add(t, a, 4, wp.int64(FX * ar))
    g = wp.vec3(0.0, 0.0, 0.0)
    f = wp.vec3(0.0, 0.0, 0.0)
    for k in range(6):
        q = nb[c, k]
        if q < 0:
            continue
        b = plate[q]
        d = wp.normalize(tangent(pos[q] - x, x))
        if b == a:
            if kind[c] == 0 and kind[q] == 0:              # 海嶺の押し: 若い側から古い側へ
                g += d * (wp.min(age[q], 100.0) - wp.min(age[c], 100.0)) / 3.0
            continue
        v = wp.dot(wp.cross(w[a] - w[b], x), d) * R_KM
        # プレートどうしのこすれ合い
        kc = fric
        if kind[c] == 1 and kind[q] == 1:
            wp.atomic_add(stat, a * NP + b, 0, 1)          # 大陸どうしの接触
            if v > 0.0:
                kc = jam * wp.max(hc[c] + hc[q] - 60.0, 4.0) / 45.0      # 厚くなった山脈ほど、押し広がろうとして押し返す
        add_drag(pair, a * NP + b, 0, x, kc)
        wp.atomic_add(stat, a * NP + b, 1, 1)
        wp.atomic_add(stat, a * NP + b, 2, wp.int32(v * 16.0))
        if kind[c] == 0 and kind[q] == 0:
            wp.atomic_add(stat, a * NP + b, 3, wp.int32(age[c]))
            wp.atomic_add(stat, a * NP + b, 4, 1)
        on = wp.clamp((v + 12.0) / 16.0, 0.0, 1.0)
        if young[a, b] > 0.0:                              # 始まったばかりの裂け目: マントルの上昇流が押し広げる
            f -= d * (0.12 * sp * young[a, b])
            on = 0.0
        sub = int(0)                                       # 1: c が沈む -1: q が沈む
        if kind[c] == 0 and kind[q] == 1:
            sub = 1
        elif kind[c] == 1 and kind[q] == 0:
            sub = -1
        elif kind[c] == 0:
            if pol[a, b] > 0:
                sub = 1
            elif pol[a, b] < 0:
                sub = -1
        if sub == 1:                                       # ぶら下がっている板の重さの分だけ引く
            f += d * (hang[c] * sp * wp.sqrt(wp.clamp(age[c], 0.0, 80.0) / 80.0) * on / SIDES)
        elif sub == -1:
            f += d * (hang[q] * suction * sp * wp.sqrt(wp.clamp(age[q], 0.0, 80.0) / 80.0) * on / SIDES)
    f += g * (rp * ar)
    f += tangent(tow[c], x) * ar                           # 深い板が起こす流れが、底を引く
    add3(t, a, 0, wp.cross(x, f))


@wp.kernel
def k_dist0(pos: wp.array(dtype=wp.vec3), plate: wp.array(dtype=wp.int32), btype: wp.array(dtype=wp.int32),
            vn: wp.array(dtype=wp.float32), nrm: wp.array(dtype=wp.vec3), w: wp.array(dtype=wp.vec3), squeeze: wp.float32,
            d: wp.array(dtype=wp.float32), v: wp.array(dtype=wp.vec2)):
    """海溝での値 v = [収束の速さ, 背後の大陸が縮む速さ] km/Myr。

    縮むか広がるかは、上側と沈む側のプレートの、マントルに対する速さで決まる。境目は 上側 + 0.32 沈む側 = 19 km/Myr
    （どちらも海溝へ向かう向きを正とする。Lallemand et al. 2008 の166か所の統計。全体の回転がない座標での回帰線）。"""
    c = wp.tid()
    d[c] = 1.0e9
    v[c] = wp.vec2(0.0, 0.0)
    if btype[c] == 2:
        d[c] = 0.0
        u = wp.dot(wp.cross(w[plate[c]], pos[c]), nrm[c]) * R_KM
        v[c] = wp.vec2(vn[c], squeeze * wp.max(u + 0.32 * (vn[c] - u) - 19.0, 0.0))


@wp.kernel
def k_dist(pos: wp.array(dtype=wp.vec3), nb: wp.array2d(dtype=wp.int32), plate: wp.array(dtype=wp.int32),
           d0: wp.array(dtype=wp.float32), v0: wp.array(dtype=wp.vec2),
           d1: wp.array(dtype=wp.float32), v1: wp.array(dtype=wp.vec2)):
    """海溝からの距離 km（同じプレートの中だけ）と、一番近い海溝での値。"""
    c = wp.tid()
    b = float(d0[c])
    v = v0[c]
    for k in range(6):
        q = nb[c, k]
        if q >= 0 and plate[q] == plate[c]:
            e = d0[q] + wp.length(pos[q] - pos[c]) * R_KM
            if e < b:
                b = e
                v = v0[q]
    d1[c] = b
    v1[c] = v


@wp.kernel
def k_smooth_cons(nb: wp.array2d(dtype=wp.int32), mask: wp.array(dtype=wp.int32), a: wp.array(dtype=wp.float32),
                  b: wp.array(dtype=wp.float32)):
    """合計を変えずに、mask の中だけで広げる。"""
    c = wp.tid()
    s = float(a[c])
    if mask[c] != 0:
        for k in range(6):
            q = nb[c, k]
            if q >= 0 and mask[q] != 0:
                s += (a[q] - a[c]) / 7.0
    b[c] = s


@wp.kernel
def k_flow_crust(nb: wp.array2d(dtype=wp.int32), kind: wp.array(dtype=wp.int32), base: wp.float32,
                 rate: wp.float32, thick: wp.float32,
                 h: wp.array(dtype=wp.float32),
                 h2: wp.array(dtype=wp.float32)):
    """厚くなりすぎた地殻は下部が流れて横へ広がる（チベットのような高原ができる）。"""
    c = wp.tid()
    s = float(h[c])
    for k in range(6):
        q = nb[c, k]
        if q >= 0:
            m = wp.max(h[c], h[q])
            lim = wp.where(kind[c] == 1 and kind[q] == 1, thick, thick + 10.0)     # 海へは、よほど厚くならないとはみ出さない
            k0 = rate * wp.clamp((m - lim) / 14.0, 0.0, 1.0)
            if kind[c] == 1 and kind[q] == 1:
                k0 = wp.max(k0, base)                                          # 地殻の凸凹がゆっくりならされる
            s += (h[q] - h[c]) * k0
    h2[c] = s


@wp.kernel
def k_unfix(a: wp.array(dtype=wp.int64), b: wp.array(dtype=wp.float32), s: wp.float32):
    c = wp.tid()
    b[c] = b[c] + s * wp.float32(wp.float64(a[c]) / wp.float64(FX))


@wp.kernel
def k_squeeze(kind: wp.array(dtype=wp.int32), hc: wp.array(dtype=wp.float32), dtr: wp.array(dtype=wp.float32),
              vtr: wp.array(dtype=wp.vec2), back: wp.float32, dx: wp.float32,
              gain: wp.array(dtype=wp.float32), cut: wp.array(dtype=wp.float32)):
    """海溝の背後の大陸の縮み。縮んだ分だけ縁が後退し（cut）、同じ体積が背後を厚くする（gain。合計は後でそろえる）。km/Myr"""
    c = wp.tid()
    gain[c] = 0.0
    cut[c] = 0.0
    if kind[c] == 1 and dtr[c] < 900.0:
        y = (dtr[c] - 1.3 * back) / back
        gain[c] = vtr[c][1] * wp.exp(-y * y)
        if dtr[c] == 0.0:
            cut[c] = vtr[c][1] * hc[c] / dx


@wp.kernel
def k_thicken(pos: wp.array(dtype=wp.vec3), nb: wp.array2d(dtype=wp.int32), kind: wp.array(dtype=wp.int32), btype: wp.array(dtype=wp.int32),
              hc: wp.array(dtype=wp.float32), dtr: wp.array(dtype=wp.float32), vtr: wp.array(dtype=wp.vec2),
              hot: wp.array(dtype=wp.vec4), hrad: wp.array(dtype=wp.float32), arc: wp.float32, eat: wp.float32, fill: wp.float32,
              gain: wp.array(dtype=wp.float32), cut: wp.array(dtype=wp.float32), scale: wp.float32, dt: wp.float32,
              dh: wp.array(dtype=wp.float32), er: wp.array(dtype=wp.float32)):
    c = wp.tid()
    s = 0.0
    e = 0.0
    if dtr[c] < 900.0:
        v = wp.clamp(vtr[c][0] / 50.0, 0.0, 2.0)
        x = (dtr[c] - 170.0) / 75.0
        s += arc * v * wp.exp(-x * x)                                  # 火山弧のマグマ
        s += scale * gain[c]                                            # 背後の短縮（アンデス型）
        if kind[c] == 1 and dtr[c] == 0.0:
            e = eat * v + cut[c]                                       # 海溝側の縁が削り取られ、縮んだ分も後退する
    s = s * wp.clamp((68.0 - hc[c]) / 14.0, 0.0, 1.0)                  # 厚くなりすぎると下部がはがれ落ちる
    room = wp.clamp((wp.where(kind[c] == 1, 52.0, 27.0) - hc[c]) / 10.0, 0.0, 1.0)
    for i in range(hot.shape[0]):
        q = hot[i]
        d = wp.length(pos[c] - wp.vec3(q[0], q[1], q[2])) * R_KM
        if d < 3.0 * hrad[i]:
            s += q[3] * room * wp.exp(-(d / hrad[i]) * (d / hrad[i]))
    if kind[c] == 0:                                                   # 大陸の中で止まった裂け目は、マグマと土砂で埋まる
        n = 0
        for k in range(6):
            o = nb[c, k]
            if o >= 0 and kind[o] == 1:
                n += 1
        if n >= 4:
            s += fill
    dh[c] = dh[c] + s * dt
    er[c] = e * dt


@wp.kernel
def k_apply(p: Parts, dh: wp.array(dtype=wp.float32), er: wp.array(dtype=wp.float32),
            btype: wp.array(dtype=wp.int32), nrm: wp.array(dtype=wp.vec3), left: wp.array(dtype=wp.int64), dt: wp.float32):
    i = wp.tid()
    if p.plate[i] < 0:
        return
    c = p.cell[i]
    d = dh[c]
    p.hc[i] = wp.max(p.hc[i] + d - er[c], 4.0)
    if p.kind[i] == 1 and er[c] > 0.0 and p.hc[i] < 13.0:      # 削り尽くされた大陸の縁はなくなり（海溝が後退する）、残りは内側に付く
        wp.atomic_add(left, c, wp.int64(FX * (p.hc[i] + p.sed[i])))
        p.plate[i] = -1
        return
    r = d / dt
    p.orog[i] = p.orog[i] + (r - p.orog[i]) * wp.min(dt / 12.0, 1.0)
    if r > 0.05:
        p.orogt[i] = 0.0
    if p.kind[i] == 1 and btype[c] > 0 and wp.length_sq(nrm[c]) > 0.5:
        g = wp.cross(nrm[c], p.pos[i])
        if wp.dot(g, p.fdir[i]) < 0.0:
            g = -g
        p.fdir[i] = wp.normalize(p.fdir[i] * 0.7 + g * 0.3 + wp.vec3(1.0e-9, 0.0, 0.0))
    if p.kind[i] == 0 and p.hc[i] > 21.0:       # 厚くなった島弧は大陸地殻になる
        p.kind[i] = 1
        p.prov[i] = NEW


# 大陸の、堆積物を除いた地殻の厚さ km → 海水の重さを除いた標高 m。今の地球の CRUST1.0 と地形から求めた平均（南極とグリーンランドを除く）。
# 古い大陸は、下のマントルも冷えて重いので、地殻の厚さだけで計算したほどには高くならない（Zoback & Mooney 2003）
CRUST_HEIGHT = np.array([(4, -3690), (11.5, -2620), (14.5, -2240), (18, -1740), (22, -1360), (26, -940), (30, -420), (34, -50), (38, 170), (42, 350), (46, 740), (51, 1610),
                         (57, 3270), (70, 4480), (90, 7330)], np.float32)


@wp.func
def crust_height(h: wp.float32, tab: wp.array(dtype=wp.vec2)):
    n = tab.shape[0]
    i = int(0)
    while i < n - 2 and h > tab[i + 1][0]:
        i += 1
    a = tab[i]
    b = tab[i + 1]
    return a[1] + (b[1] - a[1]) * (h - a[0]) / (b[0] - a[0])


@wp.kernel
def k_elev(kind: wp.array(dtype=wp.int32), hc: wp.array(dtype=wp.float32), sed: wp.array(dtype=wp.float32),
           age: wp.array(dtype=wp.float32), btype: wp.array(dtype=wp.int32), nb: wp.array2d(dtype=wp.int32),
           orog: wp.array(dtype=wp.float32), sea: wp.float32, pos: wp.array(dtype=wp.vec3), shift: wp.mat33,
           trench: wp.float32, tab: wp.array(dtype=wp.vec2), z: wp.array(dtype=wp.float32)):
    c = wp.tid()
    up = wp.dot(pos[c], shift @ pos[c])                   # 極移動による、その場所の海面のずれ
    if kind[c] == 1:
        h = crust_height(hc[c], tab) + (RHO_M - RHO_S) * sed[c] / RHO_M * 1000.0 - up
        if h < sea:                                       # 海の下では水の重さが加わる
            h = sea + (h - sea) * RHO_M / (RHO_M - RHO_W)
        z[c] = h
    else:
        h = -plate_depth(age[c]) + ((RHO_M - RHO_O) * (hc[c] - 7.0) + (RHO_M - RHO_S) * sed[c]) / (RHO_M - RHO_W) * 1000.0 - up
        z[c] = h
    if btype[c] == 1:
        z[c] = z[c] - trench                              # 海溝
    elif kind[c] == 0:
        for k in range(6):
            q = nb[c, k]
            if q >= 0 and btype[q] == 1:
                z[c] = z[c] - 250.0


@wp.kernel
def k_apply_surface(p: Parts, dsed: wp.array(dtype=wp.float32), dbase: wp.array(dtype=wp.float32)):
    i = wp.tid()
    if p.plate[i] < 0:
        return
    c = p.cell[i]
    s = p.sed[i] + dsed[c]
    b = dbase[c]
    if s < 0.0:
        b += s
        s = 0.0
    p.sed[i] = s
    p.hc[i] = wp.max(p.hc[i] + b, 4.0)
    p.hc[i] = wp.min(p.hc[i], 78.0)
    if p.sed[i] > 12.0:                                   # 深く埋まった堆積物は変成して基盤になる
        p.hc[i] = p.hc[i] + (p.sed[i] - 12.0)
        p.sed[i] = 12.0
    if p.kind[i] == 0 and p.hc[i] + p.sed[i] > 24.0:
        p.kind[i] = 1
        p.prov[i] = NEW


def fbm(pts: np.ndarray, rng: np.random.Generator, base: float, octaves: int, gain=0.55) -> np.ndarray:
    """球面上のなめらかな乱れ（平面波の重ね合わせ。平均0、標準偏差1）。"""
    pts = np.asarray(pts, np.float32)
    out = np.zeros(len(pts), np.float32)
    amp = 1.0
    for o in range(octaves):
        k = (rng.normal(size=(14, 3)) * base * 2 ** o).astype(np.float32)
        ph = rng.uniform(0, 2 * np.pi, 14).astype(np.float32)
        for a, b in zip(k, ph):
            out += np.float32(amp) * np.sin(pts @ a + b)
        amp *= gain
    return (out - out.mean()) / out.std()


@dataclass
class Tectonics:
    par: TectParams = field(default_factory=TectParams)

    def __post_init__(self):
        P = self.par
        self.m: Mesh = get_mesh(P.f)
        m = self.m
        self.rng = np.random.default_rng(P.seed)
        self.t = P.t_start
        self.step_no = 0
        self.log: list[dict] = []
        self.events: list[dict] = []                      # 出来事（時刻、種類、説明、場所）。場所はプレートと一緒に動く
        self.cap = int(m.n * 1.35)
        self.p = Parts()
        for k, d in FIELDS.items():
            setattr(self.p, k, wp.zeros(self.cap, dtype=d, device=DEV))
        i32 = wp.int32
        self.cnt, self.own, self.own2, self.gap, self.slot = (m.zeros(i32) for _ in range(5))
        self.bucket = wp.zeros((m.n, KB), dtype=i32, device=DEV)
        self.dist = m.zeros()
        self.lose, self.dead, self.dscan, self.free = (wp.zeros(self.cap, dtype=i32, device=DEV) for _ in range(4))
        self.plate, self.kind, self.btype, self.prov = (m.zeros(i32) for _ in range(4))
        self.hc, self.sed, self.age, self.hard, self.orog, self.vn = (m.zeros() for _ in range(6))
        self.nrm = m.zeros(wp.vec3)
        self.coll, self.accr, self.thin = (m.zeros(wp.int64) for _ in range(3))
        self.lostv = wp.zeros(1, dtype=wp.int64, device=DEV)
        self.slab = m.zeros(wp.int64)
        self.tow = m.zeros(wp.vec3)                        # 深い板と熱い塊がプレートの底を引く力（1マスあたり、単位は UNIT）
        self.heat = np.zeros(m.n, np.float32)              # マントルの底の熱い塊 0〜1
        self.warm = np.zeros(m.n, np.float32)              # 大陸の下にこもった熱 0〜1
        self.mantle = Mantle(P.mantle)
        self.under = PlateDrag(m, P.mantle.eta_low, P.mantle.eta, UNIT)
        self.tpw, self.tpw_from = np.eye(3), None          # この1ステップの極移動、続いている速い極移動の始まり
        self.tpw_to, self.tpw_ev, self.tpw_why, self.tpw_old, self.tpw_gap, self.pull_log = 0.0, None, "", None, 1.0, []
        self.ages = None                                   # 太陽・二酸化炭素・氷の歴史（pipeline が入れる）
        self.life = None                                   # 生き物の多様さ（同上）
        self.ice_km3 = 0.0                                 # 氷床になっている水 km3（水に直した量）
        self.perils = None                                 # 生き物を大きく減らす出来事（同上）
        self.vents = []                                    # 起きたばかりの巨大噴火（次に perils が使うまでためておく）
        self.super, self.share, self.gather = False, 0.0, 0.0      # 超大陸か、最大の大陸の割合、集まりぐあい
        self.tmp, self.tmp2 = [m.zeros() for _ in range(6)], [m.zeros(wp.vec2) for _ in range(2)]
        self.left = m.zeros(wp.int64)                      # 削り尽くされた大陸の縁の残り。次のステップで内側に付ける
        self.er = m.zeros()
        self.tab = wp.array(CRUST_HEIGHT, dtype=wp.vec2, device=DEV)
        self.z = m.zeros()
        self.flag = wp.zeros(1, dtype=i32, device=DEV)
        self.sea = self.tpw_rate = 0.0
        self.pol = np.zeros((NP, NP), np.int32)
        self.since = np.zeros((NP, NP), np.float32)      # 衝突が続いている時間
        self.young = np.zeros((NP, NP), np.float32)      # 裂けた直後の押し広げる力（1から減る）
        self.born = np.full(NP, P.t_start, np.float32)   # 最後に割れたり合わさったりした時刻
        self.w = np.zeros((NP, 3))
        self.surface = None                               # 侵食の関数（pipeline が入れる）
        # 力の換算
        cell = 4 * np.pi * (R_KM * 1e3) ** 2 / m.n
        unit = UNIT * cell * 1e3 / 3.156e13
        d_rho = RHO_M * 3e-5 * 1300.0
        h80 = 2.32 * np.sqrt(1e-6 * 80 * 3.156e13)
        self.f_slab = P.slab_c * d_rho * 9.8 * 7e5 * min(h80, 1e5) * m.dx_km * 1e3 / unit
        self.rub, self.jam = (F * m.dx_km * 1e3 / (EDGES * unit * v) for F, v in ((P.friction, 62.0), (P.collide, 45.0)))
        self.slab_kg = 2 * d_rho * np.sqrt(1e-6 * 3.156e13 / np.pi) * cell    # 1マスの板の重さ ÷ √年齢（冷却の理論解）
        # 海嶺の押し: 全体で g d_rho k A。年齢1Myrの差あたりの力 × マスの広さ ÷ マスの幅（六角形なので 0.866 × 幅）
        self.f_ridge = 9.8 * d_rho * 1.035 * 1e-6 * 3.156e13 * cell / (m.dx_km * 1e3) / unit
        self._init_world()

    # ---- 初期状態 -------------------------------------------------------
    def _init_world(self):
        P, m, rng = self.par, self.m, self.rng
        pts = m.pos_np
        warp = np.stack([fbm(pts, rng, 3.0, 4) for _ in range(3)], 1) * 0.10
        c = rng.normal(size=(P.n_plates, 3))
        c /= np.linalg.norm(c, axis=1, keepdims=True)
        wt = rng.uniform(0.0, 0.25, P.n_plates)
        plate = ((pts + warp) @ c.T + wt).argmax(1).astype(np.int32)
        n = fbm(pts, rng, 1.9, 6, 0.6)
        thr = np.quantile(n, 1 - P.cont_frac)
        cont = n > thr
        # 海洋地殻の年齢は、プレートの境からの距離で決めておく
        nb = m.nb_np
        d = np.where((plate[nb] != plate[:, None]).any(1), 0.0, 1e9)
        for _ in range(140):
            d = np.minimum(d, np.where(nb >= 0, d[nb], 1e9).min(1) + m.dx_km)
        age = np.clip(d / 28.0, 0, 170)
        k = m.n
        # 大陸は縁が薄く、奥が厚い（CRUST1.0 で集計した、大陸の縁からの距離ごとの平均。堆積物の 0.5km を除く）
        into = np.where(cont, 1e9, 0.0)
        for _ in range(int(2600 / m.dx_km)):
            into = np.minimum(into, np.where(nb >= 0, into[nb], 1e9).min(1) + m.dx_km)
        hc = np.where(cont, np.interp(into, [0, 75, 225, 450, 800, 1250, 2200], [17.0, 21.4, 29.7, 34.6, 36.5, 38.8, 42.3]) + 3.5 * fbm(pts, rng, 4.0, 5), 7.0)
        hc = np.where(cont, np.clip(hc, 7, 50), 7.0)
        for _ in range(4):                                 # 平均の厚さ（堆積物の 0.5km を含む）を地球の値にそろえる
            hc = np.where(cont, np.clip(hc + P.crust_km - 0.5 - np.average(hc[cont], weights=m.area_np[cont]), 7, 50), hc)
        fd = np.cross(rng.normal(size=3), pts)
        init = dict(pos=pts, cell=np.arange(k), plate=plate, kind=cont.astype(np.int32), hc=np.clip(hc, 7, 50),
                    sed=np.where(cont, 0.5, np.clip(age * 0.004, 0, 0.6)), age=age,
                    orog=np.zeros(k), orogt=np.full(k, 300.0), hard=np.exp(0.45 * fbm(pts, rng, 6.0, 4)),
                    fdir=fd / np.linalg.norm(fd, axis=1, keepdims=True), prov=np.where(cont, plate + 1, 0))
        for name, dt in FIELDS.items():
            a = np.zeros((self.cap, 3) if dt is wp.vec3 else self.cap, np.float32 if dt is not wp.int32 else np.int32)
            if name == "plate":
                a[:] = -1
            a[:k] = init[name]
            getattr(self.p, name).assign(a)
        h = rng.normal(size=(P.n_hotspots, 3))
        self.hot_pos = h / np.linalg.norm(h, axis=1, keepdims=True)
        self.hot_flux = rng.lognormal(np.log(2.2), 0.6, P.n_hotspots)   # km/Myr（中心）
        self.hot_age = rng.uniform(0, 120, P.n_hotspots)
        self.hot_life = rng.uniform(60, 180, P.n_hotspots)
        self.hot_head, self.rng_lip = np.ones(P.n_hotspots), np.random.default_rng(P.seed + 7001)
        self._upload_plates()
        self.resample()
        self.boundaries()
        for _ in range(8):
            self.velocities(relax=1.0)
        self.update_elevation()

    def _run(self, k, args, n=None):
        wp.launch(k, n or self.m.n, args, device=DEV)

    def _upload_plates(self):
        self.g_w = wp.array(self.w.astype(np.float32), dtype=wp.vec3, device=DEV)
        self.g_pol = wp.array(self.pol, dtype=wp.int32, device=DEV)
        self.g_young = wp.array(self.young, dtype=wp.float32, device=DEV)

    # ---- 粒子と格子 -----------------------------------------------------
    def buckets(self):
        self.cnt.zero_()
        self._run(k_bucket, [self.p, self.cnt, self.bucket], self.cap)

    def owners(self):
        m = self.m
        self._run(k_own, [self.p, m.pos, m.nb, self.cnt, self.bucket, self.own, self.dist])
        for _ in range(60):
            self.flag.zero_()
            self._run(k_spread, [self.p, m.pos, m.nb, self.own, self.own2, self.dist, self.flag])
            self.own, self.own2 = self.own2, self.own
            if self.flag.numpy()[0] == 0:
                break

    def resample(self):
        self.buckets()
        self.owners()
        self._run(k_sample, [self.p, self.own, self.plate, self.kind, self.hc, self.sed, self.age, self.hard,
                             self.orog, self.prov])

    def boundaries(self):
        m = self.m
        self._run(k_boundary, [m.pos, m.nb, self.plate, self.kind, self.age, self.g_w, self.g_pol, self.btype,
                               self.vn, self.nrm])

    # ---- プレートの速度 -------------------------------------------------
    def hanging(self):
        """マスごとの、ぶら下がっている板の割合 0〜1（長さ700km の板を1とする）。

        付近の上部マントルに実際に沈んでいる板の重さを、沈み込める境目の長さで割る。沈んだ板のない境目は、近づいていても引かれない。"""
        m, M = self.m, self.mantle
        out = np.ones(m.n, np.float32)
        have = M.hanging(self.t)
        if have is None:                                       # 計算の始めは、どの海溝にも板がぶら下がっているとする
            return m.array(out)
        c, need = self.slab_edges()
        tri, wt = M.m.locate(m.pos_np[c] @ M.R)
        full = np.bincount(tri.ravel(), (wt * need[:, None]).ravel(), M.m.n)
        p = np.clip(M.near(have) / np.maximum(M.near(full), 1e-9 * max(full.max(), 1.0)), 0, 1)
        out[:] = 0
        out[c] = (p[tri] * wt).sum(1)
        return m.array(out)

    def slab_edges(self, pair=None):
        """沈み込める境目の海側のマスと、そこに 700km の板がぶら下がったときの重さ kg。pair: (沈む側, 上側) だけを数える。"""
        m, plate = self.m, self.plate.numpy()
        nb = m.nb_np
        c = np.flatnonzero((plate[nb] != plate[:, None]).any(1))
        kind, age = self.kind.numpy(), self.age.numpy()
        q = nb[c]
        a, b = plate[c][:, None], plate[q]
        on = (q >= 0) & (a != b) & (kind[c] == 0)[:, None] & ((kind[q] == 1) | (self.pol[a, b] > 0))
        v = (np.cross(self.w[a] - self.w[b], m.pos_np[c][:, None]) * (m.pos_np[q] - m.pos_np[c][:, None])).sum(2) * R_KM / m.dx
        on &= (v > -12) & (self.young[a, b] <= 0)
        if pair is not None:
            on &= (a == pair[0]) & (b == pair[1])
        n = on.sum(1)
        i = n > 0
        per = self.slab_kg / (4 * np.pi * R_KM ** 2 / m.n) * 700.0 * m.dx_km / SIDES
        return c[i], per * n[i] * np.sqrt(np.clip(age[c[i]], 0, 80))

    def velocities(self, relax=None):
        P, m = self.par, self.m
        t = wp.zeros((NP, 5), dtype=wp.int64, device=DEV)
        pair = wp.zeros((NP * NP, 6), dtype=wp.int64, device=DEV)
        stat = wp.zeros((NP * NP, 5), dtype=wp.int32, device=DEV)
        self._run(k_torque, [m.pos, m.nb, m.area, self.plate, self.kind, self.age, self.hc, self.g_pol, self.g_w,
                             4 * np.pi / m.n, m.dx, self.f_slab, self.f_ridge, P.suction, self.rub, self.jam, self.g_young, self.hanging(), self.tow,
                             t, pair, stat])
        t = t.numpy() / FX
        pair = pair.numpy().reshape(NP, NP, 6) / FX
        self.stat = stat.numpy().reshape(NP, NP, 5)
        self.size, self.csize = t[:, 3], t[:, 4]
        ids = np.flatnonzero(self.size > 0)
        k = len(ids)
        sym = lambda v: np.array([[v[0], v[3], v[4]], [v[3], v[1], v[5]], [v[4], v[5], v[2]]])
        A, rhs = self.under.matrix(self.plate.numpy(), ids), np.zeros(3 * k)
        for a, i in enumerate(ids):
            rhs[3 * a:3 * a + 3] = t[i, :3]
            for b, j in enumerate(ids):
                if self.stat[i, j, 1]:
                    K = sym(pair[i, j])
                    A[3 * a:3 * a + 3, 3 * a:3 * a + 3] += K
                    A[3 * a:3 * a + 3, 3 * b:3 * b + 3] -= K
        w = np.zeros((NP, 3))
        w[ids] = np.linalg.solve(A + 1e-6 * np.eye(3 * k), rhs).reshape(-1, 3) / R_KM
        sp = np.linalg.norm(w, axis=1, keepdims=True) * R_KM
        w *= np.minimum(1.0, P.vmax / np.maximum(sp, 1e-9))
        r = relax if relax is not None else min(1.0, P.dt / 3.0)
        fresh = np.linalg.norm(self.w, axis=1) == 0
        self.w = np.where(fresh[:, None], w, self.w + (w - self.w) * r)
        self.w[self.size == 0] = 0
        self._upload_plates()

    # ---- 1ステップ ------------------------------------------------------
    def step(self):
        P, m, dt = self.par, self.m, self.par.dt
        self.wander(dt)
        self.velocities()
        S = self.tpw
        self._run(k_move, [self.p, self.g_w, dt, m.pos, m.nb, mat33(S)], self.cap)
        self._carry_events(S, dt)
        self.w, self.hot_pos = self.w @ S.T, self.hot_pos @ S.T        # プレートの回転軸とホットスポットも一緒に回る
        self._upload_plates()
        self.buckets()
        self.coll.zero_(), self.accr.zero_(), self.thin.zero_(), self.slab.zero_()
        loss = wp.zeros((NP, NP), dtype=wp.int32, device=DEV)
        self._run(k_overlap, [self.p, m.nb, self.cnt, self.bucket, self.g_pol, 0.68 * m.dx, self.lose], self.cap)
        self._run(k_remove, [self.p, self.lose, self.coll, self.accr, loss, self.lostv, self.slab, P.keep_sed, P.sink], self.cap)
        self._run(k_kill, [self.p, self.lose], self.cap)
        self.loss = loss.numpy()
        self.create()
        self.resample()
        self.boundaries()
        self.tectonic_growth()
        self.resample()
        self.update_elevation()
        self.t += dt
        self.step_no += 1
        if self.surface and self.step_no % P.erosion_every == 0:
            self.surface(self, dt * P.erosion_every)
        self.reorganize()
        if self.step_no % 5 == 0:
            self.watch_continents()

    # ---- 出来事 ---------------------------------------------------------
    def note(self, kind, text, x=None, t=None, why="", luck=why.RULE, **kw):
        """出来事を記録する。x: 場所（単位ベクトル）、why, luck: 起きた理由と、乱数の関わり方（why.py）。慣らし期間の出来事は数えない。"""
        if (self.t if t is None else t) < 0:
            return None
        self.events.append(dict(t=self.t if t is None else t, kind=kind, text=text, x=None if x is None else np.array(x, float), why=why, luck=luck, **kw))
        return self.events[-1]

    def recent(self, kind, my):
        """この my 百万年に、その種類の出来事があった回数。"""
        return sum(e["kind"] == kind and self.t - e["t"] <= my for e in self.events)

    def _carry_events(self, S, dt, keep=60.0):
        """最近の出来事の場所を、その下のプレートと一緒に動かす。"""
        ev = [e for e in self.events if e["x"] is not None and self.t - e["t"] < keep]
        if not ev:
            return
        x = np.array([e["x"] for e in ev])
        tri, wt = self.m.locate(x)
        w = self.w[self.plate.numpy()[tri[np.arange(len(tri)), wt.argmax(1)]]]
        for e, a, b in zip(ev, x, w):
            a = S @ rotation(b * dt) @ a
            e["x"] = a / np.linalg.norm(a)

    def watch_continents(self):
        """超大陸ができたか、割れたかを見る。"""
        m = self.m
        k = self.kind.numpy() == 1
        c = (m.pos_np[k] * m.area_np[k, None]).sum(0) / m.area_np[k].sum()
        self.share, self.gather = self.clump(), float(np.linalg.norm(c))
        if not self.super and self.share > SUPER_ON:
            self.super = True
            n = self.recent("merge", 150)
            self.note("super", f"超大陸の形成（全大陸の{self.share:.0%}）", c / np.linalg.norm(c),
                      why=f"1億5000万年の間に{n}回の大陸衝突が重なり、陸が1つに集まった" if n else "離れていた大陸が動いて触れ合い、1つにつながった")
        elif self.super and self.share < SUPER_OFF:
            self.super = False
            n = self.recent("rift", 100)
            self.note("super", f"超大陸の分裂（最大大陸 {self.share:.0%}）", c / np.linalg.norm(c),
                      why=f"1億年の間に{n}回の大陸の分裂が起き、割れ目が海に広がった" if n else "つながっていた大陸が離れた")

    # ---- 真の極移動 -----------------------------------------------------
    def wander_log(self, t, run):
        """速い極移動（1度/百万年を超える動き）を記録する。動いている間に書き始め、止まったら長さと角度を書き込む。

        1度/百万年を下回っても、1000万年以内にまた速くなれば、1つの続きとみなす。"""
        M = self.mantle
        if self.tpw_rate > 1.0 and run > 5:
            if self.tpw_from is None:
                self.tpw_from, self.tpw_ev = t - 5, None
                self.tpw_old = min(self.pull_log, key=lambda e: abs(e[0] + 5 - self.tpw_from))        # 速さは直前の500万年の平均なので、少し前から比べる
                self.tpw_gap = 1.0
            self.tpw_to = t
            w = np.linalg.eigvalsh(M.I)
            self.tpw_gap = min(self.tpw_gap, float(w[2] - w[1]))
            a = M.shift(self.tpw_from, t)
            self.tpw_why = why.pole(self.tpw_old[1:], (M.I_slab, M.I_hot), M.slabs_since(self.t, self.tpw_old[0]), self.tpw_gap)
            if self.tpw_ev is None and a > 8:
                self.tpw_ev = self.note("tpw", "真の極移動の開始", [0, 0, 1.0], t=self.tpw_from + 2.5, why=self.tpw_why)
        elif self.tpw_from is not None and t - self.tpw_to > 10:
            if self.tpw_ev is not None:
                a = M.shift(self.tpw_from, self.tpw_to)
                self.tpw_ev.update(text=f"真の極移動: {why.span(self.tpw_to - self.tpw_from)}で{a:.0f}度", deg=a, why=self.tpw_why)
            self.tpw_from = None

    def wander(self, dt):
        """前のステップで沈んだ板の重さを加えて、このステップの極移動を決める。"""
        s = self.slab.numpy()
        i = np.flatnonzero(s)
        M, m = self.mantle, self.m
        under = m.locate(M.x @ M.R.T)[0][:, 0]
        M.insulate(dt, (self.kind.numpy()[under] == 1).astype(float))
        self.tpw = M.step(self.t, dt, m.pos_np[i], s[i] / FX * self.slab_kg)
        run = self.t + dt - self.par.t_start
        self.tpw_rate = M.shift(self.t + dt - 5, self.t + dt) / min(5.0, run)
        self.pull_log = [e for e in self.pull_log if e[0] > self.t - 40] + [(self.t, M.I_slab.copy(), M.I_hot.copy())]
        self.wander_log(self.t + dt, run)
        if self.step_no % 4 == 0:
            self.pull_under()

    def pull_under(self):
        """マントルが、いまのプレートの底に及ぼす力と熱を写し取る。"""
        M, m = self.mantle, self.m
        q, h, w = M.view(M.pull(self.t) / UNIT * 3.156e13 / 1e3 * (1.0 if M.par.flow else 0.0), M.hot, M.warm)
        up = (lambda a: upsample(a, 32, m.f)) if m.f > 32 else (lambda a: a)
        self.tow = m.array(up(q.astype(np.float32)), wp.vec3)
        self.heat, self.warm = up(h.astype(np.float32)), up(w.astype(np.float32))

    def create(self):
        m = self.m
        self.buckets()
        self.owners()
        self._run(k_gap, [self.p, self.own, self.dist, 0.90 * m.dx, self.gap])
        wp.utils.array_scan(self.gap, self.slot, inclusive=False)
        self._run(k_dead, [self.p, self.dead], self.cap)
        wp.utils.array_scan(self.dead, self.dscan, inclusive=False)
        self._run(k_list, [self.dead, self.dscan, self.free], self.cap)
        # 書き込み先は空き粒子だけなので、読み出しとは重ならない
        self._run(k_create, [self.p, m.pos, m.nb, self.own, self.g_w, self.gap, self.slot, self.free, self.par.dt,
                             self.par.breakup, self.thin])

    def tectonic_growth(self):
        P, m, dt = self.par, self.m, self.par.dt
        d0, v0, d1, v1, a, b = self.tmp
        q0, q1 = self.tmp2
        self._run(k_dist0, [m.pos, self.plate, self.btype, self.vn, self.nrm, self.g_w, P.squeeze, d0, q0])
        for _ in range(int(900 / m.dx_km)):
            self._run(k_dist, [m.pos, m.nb, self.plate, d0, q0, d1, q1])
            d0, d1, q0, q1 = d1, d0, q1, q0
        a.zero_()
        self._run(k_unfix, [self.coll, a, 1.0])
        self._run(k_unfix, [self.accr, a, 1.0])
        self._run(k_unfix, [self.left, a, 1.0])
        self.left.zero_()
        self.lose.fill_(1)
        rounds = lambda km: max(1, round((km / m.dx_km) ** 2 / 0.43))    # 標準偏差 km の幅に広げるのに要る、ならしの回数
        first = rounds(32.0)
        for _ in range(first):                                      # まず海陸を問わず広げ、1か所に集中させない
            self._run(k_smooth_cons, [m.nb, self.lose, a, b])
            a, b = b, a
        for _ in range(max(rounds(P.orogen_km) - first, 0)):        # 衝突で余った地殻を、内陸まで広い幅で厚くする
            self._run(k_smooth_cons, [m.nb, self.kind, a, b])
            a, b = b, a
        # 割れ目に引き伸ばされて出ていった分は、両側の大陸の広い幅から減らす
        v0.zero_()
        self._run(k_unfix, [self.thin, v0, -1.0])
        for _ in range(rounds(P.rift_km)):
            self._run(k_smooth_cons, [m.nb, self.kind, v0, v1])
            v0, v1 = v1, v0
        v1.zero_()
        self._run(k_axpy, [a, v0, v1])
        self._run(k_axpy, [a, self.relax(self.hc, d1, v1), self.hc])     # 地殻の流動。差分だけを粒子へ戻す
        # 大陸地殻の総量（堆積物を含む）が地球の量に釣り合うように、作られる量と削り取られる量を変える
        # （顕生代の大陸地殻は、火山弧での生成と沈み込みでの消失がほぼ同じ量だった。Clift & Vannucchi 2004）
        vol = float(((self.hc.numpy() + self.sed.numpy()) * self.kind.numpy() * m.area_np).sum())
        grow = float(np.clip(1.0 - (vol / (P.crust_km * P.cont_frac * m.area_np.sum()) - 1.0) / 0.05, 0.25, 1.8))
        self._hotspots(dt)
        act = self.hot_age < self.hot_life
        # 生まれたばかりのプルームは巨大な溶岩台地を作る
        boost = np.where(self.hot_age < 3, 3.0 * np.minimum(self.hot_head, 3.0), 1.0)
        rad = np.where(self.hot_age < 3, HEAD_KM, 60.0)
        hot = np.c_[self.hot_pos, self.hot_flux * boost * act].astype(np.float32)
        self._run(k_squeeze, [self.kind, self.hc, d0, q0, P.back_km, m.dx_km, v0, v1])
        gain, cut = (float((x.numpy() * m.area_np).sum()) for x in (v0, v1))
        self._run(k_thicken, [m.pos, m.nb, self.kind, self.btype, self.hc, d0, q0,
                              wp.array(hot, dtype=wp.vec4, device=DEV),
                              wp.array(rad.astype(np.float32), dtype=wp.float32, device=DEV), P.arc_rate * grow, P.eat / grow / m.dx_km, P.fill,
                              v0, v1, cut / max(gain, 1e-12), dt, a,
                              self.er])
        self._run(k_apply, [self.p, a, self.er, self.btype, self.nrm, self.left, dt], self.cap)

    def relax(self, hc, h0, h1):
        """1ステップぶん、地殻の厚さの凸凹をならした厚さ。h0, h1: 作業用の配列。"""
        P, m = self.par, self.m
        wp.copy(h0, hc)
        for _ in range(8):
            self._run(k_flow_crust, [m.nb, self.kind, P.smear * P.dt / (12.0 * m.dx_km ** 2), 0.15 * min(1.0, (28.0 / m.dx_km) ** 2),
                                     P.crust_flow, h0, h1])
            h0, h1 = h1, h0
        return h0

    def _hotspots(self, dt):
        self.hot_age += dt
        for i in np.flatnonzero(self.hot_age > self.hot_life + 40):
            # 熱い塊の縁から上がることが多い（Torsvik et al. 2014 で引用される、溶岩台地と塊の縁の対応）
            p = (0.05 + 4 * self.heat * (1 - self.heat)) * self.m.area_np
            self.hot_pos[i] = self.m.pos_np[self.rng.choice(self.m.n, p=p / p.sum())]
            self.hot_age[i], self.hot_life[i] = 0.0, self.rng.uniform(60, 180)
            # はじめの巨大噴火の大きさは、1回ごとに大きく違う
            self.hot_head[i] = self.rng_lip.lognormal(-0.3, 0.7)
            r = np.pi * HEAD_KM ** 2 * self.hot_flux[i] * 3.0 * self.hot_head[i] / 1e6 * OUT_FRAC      # 地表に出る溶岩 km3/年
            c = (self.m.pos_np @ self.hot_pos[i]).argmax()
            land = bool(self.kind.numpy()[c] == 1)
            on = "海底" if not land else "陸" if self.z.numpy()[c] > self.sea else "浅い海"      # 浅い海: 水をかぶった大陸
            name = rank(r) if land else ""
            if r > (0.8 if land else 1.2):
                e = self.note("lip", f"{on}で巨大噴火（{name + '、' if name else ''}溶岩 約{r:.1f} km³/年）", self.hot_pos[i], rate=round(float(r), 2), why=why.plume(float(self.heat[c])), luck=why.DICE)
                if e:
                    self.vents.append((float(r), land, e))

    # ---- 標高と海面 -----------------------------------------------------
    def update_elevation(self):
        m = self.m
        if self.step_no % 5 == 0:
            oc = self.kind.numpy() == 0
            self.old_ocean = float((self.age.numpy()[oc] > 150).mean()) if oc.any() else 0.0
        for _ in range(2):
            self._run(k_elev, [self.kind, self.hc, self.sed, self.age, self.btype, m.nb, self.orog, self.sea, m.pos,
                               mat33(self.mantle.sea_shift()), 2600.0 * min(1.0, 45.0 / m.dx_km), self.tab, self.z])   # 海溝の幅は約45km。粗いマスでは平均の深さ
            z = self.z.numpy()
            self.sea = sea_level(z, m.area_np, self.par.water_km3 - self.ice_km3)

    # ---- プレートの再編 -------------------------------------------------
    def _set_plate(self, cell_plate: np.ndarray):
        """格子上のプレート番号を粒子へ戻す。"""
        self.plate.assign(cell_plate.astype(np.int32))
        self._run(k_set_plate, [self.p, self.plate], self.cap)

    def _new_id(self, plate):
        used = np.bincount(plate, minlength=NP) > 0
        free = np.flatnonzero(~used)
        return int(free[0]) if len(free) else -1

    def _reset(self, i, t0=None):
        self.pol[i, :] = self.pol[:, i] = 0
        self.since[i, :] = self.since[:, i] = 0
        self.young[i, :] = self.young[:, i] = 0
        self.born[i] = self.t if t0 is None else t0

    def reorganize(self):
        P, dt = self.par, self.par.dt
        self.young = np.maximum(self.young - dt / 25.0, 0)
        # どちらが沈むか: 一度決まったら、接している間は変えない
        contact = self.stat[:, :, 1] > 0
        self.pol[~contact] = 0
        d = self.loss - self.loss.T
        s, age = self.stat, np.zeros((NP, NP))
        ok = s[:, :, 4] > 0
        age[ok] = s[:, :, 3][ok] / s[:, :, 4][ok]
        older = np.sign(age - age.T) * (ok & (np.abs(age - age.T) > 1))
        self.pol = np.where((self.pol == 0) & contact, np.where(np.abs(d) > 2, np.sign(d), older), self.pol).astype(np.int32)
        # 大陸の衝突が続いたら1枚に縫い合わせる
        cc = s[:, :, 0]
        v = np.where(s[:, :, 1] > 0, s[:, :, 2] / 16.0 / np.maximum(s[:, :, 1], 1), 0)
        hit = (cc * self.m.dx_km / 2 > 1000) & (v > -3)
        self.since = np.where(hit, self.since + dt, np.maximum(self.since - 2 * dt, 0))
        limit = np.where(v < 8, 25.0, 70.0)
        a, b = np.unravel_index(np.argmax(np.where(hit, self.since / limit, 0)), (NP, NP))
        changed = False
        plate = None
        if hit[a, b] and self.since[a, b] > limit[a, b]:
            story = why.merge(cc[a, b] * self.m.dx_km / 2, self.since[a, b], v[a, b])
            if self.size[a] < self.size[b]:
                a, b = b, a
            plate = self.plate.numpy()
            nb, k = self.m.nb_np, self.kind.numpy() == 1
            seam = np.flatnonzero((plate == a) & k & ((plate[nb] == b) & k[nb]).any(1))
            place = None
            if len(seam):                                           # 境目の真ん中に一番近いマス
                x = self.m.pos_np[seam]
                place = x[(x @ x.mean(0)).argmax()]
            plate[plate == b] = a
            w = self.size[a] / (self.size[a] + self.size[b])
            self.w[a] = self.w[a] * w + self.w[b] * (1 - w)
            born = self.born[a] * w + self.t * (1 - w)              # 小さな大陸がぶつかっただけなら、割れにくさは変わらない
            self._reset(b), self._reset(a, born)
            self.note("merge", "大陸衝突（プレートの合体）", place, why=story)
            changed = True
        # 分裂と沈み込みの開始
        n_big = int((self.size > 0.004 * self.m.n).sum())
        lack = np.exp(np.clip((P.n_plates - n_big) / 3.0, -4, 2.5))
        if self.rng.random() < 0.030 * dt * lack:
            plate = self.plate.numpy() if plate is None else plate
            changed |= self.rift(plate, n_big, float(lack))
        # 古く冷えた海底は重く、不安定になって沈み始める（地球では1.5億年より古い海底は約5%しかない）
        want = np.clip(self.old_ocean / 0.05, 0.1, 4.0)
        if self.rng.random() < 0.05 * dt * want:
            plate = self.plate.numpy() if plate is None else plate
            changed |= self.start_subduction(plate, float(want))
        docked = False
        if ((cc > 0) & (v > 0)).any():
            docked, plate = self.dock(self.plate.numpy() if plate is None else plate)
        if changed or docked or self.step_no % 5 == 0:
            plate = self.plate.numpy() if plate is None else plate
            self._set_plate(self.tidy(plate) if changed or self.step_no % 5 == 0 else plate)
            self.resample()
            self._upload_plates()

    def dock(self, plate):
        """海のプレートに乗ってきた小さな大陸のかけらを、ぶつかった大陸に付け加える（付加体。北米の西部など）。

        プレートの合体には 1000km を超える接触が要るので、それより小さなかけら（直径1000kmの円より狭いもの）だけを移す。
        移さないと、かけらが止まらずに大陸の中へ進み、後ろに細長い海を残す。返り値は (移したか, プレート)"""
        m, k = self.m, self.kind.numpy() == 1
        nb = m.nb_np
        lab = self._components(np.where(k, plate + 1, 0))
        area = np.bincount(lab, m.area_np * k)
        small = (area[lab] < np.pi * (500.0 / R_KM) ** 2) & k
        c = np.flatnonzero(small)
        q = nb[c]
        a, b = plate[c][:, None], plate[q]
        v = (np.cross(self.w[a] - self.w[b], m.pos_np[c][:, None]) * (m.pos_np[q] - m.pos_np[c][:, None])).sum(2) * R_KM / m.dx
        hit = (q >= 0) & (a != b) & k[q] & (v > 0) & (area[lab[q]] > area[lab[c]][:, None])
        i, j = np.nonzero(hit)
        if len(i) == 0:
            return False, plate
        plate = plate.copy()
        votes = np.zeros((lab.max() + 1, NP), np.int32)
        np.add.at(votes, (lab[c[i]], b[i, j]), 1)              # いちばん長く接している相手へ
        to = np.where(votes.any(1), votes.argmax(1), -1)[lab]
        go = small & (to >= 0)
        plate[go] = to[go]
        return True, plate

    def _split(self, plate, p, side):
        """プレート p のうち side が True の部分を新しいプレートにする。"""
        q = self._new_id(plate)
        if q < 0:
            return -1
        plate[(plate == p) & side] = q
        self._reset(q, self.born[p])
        self.w[q] = self.w[p]
        for M in (self.pol, self.since, self.young):
            M[q, :], M[:, q] = M[p, :], M[:, p]
        return q

    def rift(self, plate, n_big, lack) -> bool:
        P, rng, m = self.par, self.rng, self.m
        cs, s = self.csize / m.n, self.size / m.n
        calm = np.clip((self.t - self.born) / 60.0, 0, 1)            # できたばかりのプレートは割れにくい
        # 大陸は、下のマントルに熱がたまってから割れる（大きいほど割れやすい）。大きすぎる海のプレートも割れる
        heat = self.heat + P.insulate * self.warm
        k = (self.kind.numpy() == 1) * m.area_np
        warm = np.bincount(plate, k * heat, NP) / np.maximum(np.bincount(plate, k, NP), 1e-12)
        by = 6.0 * cs ** 1.5 * P.rift_cold, 6.0 * cs ** 1.5 * 6.0 * np.maximum(warm - 0.25, 0), 1.2 * np.maximum(s - 0.10, 0) ** 1.2
        score = (by[0] + by[1] + by[2]) * calm
        score[s < 0.02] = 0
        if score.sum() <= 0:
            return False
        p = int(rng.choice(NP, p=score / score.sum()))
        idx = np.flatnonzero(plate == p)
        x = m.pos_np[idx]
        cont = self.kind.numpy()[idx] == 1
        # 冷えた大陸は硬いので、割れ目は熱い大陸か海を通る。海が広いだけのプレートは、海の側で割れる
        hot = np.clip((heat[idx] - 0.28) / 0.35, 0, 1)
        w = np.where(cont, 0.02 + hot, 0.10 + 0.5 * max(s[p] - 0.10, 0)) + 1e-6
        cold = cont & (hot < 0.15)
        hard = np.where(cont, self.hc.numpy()[idx] / 40.0 * (4.0 - 3.0 * hot), 0.7)
        best, side, line = 1e9, None, None
        warp = fbm(x, rng, 5.0, 5, 0.6) * 0.075
        for _ in range(40):
            c = x[rng.choice(len(x), p=w / w.sum())]
            t = rng.normal(size=3)
            t -= c * (t @ c)
            t /= np.linalg.norm(t)
            v = (x - c) @ t + warp
            f = (w * (v > 0)).sum() / w.sum()
            fa = (v > 0).mean()
            if min(f, 1 - f) < 0.15 or min(fa, 1 - fa) < 0.12:
                continue
            near = np.abs(v) < m.dx * 1.5
            if (near & cold).sum() * m.dx_km / 3 > 700:                # 冷えて硬い大陸は横切れない
                continue
            cost = (hard * near).sum() / np.sqrt(min(f, 1 - f))
            if cost < best:
                best, side, line = cost, v > 0, near
        if side is None:
            return False
        story = why.rift(float(warm[p]), float(s[p]), *(float(b[p]) for b in by), n_big, P.n_plates, lack)
        full = np.zeros(m.n, bool)
        full[idx[side]] = True
        q = self._split(plate, p, full)
        if q < 0:
            return False
        self.young[p, q] = self.young[q, p] = 1.0
        self.pol[p, q] = self.pol[q, p] = 0
        cut = np.flatnonzero(line)
        on = cut[cont[cut]]
        if on.size * m.dx_km > 1500:
            self.born[p] = self.born[q] = self.t                  # 海の側が割れただけなら、大陸の割れやすさは変わらない
            self.note("rift", "大陸の分裂開始", x[on[((x[on] @ x[on].mean(0))).argmax()]], why=story, luck=why.CHANCE)
        else:
            self.note("crack", "海のプレートが割れた", x[cut[((x[cut] @ x[cut].mean(0))).argmax()]], why=why.crack(float(s[p]), float(by[2][p]), float(by[0][p] + by[1][p]), n_big, P.n_plates, lack), luck=why.CHANCE)
        return True

    def start_subduction(self, plate, want) -> bool:
        """古い海が大陸の縁（受動的縁辺）から沈み始める。海の部分が別のプレートになる。"""
        rng, m = self.rng, self.m
        kind, age = self.kind.numpy(), self.age.numpy()
        nb = m.nb_np
        same = plate[nb] == plate[:, None]
        margin = (kind == 0) & (age > 90) & ((kind[nb] == 1) & same).any(1)
        idx = np.flatnonzero(margin)
        if len(idx) * m.dx_km < 1100:                             # 古い海に面した縁が短すぎる
            return False
        w = (np.clip(age[idx], 0, 220) / 100.0) ** 4
        c = int(rng.choice(idx, p=w / w.sum()))
        p = plate[c]
        x0 = m.pos_np[c]
        in_p = plate == p
        ang = np.arccos(np.clip(m.pos_np @ x0, -1, 1))
        near = in_p & (kind == 1) & (ang < 0.35)
        land = m.pos_np[near].mean(0) - x0
        land -= x0 * (land @ x0)
        land /= np.linalg.norm(land) + 1e-9
        v = -(m.pos_np @ land) + 0.05 * fbm(m.pos_np, rng, 5.0, 4)
        side = in_p & (kind == 0) & (v > -0.10)
        # 選んだ点とつながった部分だけ
        lab = self._components(np.where(side, 1, 0))
        side &= lab == lab[c]
        f = side.sum() / in_p.sum()
        if side.sum() < 0.008 * m.n or f > 0.97:
            return False
        q = self._split(plate, p, side)
        if q < 0:
            return False
        self.pol[q, p], self.pol[p, q] = 1, -1
        old = self.plate.numpy()
        self.plate.assign(plate.astype(np.int32))
        c1, full = self.slab_edges((q, p))                       # 折れて沈んだ縁の重さ
        self.plate.assign(old)
        M = self.mantle
        if len(c1):
            tri, wt = M.m.locate(m.pos_np[c1] @ M.R)
            M.slab.append((self.t, np.bincount(tri.ravel(), (wt * full[:, None]).ravel(), M.m.n) * self.par.start))
        self.note("trench", "沈み込みの開始（大陸縁）", x0, why=why.trench(float(age[c]), self.old_ocean, want), luck=why.CHANCE)
        return True

    def _components(self, label):
        lab = connected(self.m, self.m.array(label.astype(np.int32), wp.int32)).numpy()
        return np.unique(lab, return_inverse=True)[1]

    def tidy(self, plate):
        """飛び地を整理する。大きな飛び地は別のプレートに、小さなものは隣に付ける。"""
        m = self.m
        nb = m.nb_np
        for _ in range(3):
            lab = self._components(plate)
            cnt = np.bincount(lab)
            first = np.zeros(len(cnt), np.int64)
            first[lab[::-1]] = np.arange(m.n)[::-1]
            owner = plate[first]
            order = np.argsort(-cnt, kind="stable")
            seen, change = set(), False
            newp = owner.copy()
            small = []
            for l in order:
                p = owner[l]
                if cnt[l] < 0.0012 * m.n:                 # 地球でいえばファンデフカ程度より小さい
                    small.append(l)
                elif p in seen:
                    q = self._new_id(np.r_[plate, newp])
                    if q < 0:
                        small.append(l)
                        continue
                    newp[l] = q
                    self._reset(q)
                    self.w[q] = self.w[p]
                    for M in (self.pol, self.young):
                        M[q, :], M[:, q] = M[p, :], M[:, p]
                    change = True
                else:
                    seen.add(p)
            if small:
                is_small = np.zeros(len(cnt), bool)
                is_small[small] = True
                cells = np.flatnonzero(is_small[lab])
                q = nb[cells]
                good = (q >= 0) & (lab[q] != lab[cells][:, None])
                la = np.repeat(lab[cells], 6)[good.ravel()]
                pb = newp[lab[q[good]]]
                tab = np.zeros((len(cnt), NP), np.int32) if len(cnt) < 200000 else None
                if tab is not None:
                    np.add.at(tab, (la, pb), 1)
                    t = tab[small].argmax(1)
                    has = tab[small].max(1) > 0
                    newp[np.array(small)[has]] = t[has]
                change = True
            plate = newp[lab].astype(np.int32)
            if not change:
                break
        return plate

    # ---- 記録 -----------------------------------------------------------
    def clump(self) -> float:
        """一番大きい大陸のかたまりが、大陸全体に占める割合。細い棚だけでつながった所は切り離して数える。"""
        k = (self.kind.numpy() == 1) & (self.hc.numpy() + self.sed.numpy() > 28.0)      # 引き伸ばされて薄くなった縁を除く
        return biggest(k.astype(np.float32), self.par.f)

    def closure(self) -> float:
        """沈み込みと衝突で、このステップに消えた面積 km2/Myr。"""
        alive = int((self.p.plate.numpy() >= 0).sum())
        return float(self.loss.sum()) * 4 * np.pi * R_KM ** 2 / alive / self.par.dt

    def stats(self) -> dict:
        m = self.m
        a = m.area_np / m.area_np.sum()
        z = self.z.numpy() - self.sea
        kind, age, plate = self.kind.numpy(), self.age.numpy(), self.plate.numpy()
        v = np.linalg.norm(np.cross(self.w[plate], m.pos_np), axis=1) * R_KM
        oc = kind == 0
        bt = self.btype.numpy()
        s = np.bincount(plate, a, NP)
        hc = self.hc.numpy() + self.sed.numpy()
        more = dict(tpw=self.tpw_rate, share=self.share, gather=self.gather, sup=self.super)
        if self.ages:
            g = self.ages
            more |= dict(co2=g.co2, temp=g.mean, edge=g.edge, frozen=g.frozen, ice=g.ice_frac, drop=g.drop(m.area_np, z <= 0), life=self.life.n, albedo=g.albedo, albedo_bare=g.albedo_bare, jolt=round(self.perils.jolt, 2), puff=round(self.perils.puff))
        return more | dict(t=self.t, land=float(a[z > 0].sum()), cont=float(a[~oc].sum()), sea=self.sea,
                    zland=float((z * a)[z > 0].sum() / a[z > 0].sum()), zmax=float(z.max()), zmin=float(z.min()),
                    high=float(a[z > 3000].sum() / a[z > 0].sum()),
                    ocean_age=float((age * a)[oc].sum() / a[oc].sum()), vrms=float(np.sqrt((v ** 2 * a).sum())),
                    plates=int((s > 0.0012).sum()), big=float(s.max()),
                    trench_km=float((bt == 1).sum() * m.dx_km), ridge_km=float((bt == 4).sum() * m.dx_km / 2),
                    hc=float((hc * a)[~oc].sum() / a[~oc].sum()), vol=float((hc * a)[~oc].sum() * 5.1e8 / 1e9))

    def event_list(self) -> list[dict]:
        """出来事の一覧（JSON にできる形）。場所は経度・緯度。id は起きた順の番号。"""
        out = []
        for i, e in enumerate(self.events):
            d = dict(id=i) | {k: v for k, v in e.items() if k != "x"}
            if e["x"] is not None:
                x = e["x"]
                d["lon"], d["lat"] = (round(float(np.degrees(a)), 2) for a in (np.arctan2(x[1], x[0]), np.arcsin(np.clip(x[2], -1, 1))))
            out.append(d)
        return out

    def save(self, path):
        d = {k: getattr(self.p, k).numpy() for k in FIELDS}
        g = {k: getattr(self, k).numpy() for k in ("plate", "kind", "hc", "sed", "age", "hard", "orog", "btype", "vn", "z", "prov")}
        i = self.own.numpy()
        np.savez(path, sea=self.sea, t=self.t, w=self.w, f=self.par.f, hot=np.c_[self.hot_pos, self.hot_age, self.hot_life],
                 fdir=d["fdir"][i], orogt=d["orogt"][i], events=json.dumps(self.event_list(), ensure_ascii=False),
                 **({} if not self.ages else dict(drop=self.ages.drop(self.m.area_np, g["z"] <= self.sea), warm=self.ages.warmer, chill=self.ages.chill,
                                                  co2=np.clip(self.ages.co2, 180, 1000))), **{"c_" + k: v for k, v in g.items()})


def biggest(land: np.ndarray, f: int) -> float:
    """一番大きいかたまりの割合。計算の格子によらないよう、いつも約110kmの格子に落とし、縁を1マス削ってから数える。"""
    m = get_mesh(min(f, 64))
    k = (downsample(land, f, 64) if f > 64 else land) > 0.5
    k &= k[np.maximum(m.nb_np, 0)].all(1)
    lab = np.unique(connected(m, m.array(k.astype(np.int32), wp.int32)).numpy(), return_inverse=True)[1]
    a = np.bincount(lab, m.area_np * k)
    return float(a.max() / max(a.sum(), 1e-9))


@wp.kernel
def k_axpy(a: wp.array(dtype=wp.float32), h: wp.array(dtype=wp.float32), h0: wp.array(dtype=wp.float32)):
    c = wp.tid()
    a[c] = a[c] + h[c] - h0[c]


@wp.kernel
def k_set_plate(p: Parts, plate: wp.array(dtype=wp.int32)):
    i = wp.tid()
    if p.plate[i] >= 0:
        p.plate[i] = plate[p.cell[i]]


def mat33(a: np.ndarray):
    return wp.mat33(*np.asarray(a, np.float32).ravel().tolist())


def sea_level(z: np.ndarray, area: np.ndarray, vol_km3: float) -> float:
    """海水の体積が vol_km3 になる水面の高さ m。"""
    tot = vol_km3 / R_KM ** 2 * 1000.0          # 立体角 × m
    h, e = np.histogram(z, bins=4000, range=(-13000.0, 11000.0), weights=area)
    cum = np.cumsum(h)
    v = np.r_[0, np.cumsum(cum * np.diff(e))]
    return float(np.interp(tot, v, e))
