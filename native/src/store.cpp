#include "store.h"

#include <fstream>
#include <stdexcept>

double read_as_double(const std::string& t, const char* b, int64_t i) {
    if (t == "f8") return ((const double*)b)[i];
    if (t == "f4") return ((const float*)b)[i];
    if (t == "i8") return (double)((const int64_t*)b)[i];
    if (t == "i4") return ((const int32_t*)b)[i];
    if (t == "i2") return ((const int16_t*)b)[i];
    if (t == "u4") return ((const uint32_t*)b)[i];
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
double Array::at(int64_t i) const { return read_as_double(type, bytes.data(), i); }

Store load_store(const std::filesystem::path& p) {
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
    if (!f || text() != "GOLD1") throw std::runtime_error("読めません: " + std::string((const char*)p.u8string().c_str()));
    Store g;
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
    if (!f) throw std::runtime_error("途中で切れています: " + std::string((const char*)p.u8string().c_str()));
    return g;
}

void save_store(const std::filesystem::path& p, const Store& g) {
    std::ofstream f(p, std::ios::binary);
    auto num = [&](int64_t v) { f.write((const char*)&v, 8); };
    auto text = [&](const std::string& s) { num(s.size()), f.write(s.data(), s.size()); };
    text("GOLD1"), num(g.size());
    for (auto& [name, a] : g) {
        text(name), text(a.type), num(a.shape.size());
        for (int64_t s : a.shape) num(s);
        num(a.bytes.size()), f.write(a.bytes.data(), a.bytes.size());
    }
    if (!f) throw std::runtime_error("書けません: " + std::string((const char*)p.u8string().c_str()));
}
