// GPU での計算（Direct3D 12 の計算シェーダー）。シェーダーは native/gpu/shaders/*.hlsl で、ビルドのときに変換して中に入れる
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class Gpu {
public:
    struct Impl;
    struct Buf {                                     // GPU の上の配列
        std::shared_ptr<void> hold;
        uint64_t bytes = 0;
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
    void run(const std::string& kernel, uint32_t n, const std::vector<Buf>& bufs, const std::vector<Num>& nums = {});
    void read(const Buf& b, void* out);              // それまでの計算が終わるのを待って、読み出す
    void wait();

private:
    std::unique_ptr<Impl> m_;
};
