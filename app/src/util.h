// 小さな道具: ベクトル、行列、四元数、JSON、zlibの展開
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace atlas {      // 計算の部分（native/）にも Json など同じ名前の型があるので、分けておく

constexpr float PI = 3.14159265358979f;

struct V3 {
    float x = 0, y = 0, z = 0;
    V3 operator+(V3 b) const { return {x + b.x, y + b.y, z + b.z}; }
    V3 operator-(V3 b) const { return {x - b.x, y - b.y, z - b.z}; }
    V3 operator*(float k) const { return {x * k, y * k, z * k}; }
};
inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(V3 a) { return std::sqrt(dot(a, a)); }
inline V3 normalize(V3 a) { return a * (1.0f / std::fmax(length(a), 1e-12f)); }
inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
inline float mixf(float a, float b, float t) { return a + (b - a) * t; }
inline V3 fromLonLat(float lonDeg, float latDeg) {
    float a = lonDeg * PI / 180, b = latDeg * PI / 180;
    return {std::cos(b) * std::cos(a), std::cos(b) * std::sin(a), std::sin(b)};
}

// 行ベクトル × 行列（p' = p M）
struct M4 {
    float m[4][4] = {};
    static M4 identity() { M4 r; for (int i = 0; i < 4; i++) r.m[i][i] = 1; return r; }
    M4 operator*(const M4& b) const {
        M4 r;
        for (int i = 0; i < 4; i++)
            for (int j = 0; j < 4; j++)
                for (int k = 0; k < 4; k++) r.m[i][j] += m[i][k] * b.m[k][j];
        return r;
    }
};
// 右手系のカメラ。right, up, fwd は正規直交
inline M4 viewMatrix(V3 eye, V3 right, V3 up, V3 fwd) {
    M4 r;
    V3 c[3] = {right, up, fwd};
    for (int j = 0; j < 3; j++) {
        r.m[0][j] = c[j].x; r.m[1][j] = c[j].y; r.m[2][j] = c[j].z; r.m[3][j] = -dot(eye, c[j]);
    }
    r.m[3][3] = 1;
    return r;
}
// 奥行きは手前が1、奥が0（遠くまで精度を保つ）
inline M4 projMatrix(float fovY, float aspect, float zn, float zf) {
    M4 r;
    float s = 1 / std::tan(fovY / 2);
    r.m[0][0] = s / aspect; r.m[1][1] = s;
    r.m[2][2] = -zn / (zf - zn); r.m[2][3] = 1; r.m[3][2] = zn * zf / (zf - zn);
    return r;
}
M4 inverse(const M4& a);

struct Quat { float x = 0, y = 0, z = 0, w = 1; };
inline Quat conj(Quat q) { return {-q.x, -q.y, -q.z, q.w}; }
inline Quat mul(Quat a, Quat b) {        // b を先に、次に a
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
Quat part(Quat q, float s);              // 回転 q の s 倍
V3 rotate(Quat q, V3 v);

struct Json {
    enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
    double num = 0;
    std::string str;
    std::vector<Json> arr;
    std::map<std::string, Json> obj;
    static Json parse(const char* p, size_t n);
    const Json& operator[](const char* k) const;
    const Json& operator[](size_t i) const { return i < arr.size() ? arr[i] : none(); }
    const Json& operator[](int i) const { return (*this)[(size_t)i]; }
    double n(double d = 0) const { return type == Num || type == Bool ? num : d; }
    float f(float d = 0) const { return (float)n(d); }
    const std::string& s() const { return str; }
    explicit operator bool() const { return type != Null && !(type == Bool && num == 0); }
    size_t size() const { return arr.size(); }
    static const Json& none();
};

bool inflateZlib(const uint8_t* in, size_t n, uint8_t* out, size_t outN);
std::string fold(const std::string& t, float width);              // 日本語の決まりに沿って改行を入れる（ui_story.cpp）
std::wstring wide(const std::string& s);
std::string narrow(const std::wstring& s);
}  // namespace atlas
