// GPU での計算（Vulkan の計算シェーダー）。シェーダーは native/gpu/shaders/*.hlsl で、ビルドのときに変換して中に入れる
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

class Gpu {
public:
    struct Impl;
    struct Buf {                                     // GPU の上の配列。写すと、同じ配列を指す（Python の wp.array と同じ）
        std::shared_ptr<void> hold;
        uint64_t bytes = 0;
        explicit operator bool() const { return (bool)hold; }
    };
    // 計算に渡す1つの数（32ビットの整数か小数）。渡した順に、シェーダーの PARAMS に入る
    union Num {
        int32_t i;
        float f;
        Num(int32_t v) : i(v) {}
        Num(float v) : f(v) {}
        Num(double v) : f((float)v) {}
    };

    Gpu();                                           // 使える GPU がなければ、理由を書いた std::runtime_error
    ~Gpu();
    std::string name() const;
    Buf buffer(uint64_t bytes, const void* init = nullptr);          // init がなければ 0
    // 計算 kernel を n 個の点で行う。n はいくつでもよい。命令はためておき、read か wait、たまりすぎたときに、まとめて送る
    void run(const std::string& kernel, uint32_t n, const std::vector<Buf>& bufs, const std::vector<Num>& nums = {});
    void copy(const Buf& to, const Buf& from);       // 中身を写す（wp.copy。大きさは同じであること）
    void fill(const Buf& b, uint32_t word = 0);      // 4バイトごとに同じ値を入れる（zero_ など）
    void write(const Buf& b, const void* data);      // 中身の全部を書きかえる（assign）
    void read(const Buf& b, void* out);              // それまでの計算が終わるのを待って、読み出す
    void read(const std::vector<std::pair<Buf, void*>>& list);      // いくつかの配列を、まとめて読み出す（待つのは1回）
    void wait();

    template <class T> Buf array(const std::vector<T>& v) { return buffer(v.size() * sizeof(T), v.data()); }
    template <class T> std::vector<T> list(const Buf& b) {
        std::vector<T> r(b.bytes / sizeof(T));
        read(b, r.data());
        return r;
    }

private:
    std::unique_ptr<Impl> m_;
};
Gpu& gpu();                                          // プログラムで1つだけ使う
