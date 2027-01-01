// 理由の文などを作る。Python の f"{x:.1f}" は std::format("{:.1f}", x) と同じ答えになる（32ビットの小数は double に直してから渡す）
#pragma once
#include <format>
#include <string>

inline std::string comma(double x) {                               // f"{x:,.0f}"
    std::string s = std::format("{:.0f}", x);
    for (int i = (int)s.size() - 3; i > (s[0] == '-' ? 1 : 0); i -= 3) s.insert(i, ",");
    return s;
}
inline std::string percent(double x) { return std::format("{:.0f}%", x * 100); }      // f"{x:.0%}"
