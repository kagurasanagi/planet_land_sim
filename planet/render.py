"""地図の描画（正距円筒図）。"""
from __future__ import annotations

import numpy as np
from PIL import Image, ImageDraw

from .debugview import ramp, shade
from .mesh import Raster, get_mesh, lonlat_points

BIOME_RGB = np.array([
    (40, 78, 130), (16, 84, 40), (46, 122, 52), (152, 166, 64), (60, 142, 86), (104, 164, 84), (84, 146, 110),
    (52, 116, 100), (40, 92, 86), (92, 132, 118), (124, 150, 130), (172, 158, 92), (214, 196, 104), (190, 198, 124),
    (164, 176, 164), (236, 212, 156), (208, 190, 158), (214, 220, 222), (246, 250, 252)], np.uint8)
SEA = [(-9000, (14, 34, 78)), (-6000, (30, 66, 122)), (-4000, (52, 98, 156)), (-2500, (80, 132, 184)), (-200, (138, 184, 214)),
       (-60, (168, 206, 226)), (0, (188, 220, 234))]
LAND = [(-200, (98, 146, 104)), (0, (120, 168, 112)), (150, (150, 186, 122)), (400, (196, 208, 142)), (900, (224, 204, 140)), (1600, (204, 164, 104)),
        (2800, (168, 120, 84)), (4200, (140, 104, 92)), (6000, (236, 232, 230))]
WATER = (92, 142, 186)
SALT = (150, 196, 200)


class Canvas:
    """1枚の地図の下ごしらえ。world.npz の内容を画像の格子に移しておく。"""

    def __init__(self, w: dict, width=8192):
        self.w, self.W, self.H = w, width, width // 2
        self.m = m = get_mesh(int(w["f"]))
        self.R = Raster(m, lonlat_points(width, self.H), (self.H, width))
        self.z = self.R.linear(w["z"].astype(np.float32))
        # 海岸線をなめらかにするため、海かどうかも内そうして 0.5 で分ける
        self.sea = self.R.linear(w["sea"].astype(np.float32)) > 0.5
        self.ice = self.R.linear((w["ice"] > 0).astype(np.float32)) > 0.5
        self.lake = (self.R.linear((w["lake"] > 0).astype(np.float32)) > 0.5) & ~self.sea
        self.salt = self.R.nearest(w["salt"].astype(np.uint8)) > 0
        self.wet = (self.R.linear(w["wet"].astype(np.float32)) > 0.5) & ~self.sea & ~self.lake
        self.sh = shade(np.where(self.sea, self.z * 0.3, self.z)).astype(np.float32)
        self.riv = self._rivers()

    def xy(self, ids):
        m = self.m
        return (m.lon[ids] / (2 * np.pi) + 0.5) * self.W, (0.5 - m.lat[ids] / np.pi) * self.H

    def _rivers(self, qmin=120.0):
        """川を太さつきの線で描いたマスク（0..1）。"""
        w = self.w
        q, rec = w["q"], w["rec"]
        ids = np.flatnonzero((q > qmin) & ~w["sea"] & (w["ice"] <= 0))
        ids = ids[rec[ids] != ids]
        ids = ids[np.argsort(q[ids])]
        S = 2
        im = Image.new("L", (self.W * S, self.H * S))
        d = ImageDraw.Draw(im)
        nx = rec[ids]
        nn = rec[nx]
        x0, y0 = self.xy(ids)
        x1, y1 = self.xy(nx)
        x2, y2 = self.xy(nn)
        near = lambda a, b: a + (b - a + self.W / 2) % self.W - self.W / 2
        x1, x2 = near(x0, x1), near(x0, x2)
        # 中点から中点へ、頂点で曲げる（2次曲線）
        ax, ay, bx, by = (x0 + x1) / 2, (y0 + y1) / 2, (x1 + x2) / 2, (y1 + y2) / 2
        end = w["sea"][nx] | (nn == nx)
        bx, by = np.where(end, x1, bx), np.where(end, y1, by)
        k = self.W / 8192 * S
        wd = np.clip(0.55 * (q[ids] / 500.0) ** 0.36, 0.45, 5.0) * k * 1.15
        t = np.linspace(0, 1, 5)
        px = (np.outer((1 - t) ** 2, ax) + np.outer(2 * t * (1 - t), x1) + np.outer(t ** 2, bx)) * S
        py = (np.outer((1 - t) ** 2, ay) + np.outer(2 * t * (1 - t), y1) + np.outer(t ** 2, by)) * S
        px, py = px.T.tolist(), py.T.tolist()
        for i in range(len(ids)):
            v = int(min(255, 110 + 145 * wd[i] / k))
            d.line(list(zip(px[i], py[i])), fill=v, width=max(1, int(round(wd[i]))))
        return np.asarray(im.resize((self.W, self.H), Image.BOX), np.float32) / 255

    def finish(self, rgb, shade_land=1.0, rivers=True, river_rgb=WATER):
        """陸の色に、陰影・川・湖・氷・海を重ねる。"""
        out = rgb.astype(np.float32) * (1 + (self.sh - 1) * shade_land)[..., None]
        ice = np.array([244, 248, 252]) * (0.35 * np.clip(self.sh, .6, 1.1) + 0.65)[..., None]
        out = np.where(self.ice[..., None], ice, out)
        if rivers:
            r = (self.riv * ~self.sea)[..., None]
            out = out * (1 - r) + np.array(river_rgb, np.float32) * r
        out[self.lake] = WATER
        out[self.lake & self.salt] = SALT
        sea = ramp(self.z, SEA) * (0.45 * self.sh + 0.55)[..., None]
        out = np.where(self.sea[..., None], sea, out)
        edge = self.sea ^ np.roll(self.sea, 1, 1) | self.sea ^ np.roll(self.sea, 1, 0)
        out[edge] = out[edge] * 0.6
        return np.clip(out, 0, 255).astype(np.uint8)

    def physical(self):
        rgb = ramp(self.z, LAND).astype(np.float32)
        rgb[self.wet] = rgb[self.wet] * 0.55 + np.array([70, 140, 140]) * 0.45
        return self.finish(rgb)

    def biomes(self):
        b = self.R.nearest(self.w["biome"].astype(np.int32))
        rgb = BIOME_RGB[b].astype(np.float32)
        # 海岸のすき間は、まわりの陸の色で埋める
        gap = (b == 0) & ~self.sea
        rgb[gap] = (170, 170, 130)
        rgb[self.wet] = rgb[self.wet] * 0.6 + np.array([50, 120, 140]) * 0.4
        return self.finish(rgb, 0.7)

    def field(self, v, stops, sea_too=True):
        rgb = ramp(v, stops).astype(np.float32)
        out = rgb * (1 + (self.sh - 1) * np.where(self.sea, 0, 0.35))[..., None]
        edge = self.sea ^ np.roll(self.sea, 1, 1) | self.sea ^ np.roll(self.sea, 1, 0)
        out[edge] = 40
        return np.clip(out, 0, 255).astype(np.uint8)


TEMP = [(-40, (110, 80, 160)), (-20, (80, 110, 200)), (-8, (120, 180, 230)), (0, (220, 240, 245)), (8, (190, 220, 150)),
        (16, (250, 225, 120)), (24, (240, 150, 70)), (32, (180, 40, 40))]
RAIN = [(0, (240, 220, 170)), (200, (225, 215, 150)), (500, (170, 205, 130)), (1000, (90, 175, 130)), (2000, (40, 125, 160)),
        (4000, (40, 60, 140))]
