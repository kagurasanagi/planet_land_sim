"""仮想惑星の地図生成シミュレーション。"""
import warp as wp

# 逆伝播は使わないので無効にし、カーネルのコンパイル時間を減らす
wp.config.enable_backward = False
wp.config.quiet = True
