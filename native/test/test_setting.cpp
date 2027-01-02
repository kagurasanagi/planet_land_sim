// 設定と、乱数の種、惑星ファイルの書き出し
#include <fstream>

#include "json.h"
#include "miniz.h"
#include "setting.h"
#include "toy.h"
#include "writer.h"

static Test setting("setting", [](Check& c) {
    struct { const char *name, *seed; uint32_t want; } q[] = {
        {"", "", 1u},
        {"", "7", 7u},
        {"", "-12", 12u},
        {"", "3000000000", 852516352u},
        {"", "1_000", 1000u},
        {"", "1__0", 1733620800u},
        {"", "abc", 1939683775u},
        {"アオバ", "7", 1041675333u},
        {"アオバ", "７", 1041675333u},
        {"　アオバ ", "", 743822752u},
        {"ｱｵﾊﾞ", "7", 1041675333u},
        {"はつゆめ星", "", 381491082u},
        {"Ａ㍿", "①", 582856543u},
        {"", "１２", 12u},
    };
    for (auto& [name, seed, want] : q) {
        Setting s;
        s.name = name, s.seed = seed;
        c.number("乱数の種", s.number(), want, 0);
    }
    Setting s = Setting::of(R"({"name": "ア\u30aa\ud83c\udf0d\n", "seed": 7, "total": 99999, "plates": 3.9, "tilt": null, "water": 0.5, "people": 1})");
    c.bad += s.name != "アオ🌍\n" || s.seed != "7" || s.total != 3000 || s.plates != 5 || s.tilt != 23.44 || s.water != 0.5 || s.people != 1, c.seen += 7;
    const std::string t = R"({"b": [1, -2.5, "x\"\\\n", true, null], "a": {"z": 1e-07, "長さ": 0.1}})";
    c.bad += Json::parse(t).dump() != t, c.seen++;
});

static Test record("writer", [](Check& c) {                                // 書き出した惑星ファイルを読みもどすと、元の値になる
    Rng g{3};
    std::vector<int16_t> z;
    std::vector<int32_t> i;
    std::vector<uint8_t> u{0};
    std::vector<float> x;
    for (int k = 0; k < 1000; k++) z.push_back((int16_t)g.integers(-32768, 32768)), i.push_back((int32_t)g.integers(0, 600000)), u.push_back((uint8_t)(u.back() + g.integers(0, 3))), x.push_back((float)g.normal());
    const auto file = std::filesystem::temp_directory_path() / L"惑星の試験.planet";
    {
        Writer w(file);
        Json j = Json::object();
        j["name"] = "惑星";
        w.add("TEST", std::move(j), {column("z", z), column("i", i), column("u", u), column("x", x)});
        w.done();
    }
    std::ifstream f(file, std::ios::binary);
    const std::string b{std::istreambuf_iterator<char>(f), {}};
    f.close(), std::filesystem::remove(file);
    yes(c, "始まり", b.starts_with("PLANET01TEST"));
    uint32_t n;
    uint64_t size;
    memcpy(&n, &b[12], 4), memcpy(&size, &b[16], 8);
    const Json j = Json::parse(b.substr(24, n));
    yes(c, "名前", j.find("name")->s == "惑星"), c.number("大きさ", b.size() - 24 - n, size, 0), c.number("配列の数", j.find("arrays")->arr.size(), 4, 0);
    auto back = [&]<class T>(size_t k, const std::vector<T>& want) {
        const Json& a = j.find("arrays")->arr[k];
        std::vector<char> raw(want.size() * sizeof(T)), v(raw.size());
        mz_ulong got = (mz_ulong)raw.size();
        yes(c, "縮めた配列", mz_uncompress((unsigned char*)raw.data(), &got, (const unsigned char*)&b[24 + n + (size_t)a.find("at")->number()], (mz_ulong)a.find("size")->number()) == MZ_OK && got == raw.size());
        for (size_t p = 0; p < want.size(); p++)
            for (size_t q = 0; q < sizeof(T); q++) v[p * sizeof(T) + q] = raw[q * want.size() + p];
        std::vector<T> r((const T*)v.data(), (const T*)v.data() + want.size());
        const Json* d = a.find("d");
        if (d->number()) for (size_t p = 1; p < r.size(); p++) r[p] = (T)(r[p] + r[p - 1]);
        yes(c, "読みもどした値", r == want);
    };
    back(0, z), back(1, i), back(2, u), back(3, x);
});
