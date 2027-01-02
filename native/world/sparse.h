// 格子の上の連立一次方程式（scipy の spsolve の代わり）
#pragma once
#include "mesh.h"

// in のマス c ごとの式 diag[c] x[c] + Σ a[c*6+k] x[となり k] = rhs[c] を、そのまま解く（in でない所の x は 0）。
// 枢軸の選び直しをしないので、対角の成分が大きい式（拡散が主なもの）に使う
std::vector<double> solve_cells(const Mesh& m, const std::vector<uint8_t>& in, const std::vector<double>& a, const std::vector<double>& diag, const std::vector<double>& rhs);
