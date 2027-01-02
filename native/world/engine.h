// 惑星を、大地の歴史から人と国まで計算する（planet/engine.py）。計算しながら、結果を1つのファイル（.planet）に書き足していく
//
//   planet.exe --generate 惑星.planet [--set name=アオバ seed=7 …]
//
//   --set 項目=値 …   初期設定（setting.h の項目）
//   --f 256           大地の歴史の格子（256=約30km、128=約60km）
//   --fine 1024       目的の時代の格子（1024=約7.5km）
//   --every 2         何ステップごとに記録するか
//   --no-story        大地の歴史だけで止める
//   --keep フォルダー 章ごとの結果も残す（tect.npz, terrain.npz, climate.npz, world.npz）
//   --from フォルダー 残した結果の、一番後の章の続きから作る
//   --stdin           標準入力から命令を受ける（アプリが使う）。1行目に初期設定の JSON、そのあと pause / resume / quit
#pragma once

int generate(int argc, wchar_t** argv);               // argv: --generate より後。戻り値: 0 なら、できあがったか、やめるように言われた
