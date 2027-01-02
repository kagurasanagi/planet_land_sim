#include "json.h"

#include <charconv>
#include <cmath>
#include <cstring>
#include <stdexcept>

Json& Json::operator[](const std::string& k) {
    type = Obj;
    for (auto& [n, v] : obj)
        if (n == k) return v;
    return obj.emplace_back(k, Json()).second;
}
const Json* Json::find(const std::string& k) const {
    for (auto& [n, v] : obj)
        if (n == k) return &v;
    return nullptr;
}

static void quote(std::string& o, const std::string& s) {
    o += '"';
    for (char c : s) {
        if (c == '"' || c == '\\') o += '\\', o += c;
        else if (c == '\n') o += "\\n";
        else if (c == '\r') o += "\\r";
        else if (c == '\t') o += "\\t";
        else if ((unsigned char)c < 0x20) { const char* h = "0123456789abcdef"; o += "\\u00", o += h[c >> 4], o += h[c & 15]; }
        else o += c;
    }
    o += '"';
}
static void put(std::string& o, const Json& j) {
    char b[40];
    switch (j.type) {
    case Json::Null: o += "null"; break;
    case Json::Bool: o += j.i ? "true" : "false"; break;
    case Json::Int: o.append(b, std::to_chars(b, b + 40, j.i).ptr); break;
    case Json::Real: std::isfinite(j.d) ? o.append(b, std::to_chars(b, b + 40, j.d).ptr) : o += "null"; break;
    case Json::Str: quote(o, j.s); break;
    case Json::Arr:
        o += '[';
        for (size_t k = 0; k < j.arr.size(); k++) { if (k) o += ", "; put(o, j.arr[k]); }
        o += ']';
        break;
    case Json::Obj:
        o += '{';
        for (size_t k = 0; k < j.obj.size(); k++) { if (k) o += ", "; quote(o, j.obj[k].first), o += ": ", put(o, j.obj[k].second); }
        o += '}';
    }
}
std::string Json::dump() const { std::string o; put(o, *this); return o; }

namespace {
struct Reader {
    const char *p, *e;
    [[noreturn]] void bad() const { throw std::runtime_error("JSON として読めません"); }
    void space() { while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++; }
    char peek() { space(); return p < e ? *p : (bad(), 0); }
    void want(char c) { if (peek() != c) bad(); p++; }
    uint32_t hex() {
        uint32_t v = 0;
        if (e - p < 4 || std::from_chars(p, p + 4, v, 16).ptr != p + 4) bad();
        return p += 4, v;
    }
    std::string text() {
        std::string s;
        want('"');
        for (;;) {
            if (p >= e) bad();
            char c = *p++;
            if (c == '"') return s;
            if (c != '\\') { s += c; continue; }
            if (p >= e) bad();
            c = *p++;
            if (c != 'u') {
                const char *from = "\"\\/bfnrt", *to = "\"\\/\b\f\n\r\t", *q = strchr(from, c);
                if (!c || !q) bad();
                s += to[q - from];
                continue;
            }
            uint32_t v = hex();
            if (v >= 0xd800 && v < 0xdc00 && e - p > 6 && p[0] == '\\' && p[1] == 'u') p += 2, v = 0x10000 + ((v - 0xd800) << 10) + (hex() - 0xdc00);
            if (v < 0x80) s += (char)v;
            else if (v < 0x800) s += (char)(0xc0 | v >> 6), s += (char)(0x80 | (v & 63));
            else if (v < 0x10000) s += (char)(0xe0 | v >> 12), s += (char)(0x80 | (v >> 6 & 63)), s += (char)(0x80 | (v & 63));
            else s += (char)(0xf0 | v >> 18), s += (char)(0x80 | (v >> 12 & 63)), s += (char)(0x80 | (v >> 6 & 63)), s += (char)(0x80 | (v & 63));
        }
    }
    bool word(const char* w) {
        size_t n = strlen(w);
        if ((size_t)(e - p) < n || memcmp(p, w, n)) return false;
        return p += n, true;
    }
    Json value(int deep = 0) {
        if (deep > 200) bad();
        char c = peek();
        if (c == '"') return text();
        if (c == '[' || c == '{') {
            Json j = c == '[' ? Json::array() : Json::object();
            const char end = c == '[' ? ']' : '}';
            p++;
            if (peek() == end) return p++, j;
            for (;;) {
                if (c == '[') j.arr.push_back(value(deep + 1));
                else { space(); std::string k = text(); want(':'); j[k] = value(deep + 1); }
                if (peek() == end) return p++, j;
                want(',');
            }
        }
        if (word("true")) return true;
        if (word("false")) return false;
        if (word("null")) return {};
        if (word("NaN")) return std::nan("");
        int64_t i;
        double d;
        auto a = std::from_chars(p, e, i);
        auto b = std::from_chars(p, e, d);
        if (b.ec != std::errc()) bad();
        bool whole = a.ec == std::errc() && a.ptr == b.ptr;
        p = b.ptr;
        return whole ? Json(i) : Json(d);
    }
};
}  // namespace
Json Json::parse(const std::string& s) {
    Reader r{s.data(), s.data() + s.size()};
    Json j = r.value();
    r.space();
    if (r.p != r.e) r.bad();
    return j;
}
