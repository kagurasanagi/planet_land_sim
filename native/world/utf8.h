// UTF-8 の文字列を、文字の単位で扱う。名前づくり（language, tongues, names, nouns, samurai, chronicle）で使う
#pragma once
#include <functional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "rng.h"

using Texts = std::vector<std::string>;
using Set = std::unordered_set<std::string>;
using Has = std::function<bool(const std::string&)>;      // その名が、もう使われているか
inline Has in(const Set& s) { return [&s](const std::string& x) { return s.count(x) > 0; }; }

inline Texts split(std::string_view s, std::string_view by = " \t\r\n") {      // 区切りが続く所は、1つとみなす
    Texts r;
    for (size_t i = 0, j; (i = s.find_first_not_of(by, i)) != s.npos; i = j) j = std::min(s.find_first_of(by, i), s.size()), r.emplace_back(s.substr(i, j - i));
    return r;
}
inline Set set_of(std::string_view s) {
    Texts t = split(s);
    return {t.begin(), t.end()};
}
inline size_t step(unsigned char c) { return c < 0x80 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4; }      // その字の長さ（バイト）
inline size_t length(std::string_view s) {                        // 文字の数
    size_t n = 0;
    for (unsigned char c : s) n += (c & 0xc0) != 0x80;
    return n;
}
inline std::string head(std::string_view s, size_t n = 1) {       // 先頭の n 文字
    size_t i = 0;
    while (n-- && i < s.size()) i += step(s[i]);
    return std::string(s.substr(0, i));
}
inline std::string tail(std::string_view s) {                     // 最後の1文字
    size_t i = s.size();
    while (i && (s[--i] & 0xc0) == 0x80) {}
    return std::string(s.substr(i));
}
inline bool any(std::string_view s, const std::string& c) { return !c.empty() && s.find(c) != s.npos; }      // 文字 c が s の中にあるか
inline std::string without(std::string s, char c) { return std::erase(s, c), s; }
inline std::string swap_all(std::string s, std::string_view from, std::string_view to) {
    for (size_t i = 0; (i = s.find(from, i)) != s.npos; i += to.size()) s.replace(i, from.size(), to);
    return s;
}
template <class T> const T& pick(Rng& g, const std::vector<T>& v) { return v[g.integers((int64_t)v.size())]; }
