#include "engine.h"

#include <atomic>
#include <cstdio>
#include <fstream>
#include <iostream>

#include "cube.h"
#include "curve.h"
#include "finish.h"
#include "history.h"
#include "motion.h"
#include "refine.h"
#include "setting.h"
#include "world.h"
#include "writer.h"

#include <windows.h>      // near などの名前を変えてしまうので、最後に読む

namespace fs = std::filesystem;
namespace {
constexpr int CUBE_T = 512, CUBE_C = 128;             // 立方体の1面の画素数: 大地の歴史と、その気候
struct Stop {};                                       // やめるように言われた

struct Options {
    fs::path file, keep, from;
    int f = 256, fine = 1024, every = 2;
    bool story = true, input = false;
    Json set = Json::object();
};

std::string utf8(const std::wstring& w) {
    std::string s(w.size() * 3, 0);
    s.resize(WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), (int)s.size(), nullptr, nullptr));
    return s;
}
std::string read_text(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) throw std::runtime_error("開けません: " + utf8(p.wstring()));
    return {std::istreambuf_iterator<char>(f), {}};
}

class Engine {
public:
    explicit Engine(const Options& o) : o(o), w(o.file) {}
    void listen();
    void run();
    Writer& out() { return w; }

private:
    const Options& o;
    Writer w;
    std::atomic<bool> paused = false, quit = false;
    std::string events_;                              // 最後に書いた、出来事の一覧
    const std::chrono::steady_clock::time_point t0_ = std::chrono::steady_clock::now();
    std::thread th_;

    void check() {
        while (paused && !quit) Sleep(50);
        if (quit) throw Stop();
    }
    void note(const std::string& text) {
        Json j = Json::object();
        j["text"] = text;
        w.add("NOTE", std::move(j));
    }
    Say say() {
        return [this](const std::string& s) { printf("[%5.0fs] %s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0_).count(), s.c_str()), fflush(stdout); };
    }
    void grid(int f, int n);
    void frame(History& H, Motion& mot);
    Store tectonics(uint32_t seed);
    void ice_frame(Refiner& r, const std::string& label, double cool, double sea);
};

// 標準入力の命令を待つ。アプリが閉じると標準入力も閉じるので、計算もやめる
void Engine::listen() {
    th_ = std::thread([this] {
        for (std::string s; std::getline(std::cin, s);) {
            if (!s.empty() && s.back() == '\r') s.pop_back();
            if (s == "pause") paused = true;
            else if (s == "resume") paused = false;
            else if (s == "quit") break;
        }
        quit = true;
    });
    th_.detach();                                     // 読み取りは途中でやめられないので、プログラムの終わりまで待たせておく
}

// 格子から立方体への対応表。アプリはこれを使い、GPUで格子の値を絵に写す
void Engine::grid(int f, int n) {
    const Cube& c = Cube::get(f, n);
    const int64_t N = c.spot.wt.size();
    std::vector<int32_t> p[3];
    std::vector<uint16_t> wt[2];
    for (auto& v : p) v.resize(N);
    for (auto& v : wt) v.resize(N);
    parallel(N, [&](int64_t from, int64_t to) {
        for (int64_t i = from; i < to; i++) {
            const float q[3] = {c.spot.wt[i].x, c.spot.wt[i].y, c.spot.wt[i].z};
            int k[3] = {0, 1, 2};
            std::stable_sort(k, k + 3, [&](int a, int b) { return q[a] > q[b]; });          // 1つ目が一番近い点
            for (int j = 0; j < 3; j++) p[j][i] = c.spot.tri[i * 3 + k[j]];
            for (int j = 0; j < 2; j++) wt[j][i] = (uint16_t)std::nearbyint(std::clamp(q[k[j]], 0.0f, 1.0f) * 65535);
        }
    });
    Json meta = Json::object();
    meta["f"] = f, meta["cube"] = n, meta["cells"] = 10 * f * f + 2;
    w.add("GRID", std::move(meta), {column("a", p[0]), column("b", p[1]), column("c", p[2]), column("wa", wt[0]), column("wb", wt[1])});
}

// 大地の歴史の1コマ
void Engine::frame(History& H, Motion& mot) {
    Tectonics& T = H.T;
    const int64_t n = T.m.n, nc = H.clim.m.n;
    fetch(T.z, T.kind, T.hc, T.sed, T.plate, T.btype, T.age, T.prov);
    std::vector<int16_t> z(n), temp(nc);
    std::vector<uint8_t> plate(n), kind(n), age(n), crust(n), prov(n), rain(nc), deep[3];
    for (int64_t i = 0; i < n; i++) {
        z[i] = height(T.z.cpu[i] - (float)T.sea), plate[i] = (uint8_t)T.plate.cpu[i], kind[i] = (uint8_t)(T.kind.cpu[i] + 2 * T.btype.cpu[i]);
        age[i] = u8(T.age.cpu[i]), crust[i] = u8(T.hc.cpu[i] + T.sed.cpu[i], 3.0f), prov[i] = (uint8_t)T.prov.cpu[i];
    }
    for (int64_t i = 0; i < nc; i++) {
        temp[i] = temp16((float)(H.t0[i] + (curve::interp(std::sin(H.clim.m.lat[i]), H.ages.x, H.ages.T) - H.zonal[i])));
        rain[i] = rain8(H.rain[i] * clip(1 + 0.025 * (H.ages.mean - 15), 0.05, 2));
    }
    const auto under = T.mantle.fields(T.t);
    for (int k = 0; auto* v : {&under.slab, &under.deep, &under.hot}) deep[k++] = each(*v, [](double x) { return u8(x, 255.0); });
    const Json list = T.event_list();
    Json meta = Json::object(), path = Json::array(), marks = Json::array(), now = Json::array(), rows = Json::array();
    for (auto& [k, v] : H.stats().obj) meta[k] = v.type == Json::Real ? Json(rounded(v.d, 5)) : v;
    const auto track = T.mantle.path(60);
    for (size_t i = 0; i < track.size(); i += 3) path.push(rounded(std::atan2(track[i].y, track[i].x) * (180 / M_PI), 1)), path.push(rounded(std::asin(clip(track[i].z, -1, 1)) * (180 / M_PI), 1));
    for (const Json& e : list.arr) {
        if (const Json* lon = e.find("lon"); lon && T.t - e.find("t")->number() < 60) marks.push(*e.find("id")), marks.push(*lon), marks.push(*e.find("lat"));
        const Json* then = e.find("then");
        now.push(*e.find("text")), now.push(then ? *then : Json());
        Json r = Json::object();
        for (const char* k : {"id", "t", "kind", "text", "lon", "lat", "why", "luck", "then", "rate", "size"})
            if (const Json* v = e.find(k)) r[k] = *v;
        rows.push(std::move(r));
    }
    meta["path"] = std::move(path), meta["marks"] = std::move(marks), meta["ago"] = T.par.t_total - T.t;
    H.perils.jolt = H.perils.puff = 0;                // 次の記録までの、一番大きい変化を測り直す
    if (std::string s = now.dump(); s != events_) {   // 増えたか、続いていた極移動が終わった
        events_ = std::move(s);
        Json j = Json::object();
        j["events"] = std::move(rows);
        w.add("EVNT", std::move(j));
    }
    const Motion::Turn turn = mot.take();
    w.add("FRAM", std::move(meta), {column("z", z), column("plate", plate, false), column("kind", kind, false), column("age", age), column("crust", crust), column("prov", prov, false), column("temp", temp), column("rain", rain),
                                    column("slab", deep[0]), column("deep", deep[1]), column("hot", deep[2]), column("rot_new", turn.rot_new), column("rot_old", turn.rot_old), column("rot_sum", turn.rot_sum)});
}

// 大地の歴史。慣らし期間（時刻が負）も記録する。はじめの大陸がどう動き出したかを見られるように
Store Engine::tectonics(uint32_t seed) {
    std::unique_ptr<Motion> mot;
    Start how;
    how.begin = [&](History& H) {
        grid(o.f, o.f >= 256 ? CUBE_T : 2 * o.f), grid(64, CUBE_C);
        mot = std::make_unique<Motion>(H.T), frame(H, *mot);
    };
    how.watch = [&](History& H) {
        check();
        if ((int)H.T.t % 5 == 0) note(H.T.t < 0 ? "プレートの沈み込みを計算中…" : "");
        mot->step();
        if (H.T.step_no % o.every == 0) frame(H, *mot);
    };
    note("計算を準備中…");
    const double total = HERE.total;
    auto H = make_tectonics(o.f, seed, total, how);
    note("");
    while (H->T.t < total) {
        check();
        H->step(), mot->step();
        if (H->T.step_no % o.every == 0 || H->T.t >= total) frame(*H, *mot);      // 最後のコマは必ず残す
    }
    Store r = H->save();
    mot.reset();                                      // H の中の関数を使っているので、先に消す
    return r;
}

// 氷期と間氷期の、途中の地形
void Engine::ice_frame(Refiner& r, const std::string& label, double cool, double sea) {
    check();
    const int n = std::min(1024, r.f * 2), c = 256;
    const Cube &C = Cube::get(r.f, n), &K = Cube::get(r.f, c);
    const auto z = gpu().list<float>(r.z), t = gpu().list<float>(r.t), tz = gpu().list<float>(r.tz), p = gpu().list<float>(r.p);
    auto temp = K.linear([&](int64_t i) { return t[i] + 6.0f * tz[i] / 1000; });              // 海面の高さでの気温
    for (int k = 0, i = 0; k < 6; k++)
        for (const F3& x : cube_points(c, k)) temp[i++] -= (float)(cool * (0.55 + 1.35 * x.z * x.z));
    char land[40], level[60];
    snprintf(land, sizeof land, "%.1f%%", r.land_at(sea) * 100);
    if (sea < 0) snprintf(level, sizeof level, "現在比 −%.0f m", -sea);
    Json meta = Json::object(), rows = Json::array();
    rows.push(Json(std::vector<std::string>{"陸地", land})), rows.push(Json(std::vector<std::string>{"海面", sea < 0 ? level : "現在と同じ"}));
    meta["label"] = label, meta["sea"] = sea, meta["cool"] = cool, meta["cube"] = n, meta["cubec"] = c, meta["rows"] = std::move(rows);
    w.add("FINE", std::move(meta), {column("z", each(C.linear([&](int64_t i) { return z[i]; }), [&](float v) { return height(v - (float)sea); })), column("temp", each(temp, temp16)),
                                    column("rain", each(K.linear([&](int64_t i) { return p[i]; }), rain8<float>))});
}

void Engine::run() {
    const uint32_t seed = HERE.number();
    Json meta = Json::object();
    meta["version"] = 2, meta["number"] = seed, meta["f"] = o.f, meta["fine"] = o.fine, meta["zstep"] = Z_STEP, meta["run_in"] = RUN_IN;
    for (auto& [k, v] : HERE.json().obj) meta[k] = v;
    w.add("META", std::move(meta));
    // 章ごとの結果。続きから作るときは、残してあるものを読む
    auto load = [&](const char* name, Store& s) {
        const fs::path p = o.from / name;
        if (o.from.empty() || !fs::exists(p)) return false;
        s = load_npz(p);
        return true;
    };
    auto save = [&](const char* name, const Store& s) { if (!o.keep.empty()) save_npz(o.keep / name, s); };
    if (!o.keep.empty()) {
        fs::create_directories(o.keep);
        std::ofstream(o.keep / "setting.json", std::ios::binary) << HERE.json().dump();
    }
    Store tect;
    if (!load("tect.npz", tect)) tect = tectonics(seed), save("tect.npz", tect);
    if (o.story) {
        Built b;
        if (!load("world.npz", b.world) || !load("climate.npz", b.climate)) {
            Store terrain;
            if (!load("terrain.npz", terrain)) {
                note("氷河期と細かい地形を計算中…");
                terrain = run_terrain(tect, seed, o.fine, 0.31, say(), [this](auto&&... a) { ice_frame(a...); });
                save("terrain.npz", terrain);
            }
            check();
            note("気候と川を計算中…");
            b = run_world(terrain, say());
            save("world.npz", b.world), save("climate.npz", b.climate);
        }
        check();
        note("人類の拡散と国家の形成を計算中…");
        finish(w, tect, b.climate, b.world, seed, {say(), [this](const std::string& s) { note(s); }, [this](int64_t y) {
            check();
            if (y % 100 == 0) note("国家の興亡を計算中… " + std::to_string(5000 - y) + "年前");
        }});
        note("");
    }
    w.add("DONE", Json::object());
}

Options parse(int argc, wchar_t** argv) {
    Options o;
    auto value = [&](int& i) {
        if (i + 1 >= argc) throw std::runtime_error("値がありません: " + utf8(argv[i]));
        return std::wstring(argv[++i]);
    };
    for (int i = 0; i < argc; i++) {
        const std::wstring a = argv[i];
        if (a == L"--f") o.f = std::stoi(value(i));
        else if (a == L"--fine") o.fine = std::stoi(value(i));
        else if (a == L"--every") o.every = std::stoi(value(i));
        else if (a == L"--keep") o.keep = value(i);
        else if (a == L"--from") o.from = value(i);
        else if (a == L"--no-story") o.story = false;
        else if (a == L"--stdin") o.input = true;
        else if (a == L"--set")
            for (; i + 1 < argc && argv[i + 1][0] != L'-'; i++) {
                const std::string s = utf8(argv[i + 1]);
                const size_t k = s.find('=');
                if (k == std::string::npos) throw std::runtime_error("項目=値 の形にしてください: " + s);
                o.set[s.substr(0, k)] = s.substr(k + 1);
            }
        else if (o.file.empty() && a[0] != L'-') o.file = a;
        else throw std::runtime_error("知らない指定です: " + utf8(a));
    }
    if (o.file.empty()) throw std::runtime_error("書き出すファイル（.planet）を指定してください");
    return o;
}
}  // namespace

int generate(int argc, wchar_t** argv) {
    try {
        Options o = parse(argc, argv);
        if (o.input) {
            std::string line;
            std::getline(std::cin, line);
            const Json j = Json::parse(line);
            for (auto& [k, v] : j.obj) o.set[k] = v;
            for (auto [k, v] : {std::pair{"f", &o.f}, std::pair{"fine", &o.fine}, std::pair{"every", &o.every}}) if (const Json* x = j.find(k)) *v = (int)x->number(*v);
        }
        HERE = Setting::of(!o.from.empty() && fs::exists(o.from / "setting.json") ? read_text(o.from / "setting.json") : o.set.dump());
        Engine e(o);
        if (o.input) e.listen();
        int code = 0;
        try {
            e.run();
        } catch (const Stop&) {
        } catch (const std::exception& x) {
            fprintf(stderr, "エラー: %s\n", x.what());
            Json j = Json::object();
            j["text"] = std::string("エラーで止まりました: ") + x.what();
            e.out().add("FAIL", std::move(j));
            code = 1;
        }
        e.out().done();
        fflush(stdout);
        std::_Exit(code);                             // 標準入力を待っているスレッドがあるので、ふつうの終わり方では止まらないことがある
    } catch (const std::exception& x) {
        fprintf(stderr, "エラー: %s\n", x.what());
        return 2;
    }
}
