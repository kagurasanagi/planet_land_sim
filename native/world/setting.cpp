#include "setting.h"

#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <stdexcept>


Setting HERE;

Setting Setting::of(const std::string& json) {
    Setting s;
    Json j = Json::parse(json);
    auto text = [&](const char* k, std::string& v) {
        const Json* x = j.find(k);
        if (x && x->type != Json::Null) v = x->type == Json::Str ? x->s : x->dump();
    };
    auto num = [&](const char* k, auto& v, double lo, double hi) {
        const Json* x = j.find(k);
        if (x && x->type != Json::Null) v = (std::decay_t<decltype(v)>)std::clamp(x->type == Json::Str ? std::stod(x->s) : x->number(), lo, hi);
    };
    text("name", s.name), text("seed", s.seed);
    num("total", s.total, 50, 3000), num("plates", s.plates, 5, 30), num("continents", s.continents, 0.10, 0.70), num("water", s.water, 0.2, 2.0), num("hotspots", s.hotspots, 4, 80), num("erosion", s.erosion, 0.1, 5.0);
    num("stiff", s.stiff, 1.0, 100.0), num("star", s.star, 0.85, 1.15), num("tilt", s.tilt, 0.0, 60.0), num("naming", s.naming, 0, 1), num("people", s.people, 0, 1);
    return s;
}

Json Setting::json() const {
    Json j = Json::object();
    j["name"] = name, j["seed"] = seed, j["total"] = total, j["plates"] = plates, j["continents"] = continents, j["water"] = water, j["hotspots"] = hotspots, j["erosion"] = erosion;
    j["stiff"] = stiff, j["star"] = star, j["tilt"] = tilt, j["naming"] = naming, j["people"] = people;
    return j;
}

// 全角と半角などの書き方の違いをそろえ、両はしの空白を除く（unicodedata.normalize("NFKC", v).strip()）
static std::string plain(const std::string& v) {
    if (v.empty()) return v;
    std::wstring w(v.size(), 0), n;
    w.resize(MultiByteToWideChar(CP_UTF8, 0, v.data(), (int)v.size(), w.data(), (int)w.size()));
    n.resize(w.size() * 20 + 16);
    int len = NormalizeString(NormalizationKC, w.data(), (int)w.size(), n.data(), (int)n.size());
    if (len <= 0) n = w; else n.resize(len);
    auto blank = [](wchar_t c) { return (c >= 9 && c <= 13) || (c >= 0x1c && c <= 0x20) || c == 0x85 || c == 0x1680 || c == 0x2028 || c == 0x2029; };
    size_t a = 0, b = n.size();
    while (a < b && blank(n[a])) a++;
    while (b > a && blank(n[b - 1])) b--;
    std::string r((b - a) * 3, 0);
    r.resize(WideCharToMultiByte(CP_UTF8, 0, n.data() + a, (int)(b - a), r.data(), (int)r.size(), nullptr, nullptr));
    return r;
}

uint32_t Setting::number() const {
    const std::string n = plain(name), s = plain(seed);
    if (n.empty()) {                               // 名前がなく、シードが整数なら、その数をそのまま使う
        const std::string q = s.empty() ? "1" : s;
        uint64_t v = 0;
        size_t i = q[0] == '-' || q[0] == '+';
        bool ok = i < q.size() && q.back() != '_';
        for (char last = '_'; ok && i < q.size(); last = q[i++])
            if (q[i] == '_') ok = last != '_'; else ok = q[i] >= '0' && q[i] <= '9', v = (v * 10 + (q[i] - '0')) % (1ull << 31);
        if (ok) return (uint32_t)v;
    }
    const std::string t = n + "\n" + s;
    unsigned char h[32];
    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, (PUCHAR)t.data(), (ULONG)t.size(), h, 32)) throw std::runtime_error("SHA-256 が計算できません");
    return ((uint32_t)h[0] << 24 | h[1] << 16 | h[2] << 8 | h[3]) % (1u << 31);
}
