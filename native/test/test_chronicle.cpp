// 名前と年表。見本（tools/golden_d.py）と1文字も違わないかと、名前の決まりが守られているか
#include <chrono>
#include <set>

#include "chronicle.h"
#include "forms.h"
#include "gold.h"
#include "nouns.h"
#include "samurai.h"
#include "setting.h"

namespace {
using Clock = std::chrono::steady_clock;
double since(Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); }

Store inside(const Store& s, const std::string& head) {           // 名前が head で始まるもの。head は除く
    Store r;
    for (auto i = s.lower_bound(head); i != s.end() && i->first.starts_with(head); ++i) r[i->first.substr(head.size())] = i->second;
    return r;
}
std::string line(const names::Name& n) { return n.text + "|" + n.yomi + "|" + n.mean + "|" + n.roman + "|" + n.mod + "|" + n.head + "|" + std::to_string(n.lang); }
std::string join(const Texts& v) {
    std::string r;
    for (auto& x : v) r += (r.empty() ? "" : " ") + x;
    return r;
}
template <class... T> std::string row(const T&... v) {            // 「|」でつなぐ
    std::string r;
    auto put = [&](const auto& x) {
        if constexpr (std::is_arithmetic_v<std::decay_t<decltype(x)>>) r += std::to_string(x) + "|";
        else r += std::string(x) + "|";
    };
    (put(v), ...);
    r.pop_back();
    return r;
}

// 名づけの関数を、でたらめな言語の移り変わりで呼ぶ。歴史の中ではめったに通らない所も確かめるため（tools/golden_d.py の mix）
Texts mix(Chronicle& C) {
    Texts r;
    Ints ts;
    Set used;
    std::vector<names::Name> old;
    for (auto& x : C.tongues.items) ts.push_back(x.first);
    for (int i = 0; i < 3000; i++) {
        Rng g = C.N->rng({90, i});
        auto& a = *C.tongues.find(pick(g, ts));
        auto& b = *C.tongues.find(pick(g, ts));
        std::vector<names::Spoken> way;
        for (int q = 0; q < 4; q++) way.push_back({q * 100, pick(g, ts), g.random(), g.random()});
        const std::string kind = split("港 川 山 野")[g.integers(4)];
        const double stay = 2 * g.random() - 1;
        auto h = C.N->history(way, [&](const tongues::Tongue& t, Rng& g) { return C.N->town(t, g, kind, in(used)); }, stay, g);
        used.insert(h[0].n.text);
        const names::Name folk = C.N->folk(b, g, in(used));
        names::Founding f;
        f.folk = &folk, f.town = &h.back().n, f.used = in(used);
        f.living = [](const std::string&) { return false; }, f.folks = [&](const std::string& x) { return x == folk.text; };
        if (!old.empty())
            for (int64_t n = g.integers(3); n--;) f.kin.push_back(pick(g, old));
        if (!f.kin.empty() && g.random() < 0.5) f.side[f.kin[0].text] = {"東:ひがし", "西:にし"};
        old.push_back(C.N->land(b, g, f));
        for (auto& [y, n, how] : h) r.push_back(row(y, how, line(n)));
        r.push_back(line(folk)), r.push_back(line(old.back()));
        const auto x = C.N->person(b, g), y = C.N->person(b, g, true), z = C.N->faith(a, g, i % 2);
        r.push_back(row(x.first, x.second, y.first, y.second, z.first, z.second));
    }
    return r;
}

// 見本と同じ並びの、全部の名前
std::map<std::string, Texts> dump(Chronicle& C, const State& w, const Json& meta) {
    std::map<std::string, Texts> r;
    for (auto& [k, x] : C.tongues.items) {
        Texts words, kanji;
        for (auto& [c, v] : x.words.items) words.push_back(c + "=" + v);
        for (auto& [c, v] : x.kanji) kanji.push_back(c + "=" + v);
        r["tongues"].push_back(row(k, x.name, x.family, x.seat, x.kind, join(x.rules), join(words), join(kanji)));
    }
    for (auto& [k, v] : C.family) r["family"].push_back(row(k, v));
    for (auto& n : C.fname) r["folk"].push_back(line(n));
    for (size_t i = 0; i < C.creed.size(); i++) r["creed"].push_back(row(C.creed[i].first, C.creed[i].second, C.pope[i]));
    for (auto& [u, h] : C.sname)
        for (auto& [y, n] : h) r["state"].push_back(row(u, y, line(n)));
    for (size_t i = 0; i < C.rname.size(); i++) r["ruler"].push_back(row(C.rname[i].name, C.rname[i].house, C.read(i), C.title(i), C.ruler_at(w.rulers_reign[i].uid, w.rulers_reign[i].from)));
    for (size_t i = 0; i < C.oname.size(); i++) r["courtier"].push_back(row(C.oname[i].name, C.oname[i].house, C.read(i, true), C.officer(i)));
    r["battle"] = C.bname;
    for (int64_t k = 0; k < w.K; k++)
        for (auto& [y, n, how] : C.town(k)) r["town"].push_back(row(k, y, how, line(n)));
    static const Texts H = split("山 砂 海 川 湖 氷 森 沼 国 島 野"), S = split("山脈 砂漠 海 川 湖 氷床 森 湿原 高原 島 平原");
    Set used;
    for (int64_t i = 0; i < w.K; i += 5) {                        // 地形の名
        const size_t q = i / 5 % H.size();
        auto make = [&](const tongues::Tongue& t, Rng& g) {
            auto n = C.N->feature(t, g, H[q], in(used));
            used.insert(n.text);
            return n;
        };
        Rng g = C.N->rng({6, i});
        auto stay = names::STAY.find(S[q]);
        for (auto& [y, n, how] : C.N->history(C.line(i), make, stay == names::STAY.end() ? -1.8 : stay->second, g)) r["place"].push_back(row(i, y, how, names::label(n, S[q]), line(n)));
    }
    r["meta"] = {meta.dump()};
    r["mix"] = mix(C);
    return r;
}

void same_lines(Check& c, const std::string& what, const Texts& got, const Array& want) {
    std::string_view s(want.bytes.data(), want.bytes.size());
    Texts w;
    for (size_t i = 0; want.size() && i <= s.size();) {
        const size_t j = std::min(s.find('\n', i), s.size());
        w.emplace_back(s.substr(i, j - i)), i = j + 1;
    }
    int bad = got.size() != w.size();
    if (bad) printf("    %s: %zu 行（見本は %zu 行）\n", what.c_str(), got.size(), w.size());
    for (size_t i = 0; i < std::min(got.size(), w.size()); i++)
        if (c.seen++; got[i] != w[i] && ++bad <= 3) {
            size_t k = 0;
            while (k < got[i].size() && got[i][k] == w[i][k]) k++;
            while (k && ((unsigned char)got[i][k] & 0xc0) == 0x80) k--;      // 文字の途中で切らない
            printf("    %s %zu 行目、%zu バイト目から:\n      %.300s\n      見本 %.300s\n", what.c_str(), i, k, got[i].substr(k).c_str(), w[i].substr(k).c_str());
        }
    c.bad += bad;
}

struct World {                                                    // 見本の、計算が終わった状態と土地
    Store s;
    std::unique_ptr<State> st;
    Ground land;
    explicit World(Store g) : s(std::move(g)), st(std::make_unique<State>(inside(s, "in/"))) {
        auto span = [&](const char* k) { return std::span(s.at(k).as<double>(), s.at(k).size()); };
        land = {span("land/pos"), span("land/relief"), span("land/elev"), std::span(s.at("land/land").as<uint8_t>(), s.at("land/land").size())};
    }
};
struct Keep {                                                     // 終わったら、設定を元に戻す
    Setting was = HERE;
    ~Keep() { HERE = was; }
};

void gold(Check& c) {
    Keep keep;
    for (auto& f : files("chronicle_")) {
        const std::string tag = name_of(f).substr(10);
        World w(load_store(f));
        for (auto& p : files("names_" + tag + "_")) {
            const Store g = load_store(p);
            const std::string what = name_of(p);
            HERE.naming = g.at("how").at(0), HERE.people = g.at("how").at(1);
            auto t = Clock::now();
            Chronicle C(*w.st, w.land, g.at("seed").at(0));
            const double made = since(t);
            t = Clock::now();
            auto [meta, A] = C.pack(g.at("order").list<int64_t>());
            const double packed = since(t);
            const Store texts = inside(g, "text/"), want = inside(g, "A/");
            for (auto& [k, v] : dump(C, *w.st, meta)) same_lines(c, what + " " + k, v, texts.at(k));
            c.states(what, A, want, true);
            c.same(what + " par", C.tree.par.data(), C.tree.par.size(), "i8", g.at("par"));
            c.same(what + " root", C.tree.root.data(), C.tree.root.size(), "i8", g.at("root"));
            c.same(what + " age", C.tree.age.data(), C.tree.age.size(), "f8", g.at("age"));
            c.same(what + " speak", C.speak.data(), C.speak.size(), "f8", g.at("speak"));
            printf("    %s: 名づけ %.3f 秒（Python %.2f）、まとめ %.3f 秒（Python %.2f）\n", what.c_str(), made, g.at("sec").at(0), packed, g.at("sec").at(1));
        }
    }
}
Test chronicle("chronicle", gold);

// 使わない名の一覧。見本の世界では、たまたま当たらない語もあるので、中身を直に比べる
Test tables("tables", [](Check& c) {
    const Store g = load_store(files("tables_")[0]);
    for (auto [k, v] : {std::pair("AVOID", &names::AVOID), {"SECTS", &names::SECTS}, {"FAMOUS", &names::FAMOUS}, {"CLANS", &samurai::CLANS}, {"GIVEN", &samurai::GIVEN}, {"REAL", &samurai::REAL}}) {
        Texts t(v->begin(), v->end());
        std::sort(t.begin(), t.end());
        same_lines(c, k, t, g.at(k));
    }
});

// 費用の合計が一番小さい組。費用の同じ組があるときの選び方も、scipy と同じか
Test match("match", [](Check& c) {
    const Store g = load_store(files("match_")[0]);
    for (auto& [k, a] : inside(g, "cost")) {
        Ints got;
        for (auto& [i, j] : tongues::match(a.list<double>(), a.shape[0], a.shape[1])) got.push_back(i), got.push_back(j);
        c.same("組 " + k, got.data(), got.size(), "i8", g.at("pair" + k));
    }
});
}
