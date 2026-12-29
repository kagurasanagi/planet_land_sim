"""実際の地球の地形で、気候・植生・川のモデルを確かめる。

    uv run python -m planet.earth

地形は NOAA ETOPO を0.5度に間引いたもの（data/earth_topo_05deg.npz）。
"""
from pathlib import Path

import numpy as np

from .mesh import R_KM, get_mesh


# 地球の緯度ごとの年平均気温 ℃（海面の高さに直した、およその値）。南緯85度から10度ごと
ZONAL = np.arange(-85, 90, 10.0), np.array([-30, -20, -5, 3, 10, 16.5, 21.5, 25, 26.5, 26.5, 26.5, 23.5, 17, 9.5, 2, -6, -13.5, -17.0])


def bare_earth(z: np.ndarray, m) -> np.ndarray:
    """南極とグリーンランドの氷を取り除き、地面が浮き上がったあとの、およその高さ（自分で決めた、ならした値）。"""
    la, lo = np.rad2deg(m.lat), np.rad2deg(m.lon)
    ant, east = (la < -62) & (z > 0), (lo > -20) | (lo < -170)
    gr = (la > 60) & (la < 84) & (lo < -20) & (lo > -73 + (la < 70) * 13) & (z > 300)
    return np.where(ant, np.minimum(z, np.where(east, 600, 50)), np.where(gr, np.minimum(z, 300), z)).astype(z.dtype)


def earth_topo(f: int) -> np.ndarray:
    z = np.load(Path(__file__).parent.parent / "data" / "earth_topo_05deg.npz")["z"].astype(np.float32)
    m = get_mesh(f)
    y = (90 - np.rad2deg(m.lat)) * 2
    x = (np.rad2deg(m.lon) + 180) * 2
    s = max(m.dx_km / 111.0 * 2, 1.0)          # マスの大きさに合わせて平均する
    out = np.zeros(m.n, np.float32)
    o = np.linspace(-0.4, 0.4, 5) * s
    for dy in o:
        for dx in o:
            yy = np.clip(np.rint(y + dy), 0, 360).astype(int)
            xx = np.rint(x + dx).astype(int) % 720
            out += z[yy, xx]
    out /= 25
    caspian = (np.abs(np.rad2deg(m.lon) - 51) < 5) & (np.abs(np.rad2deg(m.lat) - 42) < 6) & (out < 0)
    out[caspian] = 5
    return out


# 観測のおよその値: 1月と7月の気温（℃）、年降水量（mm）
CITIES = [("サハラ中央", 15, 24, 5, 33, 20), ("アマゾン", -62, -4, 26, 27, 2300), ("コンゴ", 22, -1, 25, 25, 1700), ("インド中部", 79, 20, 21, 31, 1100),
          ("ゴビ", 100, 42, -12, 22, 100), ("ヤクーツク", 129, 62, -39, 19, 240), ("モスクワ", 37, 55, -7, 19, 690), ("ロンドン", 0, 52, 5, 18, 600),
          ("ニューヨーク", -75, 41, 0, 25, 1150), ("シアトル", -122, 47, 4, 19, 1000), ("関東", 138, 36, 5, 26, 1500), ("豪州中央", 134, -25, 29, 12, 280),
          ("ボルネオ", 114, 1, 26, 26, 3000), ("サヘル", 5, 13, 24, 28, 600)]


def main(picture=Path("out/earth_biome.png")):
    import warp as wp
    from PIL import Image

    from .climate import Climate, ClimateParams
    from .debugview import raster
    from .label import drop_small
    from .refine import Transfer, smooth
    from .render import BIOME_RGB
    from .world import BIOMES, monthly_climate, rivers_and_lakes, vegetation
    C = Climate(ClimateParams())
    z = earth_topo(C.m.f)
    r = C.run(z, z <= 0)
    a, land = C.m.area_np / C.m.area_np.sum(), z > 0
    T, P = r["T"].mean(0), r["P"].mean(0)
    print(f"気温の全球平均 {(T * a).sum():.1f} ℃（観測 14〜15）")
    print(f"降水 全球 {(P * a).sum():.2f}（2.7） 陸 {np.average(P[land], weights=a[land]):.2f}（2.0〜2.2） 海 {np.average(P[~land], weights=a[~land]):.2f}（2.9〜3.1） mm/日")
    for n, lo, la, jan, jul, p in CITIES:
        lo, la = np.deg2rad(lo), np.deg2rad(la)
        c = np.argmax(C.m.pos_np @ [np.cos(la) * np.cos(lo), np.cos(la) * np.sin(lo), np.sin(la)])
        print(f"  {n}: 1月 {r['T'][0, c]:.0f}（{jan}） 7月 {r['T'][6, c]:.0f}（{jul}）℃  降水 {P[c] * 365:.0f}（{p}）mm")
    f = 256
    m, tr = get_mesh(f), Transfer()
    z = earth_topo(f)
    gz = m.array(z)
    base = m.array((z <= 0).astype(np.int32), wp.int32)
    drop_small(m, base, 500)
    # 南極とグリーンランドの標高は氷の表面なので、氷床は計算しない
    b, bio, ro = (x.numpy() for x in vegetation(m, tr, monthly_climate(tr, gz, f), gz, smooth(m, gz, 4), base, m.zeros()))
    area = m.area_np * R_KM ** 2
    dry = base.numpy() == 0
    print("植生の面積（百万km2）: " + "、".join(f"{BIOMES[i]} {area[b == i].sum() / 1e6:.1f}" for i in range(1, 18)))
    print(f"植物の生産量 {(bio[7] * area)[dry].sum() / 1e9 * 10:.0f} 億t/年（約1200）、流出 {(ro * area)[dry].sum() / 1e6 / 1e4:.1f} 万km3/年（約4）")
    h = rivers_and_lakes(m, z, base.numpy(), ro, bio[8], bio[1])
    print(f"最大の川の流量 {h['q'].max() / 1e4:.0f} 万m3/秒（アマゾン川 約21）")
    picture.parent.mkdir(exist_ok=True)
    Image.fromarray(BIOME_RGB[raster(f, 1600).nearest(b)]).save(picture)
    print("植生の図:", picture)


if __name__ == "__main__":
    main()
