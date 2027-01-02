// 湖の水の釣り合い（planet/lakes.py）
#pragma once
#include "mesh.h"

struct Balance {
    struct End { int32_t pit; double water; std::vector<int32_t> cells; };       // 川の終わる盆地: 底のマス、流れ込む水 m3/s、湖になりうるマス（低い順）
    std::vector<End> ends;
    std::vector<int32_t> full;                                                   // あふれる湖のマス
};
// z: 標高、sea: 海なら1、rec: 一番急に下るとなり（くぼ地の底では自分）、src: 湧く水 m3/s、need: 湖になると蒸発で失う水 m3/s。
// min_depth より浅いくぼ地と、min_cells より小さいくぼ地は、蒸発を無視して素通りさせる
Balance balance(const Mesh& m, const std::vector<float>& z, const std::vector<uint8_t>& sea, const std::vector<int32_t>& rec, const std::vector<double>& src, const std::vector<double>& need, double min_depth = 3, int min_cells = 4);
