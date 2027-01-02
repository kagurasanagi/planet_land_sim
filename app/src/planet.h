// .planet ファイル（計算の記録）を読む。書きかけのファイルも、書き足されるそばから読める
#pragma once
#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include "util.h"

namespace atlas {

struct Array {
    std::string type;
    size_t n = 0;
    std::vector<uint8_t> bytes;
    template <class T> const T* as() const { return reinterpret_cast<const T*>(bytes.data()); }
};
using Arrays = std::map<std::string, Array>;

struct Chunk { char tag[5] = {}; Json js; uint64_t at = 0, size = 0; };

struct History {                       // 大地の歴史の1コマ（GPUへ渡す形）
    std::vector<uint32_t> cells, coarse;
    Quat rotNew[64], rotOld[64], sum[64];
    bool ok = false;
};

class Planet {
public:
    ~Planet() { close(); }
    bool open(const std::wstring& path);
    void close();
    void pump();                                        // 新しく読めたかたまりを受け取る（画面のスレッドから呼ぶ）
    Arrays load(const Chunk& c) const;                  // 中身を展開する
    std::shared_ptr<History> history(int i, bool wait); // コマ i。まだなら null（裏で用意する）
    void prefetch(int i);

    std::wstring path;
    Json meta;
    std::vector<Chunk> frames, fine;
    std::map<std::string, Chunk> grids;                 // "256x512" → 対応表
    std::unique_ptr<Chunk> world, realm, story;         // できあがった世界、国の移り変わり、国と民族の歴史
    Json events;                                        // 起きた順
    static Json peek(const std::wstring& path);         // 先頭の説明だけ読む（名前など）
    bool settled() const { return caught; }             // いまあるぶんを読み終えたか
    std::string note, error;
    bool done = false;
    int version = 0;                                    // 何か増えるたびに増える

private:
    void reader();
    void worker();
    bool read(uint64_t at, void* p, size_t n) const;
    void* file = nullptr;
    int borrowed = 0;                                   // 生き物の節目を、いくつ補ったか
    std::thread rd, wk[2];
    std::mutex mu;
    std::condition_variable cv;
    std::vector<Chunk> incoming;
    std::atomic<bool> stop{false}, caught{false};
    std::deque<std::pair<int, Chunk>> jobs;
    std::map<int, std::pair<std::shared_ptr<History>, uint64_t>> cache;
    uint64_t tick = 0;
};
}  // namespace atlas
