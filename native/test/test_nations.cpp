// 国の歴史の関数: 見本の入る前の状態から計算し、出た後の状態と比べる
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

#include "gold.h"
#include "parts.h"

// 見本の中の、head で始まるもの。名前からは head を除く
static Store part(const Store& g, const std::string& head) {
    Store r;
    for (auto i = g.lower_bound(head); i != g.end() && i->first.rfind(head, 0) == 0; ++i) r[i->first.substr(head.size())] = i->second;
    return r;
}
static std::string text(const Array& a) { return {a.bytes.begin(), a.bytes.end()}; }
static Say say(const Store& g, const std::string& name) {
    Say r;
    r.num = g.at(name).list<double>();
    std::string t = text(g.at(name + ".t"));
    for (size_t i = 0; i < t.size();) {
        size_t j = t.find('\0', i);
        r.text.push_back(t.substr(i, j - i)), i = j + 1;
    }
    return r;
}
static void same(Check& c, const std::string& what, const Say& got, const Say& want) {
    c.number(what + " の数の個数", got.num.size(), want.num.size(), 0);
    for (size_t i = 0; i < std::min(got.num.size(), want.num.size()); i++) c.number(what + "[" + std::to_string(i) + "]", got.num[i], want.num[i]);
    c.number(what + " の文の個数", got.text.size(), want.text.size(), 0);
    for (size_t i = 0; i < std::min(got.text.size(), want.text.size()); i++)
        if (got.text[i] != want.text[i]) c.number(what + "「" + got.text[i] + "」（見本「" + want.text[i] + "」）", 1, 0);
}

// まだ C++ にない関数が呼ばれたら、見本の記録から、同じ名前のつぎの呼び出しを探す。引数と乱数の状態を比べ、変わった項目を状態に入れて、戻り値を返す
struct Replay {
    Check& c;
    const Store& g;
    std::string file;
    int at = 0;
    std::string skipped;
};
static Replay* replay;
static Say play(State& w, const std::string& name, const Say& args) {
    Replay& r = *replay;
    for (;; r.at++) {
        char head[16];
        snprintf(head, sizeof head, "call/%04d/", r.at);
        Store q = part(r.g, head);
        if (q.empty()) throw std::runtime_error(r.file + ": " + name + " の呼び出しが、見本の記録にない（記録は全部で " + std::to_string(r.at) + "）" + r.skipped);
        if (text(q["name"]) != name) {
            r.skipped += "\n      呼ばれなかった記録: " + std::to_string(r.at) + " " + text(q["name"]);
            continue;
        }
        std::string what = r.file + " " + std::to_string(r.at) + "番目の呼び出し " + name;
        same(r.c, what, args, say(q, "args"));
        Store now = part(q, "at/");
#define F(name, path)                                                                                                            \
    {                                                                                                                            \
        uint64_t s[6];                                                                                                           \
        w.name.save(s);                                                                                                          \
        if (memcmp(s, now.at(path).bytes.data(), sizeof s)) r.c.number(what + " のときの乱数 " path " の状態", 1, 0); \
    }
        RNGS(F)
#undef F
        w.patch(part(q, "set/"));
        r.at++;
        return say(q, "ret");
    }
}

static double ms_since(std::chrono::steady_clock::time_point t) { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count(); }

std::vector<std::pair<std::string, Part::Run>>& Part::all() {
    static std::vector<std::pair<std::string, Run>> v;
    return v;
}
Part::Part(const char* name, Run run) { all().push_back({name, std::move(run)}); }

void test_part(Check& c, const std::string& part_name, const Part::Run& run) {
    double ms = 0, n = 0;
    for (auto& f : files(part_name + "_")) {
        Store g = load_store(f), want = part(g, "in/");
        State w(want);
        for (auto& [k, a] : part(g, "out/")) want[k] = a;               // out/ には、変わった項目だけが入っている
        auto t = std::chrono::steady_clock::now();
        Say args = say(g, "args");
        int bad = c.bad;
        Replay now{c, g, name_of(f)};
        replay = &now, on_outside = play;
        Say r = run(w, args);
        ms += ms_since(t), n++;
        c.states(name_of(f), w.save(), want);
        same(c, name_of(f) + " 戻り値", r, say(g, "ret"));
        if (c.bad > bad && !now.skipped.empty()) printf("    %s%s\n", now.file.c_str(), now.skipped.c_str());
    }
    printf("    %s: 平均 %.3f ミリ秒（%.0f 回）\n", part_name.c_str(), ms / n, n);
}

// 地形などから作った、はじめの状態
void test_begin(Check& c) {
    for (auto& f : files("begin_")) {
        Store g = load_store(f);
        c.states(name_of(f), nations::begin(part(g, "in/"))->save(), part(g, "out/"), true);
    }
}

// 始めから通しで計算した歴史。見本にある年の状態を、全部のビットまで比べる
void test_history(Check& c) {
    for (auto& f : files("history_")) {
        Store g = load_store(f), all = part(g, "out/");
        auto w = nations::begin(part(g, "in/"));
        double ms = 0;
        int y = 0;
        for (auto i = all.begin(); i != all.end() && !c.bad; i = all.lower_bound(i->first.substr(0, 4) + "0")) {
            const std::string year = i->first.substr(0, 4);
            auto t = std::chrono::steady_clock::now();
            for (; y <= std::stoi(year); y++) nations::step(*w, y);
            ms += ms_since(t);
            c.states(name_of(f) + " " + year + "年", w->save(), part(all, year + "/"), true);
        }
        printf("    %s: %d年まで、%.2f 秒\n", name_of(f).c_str(), y - 1, ms / 1000);
    }
}

// 状態を読んで、そのまま書いて、元と同じか
void test_state(Check& c) {
    for (auto& f : files("state_")) {
        Store want = part(load_store(f), "in/");
        c.states(name_of(f), State(want).save(), want, true);
    }
}

static Part roads_year("roads.year", [](State& w, Say& a) { return roads::year(w, a.i()), Say(); });
static Part roads_opened("roads.opened", [](State& w, Say& a) {
    int64_t s = a.i(), c = a.i();
    double km = a.f();
    int64_t n = a.i(), why = a.i();
    return roads::opened(w, s, c, km, n, why, a.i()), Say();
});
static Part season_quarter("season.quarter", [](State& w, Say& a) { return season::quarter(w, a.i()), Say(); });

void test_way(Check& c) {
    double ms = 0, asked = 0;
    for (auto& f : files("way_")) {
        Store g = load_store(f);
        State w(part(g, "in/"));
        std::vector<int32_t> out(w.K);
        const Array &q = g["ask"], &p = g["path"];                  // 問い: 国の側の表の番号, 自分の側, 今のマス, 行き先, 道の長さ
        int64_t at = 0, total = 0;
        for (int64_t i = 0; i < q.shape[0]; i++) total += (int64_t)q.at(i * 5 + 4);
        if (total != p.size()) throw std::runtime_error("道の見本の長さが合わない");
        for (int64_t i = 0; i < q.shape[0]; i++) {
            auto v = [&](int k) { return (int)q.at(i * 5 + k); };
            auto t = std::chrono::steady_clock::now();
            int n = armies::way(w, g["side"].as<int8_t>() + v(0) * w.S, v(1), v(2), v(3), 900, out.data());
            ms += ms_since(t), asked++;
            std::string name = name_of(f) + " " + std::to_string(i) + "本目";
            c.number(name + " の長さ", n, v(4), 0);
            for (int k = 0; k < std::min(n, v(4)); k++) c.number(name, out[k], p.at(at + k), 0);
            at += v(4);
        }
    }
    printf("    道探し1回: 平均 %.4f ミリ秒（%.0f 回）\n", ms / asked, asked);
}
