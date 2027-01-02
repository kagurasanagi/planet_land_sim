#include "motion.h"

#include <numeric>

std::array<double, 4> quat(const Mat3& R) {
    auto& a = R.a;
    std::array<double, 4> q{a[2][1] - a[1][2], a[0][2] - a[2][0], a[1][0] - a[0][1], 1 + (a[0][0] + a[1][1] + a[2][2])};
    if (q[3] < 1e-6) {                               // ちょうど半回転
        const int i = a[1][1] > a[0][0] ? (a[2][2] > a[1][1] ? 2 : 1) : (a[2][2] > a[0][0] ? 2 : 0);
        for (int k = 0; k < 3; k++) q[k] = a[k][i] + (k == i);
        q[3] = 0;
    }
    const double n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (double& v : q) v /= n;
    return q;
}

Motion::Motion(Tectonics& T) : T_(T), R_(NP, Mat3::eye()), sum_(NP, Mat3::eye()), plate_(T.plate.get()) {
    mark();
    T.moved = [this](const Mat3& S, double dt) {
        for (int i = 0; i < NP; i++) R_[i] = S * rotation(T_.w[i] * dt);
    };
}

void Motion::mark() {
    new_.assign(NP, Mat3::eye()), old_ = new_, cur_.resize(NP);
    std::iota(cur_.begin(), cur_.end(), 0);
}

void Motion::step() {
    const auto& p = T_.plate.get();
    std::vector<int64_t> tab(NP * NP);               // 前の番号 × いまの番号の、マスの数
    for (size_t c = 0; c < p.size(); c++) tab[plate_[c] * NP + p[c]]++;
    for (int i = 0; i < NP; i++) tab[i * NP + i] *= 4;                       // 同じ番号が残っていれば、それを同じプレートとみなす
    auto most = [&](int i, int step, int side) {                            // 一番多い相手。なければ自分
        int k = 0;
        for (int j = 1; j < NP; j++)
            if (tab[i * side + j * step] > tab[i * side + k * step]) k = j;
        return tab[i * side + k * step] > 0 ? k : i;
    };
    Turns a(NP), b(NP);
    for (int i = 0; i < NP; i++) {
        const int from = most(i, NP, 1);
        a[i] = R_[from] * new_[from], b[i] = R_[from] * sum_[from];
    }
    new_ = std::move(a), sum_ = std::move(b);
    for (int i = 0; i < NP; i++) old_[i] = R_[cur_[i]] * old_[i], cur_[i] = most(cur_[i], 1, NP);
    plate_ = p;
}

Motion::Turn Motion::take() {
    auto flat = [](const Turns& v) {
        std::vector<float> r;
        for (auto& R : v)
            for (double q : quat(R)) r.push_back((float)q);
        return r;
    };
    Turn t{flat(new_), flat(old_), flat(sum_)};
    mark();
    return t;
}
