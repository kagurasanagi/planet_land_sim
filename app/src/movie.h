// 動画（MP4、H.264）の書き出し。Windows の Media Foundation を使う
#pragma once
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace atlas {

class Movie {
public:
    ~Movie() { close(); }
    bool open(const std::wstring& path, int w, int h, int fps, int bitrate, std::string& err);
    bool add(std::vector<uint8_t>&& rgba);     // 1コマ（w×h×4）。書き込みが追いつかないときは待つ
    bool close();                              // 書き終える。失敗なら false（error に理由）
    int written() const { return count; }
    std::string error;
private:
    void work();
    std::wstring path;
    int w = 0, h = 0, fps = 30, bitrate = 0, count = 0;
    std::thread th;
    std::mutex mu;
    std::condition_variable cv;
    std::deque<std::vector<uint8_t>> q;
    bool finish = false, ready = false, failed = false;
};
}  // namespace atlas
