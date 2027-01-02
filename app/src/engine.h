// 計算役を裏で動かす。計算役は、同じ planet.exe を --generate を付けて起動したもの（native/world/engine.h）。別のプログラムなので、計算が止まってもアプリは動き続ける。アプリが終わると、計算も必ず止まる
#pragma once
#include <string>

namespace atlas {

class Engine {
public:
    ~Engine() { stop(); }
    static std::wstring self();                          // この planet.exe の場所
    bool start(const std::wstring& file, const std::string& setting, std::string& err);   // setting: 初期設定の JSON（1行）
    void send(const char* cmd);
    bool running();
    void stop();
    bool paused = false;
private:
    void *proc = nullptr, *in = nullptr, *job = nullptr;
};
}  // namespace atlas
