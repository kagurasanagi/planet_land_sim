// native/data のファイル。ビルドのときに、プログラムの中に入れる（native/data/embed.cmake）
#pragma once
#include <string_view>

std::string_view data_file(std::string_view name);      // ファイルの名前 → 中身。なければ空
