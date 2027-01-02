// 惑星ファイル（.planet）の書き出し。計算しながら、かたまりを書き足していく。アプリは、書きかけのファイルを読みながら表示する
//
// ファイルの形: 先頭8文字 "PLANET01" のあとに、かたまりが並ぶ。かたまりは
//   名前4文字、JSONの長さ u32、データの長さ u64、JSON（utf-8）、データ
// JSON の arrays に、データの中の配列の名前・型・数・場所がある。配列は差分（d）と上下バイトの分離をしてから zlib で縮めてある
#pragma once
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>

#include "json.h"
#include "npz.h"

struct Column {
    std::string name;
    Array data;
    bool delta;                                       // 差分をとる（となりと近い値の続く、整数の配列）
};
template <class T> Column column(std::string name, const std::vector<T>& v, bool delta = std::is_integral_v<T>) { return {std::move(name), make_array(v), delta}; }

class Writer {
public:
    explicit Writer(const std::filesystem::path& p);
    ~Writer() { close(); }
    void add(const std::string& tag, Json meta, std::vector<Column> columns = {});       // 縮める作業は別のスレッドで行い、計算を待たせない
    void close();                                     // 残りを全部書く。書けなければ、add か close が std::runtime_error
    void done() { close(), check(); }

private:
    struct Job { std::string tag; Json meta; std::vector<Column> columns; };
    std::ofstream f_;
    std::deque<Job> jobs_;
    std::mutex mu_;
    std::condition_variable cv_;
    bool end_ = false;
    std::string error_;
    std::thread th_;
    void work(), write(Job& j), check();
};
