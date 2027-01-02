// つながった領域の番号付け（planet/label.py）
#pragma once
#include "mesh.h"

Gpu::Buf label(const Mesh& m, const Gpu::Buf& v);                    // v が同じ値でつながった領域ごとに、一番小さいマスの番号（int）
void drop_small(const Mesh& m, const Gpu::Buf& v, int cells);        // 値1の領域のうち、cells より小さいものを0にする
