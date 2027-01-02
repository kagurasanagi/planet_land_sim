// シェーダーの書き方の確かめ。隣のマスを読みながら同じ配列に書くと、GPU の計算の順番で結果が変わり、同じ種でも違う惑星になる
#include <fstream>
#include <regex>
#include <set>

#include "toy.h"

namespace {
const std::set<std::string> SAFE = {"k_tag"};      // 印を付けるだけで、どの順番でも同じ結果になる

struct Use { std::string at; bool write; };
// 1つの計算の中で、「自分の番号へ書く」と「ほかの番号を読む」が同居している配列
std::vector<std::string> racy(std::string s) {
    s = std::regex_replace(s, std::regex("//[^\n]*"), "");
    std::smatch m;
    std::set<std::string> names;
    const std::regex buf("BUF\\([^,]+,\\s*(\\w+)");
    for (auto i = std::sregex_iterator(s.begin(), s.end(), buf); i != std::sregex_iterator(); i++) names.insert((*i)[1]);
    if (!std::regex_search(s, m, std::regex("TID\\((\\w+)\\)"))) return {};
    const std::regex own("\\b" + m[1].str() + "\\b"), assign("^(\\.\\w+|\\[[^\\]]*\\])*\\s*([-+*/|&^]?=)(?!=)"), plain("^(\\.\\w+|\\[[^\\]]*\\])*\\s*=(?!=)"), step("^(\\.\\w+)*\\s*(\\+\\+|--)");
    std::vector<std::string> r;
    for (const std::string& name : names) {
        std::set<std::string> wrote, read;
        for (size_t i = s.find(name + "["); i != s.npos; i = s.find(name + "[", i + 1)) {
            if (i && (isalnum((unsigned char)s[i - 1]) || s[i - 1] == '_')) continue;
            size_t a = i + name.size() + 1, b = a;
            for (int deep = 1; b < s.size() && deep; b++) deep += (s[b] == '[') - (s[b] == ']');
            std::string at;
            for (char ch : s.substr(a, b - 1 - a)) if (!isspace((unsigned char)ch)) at += ch;
            const std::string after = s.substr(b, 80);
            (std::regex_search(after, assign) || std::regex_search(after, step) ? wrote : read).insert(at);
        }
        const bool mine = std::any_of(wrote.begin(), wrote.end(), [&](auto& x) { return std::regex_search(x, own); });
        const bool other = std::any_of(read.begin(), read.end(), [&](auto& x) { return !wrote.count(x); });
        if (mine && other) r.push_back(name);
    }
    return r;
}
}  // namespace

static Test shaders("gpu.races", [](Check& c) {
    const std::string bad = "BUF(float, a, 0); BUF(int, nb, 1);\nKERNEL {\n    TID(c);\n    int q = nb[c * 6];\n    a[c] += a[q];\n}\n";
    yes(c, "順番で変わる書き方を見つける", racy(bad) == std::vector<std::string>{"a"});
    yes(c, "別の配列へ書くのはよい", racy(std::regex_replace(bad, std::regex("a\\[c\\] \\+="), "b[c] =")).empty());
    int n = 0;
    const auto dir = std::filesystem::path((const char8_t*)__FILE__).parent_path() / "../gpu/shaders";
    for (auto& e : std::filesystem::directory_iterator(dir)) {
        if (e.path().extension() != ".hlsl") continue;
        std::ifstream f(e.path(), std::ios::binary);
        std::string name, body;
        int deep = 0;
        for (std::string line; std::getline(f, line);) {
            if (line.starts_with("#ifdef k_") && !deep) name = line.substr(7, line.find_first_of(" \r", 7) - 7), body.clear(), deep = 1;
            else if (line.starts_with("#if")) deep += deep > 0;
            else if (line.starts_with("#endif") && deep && !--deep) {
                n++;
                if (!SAFE.contains(name)) for (auto& a : racy(body)) yes(c, name + " の " + a + " は、隣を読みながら書いている", false);
            } else if (deep) body += line + "\n";
        }
    }
    yes(c, "シェーダーが読めた", n > 80);
});
