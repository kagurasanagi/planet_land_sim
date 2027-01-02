// 設定と、乱数の種。答えは planet/setting.py で作った
#include "gold.h"
#include "json.h"
#include "setting.h"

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
