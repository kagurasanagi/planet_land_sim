"""コマンド: uv run python -m planet <段階> --out out/s1

段階は tect（地殻変動）→ terrain（細かい地形）→ world（気候・氷床・植生・川）→ people（言語・国）→ map（地図）。
all で全部を順に行う。
"""
import argparse
from pathlib import Path


def main():
    a = argparse.ArgumentParser(prog="planet", description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("stage", choices=["tect", "terrain", "world", "people", "map", "all"])
    a.add_argument("--out", type=Path, default=Path("out/s1"))
    a.add_argument("--seed", type=int, default=1, help="種。変えると別の惑星になる")
    a.add_argument("--f", type=int, default=256, help="地殻変動の格子の細かさ（256で約30km）")
    a.add_argument("--fine", type=int, default=1024, help="細かい地形の格子（1024で約7.5km）")
    a.add_argument("--total", type=float, default=1000, help="地殻変動の期間（百万年）")
    a.add_argument("--land", type=float, default=0.31, help="目的の時代の陸の割合の目安")
    p = a.parse_args()
    from . import pipeline as pl
    todo = ["tect", "terrain", "world", "people", "map"] if p.stage == "all" else [p.stage]
    for s in todo:
        if s == "tect":
            pl.run_tectonics(p.out, p.f, p.seed, p.total)
        elif s == "terrain":
            pl.run_terrain(p.out, p.seed, p.fine, p.land)
        elif s == "world":
            pl.run_world(p.out)
        elif s == "people":
            pl.run_people(p.out, p.seed)
        else:
            pl.run_map(p.out)


if __name__ == "__main__":
    main()
