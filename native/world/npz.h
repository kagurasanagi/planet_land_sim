// numpy の .npz（np.savez）を読み書きする。段階の間の受け渡しと、Python の答えとの比較に使う
#pragma once
#include "store.h"

Store load_npz(const std::filesystem::path& p);
void save_npz(const std::filesystem::path& p, const Store& s);

template <class T> Array make_array(const std::vector<T>& v, std::vector<int64_t> shape = {}) {
    if (shape.empty()) shape = {(int64_t)v.size()};
    Array a{code<T>(), std::move(shape), {}};
    a.bytes.assign((const char*)v.data(), (const char*)v.data() + v.size() * sizeof(T));
    return a;
}
template <class T> Array make_scalar(T v) { return {code<T>(), {}, {(const char*)&v, (const char*)&v + sizeof(T)}}; }
// 型を変えて読む
template <class T> std::vector<T> as_list(const Array& a) {
    if (a.type == code<T>()) return a.list<T>();
    std::vector<T> r(a.size());
    for (int64_t i = 0; i < (int64_t)r.size(); i++) r[i] = (T)a.at(i);
    return r;
}
