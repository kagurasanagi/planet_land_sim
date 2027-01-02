// 途中経過の文を出す関数。計算する側は、どこへ出すかを知らない
#pragma once
#include <functional>
#include <string>

using Say = std::function<void(const std::string&)>;
