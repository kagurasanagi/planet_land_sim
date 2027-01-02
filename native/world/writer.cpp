#include "writer.h"

#include <atomic>
#include <stdexcept>

#include "miniz.h"

namespace {
constexpr size_t WAITING = 6;                         // ためておく、かたまりの数

template <class T> void difference(std::vector<char>& b) {      // 整数は桁があふれても、足し戻せば元に戻る
    T* p = (T*)b.data();
    for (size_t i = b.size() / sizeof(T); i-- > 1;) p[i] = (T)(p[i] - p[i - 1]);
}
std::string squeeze(Column& c, int64_t& n) {
    std::vector<char> b(c.data.bytes.begin(), c.data.bytes.end());
    c.data.bytes = {};
    const size_t w = c.data.type[1] - '0';
    n = b.size() / w;
    if (c.delta) w == 1 ? difference<uint8_t>(b) : w == 2 ? difference<uint16_t>(b) : w == 4 ? difference<uint32_t>(b) : difference<uint64_t>(b);
    if (w > 1) {                                      // 上のバイトどうし、下のバイトどうしを並べると、よく縮む
        std::vector<char> s(b.size());
        for (size_t k = 0; k < w; k++)
            for (int64_t i = 0; i < n; i++) s[k * n + i] = b[i * w + k];
        b.swap(s);
    }
    mz_ulong size = mz_compressBound((mz_ulong)b.size());
    std::string r(size, 0);
    if (mz_compress2((unsigned char*)r.data(), &size, (const unsigned char*)b.data(), (mz_ulong)b.size(), 1) != MZ_OK) throw std::runtime_error("縮められません: " + c.name);
    r.resize(size);
    return r;
}
}  // namespace

Writer::Writer(const std::filesystem::path& p) {
    if (p.has_parent_path()) std::filesystem::create_directories(p.parent_path());
    f_.open(p, std::ios::binary | std::ios::trunc);
    if (!(f_ << "PLANET01" << std::flush)) throw std::runtime_error("惑星ファイルを作れません");
    th_ = std::thread([this] { work(); });
}
void Writer::check() {
    std::lock_guard l(mu_);
    if (!error_.empty()) throw std::runtime_error(error_);
}
void Writer::add(const std::string& tag, Json meta, std::vector<Column> columns) {
    check();
    std::unique_lock l(mu_);
    cv_.wait(l, [&] { return jobs_.size() < WAITING || !error_.empty(); });
    jobs_.push_back({tag, std::move(meta), std::move(columns)});
    cv_.notify_all();
}
void Writer::close() {
    if (!th_.joinable()) return;
    {
        std::lock_guard l(mu_);
        end_ = true;
    }
    cv_.notify_all();
    th_.join();
    f_.close();
}
void Writer::work() {
    for (;;) {
        Job j;
        {
            std::unique_lock l(mu_);
            cv_.wait(l, [&] { return end_ || !jobs_.empty(); });
            if (jobs_.empty()) return;
            j = std::move(jobs_.front());
            jobs_.pop_front();
        }
        cv_.notify_all();
        try {
            write(j);
        } catch (const std::exception& e) {
            std::lock_guard l(mu_);
            error_ = e.what(), jobs_.clear();
            cv_.notify_all();
            return;
        }
    }
}
void Writer::write(Job& j) {
    const size_t n = j.columns.size();
    std::vector<std::string> data(n), bad(n);
    std::vector<int64_t> count(n);
    std::atomic<size_t> next = 0;
    {
        std::vector<std::jthread> pool;
        for (int k = 0; k < 3; k++)
            pool.emplace_back([&] {
                for (size_t i; (i = next++) < n;) try { data[i] = squeeze(j.columns[i], count[i]); } catch (const std::exception& e) { bad[i] = e.what(); }
            });
    }
    Json info = Json::array();
    uint64_t at = 0;
    for (size_t i = 0; i < n; i++) {
        if (!bad[i].empty()) throw std::runtime_error(bad[i]);
        Json o = Json::object();
        o["name"] = j.columns[i].name, o["type"] = j.columns[i].data.type, o["n"] = count[i], o["at"] = at, o["size"] = data[i].size(), o["d"] = (int)j.columns[i].delta;
        info.push(std::move(o));
        at += data[i].size();
    }
    if (j.meta.type != Json::Obj) j.meta = Json::object();
    j.meta["arrays"] = std::move(info);
    const std::string js = j.meta.dump();
    const uint32_t len = (uint32_t)js.size();
    f_.write(j.tag.data(), 4).write((const char*)&len, 4).write((const char*)&at, 8).write(js.data(), js.size());
    for (auto& d : data) f_.write(d.data(), d.size());
    if (!f_.flush()) throw std::runtime_error("惑星ファイルに書けません（空き容量を確かめてください）");
}
