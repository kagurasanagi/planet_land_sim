"""水の流れの経路、流量の集計、河川侵食（GPU）。

- 窪地の処理: Jain et al. 2024 (FastFlow) と同じく、Boruvka 法で窪地どうしを一番低い峠でつなぎ、流路を逆向きにする
- 集計と陰解法: 流路の木を「2^k 歩先」へ倍々にたどる。どちらも O(log n) 回で終わる
- 侵食と堆積: Yuan et al. 2019 の式（n=1）
      dh/dt = U - K Q^m S + G Qs / Q
- マスより細かい谷: マスの平均の標高は、そこを通る川の高さよりも、支流の谷の高低差のぶんだけ高い。この差は侵食の速さ E に比例する
  （定常の川の式を、源流からマスの幅まで積分した形）ので、z = h + γE として一緒に解く。これがないと、粗い格子ほど陸が低くなる
足し算は整数で行うので、同じ入力なら毎回同じ結果になる。
"""
from __future__ import annotations

import warp as wp

from .mesh import DEV, R_KM, Mesh

wp.set_module_options({"enable_backward": False})
FIX = float(2 ** 20)
NOKEY = 0x7FFFFFFFFFFFFFFF


@wp.kernel
def k_receiver(z: wp.array(dtype=wp.float32), base: wp.array(dtype=wp.int32), pos: wp.array(dtype=wp.vec3),
               nb: wp.array2d(dtype=wp.int32), rec: wp.array(dtype=wp.int32)):
    c = wp.tid()
    r = int(c)
    if base[c] == 0:
        best = float(0.0)
        for k in range(6):
            q = nb[c, k]
            if q >= 0:
                s = (z[c] - z[q]) / wp.length(pos[c] - pos[q])
                if s > best:
                    best = s
                    r = q
    rec[c] = r


@wp.kernel
def k_jump(a: wp.array(dtype=wp.int32), b: wp.array(dtype=wp.int32), more: wp.array(dtype=wp.int32)):
    c = wp.tid()
    r = a[a[c]]
    b[c] = r
    if r != a[c]:
        more[0] = 1


@wp.func
def sortable(x: wp.float32):
    """大小の順を保ったまま float を 32bit 整数にする。"""
    i = wp.int64(wp.cast(x, wp.int32))
    if i < wp.int64(0):
        i = wp.int64(-2147483648) - i
    return i + wp.int64(2147483648)


@wp.kernel
def k_saddle(z: wp.array(dtype=wp.float32), nb: wp.array2d(dtype=wp.int32), root: wp.array(dtype=wp.int32),
             base: wp.array(dtype=wp.int32), key: wp.array(dtype=wp.int64)):
    c = wp.tid()
    r = root[c]
    if base[r] != 0:
        return
    best = wp.int64(NOKEY)
    for k in range(6):
        q = nb[c, k]
        if q >= 0 and root[q] != r:
            a = c
            s = k
            if q < c:
                a = q
                for j in range(6):
                    if nb[q, j] == c:
                        s = j
            e = sortable(wp.max(z[c], z[q])) * wp.int64(134217728) + wp.int64(a) * wp.int64(6) + wp.int64(s)
            best = wp.min(best, e)
    if best != wp.int64(NOKEY):
        wp.atomic_min(key, r, best)


@wp.kernel
def k_link(nb: wp.array2d(dtype=wp.int32), root: wp.array(dtype=wp.int32), base: wp.array(dtype=wp.int32),
           key: wp.array(dtype=wp.int64), saddle: wp.array(dtype=wp.int32), outlet: wp.array(dtype=wp.int32),
           tag: wp.array(dtype=wp.int32), left: wp.array(dtype=wp.int32)):
    r = wp.tid()
    saddle[r] = -1
    if root[r] != r or base[r] != 0:
        return
    left[0] = 1
    if key[r] == wp.int64(NOKEY):
        return
    e = wp.int32(key[r] % wp.int64(134217728))
    a = e // 6
    b = nb[a, e % 6]
    if root[a] != r:
        t = a
        a = b
        b = t
    o = root[b]
    if base[o] == 0 and key[o] == key[r] and o < r:   # 互いに指し合うときは片方だけ残す
        return
    saddle[r] = a
    outlet[r] = b
    tag[a] = 1


@wp.kernel
def k_tag(tag: wp.array(dtype=wp.int32), jump: wp.array(dtype=wp.int32)):
    c = wp.tid()
    if tag[c] != 0:
        tag[jump[c]] = 1


@wp.kernel
def k_reverse(tag: wp.array(dtype=wp.int32), rec: wp.array(dtype=wp.int32), out: wp.array(dtype=wp.int32)):
    c = wp.tid()
    if tag[c] != 0 and rec[c] != c:
        out[rec[c]] = c


@wp.kernel
def k_outlet(saddle: wp.array(dtype=wp.int32), outlet: wp.array(dtype=wp.int32), out: wp.array(dtype=wp.int32)):
    r = wp.tid()
    if saddle[r] >= 0:
        out[saddle[r]] = outlet[r]


@wp.kernel
def k_anc0(rec: wp.array(dtype=wp.int32), anc: wp.array(dtype=wp.int32)):
    c = wp.tid()
    anc[c] = wp.where(rec[c] == c, -1, rec[c])


@wp.kernel
def k_anc(a: wp.array(dtype=wp.int32), b: wp.array(dtype=wp.int32), more: wp.array(dtype=wp.int32)):
    c = wp.tid()
    r = a[c]
    if r >= 0:
        r = a[r]
        if r >= 0:
            more[0] = 1
    b[c] = r


@wp.kernel
def k_to_fix(v: wp.array(dtype=wp.float32), s: wp.array(dtype=wp.int64)):
    c = wp.tid()
    s[c] = wp.int64(wp.float64(v[c]) * wp.float64(FIX))


@wp.kernel
def k_from_fix(s: wp.array(dtype=wp.int64), v: wp.array(dtype=wp.float32)):
    c = wp.tid()
    v[c] = wp.float32(wp.float64(s[c]) / wp.float64(FIX))


@wp.kernel
def k_scatter(old: wp.array(dtype=wp.int64), anc: wp.array(dtype=wp.int32), new: wp.array(dtype=wp.int64)):
    c = wp.tid()
    if anc[c] >= 0:
        wp.atomic_add(new, anc[c], old[c])


@wp.kernel
def k_maxup(old: wp.array(dtype=wp.float32), anc: wp.array(dtype=wp.int32), new: wp.array(dtype=wp.float32)):
    c = wp.tid()
    v = old[c]
    if anc[c] >= 0:
        v = wp.max(v, old[anc[c]])
    new[c] = v


@wp.kernel
def k_affine(a: wp.array(dtype=wp.float32), b: wp.array(dtype=wp.float32), anc: wp.array(dtype=wp.int32),
             a2: wp.array(dtype=wp.float32), b2: wp.array(dtype=wp.float32)):
    c = wp.tid()
    r = anc[c]
    if r >= 0:
        a2[c] = a[c] + b[c] * a[r]
        b2[c] = b[c] * b[r]
    else:
        a2[c] = a[c]
        b2[c] = b[c]


@wp.kernel
def k_sp_setup(z0: wp.array(dtype=wp.float32), zfill: wp.array(dtype=wp.float32), rec: wp.array(dtype=wp.int32),
               base: wp.array(dtype=wp.int32), pos: wp.array(dtype=wp.vec3), kq: wp.array(dtype=wp.float32),
               gam: wp.array(dtype=wp.float32), phi: wp.float32, dt: wp.float32, w: wp.array(dtype=wp.float32)):
    """川の高さの式 h_c = (1 - w) z' + w h_r の w。水面より下（窪地）と海では侵食しない（w = 0）。

    E = kq (h_c - h_r) / d、z1 = z' - phi dt E、h_c = z1 - gam E から、w = B kq / (d + B kq)、B = phi dt + gam。"""
    c = wp.tid()
    r = rec[c]
    f = 0.0
    if base[c] == 0 and r != c and z0[c] > zfill[r]:
        d = wp.length(pos[c] - pos[r]) * R_M
        b = (phi * dt + gam[c]) * kq[c]
        f = b / (d + b)
    w[c] = f


R_M = R_KM * 1000.0


@wp.kernel
def k_sp_rhs(z0: wp.array(dtype=wp.float32), zfill: wp.array(dtype=wp.float32), w: wp.array(dtype=wp.float32),
             base: wp.array(dtype=wp.int32), qs: wp.array(dtype=wp.float32), ga: wp.array(dtype=wp.float32),
             area: wp.array(dtype=wp.float32), phi: wp.float32, zp: wp.array(dtype=wp.float32),
             a: wp.array(dtype=wp.float32), b: wp.array(dtype=wp.float32)):
    """zp = z' は、土砂が積もったあと、削れる前の標高。"""
    c = wp.tid()
    if base[c] != 0:
        zp[c] = z0[c]
        a[c] = z0[c]
        b[c] = 0.0
        return
    dep = 0.0
    if qs[c] > 0.0:
        dep = phi * wp.min(ga[c], 0.95) * qs[c] / area[c]
    if zfill[c] > z0[c]:                           # 湖: 水面まで埋める
        room = zfill[c] - z0[c]
        dep = wp.min(phi * 0.95 * wp.max(qs[c], 0.0) / area[c], room)
        zp[c] = z0[c] + dep
        a[c] = zp[c]
        b[c] = 0.0
        return
    zp[c] = z0[c] + dep
    a[c] = (1.0 - w[c]) * zp[c]
    b[c] = w[c]


@wp.kernel
def k_sp_mean(zp: wp.array(dtype=wp.float32), gam: wp.array(dtype=wp.float32), phi: wp.float32, dt: wp.float32,
              z1: wp.array(dtype=wp.float32)):
    """川の高さ h（z1 に入っている）を、マスの平均の標高に直す。"""
    c = wp.tid()
    z1[c] = zp[c] - (zp[c] - z1[c]) * phi * dt / (phi * dt + gam[c])


@wp.kernel
def k_supply(z0: wp.array(dtype=wp.float32), z1: wp.array(dtype=wp.float32), area: wp.array(dtype=wp.float32),
             base: wp.array(dtype=wp.int32), phi: wp.float32, s: wp.array(dtype=wp.float32)):
    c = wp.tid()
    s[c] = wp.where(base[c] == 0, (z0[c] - z1[c]) / phi * area[c], 0.0)


class Flow:
    """流路の木。route() のあとに accumulate() や erode() を使う。"""

    def __init__(self, mesh: Mesh):
        self.m = mesh
        self.area_km2 = mesh.array(mesh.area_np * R_KM ** 2)
        self.rec = mesh.zeros(wp.int32)
        self.zfill = mesh.zeros()
        self._i = [mesh.zeros(wp.int32) for _ in range(6)]
        self._f = [mesh.zeros() for _ in range(7)]
        self._l = [mesh.zeros(wp.int64) for _ in range(2)]
        self.flag = wp.zeros(1, dtype=wp.int32, device=DEV)
        self.anc: list[wp.array] = []
        self.base = mesh.zeros(wp.int32)

    def _run(self, k, args, n=None):
        wp.launch(k, n or self.m.n, args, device=DEV)

    def route(self, z: wp.array, base: wp.array, fill=True):
        """z: 標高。base: 海など流れの終点なら1。"""
        m = self.m
        self.base = base
        rec, root, tmp, tag, saddle, outlet = self.rec, *self._i[:5]
        key = self._l[0]
        self._run(k_receiver, [z, base, m.pos, m.nb, rec])
        for _ in range(40):
            wp.copy(root, rec)
            jumps = 0
            while True:                       # 根（行き止まり）を求める
                self.flag.zero_()
                self._run(k_jump, [root, tmp, self.flag])
                root, tmp = tmp, root
                jumps += 1
                if self.flag.numpy()[0] == 0:
                    break
            if not fill:
                break
            key.fill_(NOKEY)
            tag.zero_()
            self.flag.zero_()
            self._run(k_saddle, [z, m.nb, root, base, key])
            self._run(k_link, [m.nb, root, base, key, saddle, outlet, tag, self.flag])
            if self.flag.numpy()[0] == 0:
                break
            wp.copy(root, rec)                # 峠から谷底までの道に印を付ける
            for _ in range(jumps):
                self._run(k_tag, [tag, root])
                self._run(k_jump, [root, tmp, self.flag])
                root, tmp = tmp, root
            wp.copy(tmp, rec)
            self._run(k_reverse, [tag, rec, tmp])
            self._run(k_outlet, [saddle, outlet, tmp])
            wp.copy(rec, tmp)
        # 2^k 歩先の表
        if not self.anc:
            self.anc = [m.zeros(wp.int32)]
        self._run(k_anc0, [rec, self.anc[0]])
        self.levels = 1
        while True:
            if len(self.anc) <= self.levels:
                self.anc.append(m.zeros(wp.int32))
            self.flag.zero_()
            self._run(k_anc, [self.anc[self.levels - 1], self.anc[self.levels], self.flag])
            if self.flag.numpy()[0] == 0:
                break
            self.levels += 1
        # 水面の高さ = 出口までの道で一番高い所
        a, b = self._f[0], self._f[1]
        wp.copy(a, z)
        for k in range(self.levels):
            self._run(k_maxup, [a, self.anc[k], b])
            a, b = b, a
        wp.copy(self.zfill, a)
        return self

    def accumulate(self, v: wp.array, out: wp.array | None = None) -> wp.array:
        """上流の合計（自分を含む）。"""
        a, b = self._l
        self._run(k_to_fix, [v, a])
        for k in range(self.levels):
            wp.copy(b, a)
            self._run(k_scatter, [a, self.anc[k], b])
            a, b = b, a
        out = out if out is not None else self.m.zeros()
        self._run(k_from_fix, [a, out])
        return out

    def solve(self, a: wp.array, b: wp.array, out: wp.array):
        """h_c = a_c + b_c h_rec(c) を厳密に解く。a, b は壊れる。"""
        a2, b2 = self._f[2], self._f[3]
        for k in range(self.levels):
            self._run(k_affine, [a, b, self.anc[k], a2, b2])
            a, a2, b, b2 = a2, a, b2, b
        wp.copy(out, a)

    def erode(self, z0: wp.array, kq: wp.array, ga: wp.array, gam: wp.array, dt: float, phi: float, z1: wp.array,
              qs: wp.array, iters=5):
        """河川の侵食と堆積を dt 年ぶん進める。

        z0: 標高。流れの終点（海）のマスには、海底ではなく水面の高さを入れておく。
        kq: K Q^m（m/年、勾配1のとき）。ga: G × マス面積 / 流域面積。
        gam: マスの平均の標高と川の高さの差を、侵食の速さで割った値（年）。
        phi: アイソスタシーで目減りする割合（岩を1m削ると標高は phi m 下がる）。
        qs: 出力。各マスを通る土砂（km2・m）。海岸のマスでは海へ出る量になる。
        """
        w, a, b, s, zp = self._f[4], self._f[5], self._f[0], self._f[1], self._f[6]
        self._run(k_sp_setup, [z0, self.zfill, self.rec, self.base, self.m.pos, kq, gam, phi, dt, w])
        qs.zero_()
        for _ in range(iters):
            self._run(k_sp_rhs, [z0, self.zfill, w, self.base, qs, ga, self.area_km2, phi, zp, a, b])
            self.solve(a, b, z1)
            self._run(k_sp_mean, [zp, gam, phi, dt, z1])
            self._run(k_supply, [z0, z1, self.area_km2, self.base, phi, s])
            self.accumulate(s, qs)
