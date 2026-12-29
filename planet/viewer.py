"""ブラウザで見る地図（1ファイルのHTML）を書き出す。"""
from __future__ import annotations

import base64
import io
import json
from pathlib import Path

import numpy as np
from PIL import Image

from .atlas import AGE, NONE, PASTEL, POP
from .debugview import raster
from .render import BIOME_RGB, LAND, RAIN, SEA, TEMP
from .world import BIOMES


def _uri(im: Image.Image, fmt="WEBP", **kw) -> str:
    b = io.BytesIO()
    im.save(b, fmt, **kw)
    return f"data:image/{fmt.lower()};base64," + base64.b64encode(b.getvalue()).decode()


def _legends(A):
    n = lambda c: [int(v) for v in c]
    st = lambda S, u, pick: [[n(c), f"{v:,}{u}"] for v, c in S if v in pick]
    lang = A.js["languages"]
    fam = {}
    for l in lang.values():
        fam.setdefault(l["family"], l["family_kana"])
    return dict(
        relief=[[n(c), t] for c, t in ((LAND[8][1], "6000 m 以上"), (LAND[6][1], "2800 m"), (LAND[5][1], "1600 m"), (LAND[4][1], "900 m"), (LAND[3][1], "400 m"),
                                       (LAND[1][1], "0 m"), (SEA[5][1], "浅い海（大陸棚）"), (SEA[2][1], "水深 4000 m"), (SEA[0][1], "海溝"), ((244, 248, 252), "氷床"))],
        biome=[[n(BIOME_RGB[i]), BIOMES[i]] for i in range(1, 19)],
        country=[[n(NONE), "国のない土地"], [[112, 34, 54], "国境"]],
        language=[[A.fam_col[f], fam[f]] for f in A.fam_order[:16]] + [[n(NONE), "人の住まない土地"]],
        population=st(POP, " 人/km²", (0, 1.5, 4, 8, 14)), temp=st(TEMP, " ℃", (-40, -20, 0, 8, 16, 24, 32)), rain=st(RAIN, " mm", (0, 200, 500, 1000, 2000, 4000)),
        plate=[[[190, 30, 40], "プレートの境"]], people=[[n(c), "無人" if v == 0 else f"{v:,} 年前に到達"] for v, c in AGE])


def _small(im: np.ndarray, w: int) -> Image.Image:
    i = Image.fromarray(im)
    return i if i.width <= w else i.resize((w, w // 2), Image.LANCZOS)


def _nations(A, width, every):
    """国の移り変わりの絵。"""
    s = A.p["snaps"]
    R = raster(64, width)
    from .mesh import get_mesh
    from .people import FS, parents
    par = parents(A.m.f, FS)
    land = np.bincount(par, ~A.w["sea"], get_mesh(FS).n) / np.bincount(par, minlength=get_mesh(FS).n) > 0.35
    L = R.nearest(land)
    pal = np.vstack([[(64, 104, 150), (222, 220, 212), (120, 50, 70)], PASTEL]).astype(np.uint8)
    out, when = [], []
    ks = list(range(0, len(s), every))
    if ks[-1] != len(s) - 1:
        ks.append(len(s) - 1)
    for k in ks:
        n = np.bincount(np.maximum(s[k], 0)[s[k] >= 0], minlength=s.shape[1] + 1)
        v = np.where((s[k] >= 0) & (n[np.maximum(s[k], 0)] >= 2), s[k], -1)
        g = R.nearest(v.astype(np.int32))
        e = (g != np.roll(g, 1, 1)) | (g != np.roll(g, 1, 0))
        im = np.where(~L, 0, np.where(g < 0, 1, np.where(e, 2, 3 + (g * 7) % 12))).astype(np.uint8)
        p = Image.fromarray(im, "P")
        p.putpalette(pal.tobytes())
        out.append(_uri(p, "PNG", optimize=True))
        bp = max(5000 - k * 100, 0)
        when.append(f"{bp:,} 年前" if bp else "現在")
    return dict(name="国の歴史", frames=out, when=when, legend=[[list(map(int, NONE)), "国のない土地（小さな集団だけ）"]])


def _tectonic(A, width, every, q):
    fr = sorted((A.out / "history").glob("*.jpg"))
    fr = fr[every - 1::every] or fr
    last = int(fr[-1].stem)
    pics = [_uri(Image.open(f).convert("RGB").resize((width, width // 2), Image.LANCZOS), quality=q, method=4) for f in fr]
    return dict(name="大陸の歴史", frames=pics, when=[f"{(last - int(f.stem)) / 100:.1f} 億年前" for f in fr], legend=[])


def make(A, pc, pl, path: Path, width, q, layers, idw, valw, hist, rules=True) -> Path:
    js, lg = A.js, _legends(A)
    r = lambda v, k=2: round(float(v), k)
    L = {k: dict(name=A.names[k], legend=lg[k], src=_uri(_small(A.layers[k], width), quality=q, method=4)) for k in layers}
    fam = lambda l: l["family_kana"]
    langs = [dict(kana=l["kana"], name=l["name"], fam=fam(l), speakers=r(l["speakers"], 0), area=r(l["area"], 0), age=l["age"], lx=p[0], ly=p[1],
                  rules=l["rules"][:2] if rules else [], words={k: l["words"][k] for k in ("山", "川", "海", "国") if k in l["words"]} if rules else {})
             for l, p in zip((js["languages"][str(k)] for k in A.lang_keys), pl)]
    cs = [c and dict(kana=c["kana"], name=c["name"], kind=c["kind"], capital=c["capital"], pop=r(c["pop"], 0), area=r(c["area"], 0), founded=c["founded"],
                     langs=c["langs"], lx=p[0], ly=p[1]) for c, p in zip(js["countries"], pc)]
    ft = []
    for f in js["features"]:
        d = {k: f[k] for k in ("kind", "name", "kana") if k in f}
        d.update({k: r(f[k], 2 if k in ("lon", "lat") else 0) for k in ("lon", "lat", "area", "angle", "length", "flow", "basin", "height", "depth") if k in f})
        if "peak" in f:
            d["peak"] = f["peak"]
        ft.append(d)
    ct = [dict(kana=c["kana"], name=c["name"], lon=r(c["lon"]), lat=r(c["lat"]), pop=r(c["pop"], 0), capital=bool(c["capital"]), country=c["country"],
               kind=c["kind"], lang=c["lang"]) for c in js["cities"]]
    # 場所を調べるための画像: 番号（国8ビット・言語11ビット・植生5ビット）と、値（標高・気温・降水）
    s = A.C.W // idw
    b = A.C.R.nearest(A.w["biome"].astype(np.int32))[s // 2::s, s // 2::s]
    land = A.land[s // 2::s, s // 2::s]
    b = np.where(land, np.maximum(b, 1), 0)
    co = np.where(land, np.clip(A.country[s // 2::s, s // 2::s] + 1, 0, 255), 0)
    la = np.where(land, A.lang[s // 2::s, s // 2::s] + 1, 0)
    ids = np.stack([co, la & 255, (la >> 8) | (b << 3)], -1).astype(np.uint8)
    s = A.C.W // valw
    z = A.C.z[s // 2::s, s // 2::s]
    zc = np.where(z >= 0, 128 + 127 * np.sqrt(np.clip(z / 7000, 0, 1)), 128 - 128 * np.sqrt(np.clip(-z / 11000, 0, 1)))
    val = np.stack([zc, (A.t_mean[s // 2::s, s // 2::s] + 55) * 2.5, 255 * np.sqrt(np.clip(A.rain[s // 2::s, s // 2::s] / 6000, 0, 1))], -1)
    a = A.m.area_np
    seaf = float(a[A.w["sea"]].sum() / a.sum())
    n = sum(1 for c in cs if c)
    D = dict(drop=round(float(A.w["drop"])) if "drop" in A.w else 120, summary=f"海 {seaf:.0%}、陸 {1 - seaf:.0%}。人口 {js['population'] / 1e8:.1f} 億人、{n} の国、{len(langs)} の言語。", layers=L, features=ft, countries=cs, cities=ct,
             languages=langs, biomes=[dict(name=x) for x in BIOMES], id=_uri(Image.fromarray(ids), "PNG", optimize=True),
             val=_uri(Image.fromarray(np.clip(val, 0, 255).astype(np.uint8)), "PNG", optimize=True), history=hist)
    t = (Path(__file__).parent / "viewer.html").read_text(encoding="utf8")
    data = json.dumps(D, ensure_ascii=False, separators=(",", ":")).replace("</", "<\\/")
    path.write_text(t.replace("/*DATA*/", "const DATA=" + data), encoding="utf8", newline="\n")
    return path


def write_viewer(A, pc, pl) -> Path:
    hist = dict(tect=_tectonic(A, 1024, 4, 70), nations=_nations(A, 1536, 1))
    p = make(A, pc, pl, A.out / "atlas.html", A.C.W, 84, list(A.layers), 3072, 1536, hist)
    # 小さい版（2MB以内）。画面の横などに表示する用
    hist = dict(tect=_tectonic(A, 512, 10, 45), nations=_nations(A, 512, 4))
    make(A, pc, pl, A.out / "atlas_small.html", 1536, 52, ["relief", "biome", "country", "language", "temp", "rain"], 1024, 384, hist, rules=False)
    return p
