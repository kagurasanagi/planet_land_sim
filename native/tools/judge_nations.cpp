#include <atomic>
#include <fstream>
#include <map>
#include <mutex>
#include <numeric>
#include <thread>

#include "chronicle.h"
#include "judge.h"
#include "npz.h"
#include "parts.h"
#include "people.h"
#include "setting.h"
#include "tables.h"

namespace {
constexpr int BIG = 40;                                // 大きな国: 約50万km²

struct Goal { const char* name; double lo, hi; };
constexpr Goal GOALS[] = {{"寿命の平均", 180, 260}, {"寿命の中央値", 100, 170}, {"寿命のばらつき", 0.8, 1.1}, {"在位の平均", 12, 17}, {"戦争の長さ", 2.5, 5}, {"帝国の数", 4, 12}};

struct Mean {                                          // 平均を求める
    double s = 0, n = 0;
    void add(double v) { s += v, n++; }
    double get() const { return n ? s / n : NAN; }
};

void set_number(State& w, const std::string& path, double v) {
#define F(type, name, p) if (path == p) return (void)(w.name = (type)v);
    NUMBERS(F)
#undef F
    throw std::runtime_error("その項目はありません: " + path);
}

// 順番を保つ、名前と値の一覧。群（政体ごとの数など）は 名前/内訳 と書く
using Row = std::vector<std::pair<std::string, double>>;

Row measure(const State& w) {
    Row r;
    auto put = [&](const std::string& k, double v) { r.push_back({k, v}); };
    // 大きな国ごとの、最大の半分以上の広さを保った年数（10年ごとの記録から）
    const std::vector<float>& s = std::get<0>(w.series.data);
    std::map<int64_t, std::vector<float>> size;
    for (size_t i = 0; i < s.size(); i += 20) if ((int64_t)s[i] % 10 == 0) size[(int64_t)s[i + 1]].push_back(s[i + 2]);
    std::vector<double> life;
    for (auto& [u, v] : size) {
        const float top = *std::max_element(v.begin(), v.end());
        if (top >= BIG) life.push_back(10.0 * std::count_if(v.begin(), v.end(), [&](float x) { return x >= top / 2; }));
    }
    const double mean = life.empty() ? NAN : np_mean(life);
    double var = 0;
    for (double v : life) var += (v - mean) * (v - mean) / life.size();
    put("寿命の平均", mean), put("寿命の中央値", life.empty() ? NAN : np_median(life)), put("寿命のばらつき", std::sqrt(var) / mean);
    Mean reign, length, attack, guard;
    for (const Reign& x : w.rulers_reign) if (x.to >= 0 && x.out != 5) reign.add((double)(x.to - x.from));
    for (const Ended& x : w.wars_wlog.rows) length.add(x.to - x.from), attack.add(x.score >= 0.2), guard.add(x.score <= -0.2);
    put("在位の平均", reign.get()), put("戦争の長さ", length.get()), put("大きな国", life.size()), put("戦争", length.n), put("始めた側の勝ち", attack.get()), put("守った側の勝ち", guard.get());
    int64_t states = 0;
    for (int64_t i = 0; i < w.S; i++) states += w.alive[i] && w.n[i] >= 5;
    put("国", states), put("最大の国", *std::max_element(w.n, w.n + w.S)), put("人口百万", std::accumulate(w.eco_N, w.eco_N + w.K, 0.0) / 1e6), put("最大都市万", *std::max_element(w.eco_town, w.eco_town + w.K) / 1e4);
    // 政体ごとの、数・広さ・寿命と、同時にある帝国の数
    std::map<int64_t, std::vector<std::pair<int64_t, int64_t>>> form;
    for (const Three& x : w.forms_log.rows) form[x[0]].push_back({x[1], x[2]});
    std::vector<std::array<double, 3>> kind(12);
    for (auto& [u, v] : form) {
        const Realm& q = *w.states.find(u);
        if (q.top < 3) continue;
        auto& k = kind[v.back().second];
        k[0]++, k[1] += q.top, k[2] += (q.to >= 0 ? q.to : w.y) - q.from;
    }
    for (size_t i = 0; i < kind.size(); i++) {
        const std::string n = std::string("政体/") + SUFFIX[i];
        if (kind[i][0]) put(n + " 数", kind[i][0]), put(n + " 広さ", kind[i][1] / kind[i][0]), put(n + " 寿命", kind[i][2] / kind[i][0]);
    }
    for (int64_t y = 1500; y <= w.y; y += 500) {
        int64_t n = 0;
        for (auto& [u, v] : form) {
            const Realm& q = *w.states.find(u);
            if (q.from > y || (q.to >= 0 && q.to <= y)) continue;
            int64_t f = -1;
            for (auto [t, x] : v) if (t <= y) f = x;
            n += f == EMPIRE;
        }
        put("帝国の数/" + std::to_string(y) + "年目", n);
    }
    // 大きな戦争と会戦
    Mean big, big_a, big_d, win, lose, fewer, half, calm, per;
    for (const Ended& x : w.wars_wlog.rows) if (x.big) big.add(x.to - x.from), big_a.add(x.score >= 0.2), big_d.add(x.score <= -0.2);
    std::map<int64_t, int> wars;
    std::vector<double> men;
    int64_t kings = 0, generals = 0, turned = 0;
    for (const Battle& b : w.armies_battles) {
        men.push_back((double)(b.na + b.nb)), calm.add(b.win < 0), turned += b.turn >= 0;
        kings += ((b.da & 4) > 0) + ((b.db & 4) > 0), generals += ((b.da & 3) > 0) + ((b.db & 3) > 0);
        if (b.war >= 0) wars[b.war]++;
        if (b.win < 0) continue;
        const double n[2] = {(double)b.na, (double)b.nb}, l[2] = {(double)b.la, (double)b.lb}, ratio = n[b.win] / std::max(n[1 - b.win], 1.0);
        win.add(l[b.win] / std::max(n[b.win], 1.0)), lose.add(l[1 - b.win] / std::max(n[1 - b.win], 1.0)), fewer.add(ratio < 1);
        if (ratio < 0.5 || ratio > 2) half.add(ratio < 0.5);
    }
    for (auto& [no, n] : wars) per.add(n);
    if (!men.empty()) {
        put("大きな戦争", big.n), put("大きな戦争の長さ", big.get()), put("大きな戦争で始めた側の勝ち", big_a.get()), put("大きな戦争で守った側の勝ち", big_d.get());
        put("会戦", (double)men.size()), put("会戦のある戦争ごとの数", per.get()), put("引き分け", calm.get()), put("勝った側の損害", win.get()), put("負けた側の損害", lose.get());
        put("少ない側の勝ち", fewer.get()), put("半分以下の側の勝ち", half.get()), put("会戦の人数", np_median(men)), put("会戦で死んだ君主", kings), put("会戦で失った将軍", generals), put("寝返り", turned);
    }
    if (const auto& q = w.roads_stat.rows; !q.empty()) put("街道 万km", q.back().good / 1e4), put("荒れた道 万km", q.back().poor / 1e4), put("街道 千km²あたり km", q.back().dense), put("道のりの倍率", q.back().ease);
    std::vector<int64_t> count(std::size(KINDS)), why(tables::CB.size());
    for (const Ended& x : w.wars_wlog.rows) why[x.cb]++;
    for (const Event& e : w.events.rows) count[e.kind]++;
    for (size_t i = 0; i < why.size(); i++) put(std::string("戦争の目的/") + tables::CB[i], why[i]);
    for (size_t i = 0; i < count.size(); i++) put("出来事/" + std::string(KINDS[i]), count[i]);
    return r;
}
}  // namespace

int judge_nations(const Job& o) {
    std::ifstream f(o.folder / "setting.json", std::ios::binary);
    HERE = Setting::of(f ? std::string(std::istreambuf_iterator<char>(f), {}) : "{}");
    const Store world = load_npz(o.folder / "world.npz");
    const Fine fine(world);
    People P(fine, HERE.number(), load_npz(o.folder / "tect.npz"), load_npz(o.folder / "climate.npz"), [](const std::string& s) { fprintf(stderr, "%s\n", s.c_str()); }, {});
    const Store given = P.before_states();
    std::vector<Row> got(o.seeds.size());
    std::atomic<size_t> next = 0;
    std::mutex mu;
    std::string bad;
    {
        std::vector<std::jthread> pool;
        for (int k = 0; k < o.jobs; k++)
            pool.emplace_back([&] {
                for (size_t i; (i = next++) < o.seeds.size();) try {
                    Store in = given;
                    in["seed"] = make_array(Ints{o.seeds[i]});
                    auto st = nations::begin(in);
                    for (auto& [k, v] : o.set) set_number(*st, k, v);
                    const int64_t last = o.years >= 0 ? o.years : st->start;
                    for (int64_t y = 0; y <= last; y++) nations::step(*st, y);
                    nations::close(*st, last);
                    got[i] = measure(*st);
                } catch (const std::exception& e) {
                    std::lock_guard l(mu);
                    bad = e.what();
                }
            });
    }
    if (!bad.empty()) throw std::runtime_error(bad);
    std::vector<std::string> names;                    // 種によって、ない項目がある
    for (const Row& r : got)
        for (auto& [k, v] : r) if (std::find(names.begin(), names.end(), k) == names.end()) names.push_back(k);
    int out = 0;
    Json all = Json::object();
    for (const std::string& k : names) {
        const Goal* g = std::find_if(std::begin(GOALS), std::end(GOALS), [&](const Goal& x) { return k == x.name || k.starts_with(std::string(x.name) + "/"); });
        const bool goal = g != std::end(GOALS);
        std::string line = k + (goal ? "（目標 " : "");
        char s[80];
        if (goal) snprintf(s, sizeof s, "%g〜%g）", g->lo, g->hi), line += s;
        Json values = Json::array();
        for (size_t i = 0; i < got.size(); i++) {
            const auto v = std::find_if(got[i].begin(), got[i].end(), [&](auto& x) { return x.first == k; });
            const double x = v == got[i].end() ? 0 : v->second;
            const bool miss = goal && !(x >= g->lo && x <= g->hi);
            out += miss, values.push(x);
            snprintf(s, sizeof s, "%s %.4g%s", i ? " /" : ":", x, miss ? " ×" : ""), line += s;
        }
        all[k] = std::move(values);
        puts(line.c_str());
    }
    printf("範囲の外: %d\n", out);
    if (!o.save.empty()) {
        std::filesystem::create_directories(o.save);
        Json seeds = Json::array();
        for (int64_t s : o.seeds) seeds.push(s);
        all["種"] = std::move(seeds);
        std::ofstream(o.save / "nations.json", std::ios::binary) << all.dump();
    }
    return out;
}
