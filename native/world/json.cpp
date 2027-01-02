#include "json.h"

#include <charconv>
#include <cmath>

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
