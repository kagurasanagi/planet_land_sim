// 国の移り変わりを、地図で見られる形に整える（planet/realms.py の history。計算の結果そのものは変えない）
//
//   - 1年ごとの持ち主を並べる
//   - 5年続かなかった持ち主の変化は、争いのうちとみなして動かさない。もとの国が滅びていれば、すぐ動かす。軍を出したことのある国が関わる変化も、すぐ動かす
//   - 小さな国（都市国家）は、最後の状態になるまで領土を出さない
//   - 国ごとに一つの色を決め、続いているあいだ変えない。一度でも境を接した国どうしは、なるべく違う色にする
#pragma once
#include "mesh.h"
#include "state.h"

struct Territory {
    std::vector<uint32_t> at;                      // 年ごとの、変化の始まり
    std::vector<uint16_t> cell, own;               // 変わったマスと、新しい持ち主（0 = なし）
    std::vector<uint8_t> mon, rgb;                 // 変わった月、国ごとの色（3つずつ。0番は国なし）
    std::vector<uint16_t> states, cities, top;     // 年ごとの、国の数、都市国家の数、一番大きい国の面積（万km2）
    Ints order;                                    // 国の番号の並び。keep が 1〜、uids の残りがその次
};
// keep: 最後まで残った国。host: マス → 領土を決めるマス（-1 = なし）。uids: 番号を付ける国の一覧（小さい順）
Territory territory(const State& st, const Mesh& m, const Ints& keep, const Ints& host, const Ints& uids);
