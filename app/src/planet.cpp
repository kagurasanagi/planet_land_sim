#include "planet.h"
#include <windows.h>
#include <algorithm>
#include <chrono>

namespace atlas {

bool Planet::read(uint64_t at, void* p, size_t n) const {
    auto* q = (uint8_t*)p;
    while (n) {
        OVERLAPPED o = {};
        o.Offset = (DWORD)at; o.OffsetHigh = (DWORD)(at >> 32);
        DWORD got = 0, want = (DWORD)std::min<size_t>(n, 1 << 28);
        if (!ReadFile(file, q, want, &got, &o) || !got) return false;
        q += got; at += got; n -= got;
    }
    return true;
}

bool Planet::open(const std::wstring& p) {
    close();
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) { error = "ファイルを開けません"; return false; }
    file = h; path = p; stop = false; caught = false;
    rd = std::thread([this] { reader(); });
    for (auto& w : wk) w = std::thread([this] { worker(); });
    return true;
}

void Planet::close() {
    { std::lock_guard<std::mutex> l(mu); stop = true; }
    cv.notify_all();
    if (rd.joinable()) rd.join();
    for (auto& w : wk) if (w.joinable()) w.join();
    if (file) CloseHandle(file);
    file = nullptr;
    meta = events = Json();
    frames.clear(); fine.clear(); grids.clear(); world.reset(); realm.reset(); story.reset();
    incoming.clear(); jobs.clear(); cache.clear();
    note.clear(); error.clear(); done = false; borrowed = 0; version++;
}

void Planet::reader() {
    uint64_t at = 0;
    bool magic = false;
    while (!stop) {
        LARGE_INTEGER s;
        uint64_t size = GetFileSizeEx(file, &s) ? (uint64_t)s.QuadPart : 0;
        bool moved = false;
        if (!magic && size >= 8) {
            char m[8];
            if (!read(0, m, 8) || memcmp(m, "PLANET01", 8)) {
                Chunk c; memcpy(c.tag, "FAIL", 4); c.js.type = Json::Obj; c.js.obj["text"].type = Json::Str; c.js.obj["text"].str = "惑星のファイルではありません";
                std::lock_guard<std::mutex> l(mu); incoming.push_back(c);
                return;
            }
            magic = true; at = 8;
        }
        while (magic && !stop && at + 16 <= size) {
            uint8_t h[16];
            if (!read(at, h, 16)) break;
            uint32_t jn; uint64_t dn;
            memcpy(&jn, h + 4, 4); memcpy(&dn, h + 8, 8);
            if (jn > (1u << 28) || dn > (1ull << 36) || at + 16 + jn + dn > size) break;      // まだ書いている途中
            std::string t(jn, 0);
            if (!read(at + 16, t.data(), jn)) break;
            Chunk c;
            memcpy(c.tag, h, 4);
            c.js = Json::parse(t.data(), t.size());
            c.at = at + 16 + jn; c.size = dn;
            at = c.at + dn;
            moved = true;
            std::lock_guard<std::mutex> l(mu);
            incoming.push_back(std::move(c));
        }
        caught = !moved;
        if (!moved) for (int i = 0; i < 10 && !stop; i++) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
}

Json Planet::peek(const std::wstring& p) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return Json();
    uint8_t b[24]; DWORD n = 0; uint32_t jn = 0; Json j;
    if (ReadFile(h, b, 24, &n, nullptr) && n == 24 && !memcmp(b, "PLANET01META", 12)) {
        memcpy(&jn, b + 12, 4);
        std::string t(jn < 65536 ? jn : 0, 0);
        if (ReadFile(h, t.data(), (DWORD)t.size(), &n, nullptr) && n == t.size()) j = Json::parse(t.data(), t.size());
    }
    CloseHandle(h);
    return j;
}

void Planet::pump() {
    bool fresh = false;                                                         // 出来事の一覧が新しくなった
    std::vector<Chunk> in;
    { std::lock_guard<std::mutex> l(mu); in.swap(incoming); }
    for (auto& c : in) {
        std::string t = c.tag;
        version++;
        if (t == "META") meta = c.js;
        else if (t == "NOTE") note = c.js["text"].s();
        else if (t == "EVNT") {
            events = c.js["events"]; borrowed = 0; fresh = true;
            for (auto& e : events.arr) if (e["kind"].s() == "life") borrowed = 99;
            for (auto& e : events.arr) if (e["kind"].s() == "tpw") {            // 前の版のファイルの「22200万年」を「2億2200万年」に直す
                std::string& s = e.obj["text"].str;
                size_t b = s.find("万年"), a = b;
                if (b == std::string::npos) continue;
                while (a > 0 && s[a - 1] >= '0' && s[a - 1] <= '9') a--;
                if (b - a < 5) continue;
                int n = std::atoi(s.substr(a, b - a).c_str());
                s = s.substr(0, a) + std::to_string(n / 10000) + "億" + (n % 10000 ? std::to_string(n % 10000) + "万" : "") + s.substr(b + strlen("万"));
            }
        }
        else if (t == "GRID") grids[std::to_string((int)c.js["f"].n()) + "x" + std::to_string((int)c.js["cube"].n())] = std::move(c);
        else if (t == "FRAM") frames.push_back(std::move(c));
        else if (t == "FINE") fine.push_back(std::move(c));
        else if (t == "HIST") realm.reset(new Chunk(std::move(c)));
        else if (t == "STOR") story.reset(new Chunk(std::move(c)));
        else if (t == "WRLD") world = std::make_unique<Chunk>(std::move(c));
        else if (t == "FAIL") error = c.js["text"].s();
        else if (t == "DONE") done = true;
    }
    // 生き物の節目の記録がない版のファイルには、同じ年代（planet/life.py の STEPS）で補う
    static const struct { float ago; const char *text, *why; } STEPS[] = {
        {540, "動物が海で増え始める", "骨や殻をもつ大きな動物が現れる節目。生物多様性は、ここから数え始める"}, {470, "植物が陸に上がる", "背の低い植物が、低く湿った土地に広がる節目"},
        {385, "最初の森ができる", "幹と深い根をもつ木が現れる節目"}, {365, "種子植物が内陸へ広がり始める", "水辺から離れても増えられる種子が現れる節目"}};
    const float total = meta["total"].f(), last = frames.empty() ? -1e9f : frames.back().js["t"].f();
    bool more = false;
    for (; borrowed < 4 && total - STEPS[borrowed].ago <= last; borrowed++) {
        float at = total - STEPS[borrowed].ago;
        if (at < 0) continue;
        auto text = [](const char* s) { Json j; j.type = Json::Str; j.str = s; return j; };
        auto num = [](double v) { Json j; j.type = Json::Num; j.num = v; return j; };
        Json e; e.type = Json::Obj;
        e.obj = {{"id", num(-1)}, {"t", num(at)}, {"kind", text("life")}, {"text", text(STEPS[borrowed].text)}, {"luck", num(3)}, {"why", text((std::string(STEPS[borrowed].why) + "。時期は計算せず、地球の化石の年代を借りている").c_str())}};
        events.type = Json::Arr; events.arr.push_back(e); more = true;
    }
    if (more || fresh) std::stable_sort(events.arr.begin(), events.arr.end(), [](const Json& a, const Json& b) { return a["t"].f() < b["t"].f(); });
}

Arrays Planet::load(const Chunk& c) const {
    Arrays out;
    std::vector<uint8_t> raw(c.size), tmp;
    if (!read(c.at, raw.data(), raw.size())) return out;
    for (auto& a : c.js["arrays"].arr) {
        Array r;
        r.type = a["type"].s(); r.n = (size_t)a["n"].n();
        size_t w = r.type.empty() ? 1 : r.type[1] - '0', at = (size_t)a["at"].n(), sz = (size_t)a["size"].n();
        if (r.n > (1ull << 32) || at + sz > raw.size()) continue;
        r.bytes.resize(r.n * w);
        if (w == 1) { if (!inflateZlib(raw.data() + at, sz, r.bytes.data(), r.n)) continue; }
        else {
            tmp.resize(r.n * w);
            if (!inflateZlib(raw.data() + at, sz, tmp.data(), tmp.size())) continue;
            for (size_t b = 0; b < w; b++) { const uint8_t* s = tmp.data() + b * r.n; uint8_t* d = r.bytes.data() + b; for (size_t i = 0; i < r.n; i++) d[i * w] = s[i]; }
        }
        if (a["d"].n()) {
            auto sum = [&](auto* p) { for (size_t i = 1; i < r.n; i++) p[i] = (std::remove_reference_t<decltype(*p)>)(p[i] + p[i - 1]); };
            if (w == 1) sum(r.bytes.data()); else if (w == 2) sum((uint16_t*)r.bytes.data()); else if (w == 4) sum((uint32_t*)r.bytes.data());
        }
        out[a["name"].s()] = std::move(r);
    }
    return out;
}

void Planet::worker() {
    for (;;) {
        std::pair<int, Chunk> job;
        {
            std::unique_lock<std::mutex> l(mu);
            cv.wait(l, [this] { return stop || !jobs.empty(); });
            if (stop) return;
            job = std::move(jobs.front()); jobs.pop_front();
        }
        auto h = std::make_shared<History>();
        Arrays a = load(job.second);
        size_t n = a["z"].n, m = a["temp"].n;
        bool ok = n > 0 && m > 0;
        for (auto k : {"plate", "kind", "age", "crust", "prov"}) ok = ok && a[k].n == n;
        for (auto k : {"rain", "slab", "deep", "hot"}) ok = ok && a[k].n == m;
        for (auto k : {"rot_new", "rot_old", "rot_sum"}) ok = ok && a[k].n == 256;
        if (ok) {
            auto z = a["z"].as<uint16_t>(); auto p = a["plate"].as<uint8_t>(), k = a["kind"].as<uint8_t>(), g = a["age"].as<uint8_t>(), c = a["crust"].as<uint8_t>(), v = a["prov"].as<uint8_t>();
            h->cells.resize(n * 2);
            for (size_t i = 0; i < n; i++) { h->cells[2 * i] = z[i] | p[i] << 16 | (uint32_t)k[i] << 24; h->cells[2 * i + 1] = g[i] | c[i] << 8 | v[i] << 16; }
            auto t = a["temp"].as<uint16_t>(); auto r = a["rain"].as<uint8_t>(), s = a["slab"].as<uint8_t>(), d = a["deep"].as<uint8_t>(), q = a["hot"].as<uint8_t>();
            h->coarse.resize(m * 2);
            for (size_t i = 0; i < m; i++) { h->coarse[2 * i] = t[i] | r[i] << 16; h->coarse[2 * i + 1] = s[i] | d[i] << 8 | q[i] << 16; }
            memcpy(h->rotNew, a["rot_new"].bytes.data(), 1024); memcpy(h->rotOld, a["rot_old"].bytes.data(), 1024); memcpy(h->sum, a["rot_sum"].bytes.data(), 1024);
            h->ok = true;
        }
        std::lock_guard<std::mutex> l(mu);
        cache[job.first] = {h, ++tick};
        while (cache.size() > 48) cache.erase(std::min_element(cache.begin(), cache.end(), [](auto& x, auto& y) { return x.second.second < y.second.second; }));
        cv.notify_all();
    }
}

void Planet::prefetch(int i) {
    if (i < 0 || i >= (int)frames.size()) return;
    std::lock_guard<std::mutex> l(mu);
    if (cache.count(i)) return;
    for (auto& j : jobs) if (j.first == i) return;
    if (jobs.size() > 12) jobs.pop_front();
    jobs.push_back({i, frames[i]});
    cv.notify_all();
}

std::shared_ptr<History> Planet::history(int i, bool wait) {
    if (i < 0 || i >= (int)frames.size()) return nullptr;
    for (;;) {
        {
            std::unique_lock<std::mutex> l(mu);
            auto f = cache.find(i);
            if (f != cache.end()) { f->second.second = ++tick; return f->second.first->ok ? f->second.first : nullptr; }
        }
        prefetch(i);
        if (!wait) return nullptr;
        std::unique_lock<std::mutex> l(mu);
        cv.wait_for(l, std::chrono::milliseconds(200), [&] { return cache.count(i) > 0; });
    }
}
}  // namespace atlas
