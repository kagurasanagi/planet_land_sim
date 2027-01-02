#include "util.h"
#include <windows.h>

namespace atlas {

M4 inverse(const M4& a) {
    double v[4][8] = {};
    for (int i = 0; i < 4; i++) { for (int j = 0; j < 4; j++) v[i][j] = a.m[i][j]; v[i][4 + i] = 1; }
    for (int c = 0; c < 4; c++) {
        int p = c;
        for (int i = c + 1; i < 4; i++) if (std::fabs(v[i][c]) > std::fabs(v[p][c])) p = i;
        for (int j = 0; j < 8; j++) std::swap(v[c][j], v[p][j]);
        double k = v[c][c] != 0 ? 1 / v[c][c] : 0;
        for (int j = 0; j < 8; j++) v[c][j] *= k;
        for (int i = 0; i < 4; i++) if (i != c) { double f = v[i][c]; for (int j = 0; j < 8; j++) v[i][j] -= f * v[c][j]; }
    }
    M4 r;
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) r.m[i][j] = (float)v[i][4 + j];
    return r;
}

Quat part(Quat q, float s) {
    if (q.w < 0) q = {-q.x, -q.y, -q.z, -q.w};
    float l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z);
    if (l < 1e-9f) return {};
    float a = std::atan2(l, q.w) * s, k = std::sin(a) / l;
    return {q.x * k, q.y * k, q.z * k, std::cos(a)};
}

V3 rotate(Quat q, V3 v) {
    V3 u{q.x, q.y, q.z};
    return v + cross(u, cross(u, v) + v * q.w) * 2;
}

// ---- JSON ----
const Json& Json::none() { static Json j; return j; }
const Json& Json::operator[](const char* k) const { auto i = obj.find(k); return i == obj.end() ? none() : i->second; }

namespace {
struct Parser {
    const char *p, *e;
    void ws() { while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++; }
    void put(std::string& s, unsigned c) {
        if (c < 0x80) s += (char)c;
        else if (c < 0x800) { s += (char)(0xC0 | c >> 6); s += (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { s += (char)(0xE0 | c >> 12); s += (char)(0x80 | (c >> 6 & 63)); s += (char)(0x80 | (c & 63)); }
        else { s += (char)(0xF0 | c >> 18); s += (char)(0x80 | (c >> 12 & 63)); s += (char)(0x80 | (c >> 6 & 63)); s += (char)(0x80 | (c & 63)); }
    }
    unsigned hex() { unsigned v = 0; for (int i = 0; i < 4 && p < e; i++, p++) v = v * 16 + (*p <= '9' ? *p - '0' : (*p | 32) - 'a' + 10); return v; }
    std::string text() {
        std::string s;
        p++;
        while (p < e && *p != '"') {
            if (*p != '\\') { s += *p++; continue; }
            p++;
            if (p >= e) break;
            char c = *p++;
            if (c == 'u') { unsigned v = hex(); if (v >= 0xD800 && v < 0xDC00 && p + 6 <= e) { p += 2; v = 0x10000 + ((v - 0xD800) << 10) + (hex() - 0xDC00); } put(s, v); }
            else s += c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c;
        }
        p++;
        return s;
    }
    Json value(int depth) {
        Json j;
        ws();
        if (p >= e || depth > 64) { p = e; return j; }
        if (*p == '{') {
            j.type = Json::Obj; p++; ws();
            while (p < e && *p != '}') { std::string k = text(); ws(); p++; j.obj[k] = value(depth + 1); ws(); if (p < e && *p == ',') { p++; ws(); } }
            p++;
        } else if (*p == '[') {
            j.type = Json::Arr; p++; ws();
            while (p < e && *p != ']') { j.arr.push_back(value(depth + 1)); ws(); if (p < e && *p == ',') { p++; ws(); } }
            p++;
        } else if (*p == '"') { j.type = Json::Str; j.str = text(); }
        else if (*p == 't') { j.type = Json::Bool; j.num = 1; p += 4; }
        else if (*p == 'f') { j.type = Json::Bool; p += 5; }
        else if (*p == 'n' || *p == 'N') { p += *p == 'n' ? 4 : 3; }
        else {
            char b[48]; int n = 0;
            while (p < e && n < 47 && (std::strchr("+-.eE", *p) || (*p >= '0' && *p <= '9'))) b[n++] = *p++;
            b[n] = 0;
            if (!n) { p = e; return j; }
            j.type = Json::Num; j.num = std::strtod(b, nullptr);
        }
        return j;
    }
};
}
Json Json::parse(const char* p, size_t n) { Parser q{p, p + n}; return q.value(0); }

// ---- zlib の展開（RFC 1951） ----
namespace {
struct Huff {
    uint16_t fast[1024];                       // 下10ビットから: 長さ<<12 はあふれるので、長さは別の表に
    uint8_t flen[1024];
    uint16_t count[16], sym[320];
    bool build(const uint8_t* len, int n) {
        std::memset(count, 0, sizeof count);
        for (int i = 0; i < n; i++) count[len[i]]++;
        count[0] = 0;
        uint16_t off[16]; off[1] = 0;
        for (int i = 1; i < 15; i++) off[i + 1] = off[i] + count[i];
        for (int i = 0; i < n; i++) if (len[i]) sym[off[len[i]]++] = (uint16_t)i;
        std::memset(flen, 0, sizeof flen);
        int code = 0, k = 0;
        for (int l = 1; l <= 10; l++) {
            for (int i = 0; i < count[l]; i++, code++, k++) {
                int r = 0;
                for (int b = 0; b < l; b++) if (code >> b & 1) r |= 1 << (l - 1 - b);
                for (; r < 1024; r += 1 << l) { fast[r] = sym[k]; flen[r] = (uint8_t)l; }
            }
            code <<= 1;
        }
        return true;
    }
};
struct Bits {
    const uint8_t *p, *e;
    uint64_t b = 0; int n = 0;
    void fill() { while (n <= 56) { b |= (uint64_t)(p < e ? *p : 0) << n; p++; n += 8; } }
    unsigned get(int k) { if (n < k) fill(); unsigned v = (unsigned)(b & ((1ull << k) - 1)); b >>= k; n -= k; return v; }
    int sym(const Huff& h) {
        if (n < 15) fill();
        int l = h.flen[b & 1023];
        if (l) { int s = h.fast[b & 1023]; b >>= l; n -= l; return s; }
        int code = 0, first = 0, idx = 0;
        for (l = 1; l < 16; l++) {
            code |= (int)(b & 1); b >>= 1; n--;
            int c = h.count[l];
            if (code - c < first) return h.sym[idx + code - first];
            idx += c; first = (first + c) << 1; code <<= 1;
        }
        return -1;
    }
};
}
bool inflateZlib(const uint8_t* in, size_t n, uint8_t* out, size_t outN) {
    static const uint16_t LB[] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258}, LE[] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    static const uint16_t DB[] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577}, DE[] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
    if (n < 6) return false;
    Bits s{in + 2, in + n};
    size_t at = 0;
    Huff L, D;
    for (int last = 0; !last;) {
        last = s.get(1);
        int type = s.get(2);
        if (type == 0) {
            s.get(s.n & 7);
            unsigned len = s.get(16); s.get(16);
            if (at + len > outN) return false;
            for (unsigned i = 0; i < len; i++) out[at++] = (uint8_t)s.get(8);
            continue;
        }
        uint8_t len[320] = {};
        if (type == 1) {
            for (int i = 0; i < 288; i++) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            L.build(len, 288);
            for (int i = 0; i < 30; i++) len[i] = 5;
            D.build(len, 30);
        } else if (type == 2) {
            int nl = s.get(5) + 257, nd = s.get(5) + 1, nc = s.get(4) + 4;
            static const uint8_t O[] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
            uint8_t cl[19] = {};
            for (int i = 0; i < nc; i++) cl[O[i]] = (uint8_t)s.get(3);
            Huff C; C.build(cl, 19);
            for (int i = 0; i < nl + nd;) {
                int v = s.sym(C);
                if (v < 0) return false;
                if (v < 16) { len[i++] = (uint8_t)v; continue; }
                int prev = v == 16 && i ? len[i - 1] : 0, r = v == 16 ? 3 + s.get(2) : v == 17 ? 3 + s.get(3) : 11 + s.get(7);
                while (r-- && i < nl + nd) len[i++] = (uint8_t)prev;
            }
            uint8_t dl[32] = {};
            std::memcpy(dl, len + nl, nd);
            L.build(len, nl); D.build(dl, nd);
        } else return false;
        for (;;) {
            int v = s.sym(L);
            if (v < 0 || s.p > s.e + 16) return false;
            if (v < 256) { if (at >= outN) return false; out[at++] = (uint8_t)v; continue; }
            if (v == 256) break;
            v -= 257;
            if (v > 28) return false;
            size_t l = LB[v] + s.get(LE[v]);
            int d = s.sym(D);
            if (d < 0 || d > 29) return false;
            size_t dist = DB[d] + s.get(DE[d]);
            if (dist > at || at + l > outN) return false;
            const uint8_t* q = out + at - dist;
            for (size_t i = 0; i < l; i++) out[at + i] = q[i];
            at += l;
        }
    }
    return at == outN;
}

std::wstring wide(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), w.data(), n);
    return w;
}
std::string narrow(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}
}  // namespace atlas
