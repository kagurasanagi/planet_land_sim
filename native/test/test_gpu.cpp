// GPU の計算: Warp の計算の、入る前と出た後の配列と比べる
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

#include "gold.h"
#include "gpu.h"

static std::vector<std::string> words(const Array& a) {                // 改行で区切った文字
    std::vector<std::string> r{""};
    for (char c : a.bytes)
        if (c == '\n') r.emplace_back(); else r.back() += c;
    return r;
}

// 小数は計算の順番や丸めの違いで最後の数桁が変わるので、違いの大きさを集めて表示し、大きく違うものの割合で合否を決める
void test_gpu(Check& c) {
    Gpu gpu;
    printf("    %s\n", gpu.name().c_str());
    for (auto& f : files("gpu_")) {
        Store g = load_store(f);
        std::string kernel = words(g["kernel"])[0];
        std::vector<Gpu::Buf> bufs;
        auto names = words(g["names"]);
        for (auto& n : names) bufs.push_back(gpu.buffer(g["in/" + n].bytes.size(), g["in/" + n].bytes.data()));
        std::vector<Gpu::Num> nums;
        const bool kinds = g.count("ints");                            // 数の型。なければ、全部が小数
        for (int64_t i = 0; i < g["nums"].size(); i++) nums.push_back(kinds && g["ints"].at(i) ? Gpu::Num((int32_t)g["nums"].at(i)) : Gpu::Num(g["nums"].at(i)));
        uint32_t n = (uint32_t)g["n"].at(0);
        gpu.run(kernel, n, bufs, nums);
        gpu.wait();
        std::string line;
        for (size_t i = 0; i < names.size(); i++) {
            const Array& w = g["out/" + names[i]];
            std::vector<char> got(w.bytes.size());
            gpu.read(bufs[i], got.data());
            if (names[i] == "bucket") {                                // 1マスの中の並び順は毎回変わるので、並べ直して比べる
                auto* a = (int32_t*)got.data();
                auto b = w.list<int32_t>();
                auto& cnt = g["out/cnt"];
                for (int64_t k = 0; k < cnt.size(); k++) {
                    int64_t m = std::min<int64_t>((int64_t)cnt.at(k), 6);
                    if (cnt.at(k) > 6) m = 0;                          // あふれたマスは、どれが残るかも変わる
                    std::sort(a + k * 6, a + k * 6 + m), std::sort(b.begin() + k * 6, b.begin() + k * 6 + m);
                    for (int64_t j = 0; j < m; j++) c.number(kernel + " bucket", a[k * 6 + j], b[k * 6 + j], 0);
                }
                continue;
            }
            Array h{w.type, w.shape, std::move(got)};
            if (names[i] == "p_cell") {                                // 2つのマスの境目の粒子は、丸めでどちらにもなる。番号の代わりに、選んだマスの近さを比べる
                const Array &x = g["out/p_pos"], &pos = g["in/pos"];
                int64_t differ = 0;
                double worst = 0;
                for (int64_t k = 0; k < w.size(); k++) {
                    int64_t a = (int64_t)h.at(k), b = (int64_t)w.at(k);
                    if (a == b) continue;
                    double d = 0;
                    for (int j = 0; j < 3; j++) d += x.at(k * 3 + j) * (pos.at(a * 3 + j) - pos.at(b * 3 + j));
                    differ++, worst = std::max(worst, std::abs(d));
                }
                c.seen += w.size();
                c.number(kernel + " 選んだマスの近さの差", worst, 0, 5e-7);      // 32ビット小数の内積の、丸めの数回分
                if (!differ) continue;
                char s[200];
                snprintf(s, sizeof s, " p_cell: %lld/%lld 個が隣のマス、近さの差は最大 %.1e。", (long long)differ, (long long)w.size(), worst);
                line += s;
                continue;
            }
            bool real = w.type == "f4" || w.type == "i8";             // i8 は、小数を 2^24 倍などして足しこんだもの
            int64_t differ = 0, far = 0;
            double worst = 0;
            const double unit = g.count("unit/" + names[i]) ? g["unit/" + names[i]].at(0) : w.type == "i8" ? 16777216.0 : 1;      // unit: 値の大きさの目もり（引き算で桁が落ちるもの）
            const double tol = g.count("tol") ? g["tol"].at(0) : 2e-6;                                                            // tol: 桁落ちする計算では、見本を作る側で広げる
            for (int64_t k = 0; k < w.size(); k++) {
                double a = h.at(k), b = w.at(k);
                if (a == b) continue;
                differ++;
                double e = std::abs(a - b) / unit / std::max(1.0, std::abs(b) / unit);
                worst = std::max(worst, e);
                far += real ? e > tol : 1;
            }
            c.seen += w.size();
            if (far) c.bad++, line += " [違い]";
            if (differ) {
                char s[200];
                snprintf(s, sizeof s, " %s: %lld/%lld 個が違い、最大 %.1e。", names[i].c_str(), (long long)differ, (long long)w.size(), worst);
                line += s;
            }
        }
        double ms = 1e9;                                               // 速さ。同じ計算を30回ずつ、何度か測って一番速いもの（GPU の動作の速さが上がるまで時間がかかるため）
        for (int turn = 0; turn < 8; turn++) {
            auto t = std::chrono::steady_clock::now();
            for (int k = 0; k < 30; k++) gpu.run(kernel, n, bufs, nums);
            gpu.wait();
            ms = std::min(ms, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count() / 30);
        }
        printf("    %-24s %8u個 %.3f ミリ秒（Warp %.3f）%s\n", f.stem().string().c_str(), n, ms, g["ms"].at(0), line.c_str());
    }
}
