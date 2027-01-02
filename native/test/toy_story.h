// 作りものの小さな世界（toy.h）に、名前と年表を付けて確かめるための道具
#pragma once
#include "chronicle.h"
#include "setting.h"
#include "toy.h"

inline const Ground& toy_ground() {                               // toy_history() の土地
    static const Store in = toy_input(1);
    static const Ground g = [] {
        auto span = [](const char* k) { return std::span(in.at(k).as<double>(), in.at(k).size()); };
        return Ground{span("pos"), span("relief"), span("elev"), std::span(in.at("land").as<uint8_t>(), in.at("land").size())};
    }();
    return g;
}
struct Naming {                                                   // 名の付け方を変える。終わったら元に戻す
    Setting was = HERE;
    Naming(int naming, int people) { HERE.naming = naming, HERE.people = people; }
    ~Naming() { HERE = was; }
};
inline Ints order(const Chronicle& C) {                           // 名のある国の番号。小さい順
    Ints r;
    for (auto& x : C.sname) r.push_back(x.first);
    return r;
}
inline Ints column(const Store& A, const std::string& name) { return as_list<int64_t>(A.at(name)); }
inline Texts strings(const Store& A) {                            // 文字列の表
    Texts r{""};
    for (char c : A.at("text").bytes) c == '\n' ? r.emplace_back() : r.back() += c;
    return r;
}
inline int64_t kind_of(const Json& meta, const std::string& name) {      // 出来事の種類の番号。なければ -1
    auto& v = meta.find("kinds")->arr;
    for (size_t i = 0; i < v.size(); i++)
        if (v[i].s == name) return i;
    return -1;
}
