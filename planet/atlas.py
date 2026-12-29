"""地図帳を作る: 主題ごとの画像と、ブラウザで見る1ファイルの地図（atlas.html）。"""
from __future__ import annotations

import colorsys
import json
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

from .debugview import raster
from .mesh import get_mesh
from .render import RAIN, TEMP, Canvas

NONE = (222, 220, 212)
POP = [(0, (238, 234, 222)), (0.3, (232, 218, 176)), (1.5, (226, 178, 110)), (4, (206, 116, 74)), (8, (150, 52, 58)), (14, (84, 22, 50))]
AGE = [(0, (232, 230, 222)), (300, (70, 40, 90)), (5000, (60, 90, 150)), (15000, (70, 160, 150)), (30000, (190, 205, 110)), (45000, (236, 170, 80)),
       (60000, (200, 60, 50))]


def color_graph(ids, nb, n):
    """となりどうしが同じ色にならないように色の番号を割りふる。"""
    a = np.repeat(ids, 6)
    b = np.where(nb >= 0, ids[np.maximum(nb, 0)], -1).ravel()
    k = (a >= 0) & (b >= 0) & (a != b)
    e = np.unique(a[k].astype(np.int64) * n + b[k])
    adj = [[] for _ in range(n)]
    for v in e:
        adj[v // n].append(int(v % n))
    col = -np.ones(n, int)
    for c in sorted(range(n), key=lambda c: -len(adj[c])):
        used = {col[x] for x in adj[c]}
        cnt = np.bincount(col[col >= 0], minlength=12)
        col[c] = min((x for x in range(12) if x not in used), key=lambda x: (x >= 9, cnt[x]), default=0)
    return col


PASTEL = np.array([(236, 176, 160), (246, 214, 142), (186, 210, 150), (150, 200, 190), (164, 190, 226), (200, 178, 222), (238, 188, 208),
                   (212, 196, 160), (170, 214, 220), (226, 226, 160), (196, 170, 150), (180, 184, 196)], np.uint8)


def fill_gaps(ids, land, n=4):
    """海岸線の画素のうち番号のない所を、となりの番号で埋める。"""
    ids = ids.copy()
    for _ in range(n):
        gap = land & (ids == -2)
        if not gap.any():
            break
        for ax, sh in ((0, 1), (0, -1), (1, 1), (1, -1)):
            r = np.roll(ids, sh, ax)
            k = gap & (ids == -2) & (r != -2)
            ids[k] = r[k]
    ids[ids == -2] = -1
    return ids


def edges(ids):
    return ((ids != np.roll(ids, 1, 1)) | (ids != np.roll(ids, 1, 0)))


class Atlas:
    def __init__(self, out: Path, width=6144, say=print):
        self.out, self.say = out, say
        self.dir = out / "atlas"
        self.dir.mkdir(exist_ok=True)
        self.w = w = dict(np.load(out / "world.npz"))
        self.p = np.load(out / "people.npz")
        self.js = json.loads((out / "people.json").read_text(encoding="utf8"))
        self.c = np.load(out / "climate.npz")
        self.C = Canvas(w, width)
        self.m = self.C.m
        self.land = ~self.C.sea
        say("地図の下地")
        cs = w["sea"]
        pick = lambda a: fill_gaps(np.where(self.C.R.nearest(cs.astype(np.uint8)) > 0, -2, self.C.R.nearest(a)), self.land)
        self.country = pick(self.p["country"].astype(np.int32))
        keys = np.array(sorted(int(k) for k in self.js["languages"]))
        self.lang_keys = keys
        lf = self.p["lang"]
        self.lang_idx = np.where(lf >= 0, np.searchsorted(keys, np.maximum(lf, 0)), -1).astype(np.int32)
        self.lang = pick(self.lang_idx)

    # ---- 主題図 ---------------------------------------------------------
    def tint(self, rgb, k=0.6):
        """色分けの図。陰影をうすくつける。"""
        return self.C.finish(rgb, k)

    def political(self):
        n = int(self.p["country"].max()) + 1
        self.ccol = PASTEL[color_graph(self.p["country"], self.m.nb_np, n)]
        rgb = np.where(self.country[..., None] >= 0, self.ccol[np.maximum(self.country, 0)], np.array(NONE, np.uint8)).astype(np.float32)
        im = self.tint(rgb).astype(np.float32)
        e = edges(self.country) & self.land & np.roll(self.land, 1, 0) & np.roll(self.land, 1, 1)
        e2 = e | np.roll(e, -1, 0) | np.roll(e, -1, 1)
        im[e2 & self.land] = im[e2 & self.land] * 0.45 + np.array([120, 40, 60]) * 0.55
        im[e] = (112, 34, 54)
        return im.astype(np.uint8)

    def languages(self):
        L = self.js["languages"]
        fam = [L[str(k)]["family"] for k in self.lang_keys]
        size = {}
        for k, f in zip(self.lang_keys, fam):
            size[f] = size.get(f, 0) + L[str(k)]["area"]
        order = sorted(size, key=lambda f: -size[f])
        rng = np.random.default_rng(3)
        col = np.zeros((len(fam), 3), np.uint8)
        self.fam_col = {}
        for i, f in enumerate(order):
            h = (i * 0.61803) % 1.0
            s = 0.52 if i < 24 else 0.22
            base = [int(255 * v) for v in colorsys.hls_to_rgb(h, 0.66, s)]
            self.fam_col[f] = base
            for j in [j for j, g in enumerate(fam) if g == f]:
                c = colorsys.hls_to_rgb((h + rng.uniform(-.018, .018)) % 1, rng.uniform(0.56, 0.78), s)
                col[j] = [int(255 * v) for v in c]
        self.fam_order = order
        rgb = np.where(self.lang[..., None] >= 0, col[np.maximum(self.lang, 0)], np.array(NONE, np.uint8)).astype(np.float32)
        im = self.tint(rgb, 0.45).astype(np.float32)
        e = edges(self.lang) & self.land
        im[e] = im[e] * 0.72
        return im.astype(np.uint8)

    def climate(self):
        c, f = self.c, int(self.c["f"])
        R = raster(f, 1536)
        up = lambda a: np.asarray(Image.fromarray(R.linear(a.astype(np.float32)).astype(np.float32)).resize((self.C.W, self.C.H), Image.BICUBIC))
        self.t_mean = up(c["T_sl"].mean(0)) - 6.0 * np.where(self.C.sea, 0, np.maximum(self.C.z, 0)) / 1000
        self.rain = np.maximum(up(c["P"].mean(0) * 365), 0)
        return self.C.field(self.t_mean, TEMP), self.C.field(self.rain, RAIN)

    def population(self):
        d = self.C.R.linear(self.p["dens"])
        from .debugview import ramp
        return self.tint(ramp(d, POP), 0.35)

    def plates(self):
        d = np.load(self.out / "tect.npz")
        f = int(d["f"])
        R = raster(f, self.C.W // 2)
        up = lambda a: np.asarray(Image.fromarray(a).resize((self.C.W, self.C.H), Image.NEAREST))
        pid = np.unique(d["c_plate"], return_inverse=True)[1].astype(np.int32)
        col = PASTEL[color_graph(pid, get_mesh(f).nb_np, int(pid.max()) + 1)]
        P = up(R.nearest(pid))
        im = self.C.sh[..., None] * col[P].astype(np.float32) * np.where(self.C.sea, 0.72, 1.0)[..., None]
        e = edges(P)
        e = e | np.roll(e, 1, 0) | np.roll(e, 1, 1) | np.roll(e, -1, 0) | np.roll(e, -1, 1)
        coast = edges(self.C.sea)
        im[coast] = (60, 70, 80)
        im[e] = (190, 30, 40)
        return np.clip(im, 0, 255).astype(np.uint8)

    def migration(self):
        from .debugview import ramp
        f = 128
        R = raster(f, 2048)
        up = lambda a: np.asarray(Image.fromarray(R.linear(a.astype(np.float32)).astype(np.float32)).resize((self.C.W, self.C.H), Image.BILINEAR))
        a = self.p["arrive"].astype(np.float32)
        m = get_mesh(f)
        ok = a > 0
        v = np.where(ok, a, 0)
        for _ in range(4):                                             # 海岸の外側まで値をのばして、色のにじみを防ぐ
            s = np.where(m.nb_np >= 0, np.where(ok[m.nb_np], v[m.nb_np], 0), 0).sum(1)
            c = np.where(m.nb_np >= 0, ok[m.nb_np], False).sum(1)
            new = ~ok & (c > 0)
            v[new] = s[new] / c[new]
            ok = ok | new
        return self.tint(ramp(up(v), AGE), 0.35)

    # ---- 画像と文字 -----------------------------------------------------
    def label_points(self):
        """国と言語の名前を置く場所。"""
        m = self.m
        x = m.pos_np

        def centers(ids, n):
            k = np.flatnonzero(ids >= 0)
            c = np.stack([np.bincount(ids[k], x[k, i], n) for i in range(3)], 1)
            c /= np.linalg.norm(c, axis=1, keepdims=True) + 1e-12
            s = (x[k] * c[ids[k]]).sum(1)
            o = np.lexsort((-s, ids[k]))
            u, first = np.unique(ids[k][o], return_index=True)
            r = np.zeros(n, int)
            r[u] = k[o][first]
            return r
        pc = centers(self.p["country"], int(self.p["country"].max()) + 1)
        pl = centers(self.lang_idx, len(self.lang_keys))
        deg = lambda c: (round(float(np.rad2deg(m.lon[c])), 2), round(float(np.rad2deg(m.lat[c])), 2))
        return [deg(c) for c in pc], [deg(c) for c in pl]

    def build(self):
        C = self.C
        layers = dict(relief=C.physical(), biome=C.biomes(), country=self.political(), language=self.languages(), population=self.population())
        self.say("主題図 5枚")
        layers["temp"], layers["rain"] = self.climate()
        layers["plate"], layers["people"] = self.plates(), self.migration()
        self.say("主題図 9枚")
        names = dict(relief="地形", biome="植生", country="国", language="言語", population="人口密度", temp="年平均気温", rain="年降水量", plate="プレート",
                     people="人類の拡散")
        from concurrent.futures import ThreadPoolExecutor
        with ThreadPoolExecutor(3) as ex:
            list(ex.map(lambda k: Image.fromarray(layers[k]).save(self.dir / f"{names[k]}.jpg", quality=91), layers))
        self.layers, self.names = layers, names
        self.say("画像の書き出し")


def _font(size, bold=False):
    for f in (("YuGothB.ttc", "meiryob.ttc") if bold else ()) + ("YuGothM.ttc", "meiryo.ttc", "BIZ-UDGothicR.ttc", "NotoSansCJK-Regular.ttc", "msgothic.ttc"):
        try:
            return ImageFont.truetype(f, size)
        except OSError:
            continue
    return ImageFont.load_default(size)


def labelled(im: np.ndarray, items, path: Path):
    """文字を重ねた1枚の地図。items: (優先度, 経度, 緯度, 文字, 大きさ, 色, 角度, 点の印)"""
    img = Image.fromarray(im).convert("RGB")
    W, H = img.size
    d = ImageDraw.Draw(img)
    boxes = np.zeros((0, 4))
    for _, lon, lat, text, size, color, ang, dot in sorted(items, key=lambda t: -t[0]):
        x, y = (lon / 360 + 0.5) * W, (0.5 - lat / 180) * H
        fnt = _font(int(size), size > 30)
        l, t, r, b = d.textbbox((0, 0), text, font=fnt, stroke_width=2)
        w, h = r - l + 6, b - t + 6
        if abs(ang) > 4:
            a = np.deg2rad(ang)
            bw, bh = w * abs(np.cos(a)) + h * abs(np.sin(a)), w * abs(np.sin(a)) + h * abs(np.cos(a))
        else:
            bw, bh = w, h
        cx, cy = (x + w / 2 + 8, y) if dot else (x, y)
        box = np.array([cx - bw / 2, cy - bh / 2, cx + bw / 2, cy + bh / 2])
        if box[0] < 0 or box[2] > W or box[1] < 0 or box[3] > H:
            continue
        if len(boxes) and ((boxes[:, 0] < box[2]) & (boxes[:, 2] > box[0]) & (boxes[:, 1] < box[3]) & (boxes[:, 3] > box[1])).any():
            continue
        boxes = np.vstack([boxes, box])
        halo = (255, 255, 255) if sum(color) < 380 else (24, 44, 70)
        if dot:
            r0 = 5 if dot == 2 else 3
            d.ellipse([x - r0, y - r0, x + r0, y + r0], fill=(255, 255, 255), outline=(30, 30, 30), width=2)
        if abs(ang) > 4:
            t_im = Image.new("RGBA", (int(w) + 4, int(h) + 4))
            ImageDraw.Draw(t_im).text((3 - l, 3 - t), text, font=fnt, fill=color + (255,), stroke_width=2, stroke_fill=halo + (190,))
            t_im = t_im.rotate(ang, expand=True, resample=Image.BICUBIC)
            img.paste(t_im, (int(cx - t_im.width / 2), int(cy - t_im.height / 2)), t_im)
        else:
            d.text((cx - w / 2 + 3 - l, cy - h / 2 + 3 - t), text, font=fnt, fill=color, stroke_width=2, stroke_fill=halo)
    img.save(path, quality=92)


SEA_INK, RIVER_INK = (222, 236, 246), (24, 70, 130)


def feature_items(js, W, kinds, scale=1.0):
    k = W / 6144 * scale
    out = []
    for f in js["features"]:
        if f["kind"] not in kinds:
            continue
        a = f.get("area", 0)
        s, c, pr = {"洋": (64, SEA_INK, 9e9), "海": (22 + 16 * min(a / 6e6, 1), SEA_INK, 5e7 + a), "大陸": (58, (70, 50, 30), 8e9),
                    "島": (22, (70, 50, 30), 1e6 + a), "山脈": (27, (96, 52, 24), 3e7 + a), "砂漠": (27, (130, 84, 20), 2e7 + a),
                    "平原": (23, (84, 90, 30), 1e6 + a), "森": (23, (20, 74, 40), 1.2e6 + a), "凍土": (23, (70, 84, 92), 1e6 + a),
                    "湿原": (21, (20, 90, 100), 9e6 + a), "氷原": (22, (60, 90, 120), 8e6 + a), "湖": (18, RIVER_INK, 5e5 + a * 10),
                    "川": (19, RIVER_INK, 2e6 + f.get("flow", 0) * 500)}[f["kind"]]
        ang = f.get("angle", 0) if f["kind"] in ("川", "山脈", "砂漠", "森", "平原") else 0
        out.append((pr, f["lon"], f["lat"], f["kana"], s * k, c, ang if abs(ang) < 75 else 0, 0))
    return out


def run_atlas(out: Path, say=print, width=6144):
    A = Atlas(out, width, say)
    A.build()
    js = A.js
    pc, pl = A.label_points()
    k = width / 6144
    phys = feature_items(js, width, ("洋", "海", "大陸", "島", "山脈", "砂漠", "平原", "森", "凍土", "湿原", "氷原", "湖", "川"))
    labelled(A.layers["relief"], phys, A.dir / "地形（地名入り）.jpg")
    pol = feature_items(js, width, ("洋", "海"))
    for c, (lon, lat) in zip(js["countries"], pc):
        if c:
            pol.append((1e9 + c["area"], lon, lat, c["kana"] + c["kind"], (18 + 26 * min(c["area"] / 3e6, 1) ** 0.6) * k, (60, 20, 40), 0, 0))
    for c in js["cities"]:
        pol.append(((5e8 if c["capital"] else 0) + c["pop"], c["lon"], c["lat"], c["kana"], (19 if c["capital"] else 15) * k, (20, 20, 20), 0,
                    2 if c["capital"] else 1))
    labelled(A.layers["country"], pol, A.dir / "国（地名入り）.jpg")
    say("地名入りの地図 2枚")
    return A, pc, pl
