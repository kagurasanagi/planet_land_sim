#include "gold.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>

extern std::filesystem::path gold_dir;

static double read(const std::string& t, const char* b, int64_t i) {
    if (t == "f8") return ((const double*)b)[i];
    if (t == "f4") return ((const float*)b)[i];
    if (t == "i8") return (double)((const int64_t*)b)[i];
    if (t == "i4") return ((const int32_t*)b)[i];
    if (t == "i2") return ((const int16_t*)b)[i];
    if (t == "u2") return ((const uint16_t*)b)[i];
    if (t == "u8") return (double)((const uint64_t*)b)[i];
    if (t == "i1" || t == "b1") return ((const int8_t*)b)[i];
    if (t == "u1") return ((const uint8_t*)b)[i];
    throw std::runtime_error("知らない型: " + t);
}

int64_t Array::size() const {
    int64_t n = 1;
    for (int64_t s : shape) n *= s;
    return n;
}
double Array::at(int64_t i) const { return read(type, bytes.data(), i); }

Gold load(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    auto num = [&] {
        int64_t v = 0;
        f.read((char*)&v, 8);
        return v;
    };
    auto text = [&] {
        std::string s(num(), 0);
        f.read(s.data(), s.size());
        return s;
    };
    if (!f || text() != "GOLD1") throw std::runtime_error("見本を読めません: " + p.string());
    Gold g;
    for (int64_t n = num(); n--;) {
        std::string name = text();
        Array a;
        a.type = text();
        a.shape.resize(num());
        for (auto& s : a.shape) s = num();
        a.bytes.resize(num());
        f.read(a.bytes.data(), a.bytes.size());
        g[name] = std::move(a);
    }
    if (!f) throw std::runtime_error("見本が途中で切れています: " + p.string());
    return g;
}

std::vector<std::filesystem::path> files(const std::string& prefix) {
    std::vector<std::filesystem::path> r;
    if (std::filesystem::exists(gold_dir))
        for (auto& e : std::filesystem::directory_iterator(gold_dir))
            if (e.path().filename().string().rfind(prefix, 0) == 0) r.push_back(e.path());
    std::sort(r.begin(), r.end());
    if (r.empty()) throw std::runtime_error(prefix + " の見本がありません。先に tools/golden.py を実行してください");
    return r;
}

void Check::number(const std::string& what, double a, double b, double tol) {
    seen++;
    if (a == b || (std::isnan(a) && std::isnan(b))) return;
    double e = std::abs(a - b) / std::max({std::abs(a), std::abs(b), 1.0});
    if (std::isfinite(e)) worst = std::max(worst, e);
    if (e <= tol) return;
    if (bad++ < 10) printf("    違い %s: %.17g（見本 %.17g）\n", what.c_str(), a, b);
}

void Check::same(const std::string& what, const void* got, int64_t n, const std::string& type, const Array& want) {
    if (n != want.size()) {
        printf("    %s の個数が違う: %lld（見本 %lld）\n", what.c_str(), (long long)n, (long long)want.size());
        bad++;
        return;
    }
    double tol = type == "f8" ? 1e-10 : type == "f4" ? 1e-6 : 0;
    for (int64_t i = 0; i < n; i++) number(what + "[" + std::to_string(i) + "]", read(type, (const char*)got, i), want.at(i), tol);
}
