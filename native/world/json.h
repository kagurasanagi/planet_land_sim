// JSON の書き出し。Python の dict と同じく、入れた順を保つ
#pragma once
#include <concepts>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

struct Json {
    enum Type { Null, Bool, Int, Real, Str, Arr, Obj } type = Null;
    int64_t i = 0;
    double d = 0;
    std::string s;                                                    // UTF-8
    std::vector<Json> arr;
    std::vector<std::pair<std::string, Json>> obj;

    Json() = default;
    Json(bool v) : type(Bool), i(v) {}
    template <std::integral T> requires(!std::same_as<T, bool>) Json(T v) : type(Int), i((int64_t)v) {}
    template <std::floating_point T> Json(T v) : type(Real), d(v) {}
    Json(const char* v) : type(Str), s(v) {}
    Json(std::string v) : type(Str), s(std::move(v)) {}
    template <class T> Json(const std::vector<T>& v) : type(Arr) {
        for (const auto& x : v) arr.emplace_back(x);
    }
    static Json array() { Json j; j.type = Arr; return j; }
    static Json object() { Json j; j.type = Obj; return j; }
    void push(Json v) { type = Arr, arr.push_back(std::move(v)); }
    Json& operator[](const std::string& k);                           // なければ、最後に足す
    const Json* find(const std::string& k) const;
    std::string dump() const;                                         // 小数は、読み直すと同じ値になる一番短い形。NaN と無限大は null
};
