#include "npz.h"

#include <cstring>
#include <stdexcept>

#include "miniz.h"

static std::string text(const std::filesystem::path& p) {
    auto s = p.u8string();
    return {s.begin(), s.end()};
}
static FILE* open(const std::filesystem::path& p, const wchar_t* mode) {
    FILE* f = _wfopen(p.c_str(), mode);
    if (!f) throw std::runtime_error("開けません: " + text(p));
    return f;
}

static Array parse(const std::string& name, const char* b, size_t n) {
    if (n < 10 || memcmp(b, "\x93NUMPY", 6)) throw std::runtime_error("numpy の配列ではありません: " + name);
    size_t len = b[6] == 1 ? *(const uint16_t*)(b + 8) : *(const uint32_t*)(b + 8), at = b[6] == 1 ? 10 : 12;
    std::string h(b + at, len);
    if (h.find("'fortran_order': True") != std::string::npos) throw std::runtime_error("並びの違う配列は読めません: " + name);
    Array a;
    size_t i = h.find("'descr': '") + 10;
    a.type = h.substr(i + 1, h.find('\'', i) - i - 1);                        // 先頭の < や | を除く
    i = h.find("'shape': (") + 10;
    for (const char *p = h.c_str() + i, *e = h.c_str() + h.find(')', i); p < e;) {
        char* q;
        long long v = strtoll(p, &q, 10);
        if (q == p) break;
        a.shape.push_back(v), p = q;
        while (p < e && (*p == ',' || *p == ' ')) p++;
    }
    a.bytes.assign(b + at + len, b + n);
    return a;
}

Store load_npz(const std::filesystem::path& p) {
    FILE* f = open(p, L"rb");
    mz_zip_archive z{};
    Store r;
    if (!mz_zip_reader_init_cfile(&z, f, 0, 0)) throw (fclose(f), std::runtime_error("読めません: " + text(p)));
    for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&z); i++) {
        mz_zip_archive_file_stat s;
        size_t n = 0;
        char* b = mz_zip_reader_file_stat(&z, i, &s) ? (char*)mz_zip_reader_extract_to_heap(&z, i, &n, 0) : nullptr;
        if (!b) throw (mz_zip_reader_end(&z), fclose(f), std::runtime_error("途中で壊れています: " + text(p)));
        std::string name = s.m_filename;
        if (name.ends_with(".npy")) name.resize(name.size() - 4);
        r[name] = parse(name, b, n);
        mz_free(b);
    }
    mz_zip_reader_end(&z), fclose(f);
    return r;
}

void save_npz(const std::filesystem::path& p, const Store& s) {
    FILE* f = open(p, L"wb");
    mz_zip_archive z{};
    bool ok = mz_zip_writer_init_cfile(&z, f, MZ_ZIP_FLAG_WRITE_ZIP64);
    for (auto& [name, a] : s) {
        std::string h = "{'descr': '" + std::string(a.type.back() == '1' && a.type.size() == 2 ? "|" : "<") + a.type + "', 'fortran_order': False, 'shape': (";
        for (int64_t v : a.shape) h += std::to_string(v) + ",";
        h += "), }";
        h.append(63 - (10 + h.size()) % 64, ' '), h += '\n';
        uint16_t n = (uint16_t)h.size();
        std::string b = std::string("\x93NUMPY\x01\x00", 8) + std::string((char*)&n, 2) + h;
        b.append(a.bytes.data(), a.bytes.size());
        ok = ok && mz_zip_writer_add_mem(&z, (name + ".npy").c_str(), b.data(), b.size(), MZ_NO_COMPRESSION);
    }
    ok = ok && mz_zip_writer_finalize_archive(&z);
    mz_zip_writer_end(&z), fclose(f);
    if (!ok) throw std::runtime_error("書けません: " + text(p));
}
