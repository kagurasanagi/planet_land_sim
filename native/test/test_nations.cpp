// 国の歴史の関数: 見本の入る前の状態から計算し、出た後の状態と比べる
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

#include "gold.h"
#include "state.h"

// 見本の in/ を State につなぐ。配列は見本の中のものを、そのまま書きかえる
static State open(Gold& g) {
    auto k = g["sizes"].list<int64_t>();
    State w(k[0], k[1], k[2], k[3]);
    for (auto& f : fields(w)) {
        auto i = g.find(std::string("in/") + f.path);
        if (i == g.end()) continue;
        if (i->second.type != f.type || i->second.size() != f.size) throw std::runtime_error(std::string(f.path) + " の型か大きさが、見本と違う");
        *f.slot = i->second.bytes.data();
    }
    for (auto& [name, a] : g)
        if (name.rfind("num/", 0) == 0) set_number(w, name.substr(4), a.at(0));
    return w;
}
static void compare(Check& c, State& w, Gold& g, const std::string& name) {
    for (auto& f : fields(w)) {
        auto i = g.find(std::string("out/") + f.path);
        if (i != g.end()) c.same(name + " " + f.path, *f.slot, f.size, f.type, i->second);
    }
}
static void compare(Check& c, Rng& r, const Array& want, const std::string& name) {
    uint64_t s[6];
    r.save(s);
    c.number(name + " 乱数の状態", !memcmp(s, want.as<uint64_t>(), 48), 1, 0);
}

static double ms_since(std::chrono::steady_clock::time_point t) { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count(); }

void test_roads(Check& c) {
    double ms = 0, n = 0;
    for (auto& f : files("roads_")) {
        Gold g = load(f);
        std::string name = f.stem().string();
        State w = open(g);
        Rng r{0};
        r.load(g["in/rng"].as<uint64_t>());
        const Array& j = g["in/work"];                              // 国, 席の使用回数, マス, 始めた年, 造った長さ
        for (int64_t i = 0; i < j.size(); i += 5) w.work[(int64_t)j.at(i)] = {(int64_t)j.at(i + 1), (int64_t)j.at(i + 2), (int64_t)j.at(i + 3), j.at(i + 4)};
        auto t = std::chrono::steady_clock::now();
        roads_year(w, r, w.y);
        ms += ms_since(t), n++;
        compare(c, w, g, name);
        compare(c, r, g["out/rng"], name);
        std::vector<double> left;
        for (int64_t s = 0; s < w.S; s++)
            if (w.work[s].made >= 0) left.insert(left.end(), {(double)s, (double)w.work[s].made, (double)w.work[s].cell, (double)w.work[s].since, w.work[s].built});
        c.same(name + " 造りかけ", left.data(), left.size(), "f8", g["out/work"]);
        c.same(name + " 段階の記録", w.road_log.data(), w.road_log.size(), "i8", g["out/log"]);
        c.same(name + " まとめ", w.road_stat.data(), w.road_stat.size(), "f8", g["out/stat"]);
        c.same(name + " 開通", w.road_open.data(), w.road_open.size(), "f8", g["out/open"]);
    }
    printf("    街道の1年: 平均 %.3f ミリ秒（%.0f 回）\n", ms / n, n);
}

void test_way(Check& c) {
    double ms = 0, asked = 0;
    for (auto& f : files("way_")) {
        Gold g = load(f);
        State w = open(g);
        sea_links(w);
        std::vector<int32_t> out(w.K);
        const Array &q = g["ask"], &p = g["path"];                  // 問い: 国の側の表の番号, 自分の側, 今のマス, 行き先, 道の長さ
        int64_t at = 0, total = 0;
        for (int64_t i = 0; i < q.shape[0]; i++) total += (int64_t)q.at(i * 5 + 4);
        if (total != p.size()) throw std::runtime_error("道の見本の長さが合わない");
        for (int64_t i = 0; i < q.shape[0]; i++) {
            auto v = [&](int k) { return (int)q.at(i * 5 + k); };
            auto t = std::chrono::steady_clock::now();
            int n = army_way(w, g["side"].as<int8_t>() + v(0) * w.S, v(1), v(2), v(3), 900, out.data());
            ms += ms_since(t), asked++;
            std::string name = f.stem().string() + " " + std::to_string(i) + "本目";
            c.number(name + " の長さ", n, v(4), 0);
            for (int k = 0; k < std::min(n, v(4)); k++) c.number(name, out[k], p.at(at + k), 0);
            at += v(4);
        }
    }
    printf("    道探し1回: 平均 %.4f ミリ秒（%.0f 回）\n", ms / asked, asked);
}
