// 見本（tools/golden.py が Python の計算から保存した、入る前と出た後の値）の読みこみ
#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

struct Array {
    std::string type;                     // numpy の型の名前（f8, i4 など）
    std::vector<int64_t> shape;
    std::vector<char> bytes;
    int64_t size() const;
    double at(int64_t i) const;           // 型によらず double で読む
    template <class T> const T* as() const { return (const T*)bytes.data(); }
    template <class T> std::vector<T> list() const { return {as<T>(), as<T>() + size()}; }
};
using Gold = std::map<std::string, Array>;

Gold load(const std::filesystem::path& p);
std::vector<std::filesystem::path> files(const std::string& prefix);      // 見本のフォルダーの中の、名前がこれで始まるもの

// 答え合わせ。整数は完全一致、小数は誤差 1e-10 以内（32ビットの小数は 1e-6）
struct Check {
    int bad = 0;
    int64_t seen = 0;
    double worst = 0;
    void same(const std::string& what, const void* got, int64_t n, const std::string& type, const Array& want);
    void number(const std::string& what, double got, double want, double tol = 1e-10);
};
