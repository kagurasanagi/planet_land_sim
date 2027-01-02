// numpy の default_rng と同じ乱数。同じ種なら、同じ順に呼べば、同じ数が出る
#pragma once
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <vector>

extern "C" {
struct bitgen;
}

class Rng {
public:
    Rng(std::initializer_list<uint64_t> seed);                    // default_rng([a, b, ...])。数が1つなら default_rng(a) と同じ
    explicit Rng(const std::vector<uint64_t>& seed);
    explicit Rng(bitgen* g);                                       // Python の Generator が持つ状態を、そのまま使う
    Rng(Rng&&) noexcept;
    Rng& operator=(Rng&&) noexcept;
    ~Rng();

    // 1つずつ引く。配列で引く numpy の呼び方（size=n）も、同じ順に n 回引くのと同じ
    double random();
    int64_t integers(int64_t lo, int64_t hi);                      // lo 以上 hi 未満
    int64_t integers(int64_t n) { return integers(0, n); }
    double normal(double mean = 0, double sd = 1);
    double uniform(double lo, double hi);
    double exponential(double scale = 1);
    double gamma(double shape, double scale = 1);
    double lognormal(double mean, double sd);
    double gumbel(double loc, double scale);
    int64_t poisson(double lam);
    int64_t geometric(double p);
    int64_t binomial(int64_t n, double p);

    int64_t choice(const std::vector<double>& p);                  // choice(n, p=p)
    std::vector<int64_t> choice(const std::vector<double>& p, int64_t k);           // choice(n, k, p=p)
    std::vector<int64_t> pick(int64_t n, int64_t k);               // choice(n, k, replace=False)
    std::vector<int64_t> pick(std::vector<double> p, int64_t k);   // choice(n, k, replace=False, p=p)
    std::vector<int64_t> permutation(int64_t n);
    std::vector<double> dirichlet(const std::vector<double>& alpha);

    void save(uint64_t s[6]) const;                                // 状態: state の上下、inc の上下、残りの32ビットの有無と値
    void load(const uint64_t s[6]);

private:
    struct Own;
    std::unique_ptr<Own> own_;
    bitgen* g_;
};
