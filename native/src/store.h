// 名前のついた配列の集まり。途中の状態や見本を、ファイルに保存して読む。書き方は tools/golden.py の save と同じ
#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

struct Array {
    std::string type;                     // numpy の型の名前（f8, i4, b1 など）
    std::vector<int64_t> shape;
    std::vector<char> bytes;
    int64_t size() const;
    double at(int64_t i) const;           // 型によらず double で読む
    template <class T> const T* as() const { return (const T*)bytes.data(); }
    template <class T> std::vector<T> list() const { return {as<T>(), as<T>() + size()}; }
};
using Store = std::map<std::string, Array>;

template <class T> const char* code();
template <> inline const char* code<bool>() { return "b1"; }
template <> inline const char* code<int8_t>() { return "i1"; }
template <> inline const char* code<uint8_t>() { return "u1"; }
template <> inline const char* code<int16_t>() { return "i2"; }
template <> inline const char* code<uint16_t>() { return "u2"; }
template <> inline const char* code<int32_t>() { return "i4"; }
template <> inline const char* code<uint32_t>() { return "u4"; }
template <> inline const char* code<int64_t>() { return "i8"; }
template <> inline const char* code<uint64_t>() { return "u8"; }
template <> inline const char* code<float>() { return "f4"; }
template <> inline const char* code<double>() { return "f8"; }

double read_as_double(const std::string& type, const char* bytes, int64_t i);
Store load_store(const std::filesystem::path& p);
void save_store(const std::filesystem::path& p, const Store& s);
