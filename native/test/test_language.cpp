// 言語の音と単語の性質（tests/test_language.py）
#include "gold.h"
#include "language.h"
#include "tongues.h"

using language::Lang;

static Test sound("language", [](Check& c) {
    auto want = [&](bool ok, const std::string& what) {
        c.seen++;
        if (!ok) printf("    %s\n", what.c_str()), c.bad++;
    };
    static const char* const KANA[][2] = {
        {"karuma", "カルマ"}, {"shinto", "シント"}, {"tsuba", "ツバ"}, {"nyoka", "ニョカ"}, {"fumi", "フミ"}, {"vena", "ヴェナ"}, {"tompe", "トンペ"}, {"chai", "チャイ"}, {"baan", "バーン"}, {"wiyu", "ウィユ"},
        {"thal", "サル"}, {"kyong", "キョン"}, {"ryo", "リョ"}, {"shu", "シュ"}, {"byul", "ビュル"}, {"gwok", "グウォク"}};
    for (auto& [a, b] : KANA) want(language::kana(a) == b, std::string(a) + " → " + language::kana(a));
    Rng g{0};
    for (int i = 0; i < 20; i++) {                                // どの単語も、カタカナだけになる（ローマ字が残らない）
        const Lang x = Lang::proto(g, 5000).modern(g);
        for (auto& [concept_, w] : x.words.items) {
            const std::string k = language::kana(w);
            bool ok = !k.empty();
            for (size_t j = 0; j < k.size(); j += 3) {
                const std::string q = k.substr(j, 3);
                ok &= q >= "ァ" && q <= "ヴ" || q == "ー";
            }
            want(ok, concept_ + " " + w + " → " + k);
        }
    }
    {                                                             // 娘の言語の単語は、同じ規則を祖語に当てはめたもの（入れ替わった単語をのぞく）
        Rng r{4};
        const Lang p = Lang::proto(r, 3000), d = p.daughter(r, 2000);
        int same = 0;
        for (auto [k, w] : p.words.items) {
            for (int q : d.rules) w = language::change(q, w);
            same += w == *d.words.find(k);
        }
        want(same > 0.7 * p.words.size(), "規則どおりに変わった単語が少ない: " + std::to_string(same));      // 1000年で入れ替わるのは14%
    }
    {                                                             // 分かれて間もない言語ほど、同じ単語が多い
        Rng r{1};
        const Lang p = Lang::proto(r, 6000), near = p.daughter(r, 1500), far = p.daughter(r, 1500), a = near.daughter(r, 500), b = near.daughter(r, 500);
        auto share = [](const Lang& x, const Lang& y) {
            int n = 0;
            for (auto& [k, w] : x.words.items) n += w == *y.words.find(k);
            return n;
        };
        want(share(a, b) > share(a, far), "近い言語のほうが、同じ単語が少ない");
    }
});

// 費用の合計が一番小さい組を、全部の並べ方と比べる（見本がいらない確かめ）
static Test least("match.least", [](Check& c) {
    Rng g{11};
    for (int t = 0; t < 200; t++) {
        const int64_t n = 1 + g.integers(5), m = n + g.integers(3);
        std::vector<double> cost(n * m);
        for (double& x : cost) x = g.random();
        auto total = [&](auto& pairs) {
            double s = 0;
            for (auto& [i, j] : pairs) s += cost[i * m + j];
            return s;
        };
        double best = INFINITY;
        std::vector<int64_t> p(m);
        for (int64_t i = 0; i < m; i++) p[i] = i;
        do {
            double s = 0;
            for (int64_t i = 0; i < n; i++) s += cost[i * m + p[i]];
            best = std::min(best, s);
        } while (std::next_permutation(p.begin(), p.end()));
        const auto got = tongues::match(cost, n, m);
        c.number("組の数", got.size(), n, 0), c.number("費用の合計", total(got), best, 1e-12);
    }
});
