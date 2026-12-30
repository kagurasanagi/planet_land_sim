"""マントルの大きな流れ。沈んだ板の重さと、底にたまる熱から、次の3つを求める。

  真の極移動: 地殻とマントルがひとまとまりになって、自転軸に対して傾く動き
  大陸を集める力: 深く沈んだ板がまわりの流れを引き込み、プレートを底から引く
  超大陸を割る熱: 板の沈んでこない所の底にたまる熱い塊と、大きな大陸の下で熱が逃げにくいために上部マントルにこもる熱

  1. 沈み込んだ板を、沈んだ場所と時刻ごとに覚え、マントルの底まで沈める
  2. 板の沈んでこない所には熱がたまり、マントルの底に熱い塊ができる（Evans 2003 の、超大陸の下の上昇流）
     大陸に覆われた所では、海底のように熱が逃げないので、上部マントルが温まる（Gurnis 1988、Coltice et al. 2007）。
     どちらの熱もマントルの場所ごとに持つので、大陸が動けば熱は置いていかれ、同じ所にとどまればたまる
  3. 重さの偏りから慣性モーメントを求める。流れが地表と核の境をへこませる分も入れる（Ricard et al. 1993）
  4. 同じ重さの偏りが起こす流れから、プレートの底を引く力を求める（Conrad & Lithgow-Bertelloni 2002 の slab suction）
     プレートが動くときのマントルの抵抗も、同じ粘性の層から求める。大きく広がった動きほど、抵抗は小さい（PlateDrag）
  5. 自転軸は、慣性モーメントが最大になる向きを追いかける。赤道のふくらみが直るのに時間がかかるので、すぐには
     追いつけない（Ricard et al. 1993、Cambiotti et al. 2011 の式7・8）
計算はマントルに固定した座標で行う。R がマントルの座標から、自転軸を z とする座標への回転。
"""
from __future__ import annotations

import functools
from dataclasses import dataclass

import numpy as np

from .mesh import R_KM, get_mesh

A, C, G0, GRAV = 6.371e6, 3.480e6, 9.81, 6.674e-11
MASS = 5.972e24
RHO_MANTLE, D_RHO_CORE = 4500.0, 5400.0     # マントルの平均の密度、核との密度差 kg/m3
BULGE = 1.0712e-3                           # 赤道のふくらみによる慣性モーメントの差（M a^2 を1とする。Cambiotti 2011 式11）
SPIN_M = 10990.0                            # 遠心力だけによる、赤道と極の海面の差 m（自転の速さの2乗 × a^2 / 2g）
                                            # 実際のふくらみ 21.4km の残り半分は、ふくらんだ地面自身の引力による
ELASTIC = 0.69                              # 固い地球がすぐに弾んで付いていく分を引いた割合（1 + k - h、k=0.30、h=0.61）


@dataclass
class MantleParams:
    on: bool = True                 # 真の極移動を起こす
    flow: bool = True               # 深い板がプレートを引く
    eta_lith: float = 10.0          # 粘性（上部マントルを1とする）。Cambiotti et al. 2011
    eta_low: float = 30.0
    eta: float = 4e20               # 上部マントルの粘性 Pa s（氷床がとけた後の地面の戻りから 2〜7e20。Kaufmann & Lambeck 2000, 2002）
    bulge_time: float = 0.030       # 上部マントルの粘性が 1e21 のときの、ふくらみが直る時間 Myr（粘性に比例する）
    deep: float = 0.14              # 深い板の重さのうち、プレートを引く力として伝わる割合（今の地球のプレートの速さと向きに合わせた）
    v_up: float = 70.0              # 板の沈む速さ km/Myr。上部マントル（下部の4.4倍）
    v_slow: float = 20.0            # これより遅く沈み込む海溝では、板が 670km に届く前にちぎれるとする km/Myr（自分で決めた値）
    v_low: float = 16.0             # 下部マントル（同上）
    hot_mass: float = 1.2e7         # 底の熱い塊の、軽さの上限 kg/m2（厚さ800km × 15kg/m3。自分で決めた値）
    hot_time: float = 150.0         # 熱がたまる・冷える時間 Myr（自分で決めた値。Evans は数億年とする）
    hot_depth: float = 2500.0
    cover_time: float = 150.0       # 大陸の下に熱がこもる・逃げる時間 Myr（自分で決めた値。Gurnis 1988 は数億年とする）
    remnant: float = 0.0082         # 硬い岩板が古いふくらみを覚えている割合（Calvelage et al. 2025 の値）
    remnant_time: float = 100.0     # 岩板が入れかわって忘れる時間 Myr（自分で決めた値）

    @property
    def t_bulge(self):
        """ふくらみが直る時間 Myr。"""
        return self.bulge_time * self.eta / 1e21


def _prop(l, r0, r1, eta_lith, eta_low):
    """粘性流体の球殻で、半径 r0 の状態を r1 へつなぐ行列。u = [縦の速さ, 横の速さ, r×縦の応力, r×横の応力]。"""
    L = l * (l + 1)
    P = np.eye(4)
    for a, b, eta in ((C, A - 670e3, eta_low), (A - 670e3, A - 100e3, 1.0), (A - 100e3, A, eta_lith)):
        lo, hi = max(r0, a), min(r1, b)
        if hi > lo:
            M = np.array([[-2, L, 0, 0], [-1, 1, 0, 1 / eta], [12 * eta, -6 * L * eta, 1, L],
                          [-6 * eta, 2 * (2 * L - 1) * eta, -1, -2]], float)
            w, V = np.linalg.eig(M * np.log(hi / lo))
            P = (V @ np.diag(np.exp(w)) @ np.linalg.inv(V)).real @ P
    return P


def excitation(depth_km, eta_lith=10.0, eta_low=30.0, l=2):
    """深さごとの「重さの効き方」1 + k。重い物が沈むときの流れで、地表と核の境がへこむ分を差し引いた残りの割合。

    正なら重い物は赤道へ、負なら極へ動かされる。粘性流体の球殻の釣り合いを、層ごとの厳密解でつないで解く。
    """
    vis = 1e21
    prop = functools.partial(_prop, l, eta_lith=eta_lith, eta_low=eta_low)
    out = []
    pot = lambda rs, r: 4 * np.pi * GRAV * rs / (2 * l + 1) * np.where(r >= rs, (rs / r) ** (l + 1), (r / rs) ** l)
    full = prop(C, A)
    for d in np.atleast_1d(np.asarray(depth_km, float)):
        rs = np.clip(A - d * 1e3, C, A)                             # 1 kg/m2 の重い膜を半径 rs に置く
        up = prop(rs, A) @ np.array([0, 0, rs * G0 / vis, 0])
        # 境はどちらも、出入りがなく、横にはすべる
        M = np.array([[full[0, 1], full[0, 2]], [full[3, 1], full[3, 2]]])
        vh, sc = np.linalg.solve(M, -np.array([up[0], up[3]]))
        top = full[2, 1] * vh + full[2, 2] * sc + up[2]
        sa, sc = top * vis / A, sc * vis / C
        # 地表と核の境の起伏。起伏自身の引力も含めて解く
        # ha = (rho V(a) - sa) / (rho g)、hc = sc / (drho g) + V(c) / g
        K = np.array([[RHO_MANTLE * pot(A, A), D_RHO_CORE * pot(C, A)], [RHO_MANTLE * pot(A, C), D_RHO_CORE * pot(C, C)]]) / G0
        h = np.linalg.solve(np.eye(2) - K, np.array([-sa / RHO_MANTLE, sc / D_RHO_CORE]) / G0 + np.array([pot(rs, A), pot(rs, C)]) / G0)
        V = pot(rs, A) + RHO_MANTLE * h[0] * pot(A, A) + D_RHO_CORE * h[1] * pot(C, A)
        out.append(V / pot(rs, A))
    return np.array(out)


@functools.lru_cache(maxsize=8)
def _table(eta_lith, eta_low):
    d = np.linspace(0, (A - C) / 1e3, 60)
    return d, excitation(d, eta_lith, eta_low) * ((A - d * 1e3) / A) ** 2


def rotation(v) -> np.ndarray:
    """回転ベクトル（ラジアン）→ 行列。"""
    a = np.linalg.norm(v)
    if a < 1e-12:
        return np.eye(3)
    x, y, z = np.asarray(v) / a
    K = np.array([[0, -z, y], [z, 0, -x], [-y, x, 0]])
    return np.eye(3) + np.sin(a) * K + (1 - np.cos(a)) * K @ K


def tensor(x, m):
    """単位球面上の質量 m（kg）の慣性モーメント（トレースを除く。M a^2 を1とする）。"""
    return (np.eye(3) * m.sum() / 3 - (x * m[:, None]).T @ x) / MASS


def advance(n, I, dt, t_bulge):
    """自転軸 n を dt だけ進める。dn/dt = (I n - (n·I n) n) / (ふくらみ × 直る時間)。

    I が一定の間は厳密に解ける（I の固有ベクトルごとに指数で伸び、最後に長さをそろえる）。"""
    w, V = np.linalg.eigh(I)
    c = V.T @ n * np.exp((w - w[-1]) * dt / (BULGE * t_bulge))
    n = V @ c
    return n / np.linalg.norm(n)


# ---- マントルの流れがプレートの底を引く力 -----------------------------------
@functools.lru_cache(maxsize=8)
def traction(eta_low, lmax=12):
    """深さ・次数ごとの、1 kg/m2 の重さがプレートの底を引く強さ Pa。表を止めて、流れが表を引く力を解く（Ricard & Vigny 1989 の考え方）。

    1 kg/m2 は、真上の地表の面積あたりで数える。深い所ほど球の面積が小さいので、その場所の面積あたりの重さは (A/rs)^2 倍になる。"""
    d = np.linspace(0, (A - C) / 1e3, 30)
    out = np.zeros((lmax + 1, len(d)))
    vis = 1e21
    for l in range(1, lmax + 1):
        full = _prop(l, C, A, 1.0, eta_low)
        for i, x in enumerate(d):
            rs = max(A - x * 1e3, C)
            up = _prop(l, rs, A, 1.0, eta_low) @ np.array([0, 0, rs * G0 / vis * (A / rs) ** 2, 0])
            vh, sc = np.linalg.solve(full[:2, 1:3], -up[:2])       # 表では縦にも横にも動かない
            out[l, i] = (full[3, 1] * vh + full[3, 2] * sc + up[3]) * vis / A
    return d, out


def resist(eta_low, eta, lmax):
    """表を次数 l の形で動かしたときの、マントルの抵抗 Pa s/m。[集まる・離れる動き, ねじれる動き]（それぞれ次数 0〜lmax）。

    次数の小さい（大きく広がった）動きほど、流れが深くまで素直に回るので、面積あたりの抵抗が小さい。"""
    pol, tor = np.zeros(lmax + 1), np.zeros(lmax + 1)
    for l in range(1, lmax + 1):
        f = _prop(l, C, A, 1.0, eta_low)
        vh, sc = np.linalg.solve(f[:2, 1:3], [0, 1.0])              # 表だけを横に 1 で動かす
        pol[l] = (f[3, 1] * vh + f[3, 2] * sc) * eta / A
        w, t = 1.0, 0.0                                             # 速さ w = a r^l + b r^-(l+1) と、t = r × 応力。核との境ではすべる
        for r0, r1, e in ((C, A - 670e3, eta_low), (A - 670e3, A, 1.0)):
            a, b = np.linalg.solve([[1, 1], [e * (l - 1), -e * (l + 2)]], [w, t])
            q = r1 / r0
            w, t = a * q ** l + b * q ** -(l + 1), e * ((l - 1) * a * q ** l - (l + 2) * b * q ** -(l + 1))
        tor[l] = t / w * eta / A
    tor[1] = pol[1]     # 全プレートがそろって回る動き。層だけの計算では抵抗が0になり決まらないので、次数1のもう一方と同じとする（自分で決めた値）
    return pol, tor


def harmonics(x, lmax=12):
    """実の球面調和関数の行列（点 × (次数, 位数)）と、それぞれの次数。平均の2乗を1にそろえる。"""
    from scipy.special import sph_harm_y
    th, ph = np.arccos(np.clip(x[:, 2], -1, 1)), np.arctan2(x[:, 1], x[:, 0])
    cols, deg = [], []
    for l in range(1, lmax + 1):
        for m in range(-l, l + 1):
            y = sph_harm_y(l, abs(m), th, ph)
            cols.append(np.sqrt(4 * np.pi) * (y.real if m >= 0 else y.imag) * (np.sqrt(2) if m else 1))
            deg.append(l)
    return np.stack(cols, 1), np.array(deg)


def slopes(x, lmax=12):
    """球面調和関数、次数、傾き（点 × 関数 × 3）。"""
    Y, deg = harmonics(x, lmax)
    e1 = np.cross(x, np.where(np.abs(x[:, 2:]) < 0.9, [[0, 0, 1.0]], [[1.0, 0, 0]]))
    e1 /= np.linalg.norm(e1, axis=1, keepdims=True)
    G = np.zeros(Y.shape + (3,), np.float32)
    for e in (e1, np.cross(x, e1)):
        q = [harmonics((x + h * e) / np.sqrt(1 + h * h), lmax)[0] for h in (1e-3, -1e-3)]
        G += (((q[0] - q[1]) / 2e-3)[:, :, None] * e[:, None, :]).astype(np.float32)
    return Y, deg, G


class PlateDrag:
    """プレートごとの、マントルの抵抗。

    抵抗を面積だけで決めると、大きなプレートや、広い範囲がそろった動きを止めすぎる。そこで、プレートの動きを球面調和関数に分け、
    次数ごとの抵抗（resist）をかけて、トルクに直す（Hager & O'Connell 1981 の考え方）。次数20（幅約2000km）まで数える。"""
    def __init__(self, mesh, eta_low, eta, unit, lmax=20, f=16):
        g = get_mesh(f)
        x = g.pos_np.astype(np.float64)
        tri, wt = g.locate(mesh.pos_np)
        self.n, self.at = g.n, tri[np.arange(mesh.n), wt.argmax(1)]
        self.area = mesh.area_np / mesh.area_np.mean()
        _, deg, G = slopes(x, lmax)
        self.turn, self.slope = (np.ascontiguousarray(B.reshape(g.n, -1).T, np.float32) for B in (np.cross(x[:, None, :], G), G))
        pol, tor = resist(eta_low, eta, lmax)
        k = 1 / (deg * (deg + 1.0)) / mesh.n / unit
        self.pol, self.tor = pol[deg] * k, tor[deg] * k

    def matrix(self, plate, ids):
        """plate: マスごとのプレート番号、ids: 数えるプレート。返り値は (3k, 3k) で、回転の速さをかけるとトルクになる。"""
        k, n = len(ids), self.n
        no = np.zeros(ids.max() + 1, np.int64)
        no[ids] = np.arange(k)
        Q = np.bincount(no[plate] * n + self.at, self.area, k * n).reshape(k, n).astype(np.float32)      # 粗いマスごとの、各プレートの面積
        a, b = ((B @ Q.T).T.reshape(k, -1, 3).transpose(0, 2, 1).reshape(3 * k, -1).astype(np.float64) for B in (self.turn, self.slope))
        return (a * self.pol) @ a.T + (b * self.tor) @ b.T


class Mantle:
    def __init__(self, par: MantleParams | None = None, f=16):
        self.par = par or MantleParams()
        self.m = get_mesh(f)
        self.x = self.m.pos_np.astype(np.float64)
        self.R = np.eye(3)                              # マントルの座標 → 自転軸を z とする座標
        self.slab: list[tuple[float, np.ndarray]] = []  # (沈んだ時刻, マス目ごとの重さ kg)
        self.hot = np.zeros(self.m.n)                   # 底の熱い塊の量 0〜1
        self.warm = np.zeros(self.m.n)                  # 大陸に覆われて上部マントルにこもった熱 0〜1
        self.fossil = None                              # 岩板が覚えている古いふくらみ（マントルの座標）
        self.track: list[tuple[float, np.ndarray]] = [] # 自転軸の道すじ（マントルの座標）
        self.I = self.I_slab = self.I_hot = np.zeros((3, 3))
        self.lag = np.outer([0, 0, 1.0], [0, 0, 1.0])   # いまの固い地球のふくらみの向き
        self.area = self.m.area_np / self.m.area_np.sum() * 4 * np.pi * A ** 2
        # 流れの向きを求めるための、球面調和関数とその傾き
        self.Y, self.deg, G = slopes(self.x)
        self.dY = np.ascontiguousarray(G.transpose(2, 0, 1))
        g = np.exp((self.x @ self.x.T - 1) / (1 - np.cos(np.deg2rad(18.0))))
        self.blur = g / g.sum(1, keepdims=True)

    @property
    def axis(self):
        return self.R[2].copy()                         # マントルの座標での自転軸（R^T z）

    def depth(self, age):
        p = self.par
        t0 = 670.0 / p.v_up
        return np.where(age < t0, age * p.v_up, 670.0 + (age - t0) * p.v_low)

    def hanging(self, t):
        """上部マントルにぶら下がっている板の重さ kg（マントルのマス目ごと）。まだ記録が足りないときは None。

        遅い海溝の板は、ゆっくり沈むので長く残る（小アンティル諸島は、遅いのに板が410kmより深くまで届いている）。そこで、v_slow の速さで
        670km 沈むのにかかる時間までさかのぼって足す。速い海溝では多く数えすぎるが、使う側で「いっぱい」を上限にする。"""
        t0 = 670.0 / self.par.v_slow
        if not self.slab or self.slab[0][0] > t - t0:
            return None
        s = np.array([x for x, _ in self.slab if x > t - t0 - 30])
        end = np.array([min(s[s > x], default=x) for x in s])           # 1つの記録は、次の記録までの間に沈んだ分
        part = np.clip((end - (t - t0)) / np.maximum(end - s, 1e-9), 0, 1)
        return sum((f * w for f, (_, w) in zip(part, self.slab[len(self.slab) - len(s):]) if f > 0), np.zeros(self.m.n))

    def near(self, a):
        """となりのマスとならす（標準偏差 約400km）。"""
        nb = self.m.nb_np
        return (a + np.where(nb >= 0, a[nb], 0).sum(1)) / 7.0

    def insulate(self, dt, cover):
        """大陸の下に熱をためる。cover: マントルのマス目ごとの、大陸に覆われているか（0か1）。

        半径約2000kmでならすので、小さな大陸の下の熱は横へ逃げ、大きな大陸の内側ほど熱くなる。"""
        self.warm += (self.blur @ cover - self.warm) * (1 - np.exp(-dt / self.par.cover_time))

    def step(self, t, dt, cells, mass):
        """この間に沈んだ板（自転軸の座標の位置 cells、重さ mass kg）を加えて、進める。返り値は自転軸の座標での回転行列。"""
        p, x = self.par, self.x
        if len(mass):
            tri, wt = self.m.locate(cells @ self.R)
            self.slab.append((t, np.bincount(tri[np.arange(len(tri)), wt.argmax(1)], mass, self.m.n)))
        bottom = (A - C) / 1e3
        self.slab = [s for s in self.slab if self.depth(np.array(t - s[0])) < bottom]
        d, k = _table(p.eta_lith, p.eta_low)
        if self.slab:
            ages = t - np.array([s[0] for s in self.slab])
            M, dep = np.stack([s[1] for s in self.slab]), self.depth(ages)
            self.I_slab = tensor(x, np.interp(dep, d, k) @ M)
            low = self.blur @ (M[dep > 1000].sum(0) / self.area)
        else:
            low = np.zeros(self.m.n)
        # 板の落ちてくる所は冷え、落ちてこない所には熱い塊が育つ
        mean = (low * self.area).sum() / self.area.sum()
        goal = np.clip(1 - low / mean, 0, 1) if mean > 0 else np.zeros(self.m.n)
        self.hot += (goal - self.hot) * (1 - np.exp(-dt / p.hot_time))
        self.I_hot = tensor(x, -p.hot_mass * self.hot * self.area * np.interp(p.hot_depth, d, k))
        self.I = self.I_slab + self.I_hot
        n0 = self.axis
        if self.fossil is None:
            self.fossil = np.outer(n0, n0)
        n1 = advance(n0, self.I, dt, p.t_bulge) if p.on else n0
        self.fossil += (np.outer(n1, n1) - self.fossil) * (1 - np.exp(-dt / p.remnant_time))
        # 動いている間は、固い地球のふくらみが t_bulge だけ遅れる
        c = np.clip(n0 @ n1, -1, 1)
        back = rotation(np.cross(n1, n0) / max(np.sqrt(1 - c * c), 1e-12) * np.arccos(c) * min(p.t_bulge / dt, 1.0)) @ n1
        self.lag = np.outer(back, back)
        # 自転軸の座標で n1 を z へ持っていく最小の回転
        a = self.R @ n1
        ax = np.cross(a, [0, 0, 1.0])
        s = np.linalg.norm(ax)
        S = rotation(ax / s * np.arctan2(s, a[2])) if s > 1e-12 else np.eye(3)
        self.R = S @ self.R
        self.track.append((t + dt, n1))
        return S

    def slabs_since(self, t, since):
        """since より後に沈んだ板だけによる慣性モーメント。"""
        d, k = _table(self.par.eta_lith, self.par.eta_low)
        s = [(self.depth(np.array(t - a)), m) for a, m in self.slab if a >= since]
        return tensor(self.x, sum(np.interp(z, d, k) * m for z, m in s)) if s else np.zeros((3, 3))

    def pull(self, t):
        """下部マントルに沈んだ板と熱い塊が、プレートの底を引く力 Pa（マントルの座標、マス目ごとのベクトル）。

        上部マントルの板の重さは、海溝でプレートを引く力としてすでに入っているので数えない。"""
        p = self.par
        d, K = traction(p.eta_low)
        mean = lambda v: self.Y.T @ (v * (self.area / self.area.sum())[:, None])
        a = mean(-p.hot_mass * self.hot[:, None])[:, 0] * K[self.deg, np.searchsorted(d, p.hot_depth)]
        if self.slab:
            dep = self.depth(t - np.array([s[0] for s in self.slab]))
            i = np.flatnonzero(dep > 670)
            if len(i):
                k = np.stack([np.interp(dep[i], d, K[l]) for l in range(len(K))])
                a += (mean(np.stack([self.slab[j][1] for j in i], 1) / self.area[:, None]) * k[self.deg]).sum(1)
        return -p.deep * (self.dY @ a.astype(np.float32)).T.astype(np.float64)

    def view(self, *fields, f=32):
        """マントルの座標の場を、自転軸の座標の格子 f に写す。ベクトルは向きも回す。"""
        tri, wt = self.m.locate(get_mesh(f).pos_np @ self.R)
        out = []
        for v in fields:
            q = np.einsum("nk,nk...->n...", wt, v[tri])
            out.append(q @ self.R.T if v.ndim == 2 else q)
        return out

    def moved(self, t0, t1):
        """t0 から t1 までに自転軸が動いた道のり（度）。"""
        q = [n for t, n in self.track if t0 <= t <= t1 + 1e-6]
        return float(sum(np.degrees(np.arctan2(np.linalg.norm(np.cross(a, b)), a @ b)) for a, b in zip(q, q[1:])))

    def shift(self, t0, t1):
        """t0 と t1 の自転軸の間の角度（度）。"""
        q = [n for t, n in self.track if t0 - 1e-6 <= t <= t1 + 1e-6]
        return float(np.degrees(np.arctan2(np.linalg.norm(np.cross(q[0], q[-1])), q[0] @ q[-1]))) if q else 0.0

    def path(self, span=100.0):
        """これまでの極の道すじを、いまの座標で返す。"""
        if not self.track:
            return np.zeros((0, 3))
        t = self.track[-1][0]
        return np.array([n for s, n in self.track if s >= t - span]) @ self.R.T

    def sea_shift(self):
        """場所ごとの海面のずれ m を与える行列 Q（ずれ = x^T Q x、自転軸の座標）。

        海はすぐ新しい自転軸に合わせた形になるが、固い地球は遅れるので、極から離れていく所で海面が上がる。"""
        n = self.axis
        now, old = np.outer(n, n), self.fossil if self.fossil is not None else self.lag
        d = ELASTIC * (self.lag - now) + self.par.remnant * (old - now)
        return SPIN_M * self.R @ d @ self.R.T

    def state(self):
        """慣性モーメントの大きさの差（地球の現在はおよそ 0.8e-5 と 1.5e-5）と、最大の向きとの角度。"""
        w, V = np.linalg.eigh(self.I)
        return dict(gap=float(w[2] - w[1]), span=float(w[2] - w[0]),
                    off=float(np.degrees(np.arccos(min(1.0, abs(V[:, 2] @ self.axis))))))

