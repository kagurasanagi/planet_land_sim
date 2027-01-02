// できあがった世界を、惑星ファイルの形にまとめる（planet/engine.py の world と、pipeline.py の run_people）
#pragma once
#include "people.h"
#include "writer.h"

// 人類の拡散・農耕・言語・国・都市・地名を計算し、かたまり WRLD（最後の地図）、HIST（国の移り変わり）、STOR（年表）を書く。
// note: 画面に出す、いましていること。tick(y): 国の計算の途中の呼び出し
struct Hooks {
    Say say, note;
    std::function<void(int64_t)> tick;
};
void finish(Writer& out, const Store& tect, const Store& climate, const Store& world, uint32_t seed, const Hooks& on);
