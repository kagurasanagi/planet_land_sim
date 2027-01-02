// numpy.interp と、scipy の CubicSpline（両端の傾きを 0 にするもの）
#pragma once
#include <algorithm>
#include <vector>

namespace curve {
// 折れ線。外側は、端の値のまま
inline double interp(double x, const std::vector<double>& xp, const std::vector<double>& fp) {
    const size_t j = std::upper_bound(xp.begin(), xp.end(), x) - xp.begin();
    if (j == 0) return fp.front();
    if (j == xp.size()) return fp.back();
    return (fp[j] - fp[j - 1]) / (xp[j] - xp[j - 1]) * (x - xp[j - 1]) + fp[j - 1];
}

class Spline {                                     // 3次のスプライン。節での傾き s を、2階微分がつながるように決める
public:
    Spline(std::vector<double> x, std::vector<double> y) : x_(std::move(x)), y_(std::move(y)), s_(x_.size()) {
        const size_t n = x_.size();
        std::vector<double> c(n), d(n);            // 三重対角の式を、前から消していく。両端は s = 0
        for (size_t i = 1; i + 1 < n; i++) {
            const double a = x_[i] - x_[i - 1], b = x_[i + 1] - x_[i], p = (y_[i] - y_[i - 1]) / a, q = (y_[i + 1] - y_[i]) / b;
            const double w = 2 * (a + b) - b * c[i - 1];
            c[i] = a / w, d[i] = (3 * (b * p + a * q) - b * d[i - 1]) / w;
        }
        for (size_t i = n - 1; i-- > 1;) s_[i] = d[i] - c[i] * s_[i + 1];
    }
    double operator()(double x) const {
        const size_t i = std::clamp<size_t>(std::upper_bound(x_.begin(), x_.end(), x) - x_.begin(), 1, x_.size() - 1) - 1;
        const double h = x_[i + 1] - x_[i], k = (y_[i + 1] - y_[i]) / h, t = (s_[i] + s_[i + 1] - 2 * k) / h, v = x - x_[i];
        return y_[i] + v * s_[i] + v * v * ((k - s_[i]) / h - t) + v * v * v * (t / h);
    }

private:
    std::vector<double> x_, y_, s_;
};
}  // namespace curve
