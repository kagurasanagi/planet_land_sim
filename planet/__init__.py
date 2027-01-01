"""仮想惑星の地図生成シミュレーション。"""
import os
from pathlib import Path

import warp as wp

# 逆伝播は使わないので無効にし、カーネルのコンパイル時間を減らす
wp.config.enable_backward = False
wp.config.quiet = True


def _plain_paths():
    """GPU 用のプログラムを作る部品（NVRTC）は、日本語の入ったパスを読み書きできない。英数字だけのパスに替える。"""
    from warp._src import build
    if not build.warp_home.isascii():                                    # アプリを日本語のフォルダーに置いたとき。計算は、アプリのフォルダーを起点に動いている
        try:
            p = os.path.relpath(build.warp_home)
        except ValueError:                                               # 別のドライブ
            p = build.warp_home
        if p.isascii():
            build.warp_home = p
    if "WARP_CACHE_PATH" not in os.environ and not (os.environ.get("LOCALAPPDATA") or "").isascii():      # Windows の利用者名が日本語のとき
        p = Path(os.environ.get("PROGRAMDATA") or "C:/ProgramData") / "planet_land_sim/warp"
        p.mkdir(parents=True, exist_ok=True)
        wp.config.kernel_cache_dir = str(p)


_plain_paths()
