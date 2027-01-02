#include "sparse.h"

// 行列を L D U に分けて解く。0 でない場所は、行と列を入れかえても同じ（となりどうし）なので、
// L と U の転置を、同じ並びの2つの表で持つ。1行ずつ求める手順は Davis (2005) の LDL と同じ
namespace {
// 消す順番。位置で半分ずつに分け、境目のマスを後に回す（入れ子の分割）。あとから 0 でなくなる場所が少なくてすむ
struct Order {
    const Mesh& m;
    std::vector<int32_t> out, side;
    int32_t turn = 0;
    explicit Order(const Mesh& m) : m(m), side(m.n) {}
    void split(int32_t* v, int64_t n) {
        if (n <= 24) return (void)out.insert(out.end(), v, v + n);
        int axis = 0;
        double wide = -1;
        for (int k = 0; k < 3; k++) {
            auto [lo, hi] = std::minmax_element(v, v + n, [&](int32_t a, int32_t b) { return m.pos[a * 3ll + k] < m.pos[b * 3ll + k]; });
            const double w = m.pos[*hi * 3ll + k] - m.pos[*lo * 3ll + k];
            if (w > wide) wide = w, axis = k;
        }
        std::nth_element(v, v + n / 2, v + n, [&](int32_t a, int32_t b) { return std::pair(m.pos[a * 3ll + axis], a) < std::pair(m.pos[b * 3ll + axis], b); });
        turn++;
        for (int64_t i = 0; i < n / 2; i++) side[v[i]] = turn;
        int32_t* cut = std::partition(v + n / 2, v + n, [&](int32_t c) {
            for (int k = 0; k < 6; k++)
                if (int32_t q = m.nb[c * 6ll + k]; q >= 0 && side[q] == turn) return false;
            return true;
        });
        split(v, n / 2), split(v + n / 2, cut - v - n / 2);
        out.insert(out.end(), cut, v + n);
    }
};
}  // namespace

std::vector<double> solve_cells(const Mesh& m, const std::vector<uint8_t>& in, const std::vector<double>& a, const std::vector<double>& diag, const std::vector<double>& rhs) {
    Order o(m);
    std::vector<int32_t> id(m.n, -1);
    {
        std::vector<int32_t> all;
        for (int64_t c = 0; c < m.n; c++)
            if (in[c]) all.push_back((int32_t)c);
        o.split(all.data(), all.size());
    }
    const int32_t n = (int32_t)o.out.size();
    for (int32_t k = 0; k < n; k++) id[o.out[k]] = k;
    auto before = [&](int32_t k, auto f) {                       // k より先に消すとなり: f(番号, 上の三角の成分, 下の三角の成分)
        const int64_t c = o.out[k];
        for (int j = 0; j < 6; j++) {
            const int32_t q = m.nb[c * 6 + j];
            if (q < 0 || id[q] < 0 || id[q] >= k) continue;
            const int32_t* back = &m.nb[q * 6ll];
            f(id[q], a[q * 6ll + (std::find(back, back + 6, (int32_t)c) - back)], a[c * 6 + j]);
        }
    };
    std::vector<int32_t> up(n, -1), seen(n, -1);                 // 消していく木の親と、列ごとの個数
    std::vector<int64_t> from(n + 1ll), end(n);
    for (int32_t k = 0; k < n; k++) {
        seen[k] = k;
        before(k, [&](int32_t i, double, double) {
            for (; seen[i] != k; i = up[i]) {
                if (up[i] < 0) up[i] = k;
                from[i + 1ll]++, seen[i] = k;
            }
        });
    }
    for (int32_t k = 0; k < n; k++) from[k + 1ll] += from[k], end[k] = from[k];
    std::vector<int32_t> row(from[n]), path(n), list(n);
    std::vector<double> L(from[n]), U(from[n]), D(n), Y(n), Z(n), x(n);
    std::fill(seen.begin(), seen.end(), -1);
    for (int32_t k = 0; k < n; k++) {
        int32_t top = n;
        seen[k] = k;
        before(k, [&](int32_t i, double upper, double lower) {
            Y[i] = upper, Z[i] = lower;
            int32_t len = 0;
            for (; seen[i] != k; i = up[i]) path[len++] = i, seen[i] = k;
            while (len) list[--top] = path[--len];
        });
        double d = diag[o.out[k]];
        for (; top < n; top++) {
            const int32_t i = list[top];
            const double y = Y[i], z = Z[i], l = z / D[i];
            Y[i] = Z[i] = 0;
            for (int64_t e = from[i]; e < end[i]; e++) Y[row[e]] -= L[e] * y, Z[row[e]] -= U[e] * z;
            d -= l * y;
            row[end[i]] = k, L[end[i]] = l, U[end[i]++] = y / D[i];
        }
        D[k] = d;
    }
    for (int32_t k = 0; k < n; k++) x[k] = rhs[o.out[k]];
    for (int32_t k = 0; k < n; k++)
        for (int64_t e = from[k]; e < end[k]; e++) x[row[e]] -= L[e] * x[k];
    for (int32_t k = n; k-- > 0;) {
        x[k] /= D[k];
        for (int64_t e = from[k]; e < end[k]; e++) x[k] -= U[e] * x[row[e]];
    }
    std::vector<double> r(m.n);
    for (int32_t k = 0; k < n; k++) r[o.out[k]] = x[k];
    return r;
}
