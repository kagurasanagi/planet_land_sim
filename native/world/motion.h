// 記録したコマの間に、それぞれのプレートがどれだけ回ったか。アプリはこれを使い、コマの間もなめらかに動かす（planet/engine.py の Motion）
#pragma once
#include "tectonics.h"

std::array<double, 4> quat(const Mat3& R);           // 回転行列 → 四元数 (x, y, z, w)

class Motion {
public:
    explicit Motion(Tectonics& T);                   // T の moved に入る。T より先に消さない
    Motion(const Motion&) = delete;
    void step();                                     // T.step() のたびに呼ぶ
    struct Turn { std::vector<float> rot_new, rot_old, rot_sum; };           // 番号ごとの四元数（NP×4）: 前のコマからの回転、前のコマの番号ごとの回転、はじめからの回転の合計
    Turn take();                                     // コマを記録するときに呼ぶ。次のコマまでの回転を数え直す

private:
    using Turns = std::vector<Mat3>;
    Tectonics& T_;
    Turns R_, new_, old_, sum_;                      // この1ステップの回転、いまの番号ごと、前のコマの番号ごと、はじめからの合計（細かい模様をプレートに固定するため）
    std::vector<int> cur_;                           // 前のコマの番号が、いまはどの番号か
    std::vector<int32_t> plate_;
    void mark();
};
