# /// script
# requires-python = ">=3.11"
# dependencies = ["numpy", "pillow"]
# ///
"""アプリのアイコン（app/planet.ico）を、アプリで描いた惑星の絵から作る。

    uv run tools/icon.py out/モカ星.planet --lon 188 --lat 12

作ったあとで app/build.bat を動かすと、planet.exe に入る。
"""
import argparse
import json
import subprocess
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageEnhance, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
SIZES = [16, 20, 24, 32, 40, 48, 64, 128, 256]
N, DIST = 1400, 2.9                       # 撮る大きさ（画素）と、視点の距離
RADIUS = 612                              # そのときの惑星の半径（画素）。大気の明るいふちまで入れる


def shoot(planet, lon, lat):
    """軸の線や地名、星を消して、惑星だけを撮る"""
    shot = {"a": 0, "b": 10, "ch": "now", "look": {"axis": 0, "names": 0, "marks": 0, "stars": 0}, "keys": [{"s": 0, "lon": lon, "lat": lat, "dist": DIST}]}
    with tempfile.TemporaryDirectory() as d:
        Path(d, "a.json").write_text(json.dumps({"shots": [shot]}), encoding="utf-8")
        subprocess.run([ROOT / "app/build/planet.exe", Path(planet).resolve(), f"--scene={d}\\a.json", "--at=1", f"--shots={d}", f"--size={N}x{N}"], check=True, timeout=120)
        return Image.open(Path(d, "1.png")).convert("RGB")


def globe(im):
    """丸く切り抜き、左上から光が当たったような陰を付ける"""
    im = ImageEnhance.Brightness(ImageEnhance.Color(im).enhance(1.25)).enhance(1.15)
    y, x = (np.mgrid[:N, :N] - (N - 1) / 2) / RADIUS
    r = np.hypot(x, y)
    z = np.sqrt(np.clip(1 - r * r, 0, 1))
    light = np.clip(0.55 + 0.62 * (-0.5 * x - 0.55 * y + 0.67 * z), 0.3, 1.1)
    a = np.asarray(im, float) * light[..., None]
    alpha = np.clip((1 - r) * RADIUS + 0.5, 0, 1) * 255
    out = Image.fromarray(np.dstack([np.clip(a, 0, 255), alpha]).astype("uint8"), "RGBA")
    c = (N - 2 * RADIUS) // 2 - 4
    return out.crop((c, c, N - c, N - c))


def main():
    p = argparse.ArgumentParser(description="アプリのアイコンを作る")
    p.add_argument("planet")
    p.add_argument("--lon", type=float, default=188)
    p.add_argument("--lat", type=float, default=12)
    p.add_argument("--out", default=ROOT / "app/planet.ico", type=Path)
    a = p.parse_args()
    g = globe(shoot(a.planet, a.lon, a.lat))
    ims = []
    for s in SIZES:
        im = g.resize((s, s), Image.Resampling.LANCZOS)
        ims.append(im.filter(ImageFilter.UnsharpMask(0.6, 80, 0)) if s <= 48 else im)      # 小さい絵は、陸と海の境をくっきりさせる
    ims[-1].save(a.out, sizes=[(s, s) for s in SIZES], append_images=ims[:-1])
    print(a.out, a.out.stat().st_size, "バイト")


if __name__ == "__main__":
    main()
