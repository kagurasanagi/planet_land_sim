"""地殻変動の途中の絵。1コマごとに作るので、軽さを優先する。"""
import functools

import numpy as np
from PIL import Image

from .climate import to_mesh
from .life import sea_ice, surface_color
from .mesh import Raster, get_mesh, lonlat_points


@functools.lru_cache(maxsize=4)
def raster(f, w):
    return Raster(get_mesh(f), lonlat_points(w, w // 2), (w // 2, w))


def ramp(v, stops):
    x = np.array([s[0] for s in stops], float)
    c = np.array([s[1] for s in stops], float)
    return np.stack([np.interp(v, x, c[:, k]) for k in range(3)], -1).astype(np.uint8)


RELIEF = [(-9000, (8, 12, 48)), (-5500, (18, 48, 110)), (-3500, (36, 84, 150)), (-1500, (70, 130, 190)),
          (-200, (150, 200, 225)), (-1, (190, 225, 235)), (0, (90, 145, 85)), (300, (150, 180, 105)),
          (1000, (215, 200, 130)), (2000, (180, 135, 85)), (4000, (130, 95, 80)), (6000, (245, 245, 245))]


def relief(z):
    return ramp(z, RELIEF)


def plates(p):
    pal = np.random.default_rng(5).integers(60, 240, (256, 3)).astype(np.uint8)
    return pal[p % 256]


def seq(v, lo, hi):
    return ramp((np.asarray(v, float) - lo) / (hi - lo),
                [(0, (30, 20, 80)), (.25, (40, 110, 160)), (.5, (70, 180, 130)), (.75, (240, 210, 80)), (1, (200, 40, 40))])


@functools.lru_cache(maxsize=16)
def _table(stops, lo, hi):
    return ramp(np.linspace(lo, hi, 2048), stops)


def quick(v, stops):
    """ramp と同じ色を、2048段の表から引く（速い）。"""
    lo, hi = stops[0][0], stops[-1][0]
    return _table(tuple(stops), lo, hi)[np.clip((np.nan_to_num(v) - lo) / (hi - lo) * 2047, 0, 2047).astype(np.int32)]


AGES = [(0, (255, 214, 120)), (20, (240, 140, 70)), (60, (196, 70, 90)), (110, (110, 50, 120)), (180, (40, 36, 90))]
CRUST = [(5, (24, 44, 84)), (12, (44, 90, 130)), (25, (120, 170, 160)), (36, (214, 210, 160)), (46, (222, 150, 80)), (58, (170, 60, 50)), (72, (90, 20, 50))]
# 大陸のかけらの色。となりどうしになっても見分けやすいように、明るさも変えてある
PROV = np.array([(20, 34, 60), (57, 135, 229), (0, 131, 0), (213, 81, 129), (201, 133, 0), (25, 158, 112), (217, 89, 38), (144, 133, 233),
                 (230, 103, 103), (150, 196, 240), (120, 170, 70), (240, 170, 190), (250, 200, 90), (110, 210, 180), (130, 80, 40), (90, 80, 160)], np.uint8)
LATER = (150, 150, 145)


def provenance(prov, z):
    c = PROV[np.where(prov < 255, (prov - 1) % 15 + 1, 0) * (prov > 0)]
    c[prov == 255] = LATER
    k = np.where(prov > 0, np.clip(0.72 + z / 9000.0, 0.45, 1.15), 1.0)
    k = np.where((prov > 0) & (z <= 0), 0.42, k)                         # 海の下の大陸棚は暗く
    return np.clip(c * k[:, None], 0, 255).astype(np.uint8)


def living(T, z):
    """その時代の植物・雪・海の氷まで入れた、宇宙から見た色。"""
    f, g = T.par.f, T.ages
    fc = g.m.f
    x = np.sin(g.m.lat)
    sl = T.surface.t0 + (np.interp(x, g.x, g.T) - T.surface.zonal)       # 二酸化炭素と太陽による寒暖を足す
    rain = T.surface.rain * np.clip(1 + 0.025 * (g.mean - 15), 0.05, 2)
    sl, rain = (to_mesh(a.astype(np.float32), fc, f) for a in (sl, rain))
    t = sl - 6.0 * np.maximum(z, 0) / 1000
    return surface_color(z, t, rain, (z > 0) & (t < -12.0), T.par.t_total - T.t)


def mantle_fields(T):
    """マントルの中（f=64）: 上部にある沈んだ板、下部にある沈んだ板、底の熱い塊。それぞれ 0〜1。"""
    M = T.mantle
    low = np.zeros(M.m.n)
    up = low.copy()
    for t, m in M.slab:
        if M.depth(T.t - t) > 670:
            low += m
        else:
            up += m
    q = M.view(up / M.area, low / M.area, M.hot, f=64)
    q = [np.clip(a, 0, None) for a in q]
    s = 3.0e7                                                            # 色がほぼ振り切れる重さ kg/m2
    a, b = (1 - np.exp(-v / k) for v, k in ((q[0], s / 2), (q[1], s)))
    return a, b, np.clip((q[2] - 0.35) / 0.6, 0, 1)


def mantle(T):
    """マントルの中: 沈んだ板（青）と、底の熱い塊（赤）。"""
    a, b, h = mantle_fields(T)
    c = np.array([22, 22, 30]) + h[:, None] * np.array([215, 70, 20]) + b[:, None] * np.array([20, 70, 190]) + a[:, None] * np.array([60, 190, 200])
    return np.clip(c, 0, 220)


LAYERS = ("living", "relief", "plate", "age", "crust", "prov", "mantle")


def pack(rgb) -> np.ndarray:
    """色（N,3）を1つの整数にまとめる。地図へ写すのが速くなる。"""
    c = np.zeros((len(rgb), 4), np.uint8)
    c[:, :3] = rgb
    return c.view(np.uint32)[:, 0]


def picture(a: np.ndarray) -> Image.Image:
    return Image.frombuffer("RGBX", a.shape[::-1], a.tobytes(), "raw", "RGBX", 0, 1)


def _edge(a):
    e = np.zeros(a.shape, bool)
    e[1:] = a[1:] != a[:-1]
    e[:, 1:] |= a[:, 1:] != a[:, :-1]
    return e


def tect(T, w=900) -> dict[str, Image.Image]:
    """いまの状態の絵。格子の上で色を決めてから地図に写す。"""
    r = raster(T.par.f, w)
    z = T.z.numpy() - T.sea
    rel = quick(z, RELIEF)
    plate, kind = T.plate.numpy(), T.kind.numpy()
    age = quick(T.age.numpy(), AGES)
    age[kind == 1] = 96
    age[(kind == 1) & (z > 0)] = 140
    cell = dict(living=living(T, z) if T.ages else rel, relief=rel, plate=plates(plate) // 2 + rel // 2, age=age,
                crust=quick(T.hc.numpy() + T.sed.numpy(), CRUST), prov=provenance(T.prov.numpy(), z))
    out = {k: r.nearest(pack(v)) for k, v in cell.items()}
    out["plate"][_edge(r.nearest(plate))] = 0
    land = r.nearest(z > 0)
    m = mantle(T)
    q = raster(64, w)
    m = np.where(land, q.nearest(pack(m * 0.82 + 34)), q.nearest(pack(m)))
    m[_edge(land)] = 0xC8C8C8
    out["mantle"] = m
    return {k: picture(out[k]) for k in LAYERS}


def shade(z, strength=1.0):
    """陰影。z は正距円筒図の標高。"""
    h, w = z.shape
    dy = 2.0e7 / h
    lat = np.pi / 2 - (np.arange(h) + 0.5) / h * np.pi
    dx = np.maximum(2 * dy * np.cos(lat) / 2, dy * 0.15)[:, None]
    gx = (np.roll(z, -1, 1) - np.roll(z, 1, 1)) / (2 * dx)
    gy = np.gradient(z, axis=0) / dy
    k = 18.0 * strength
    n = 1 / np.sqrt(1 + (k * gx) ** 2 + (k * gy) ** 2)
    return np.clip(((k * gx) * 0.5 + (k * gy) * 0.5 + 0.72) * n / 0.72, 0.35, 1.5)


def fine(r, z, cool, sea, w=1440) -> dict[str, Image.Image]:
    """細かい地形の途中の絵（refine.py の Refiner）。cool: いまより何度寒いか、sea: 海面 m。"""
    R = raster(r.f, w)
    h = z - sea
    s2 = np.sin(get_mesh(r.f).lat) ** 2
    t = r.t.numpy() - 6.0 * (z - r.tz.numpy()) / 1000 * (z > 0) - cool * (0.55 + 1.35 * s2)
    live = surface_color(h, t, r.p.numpy(), (h > 0) & (t < -12.0), 0.0)
    sh = shade(R.linear(np.where(h > 0, z, z * 0.3 * (1 - sea_ice(t)))), 0.7)[..., None]      # 氷の下の海底の影は見せない
    out = {}
    for k, c in (("living", live), ("relief", quick(h, RELIEF))):
        a = np.stack([np.take(c[:, i], R.near) for i in range(3)], -1).reshape(*R.shape, 3)
        out[k] = Image.fromarray(np.clip(a * sh, 0, 255).astype(np.uint8))
    return out


def nations(out, w=1440):
    """人の広がりと国の移り変わりの絵を、順に作る。返り値: (見出し, 表示する値, 絵) のくり返し。"""
    from .atlas import AGE, NONE, PASTEL
    from .people import FS, parents
    W, P = np.load(out / "world.npz"), np.load(out / "people.npz")
    f = int(W["f"])
    R, z = raster(f, w), W["z"].astype(np.float32)
    drop, sea = float(W["drop"]), W["sea"]
    sh = shade(R.linear(np.where(sea, z * 0.3, z)), 0.7)[..., None]
    par = parents(f, 128)
    arrive = np.where(sea, -1, P["arrive"][par])
    ocean, coast = quick(z, RELIEF), _edge(R.nearest(sea))
    pic = lambda c: Image.fromarray(np.clip(np.where(coast[..., None], 0.7, 1.0) * sh * np.stack([np.take(c[:, i], R.near) for i in range(3)], -1).reshape(*R.shape, 3), 0, 255).astype(np.uint8))
    area = get_mesh(f).area_np * (~sea)
    for bp in list(range(60000, 0, -2000)):
        c = np.where(sea[:, None], ocean, np.array(NONE, np.uint8))
        here = arrive >= bp
        c[here] = quick(np.maximum(arrive[here] - bp, 0), AGE)
        low = -drop * np.clip((bp - 10000) / 9000, 0, 1) if bp < 26000 else -drop * 0.6      # 最寒期は約2万年前
        c[(z > low) & sea] = (150, 160, 130)                                                   # 氷期だけ陸になる浅瀬
        yield f"{bp:,}年前", [["人のいる陸", f"{area[here].sum() / area.sum():.0%}"], ["海面", f"いまより {-low:.0f} m 低い" if low < -1 else "いまと同じ"]], dict(people=pic(c))
    snaps = P["snaps"]
    ps = parents(f, FS)
    for i, s in enumerate(snaps):
        n = np.bincount(s[s >= 0], minlength=len(s) + 1)
        v = np.where((s >= 0) & (n[np.maximum(s, 0)] >= 2), s, -1)
        g = np.where(sea, -2, v[ps])
        c = np.where(sea[:, None], ocean, np.where((g < 0)[:, None], np.array(NONE, np.uint8), PASTEL[(np.maximum(g, 0) * 7) % 12]))
        im = pic(c)
        e = _edge(R.nearest(np.where(g >= 0, g, -1))) & ~R.nearest(sea)
        a = np.asarray(im).copy()
        a[e] = (112, 34, 54)
        bp = max(5000 - 100 * i, 0)
        yield f"{bp:,}年前" if bp else "いま", [["国の数", f"{(n >= 2).sum()}"], ["一番大きい国", f"{n.max() * get_mesh(FS).area_np.mean() * 6371.0 ** 2 / 1e4:,.0f} 万km²"]], dict(country=Image.fromarray(a))
