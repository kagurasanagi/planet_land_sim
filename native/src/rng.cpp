#include "rng.h"

#include <algorithm>
#include <cmath>
#include <numeric>

extern "C" {
#include "numpy/random/distributions.h"
#include "pcg64.h"
}

struct Rng::Own {
    bitgen g{};
    pcg64_state s{};
    pcg64_random_t p{};
    binomial_t b{};
};

namespace {
uint64_t next64(void* s) { return pcg64_next64((pcg64_state*)s); }
uint32_t next32(void* s) { return pcg64_next32((pcg64_state*)s); }
double nextd(void* s) { return (next64(s) >> 11) * (1.0 / 9007199254740992.0); }

// SeedSequence: 種の列を混ぜて、64ビットの数を4つ作る
void seed_words(const uint64_t* v, size_t n, uint64_t out[4]) {
    std::vector<uint32_t> e;
    for (size_t i = 0; i < n; i++) {
        e.push_back((uint32_t)v[i]);
        if (v[i] >> 32) e.push_back((uint32_t)(v[i] >> 32));
    }
    uint32_t h = 0x43b0d7e5u, pool[4];
    auto hash = [&h](uint32_t x) { x ^= h; h *= 0x931e8875u; x *= h; return x ^ (x >> 16); };
    auto mix = [](uint32_t x, uint32_t y) { uint32_t r = 0xca01f9ddu * x - 0x4973f715u * y; return r ^ (r >> 16); };
    for (int i = 0; i < 4; i++) pool[i] = hash(i < (int)e.size() ? e[i] : 0);
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++)
            if (i != j) pool[j] = mix(pool[j], hash(pool[i]));
    for (size_t i = 4; i < e.size(); i++)
        for (int j = 0; j < 4; j++) pool[j] = mix(pool[j], hash(e[i]));
    uint32_t w[8], k = 0x8b51f9ddu;
    for (int i = 0; i < 8; i++) {
        uint32_t x = pool[i % 4] ^ k;
        k *= 0x58f38dedu;
        x *= k;
        w[i] = x ^ (x >> 16);
    }
    for (int i = 0; i < 4; i++) out[i] = w[2 * i] | (uint64_t)w[2 * i + 1] << 32;
}

std::vector<double> cdf_of(const std::vector<double>& p) {
    std::vector<double> c(p.size());
    std::partial_sum(p.begin(), p.end(), c.begin());
    double t = c.back();
    for (double& x : c) x /= t;
    return c;
}
int64_t find(const std::vector<double>& c, double u) { return std::upper_bound(c.begin(), c.end(), u) - c.begin(); }

void shuffle(bitgen* g, int64_t* d, int64_t n, int64_t first) {
    for (int64_t i = n - 1; i >= first; i--) std::swap(d[random_bounded_uint64(g, 0, i, 0, 0)], d[i]);
}
}  // namespace

Rng::Rng(const std::vector<uint64_t>& v) : own_(new Own), g_(&own_->g) {
    uint64_t w[4];
    seed_words(v.data(), v.size(), w);
    own_->s.pcg_state = &own_->p;
    *g_ = {&own_->s, next64, next32, nextd, next64};
    pcg64_set_seed(&own_->s, w, w + 2);
}
Rng::Rng(std::initializer_list<uint64_t> v) : Rng(std::vector<uint64_t>(v)) {}
Rng::Rng(bitgen* g) : g_(g) {}
Rng::Rng(Rng&&) noexcept = default;
Rng& Rng::operator=(Rng&&) noexcept = default;
Rng::~Rng() = default;

double Rng::random() { return g_->next_double(g_->state); }
int64_t Rng::integers(int64_t lo, int64_t hi) { return lo + (int64_t)random_bounded_uint64(g_, 0, (uint64_t)(hi - 1 - lo), 0, 0); }
double Rng::normal(double m, double s) { return random_normal(g_, m, s); }
double Rng::uniform(double lo, double hi) { return random_uniform(g_, lo, hi - lo); }
double Rng::exponential(double s) { return random_exponential(g_, s); }
double Rng::gamma(double k, double s) { return random_gamma(g_, k, s); }
double Rng::lognormal(double m, double s) { return random_lognormal(g_, m, s); }
double Rng::gumbel(double m, double s) { return random_gumbel(g_, m, s); }
int64_t Rng::poisson(double lam) { return random_poisson(g_, lam); }
int64_t Rng::geometric(double p) { return random_geometric(g_, p); }
int64_t Rng::binomial(int64_t n, double p) {
    binomial_t b{};                                                // 前に求めた係数の控え。答えは変わらない
    return random_binomial(g_, p, n, &b);
}

int64_t Rng::choice(const std::vector<double>& p) { return find(cdf_of(p), random()); }
std::vector<int64_t> Rng::choice(const std::vector<double>& p, int64_t k) {
    auto c = cdf_of(p);
    std::vector<int64_t> r(k);
    for (auto& x : r) x = find(c, random());
    return r;
}

std::vector<int64_t> Rng::pick(int64_t n, int64_t k) {
    if (n > 10000 && k > n / 50) {
        std::vector<int64_t> a(n);
        std::iota(a.begin(), a.end(), 0);
        shuffle(g_, a.data(), n, std::max<int64_t>(n - k, 1));
        return {a.end() - k, a.end()};
    }
    std::vector<int64_t> r;                                        // Floyd の方法。numpy はハッシュ表で調べるが、答えは同じ
    std::vector<bool> has(n);
    for (int64_t j = n - k; j < n; j++) {
        int64_t v = (int64_t)random_bounded_uint64(g_, 0, j, 0, 0);
        if (has[v]) v = j;
        has[v] = true;
        r.push_back(v);
    }
    shuffle(g_, r.data(), k, 1);
    return r;
}

std::vector<int64_t> Rng::pick(std::vector<double> p, int64_t k) {
    std::vector<int64_t> r;
    std::vector<double> u;
    while ((int64_t)r.size() < k) {
        u.resize(k - r.size());
        for (double& x : u) x = random();
        for (int64_t i : r) p[i] = 0;
        auto c = cdf_of(p);
        size_t old = r.size();
        for (double x : u) {
            int64_t i = find(c, x);
            if (std::find(r.begin() + old, r.end(), i) == r.end()) r.push_back(i);
        }
    }
    return r;
}

std::vector<int64_t> Rng::permutation(int64_t n) {
    std::vector<int64_t> a(n);
    std::iota(a.begin(), a.end(), 0);
    for (int64_t i = n - 1; i >= 1; i--) std::swap(a[random_interval(g_, i)], a[i]);
    return a;
}

std::vector<double> Rng::dirichlet(const std::vector<double>& a) {
    std::vector<double> r(a.size());
    double t = 0;
    for (size_t i = 0; i < a.size(); i++) t += r[i] = random_standard_gamma(g_, a[i]);      // すべての a が 0.1 より小さいときの別の方法は、使わないので入れていない
    t = 1 / t;
    for (double& x : r) x *= t;
    return r;
}

void Rng::save(uint64_t s[6]) const {
    auto* p = (pcg64_state*)g_->state;
    s[0] = p->pcg_state->state.high, s[1] = p->pcg_state->state.low, s[2] = p->pcg_state->inc.high, s[3] = p->pcg_state->inc.low;
    s[4] = p->has_uint32, s[5] = p->uinteger;
}
void Rng::load(const uint64_t s[6]) {
    auto* p = (pcg64_state*)g_->state;
    p->pcg_state->state.high = s[0], p->pcg_state->state.low = s[1], p->pcg_state->inc.high = s[2], p->pcg_state->inc.low = s[3];
    p->has_uint32 = (int)s[4], p->uinteger = (uint32_t)s[5];
}
