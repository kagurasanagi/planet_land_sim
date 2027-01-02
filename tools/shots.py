# /// script
# requires-python = ">=3.11"
# dependencies = ["numpy", "pillow"]
# ///
"""説明用の画像を、惑星ファイルから同じ構図で撮り直す。

  uv run tools/shots.py out/惑星.planet                 docs/images に全部の画像を作る
  uv run tools/shots.py out/惑星.planet --only map      名前に map を含むものだけ
  uv run tools/shots.py out/惑星.planet --facts         その惑星の数字と出来事を書き出す（動画の台本用）

場所（一番大きな国など）と時代は、ファイルの中身から選ぶ。アプリ（app/build/planet.exe）の --shot を使う。
"""
import argparse
import json
import struct
import subprocess
import sys
import tempfile
import zlib
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
EXE = ROOT / "app" / "build" / "planet.exe"


class Planet:
    """惑星ファイルの読み取り。書き方は native/world/writer.h。"""

    def __init__(self, path: Path):
        self.path, self.part = path, {}
        with open(path, "rb") as f:
            if f.read(8) != b"PLANET01":
                sys.exit("惑星ファイルではありません")
            while len(h := f.read(16)) == 16:
                tag, j, d = struct.unpack("<4sIQ", h)
                self.part.setdefault(tag.decode(), []).append((json.loads(f.read(j)), f.tell()))
                f.seek(d, 1)
        self.meta = self.part["META"][0][0]

    def array(self, tag: str, name: str, i: int = 0) -> np.ndarray:
        js, at = self.part[tag][i]
        a = next(a for a in js["arrays"] if a["name"] == name)
        with open(self.path, "rb") as f:
            f.seek(at + a["at"])
            raw = np.frombuffer(zlib.decompress(f.read(a["size"])), np.uint8)
        t = np.dtype("<" + a["type"])
        v = np.frombuffer(raw.reshape(t.itemsize, -1).T.tobytes(), t)
        return np.cumsum(v, dtype=t) if a["d"] else v

    def frames(self) -> list[dict]:
        return [js for js, _ in self.part.get("FRAM", [])]

    def land_center(self, t: float) -> tuple[float, float]:
        """その時刻の陸の重心の経度・緯度。"""
        part = self.part["FRAM"]
        i = min(range(len(part)), key=lambda k: abs(part[k][0]["t"] - t))
        n = self.part["GRID"][0][0]["cube"]                                 # 立方体の6つの面の画素ごとに、一番近い格子の点がある
        v, u = np.meshgrid(*[(np.arange(n) + 0.5) / n * 2 - 1] * 2, indexing="ij")
        one, l = np.ones_like(u), np.sqrt(1 + u * u + v * v)
        face = ((one, -v, -u), (-one, -v, u), (u, one, v), (u, -one, -v), (u, -v, one), (-u, -v, -one))      # native/world/cube.cpp の cube_points と同じ
        way = np.concatenate([np.stack(q, -1).reshape(-1, 3) for q in face]) / np.tile(l.ravel(), 6)[:, None] ** 4      # 向き × 画素の広さ（1/l³）
        p = way[self.array("FRAM", "z", i)[self.array("GRID", "a")] > 0].sum(0)
        return float(np.degrees(np.arctan2(p[1], p[0]))), float(np.degrees(np.arcsin(p[2] / np.linalg.norm(p)))) * 0.6

    def events(self) -> list[dict]:
        seen = {}
        for js, _ in self.part.get("EVNT", []):
            for e in js["events"]:
                seen[e.get("id", (e["t"], e["text"]))] = e
        return sorted(seen.values(), key=lambda e: e["t"])

    def world(self) -> dict:
        return self.part["WRLD"][0][0]

    def state_at(self, year: int) -> tuple[int, float, float]:
        """その年に人口が一番多い国の番号と、都の経度・緯度。"""
        s, y, pop = (self.array("STOR", "sr_" + k) for k in ("state", "y", "pop"))
        i = np.flatnonzero((y <= year) & (y > year - 25))
        k = int(s[i[np.argmax(pop[i])]])
        cs, cy, cell = (self.array("STOR", "cp_" + n) for n in ("state", "y", "cell"))
        q = np.flatnonzero((cs == k) & (cy <= year))
        p = self.array("STOR", "spot").reshape(-1, 3)[cell[q[-1]]] / 32767
        return k, float(np.degrees(np.arctan2(p[1], p[0]))), float(np.degrees(np.arcsin(np.clip(p[2], -1, 1))))


def plan(p: Planet) -> list[tuple[str, str, dict]]:
    """（名前、大きさ、引数）の一覧。その惑星にない章は飛ばす。"""
    out = []
    main = [c for c in p.world()["countries"] if c]
    big = max(main, key=lambda c: c["pop"])
    lon, lat = big["x"], big["y"]
    mid = max(-35.0, min(35.0, lat * 0.6))
    add = lambda name, size="1600x900", **k: out.append((name, size, k))
    add("hero", "1920x900", ch="now", lon=lon, lat=mid, dist=2.5, names=0)
    add("now_ui", ch="now", ui=1, lon=lon, lat=mid, dist=2.7)
    add("night", "1600x900", ch="now", star=1, hour=0, lon=lon, lat=mid, dist=2.5, names=0)
    add("close", ch="now", lon=lon, lat=lat, dist=1.35, pitch=35, names=1)
    for name, layer in (("map_surface", 0), ("map_plant", 7), ("map_country", 8), ("map_language", 9), ("map_temp", 11), ("map_rain", 12)):
        add(name, "1600x800", ch="now", map=1, layer=layer, names=0)
    add("birth", ch="birth", pos=0.42)
    add("start_ui", ch="birth", ui=1, new=1)
    if f := p.frames():
        total = p.meta["total"]
        for i, share in enumerate((0.25, 0.5, 0.75, 1.0)):
            x, y = p.land_center(total * share)
            add(f"earth_{i + 1}", "900x900", ch="earth", t=round(total * share), lon=x, lat=y, dist=2.7, names=0)
        ev = [e for e in p.events() if e["t"] >= 0 and "lon" in e]
        hit = [e for e in ev if e.get("kind") == "merge"] or ev or [dict(t=total / 2, lon=lon, lat=lat)]
        e = hit[len(hit) // 2]
        add("earth_ui", ch="earth", ui=1, charts=1, t=round(e["t"]) + 4, lon=e["lon"], lat=e["lat"], dist=2.7)
        add("earth_plate", ch="earth", layer=2, plateline=1, t=round(e["t"]), lon=e["lon"], lat=e["lat"], dist=2.7)
        add("earth_mantle", ch="earth", layer=6, t=round(e["t"]), lon=e["lon"], lat=e["lat"], dist=2.7)
    if "FINE" in p.part:
        add("ice", ch="ice", pos=max(0, len(p.part["FINE"]) - 2), lon=lon, lat=max(lat, 48), dist=2.6, names=0)
    if "STOR" in p.part:
        add("people", ch="people", ui=1, pos=0.45, lon=lon, lat=mid, dist=2.7)
        for name, year, more in (("nation_early", 2000, {}), ("nation_ui", 4300, dict(ui=1, charts=1, tab=0)), ("nation_faith", 4900, dict(layer=16))):
            k, x, y = p.state_at(year)
            add(name, ch="nation", pos=year, lon=x, lat=y, dist=1.75, **more, **(dict(state=k) if "ui" in more else {}))
        add("movie_ui", ch="nation", ui=1, moviepanel=1, pos=4300, lon=lon, lat=mid, dist=2.4)
    return out


def shoot(p: Planet, name: str, size: str, args: dict, to: Path, width: int, quality: int) -> str:
    with tempfile.TemporaryDirectory() as d:
        png = Path(d) / "a.png"
        cmd = [str(EXE), str(p.path.resolve()), f"--shot={png}", f"--size={size}", *(f"--{k}={v}" for k, v in args.items())]
        r = subprocess.run(cmd, stdin=subprocess.DEVNULL, capture_output=True, timeout=120)
        if r.returncode or not png.exists():
            return f"{name}: 撮れませんでした（終了コード {r.returncode}）"
        im = Image.open(png).convert("RGB")
        if im.width > width:
            im = im.resize((width, round(im.height * width / im.width)), Image.LANCZOS)
        to.mkdir(parents=True, exist_ok=True)
        im.save(to / f"{name}.jpg", quality=quality, optimize=True, progressive=True)
    return f"{name}: " + " ".join(f"--{k}={v}" for k, v in args.items())


def facts(p: Planet) -> None:
    m, w = p.meta, p.world()
    print(f"# {m['name'] or '無名の惑星'}\n")
    print("設定: " + json.dumps({k: v for k, v in m.items() if k != "arrays"}, ensure_ascii=False))
    main = sorted((c for c in w["countries"] if c), key=lambda c: -c["pop"])
    print(f"\n人口 {w['population'] / 1e8:.2f}億人、国 {len(main)}、都市 {len(w['cities'])}、海の割合 {w['seacells'] * 100:.1f}%\n\n## 人口の多い国")
    for c in main[:8]:
        print(f"- {c['kana']}（{c['kind']}。{c['mean']}）人口 {c['pop'] / 1e4:.0f}万、面積 {c['area'] / 1e4:.0f}万km²、都 {c['capital']}、経度 {c['x']}、緯度 {c['y']}")
    if f := [q for q in p.frames() if q["t"] >= 0]:
        sup = sum(bool(q["sup"]) for q in f) / len(f)
        print(f"\n## 地殻変動\n陸の割合 {f[0]['land']:.2f}→{f[-1]['land']:.2f}、超大陸のある時間 {sup * 100:.0f}%、気温 {min(q['temp'] for q in f):.1f}〜{max(q['temp'] for q in f):.1f}℃")
    total = m["total"]
    for e in p.events():
        if e["t"] >= 0:
            print(f"- --t={e['t']:.0f}（{total - e['t']:.0f}百万年前）{e['text']}" + (f" 経度{e['lon']:.0f} 緯度{e['lat']:.0f}" if "lon" in e else "") + (f" [{e['luck']}]" if e.get("luck") else ""))


def main() -> None:
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("planet", type=Path)
    a.add_argument("--to", type=Path, default=ROOT / "docs" / "images")
    a.add_argument("--only", default="", help="名前にこの文字を含むものだけ")
    a.add_argument("--width", type=int, default=1280, help="画像の横幅（これより大きければ縮める）")
    a.add_argument("--quality", type=int, default=84)
    a.add_argument("--facts", action="store_true")
    q = a.parse_args()
    p = Planet(q.planet)
    if q.facts:
        return facts(p)
    if not EXE.exists():
        sys.exit("app/build/planet.exe がありません。先に app/build.bat を動かしてください")
    with ThreadPoolExecutor(3) as pool:                       # 1つがGPUのメモリーを1GBほど使うので、3つまで
        for line in pool.map(lambda j: shoot(p, *j, q.to, q.width, q.quality), [j for j in plan(p) if q.only in j[0]]):
            print(line, flush=True)


if __name__ == "__main__":
    main()
