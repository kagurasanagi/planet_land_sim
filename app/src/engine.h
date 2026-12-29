// 計算役（planet.engine）を裏で動かす。アプリが終わると、計算も必ず止まる
#pragma once
#include <string>

class Engine {
public:
    ~Engine() { stop(); }
    static std::wstring findRoot();                      // プログラムのあるフォルダー（見つからなければ空）
    bool start(const std::wstring& root, const std::wstring& file, const std::string& setting, std::string& err);   // setting: 初期設定の JSON（1行）
    void send(const char* cmd);
    bool running();
    void stop();
    bool paused = false;
private:
    void *proc = nullptr, *in = nullptr, *job = nullptr;
};
