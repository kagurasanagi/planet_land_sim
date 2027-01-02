#include "state.h"

#include <cstring>
#include <stdexcept>

namespace {
template <class T> constexpr bool is_scalar = std::is_arithmetic_v<T>;
template <class T> struct is_array : std::false_type {};
template <class T, size_t N> struct is_array<std::array<T, N>> : std::true_type {};

// 1行の項目を、順に f(名前, 値) へ渡す
template <class T, class F> void visit(T& row, F&& f) {
    using U = std::remove_const_t<T>;
    if constexpr (is_scalar<U>)
        f("", row);
    else if constexpr (is_array<U>::value)
        for (auto& v : row) f("", v);
    else
        const_cast<U&>(row).each(f);
}

Array empty(const char* type, std::vector<int64_t> shape) { return {type, std::move(shape), {}}; }
template <class T> void push(Array& a, T v) { a.bytes.insert(a.bytes.end(), (const char*)&v, (const char*)&v + sizeof v); }

// ---- 表 → 配列 -------------------------------------------------------------
struct Save {
    Store d;

    template <class T> void put(const std::string& n, const std::vector<T>& v, std::vector<int64_t> shape = {}) {
        Array a = empty(code<T>(), shape.empty() ? std::vector<int64_t>{(int64_t)v.size()} : shape);
        a.bytes.assign((const char*)v.data(), (const char*)(v.data() + v.size()));
        d[n] = std::move(a);
    }
    void base(const std::string& n, int64_t b) {
        if (b) d[n + ".base"] = empty("i8", {}), push(d[n + ".base"], b);
    }

    // 1行ずつの数を、2次元の配列にする。小数の項目があれば、全部を小数で持つ
    template <class... T, class Rows> void matrix(const std::string& n, const Rows& rows) {
        int64_t cols = 0;
        bool real = false;
        std::tuple<T...> blank{};
        std::apply([&](auto&... r) { (visit(r, [&](const char*, auto& v) { cols++, real |= std::is_floating_point_v<std::remove_cvref_t<decltype(v)>>; }), ...); }, blank);
        Array a = empty(real ? "f8" : "i8", {(int64_t)rows.size(), cols});
        for (auto& row : rows) {
            auto one = [&](const char*, auto& v) { real ? push(a, (double)v) : push(a, (int64_t)v); };
            if constexpr (sizeof...(T) == 1)
                visit(row, one);
            else
                visit(row.first, one), visit(row.second, one);
        }
        if (cols == 1 && sizeof...(T) == 1) a.shape = {(int64_t)rows.size()};
        d[n] = std::move(a);
    }
    template <class T> void rows(const std::string& n, const std::vector<T>& v) { matrix<T>(n, v); }
    template <class T> void rows(const std::string& n, const Log<T>& v) { matrix<T>(n, v.rows), base(n, v.base); }
    template <class K, class V> void dict(const std::string& n, const Dict<K, V>& v) { matrix<K, V>(n, v.items); }

    // 項目ごとに1つの配列にする
    template <class T, class Get> void columns(const std::string& n, size_t count, Get get) {
        auto add = [&](const char* name, auto& v, bool blank) {
            using U = std::remove_cvref_t<decltype(v)>;
            std::string p = n + "." + name;
            auto one = [&](const std::string& q, const char* type) -> Array& {
                if (blank) d[q] = empty(type, {(int64_t)count});
                return d[q];
            };
            if constexpr (is_scalar<U>) {
                Array& a = one(p, code<U>());
                if (!blank) push(a, v);
            } else {
                Array& k = one(p + ".n", "i8");
                using V = typename U::value_type;
                Array& a = one(p, std::is_same_v<V, std::pair<int64_t, double>> ? "f8" : "i8");
                if (blank) {
                    a.shape = {0};
                    if constexpr (!is_scalar<V>) a.shape.push_back(2);
                    return;
                }
                push(k, (int64_t)v.size());
                a.shape[0] += v.size();
                for (auto& x : v)
                    if constexpr (is_scalar<V>) push(a, x);
                    else if constexpr (is_array<V>::value) push(a, x[0]), push(a, x[1]);
                    else push(a, (double)x.first), push(a, x.second);
            }
        };
        T blank{};
        blank.each([&](const char* name, auto& v) { add(name, v, true); });
        for (size_t i = 0; i < count; i++) const_cast<T&>(get(i)).each([&](const char* name, auto& v) { add(name, v, false); });
    }
    template <class T> void records(const std::string& n, const std::vector<T>& v) {
        columns<T>(n, v.size(), [&](size_t i) -> const T& { return v[i]; });
    }
    template <class T> void maybe(const std::string& n, const std::optional<T>& v) {
        columns<T>(n, v.has_value(), [&](size_t) -> const T& { return *v; });
    }
    template <class T> void table(const std::string& n, const Dict<int64_t, T>& v) {
        Ints key;
        for (auto& x : v.items) key.push_back(x.first);
        put(n + ".key", key);
        columns<T>(n, v.size(), [&](size_t i) -> const T& { return v.items[i].second; });
    }
    void hosts(const std::string& n, const Dict<int64_t, std::array<std::vector<std::shared_ptr<Host>>, 2>>& v) {
        Ints key;
        std::vector<const Host*> all;
        for (auto& [w, side] : v.items) {
            key.push_back(w);
            for (auto& s : side)
                for (auto& h : s) all.push_back(h.get());
        }
        put(n + ".key", key);
        columns<Host>(n, all.size(), [&](size_t i) -> const Host& { return *all[i]; });
    }

    template <int H, class... T> void runs(const std::string& n, const Runs<H, T...>& v) {
        matrix<std::array<int64_t, H + 1>>(n + ".n", v.rows);
        d[n + ".n"].shape = {(int64_t)v.rows.size(), H + 1};
        int i = 0;
        std::apply([&](auto&... a) { (put(n + "." + std::to_string(i++), a), ...); }, v.data);
        base(n, v.base);
    }
    void texts(const std::string& n, const std::vector<std::pair<std::string, int64_t>>& v) {
        Array a = empty("u1", {0});
        std::vector<int64_t> k;
        for (auto& [t, x] : v) a.bytes.insert(a.bytes.end(), t.begin(), t.end()), k.push_back(t.size()), k.push_back(x);
        a.shape = {(int64_t)a.bytes.size()};
        d[n] = std::move(a);
        put(n + ".n", k, {(int64_t)v.size(), 2});
    }
    void text(const std::string& n, const Log<Why>& v) {
        std::vector<std::pair<std::string, int64_t>> q;
        for (auto& x : v.rows) q.push_back({x.text, x.luck});
        texts(n, q), base(n, v.base);
    }
    void counts(const std::string& n, const Dict<std::string, int64_t>& v) { texts(n, v.items); }

    template <class T> void args(const std::string& n, const std::vector<T>& v) {
        Ints k;
        std::vector<double> a;
        for (auto& x : v) k.push_back(x.args.size()), a.insert(a.end(), x.args.begin(), x.args.end());
        put(n + ".n", k), put(n + ".args", a);
    }
    void plans(const std::string& n, const std::array<std::vector<Plan_>, 12>& v) {
        std::vector<std::array<int64_t, 4>> r;
        std::vector<Plan_> all;
        for (int m = 0; m < 12; m++)
            for (auto& p : v[m]) r.push_back({m, p.s, p.made, p.act}), all.push_back(p);
        rows(n, r), args(n, all);
    }
    void acts(const std::string& n, const std::vector<Act>& v) {
        Ints r;
        for (auto& x : v) r.push_back(x.act);
        put(n, r), args(n, v);
    }
    void takes(const std::string& n, const std::array<std::vector<Take>, 12>& v) {
        std::vector<std::array<int64_t, 5>> r;
        for (int m = 0; m < 12; m++)
            for (auto& t : v[m]) r.push_back({m, t.cell, t.by, t.from, t.war});
        rows(n, r);
    }
};

// ---- 配列 → 表 -------------------------------------------------------------
struct Load {
    const Store& d;

    // d に、この表の一部でもあるか。あれば、いまの中身を捨てて読み直す
    template <class T> bool fresh(const std::string& n, T& v) const {
        auto i = d.lower_bound(n);
        while (i != d.end() && i->first.rfind(n, 0) == 0 && i->first.size() > n.size() && i->first[n.size()] != '.') ++i;
        if (i == d.end() || i->first.rfind(n, 0) != 0) return false;
        v = {};
        return true;
    }

    const Array* get(const std::string& n) const {
        auto i = d.find(n);
        return i == d.end() ? nullptr : &i->second;
    }
    void base(const std::string& n, int64_t& b) const {
        if (auto a = get(n + ".base")) b = (int64_t)a->at(0);
    }
    static double num(const Array& a, int64_t i) { return a.type == "f8" ? a.as<double>()[i] : (double)a.as<int64_t>()[i]; }

    template <class F> void each_row(const std::string& n, F f) const {          // f(行の番号, つぎの数を返す関数)
        auto a = get(n);
        if (!a || !a->shape[0]) return;
        int64_t at = 0;
        for (int64_t i = 0; i < a->shape[0]; i++) f([&](const char*, auto& v) { v = (std::remove_reference_t<decltype(v)>)num(*a, at++); });
        if (at != a->size()) throw std::runtime_error(n + ": 1行の項目の数が合わない");
    }
    template <class T> void rows(const std::string& n, std::vector<T>& v) const {
        if (!fresh(n, v)) return;
        each_row(n, [&](auto f) { v.emplace_back(), visit(v.back(), f); });
    }
    template <class T> void rows(const std::string& n, Log<T>& v) const {
        if (fresh(n, v)) rows(n, v.rows), base(n, v.base);
    }
    template <class K, class V> void dict(const std::string& n, Dict<K, V>& v) const {
        if (!fresh(n, v)) return;
        each_row(n, [&](auto f) {
            K k{};
            V x{};
            visit(k, f), visit(x, f);
            v[k] = x;
        });
    }

    template <class T> std::vector<T> columns(const std::string& n) const {
        std::vector<T> r;
        T blank{};
        const char* first = nullptr;
        blank.each([&](const char* name, auto&) { if (!first) first = name; });
        auto head = get(n + "." + first + ".n");
        if (!head) head = get(n + "." + first);
        if (!head) return r;
        r.resize(head->shape[0]);
        std::map<std::string, int64_t> at;
        for (size_t i = 0; i < r.size(); i++)
            r[i].each([&](const char* name, auto& v) {
                using U = std::remove_cvref_t<decltype(v)>;
                std::string p = n + "." + name;
                const Array& a = d.at(p);
                if constexpr (is_scalar<U>)
                    v = (U)a.at(i);
                else {
                    using V = typename U::value_type;
                    int64_t& j = at[p];
                    for (int64_t k = d.at(p + ".n").as<int64_t>()[i]; k--; j++)
                        if constexpr (is_scalar<V>) v.push_back(a.as<int64_t>()[j]);
                        else if constexpr (is_array<V>::value) v.push_back({a.as<int64_t>()[2 * j], a.as<int64_t>()[2 * j + 1]});
                        else v.push_back({(int64_t)a.as<double>()[2 * j], a.as<double>()[2 * j + 1]});
                }
            });
        return r;
    }
    template <class T> void records(const std::string& n, std::vector<T>& v) const {
        if (fresh(n, v)) v = columns<T>(n);
    }
    template <class T> void maybe(const std::string& n, std::optional<T>& v) const {
        if (!fresh(n, v)) return;
        auto r = columns<T>(n);
        if (!r.empty()) v = r[0];
    }
    template <class T> void table(const std::string& n, Dict<int64_t, T>& v) const {
        if (!fresh(n, v)) return;
        auto r = columns<T>(n);
        for (size_t i = 0; i < r.size(); i++) v[d.at(n + ".key").as<int64_t>()[i]] = std::move(r[i]);
    }
    void hosts(const std::string& n, Dict<int64_t, std::array<std::vector<std::shared_ptr<Host>>, 2>>& v) const {
        if (!fresh(n, v)) return;
        if (auto k = get(n + ".key"))
            for (int64_t w : k->list<int64_t>()) v[w];
        for (auto& h : columns<Host>(n)) v[h.w][h.side - 1].push_back(std::make_shared<Host>(h));
    }

    template <int H, class... T> void runs(const std::string& n, Runs<H, T...>& v) const {
        if (!fresh(n, v)) return;
        rows(n + ".n", v.rows), base(n, v.base);
        int i = 0;
        std::apply([&](auto&... a) { (list(n + "." + std::to_string(i++), a), ...); }, v.data);
    }
    template <class T> void list(const std::string& n, std::vector<T>& v) const {
        auto a = get(n);
        if (!a) return;
        if (!a->size()) return v.clear();                            // 空の配列は、型を問わない（Python の None など）
        if (sizeof(T) * a->size() != a->bytes.size() || (a->type != code<T>() && a->type != "b1")) throw std::runtime_error(n + " の型が違う: " + a->type);
        v = a->list<T>();
    }
    std::vector<std::pair<std::string, int64_t>> texts(const std::string& n) const {
        std::vector<std::pair<std::string, int64_t>> r;
        auto k = get(n + ".n");
        if (!k) return r;
        const char* p = d.at(n).bytes.data();
        for (int64_t i = 0; i < k->shape[0]; i++) {
            int64_t len = k->as<int64_t>()[2 * i];
            r.push_back({std::string(p, p + len), k->as<int64_t>()[2 * i + 1]});
            p += len;
        }
        return r;
    }
    void text(const std::string& n, Log<Why>& v) const {
        if (!fresh(n, v)) return;
        for (auto& [t, l] : texts(n)) v.add({t, l});
        base(n, v.base);
    }
    void counts(const std::string& n, Dict<std::string, int64_t>& v) const {
        if (!fresh(n, v)) return;
        for (auto& [t, k] : texts(n)) v[t] = k;
    }

    template <class T> void args(const std::string& n, std::vector<T>& v) const {
        if (v.empty()) return;
        const int64_t* k = d.at(n + ".n").as<int64_t>();
        const double* a = d.at(n + ".args").as<double>();
        for (size_t i = 0; i < v.size(); a += k[i++]) v[i].args.assign(a, a + k[i]);
    }
    void plans(const std::string& n, std::array<std::vector<Plan_>, 12>& v) const {
        if (!fresh(n, v)) return;
        std::vector<std::array<int64_t, 4>> r;
        rows(n, r);
        std::vector<Plan_> all;
        for (auto& x : r) all.push_back({x[1], x[2], x[3], {}});
        args(n, all);
        for (size_t i = 0; i < r.size(); i++) v[r[i][0]].push_back(all[i]);
    }
    void acts(const std::string& n, std::vector<Act>& v) const {
        if (!fresh(n, v)) return;
        Ints r;
        list(n, r);
        for (int64_t x : r) v.push_back({x, {}});
        args(n, v);
    }
    void takes(const std::string& n, std::array<std::vector<Take>, 12>& v) const {
        if (!fresh(n, v)) return;
        std::vector<std::array<int64_t, 5>> r;
        rows(n, r);
        for (auto& x : r) v[x[0]].push_back({x[1], x[2], x[3], x[4]});
    }
};

// 行の並びと辞書の一覧。Save と Load の両方が使う
template <class W, class IO> void tables(W& w, IO& io) {
    io.rows("free", w.free), io.rows("events", w.events), io.text("whys", w.whys), io.rows("evm", w.evm), io.dict("states", w.states), io.plans("agenda", w.agenda), io.counts("causes", w.causes);
    io.rows("forms_log", w.forms_log), io.rows("caps_log", w.caps_log), io.runs("log", w.log), io.runs("held_log", w.held_log), io.runs("series", w.series), io.runs("pop_log", w.pop_log);
    io.rows("eco.world", w.eco_world), io.maybe("eco.plague", w.eco_plague);
    io.rows("folk.par_", w.folk_par_), io.rows("folk.age_", w.folk_age_), io.runs("folk.log", w.folk_log);
    io.rows("court.people", w.court_people), io.rows("court.houses", w.court_houses), io.rows("rulers.reign", w.rulers_reign), io.rows("rulers.dynasty", w.rulers_dynasty);
    io.table("wars.id", w.wars_id), io.rows("wars.free", w.wars_free), io.takes("wars.soon", w.wars_soon), io.dict("wars.odds", w.wars_odds), io.dict("wars.claim", w.wars_claim), io.rows("wars.pay", w.wars_pay);
    io.rows("wars.wlog", w.wars_wlog), io.rows("wars.pacts", w.wars_pacts), io.dict("wars.open", w.wars_open), io.table("wars.plot", w.wars_plot);
    io.runs("faith.log", w.faith_log), io.rows("faith.slog", w.faith_slog);
    io.dict("roads.work", w.roads_work), io.runs("roads.log", w.roads_log), io.rows("roads.stat", w.roads_stat);
    io.hosts("armies.at", w.armies_at), io.table("armies.mine", w.armies_mine), io.rows("armies.hosts", w.armies_hosts), io.rows("armies.track", w.armies_track), io.rows("armies.taken", w.armies_taken), io.acts("armies.after", w.armies_after);
    io.runs("armies.guards", w.armies_guards), io.records("armies.battles", w.armies_battles);
    io.rows("unions.units", w.unions_units), io.runs("unions.log", w.unions_log), io.dict("unions.heir", w.unions_heir), io.rows("unions.freed", w.unions_freed);
    io.dict("church.ban", w.church_ban), io.rows("church.log", w.church_log);
}

int64_t length(const Store& d, const char* n) {
    auto i = d.find(n);
    if (i == d.end()) throw std::runtime_error(std::string("状態に ") + n + " がない");
    return i->second.shape[0];
}
}  // namespace

State::State(int64_t cells, int64_t seats, int64_t edges, int64_t seas) : K(cells), S(seats), E(edges), N(seas) {
    auto room = [&](void** p, std::initializer_list<int64_t> shape, size_t bytes) {
        int64_t m = 1;
        for (int64_t x : shape) m *= x;
        room_.emplace_back(m * bytes + 1);
        *p = room_.back().data();
    };
#define F(T, name, path, ...) room((void**)&name, {__VA_ARGS__}, sizeof(T));
    FIELDS(F)
#undef F
}

State::State(const Store& d) : State(length(d, "own"), length(d, "alive"), length(d, "EI"), length(d, "SI")) {
    patch(d);
    sea_links(*this);
}

void State::patch(const Store& d) {
    auto get = [&](const char* n) {
        auto i = d.find(n);
        return i == d.end() ? nullptr : &i->second;
    };
#define F(T, name, path, ...)                                                                                                                    \
    if (auto a = get(path)) {                                                                                                                       \
        int64_t m = 1;                                                                                                                              \
        for (int64_t x : std::initializer_list<int64_t>{__VA_ARGS__}) m *= x;                                                                       \
        if (a->type != code<T>() || a->size() != m) throw std::runtime_error(path " の型か大きさが、fields.h と違う: " + a->type + " " + std::to_string(a->size())); \
        memcpy(name, a->bytes.data(), a->bytes.size());                                                                                             \
    }
    FIELDS(F)
#undef F
    Load io{d};
#define F(T, name, path) io.list(path, name);
    LISTS(F)
#undef F
#define F(T, name, path) \
    if (auto a = get(path)) name = (T)a->at(0);
    NUMBERS(F)
#undef F
#define F(name, path) \
    if (auto a = get(path)) name.load(a->as<uint64_t>());
    RNGS(F)
#undef F
    tables(*this, io);
}

Store State::save() const {
    Save io;
#define F(T, name, path, ...)                                                                             \
    {                                                                                                        \
        Array a{code<T>(), {__VA_ARGS__}, {}};                                                            \
        a.bytes.assign((const char*)name, (const char*)(name + a.size()));                                   \
        io.d[path] = std::move(a);                                                                           \
    }
    FIELDS(F)
#undef F
#define F(T, name, path) io.put(path, name), io.d[path].type = code<std::conditional_t<sizeof(T) == 1, bool, T>>();
    LISTS(F)
#undef F
#define F(T, name, path) io.d[path] = empty(code<T>(), {}), push(io.d[path], name);
    NUMBERS(F)
#undef F
#define F(name, path)                     \
    {                                     \
        std::vector<uint64_t> s(6);       \
        name.save(s.data());              \
        io.put(path, s);                  \
    }
    RNGS(F)
#undef F
    tables(*this, io);
    io.d["series.0"].shape = {(int64_t)std::get<0>(series.data).size() / 20, 20};           // 国の記録は1行20個、となり合う国の組は2行
    io.d["wars.pairs"].shape = {2, (int64_t)wars_pairs.size() / 2};
    for (auto [n, v] : {std::pair{"K", K}, {"S", S}}) io.d[n] = empty("i8", {}), push(io.d[n], v);
    return std::move(io.d);
}

void State::later(int64_t s, ActNo act, std::vector<double> args, int m) {
    if (m < 0) m = (int)rng.integers(12);
    agenda[m].push_back({s, s >= 0 ? made[s] : 0, act, std::move(args)});
}
