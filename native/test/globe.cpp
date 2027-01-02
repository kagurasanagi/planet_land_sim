#include "globe.h"

std::filesystem::path data_dir() {                                                 // ソースの場所から探す（見本のフォルダーを変えても動くように）
    return std::filesystem::path((const char8_t*)__FILE__).parent_path() / "../../data";
}

std::vector<float> bare_earth(std::vector<float> z, const Mesh& m) {
    for (int64_t c = 0; c < m.n; c++) {
        const double la = m.lat[c] * (180 / M_PI), lo = m.lon[c] * (180 / M_PI);
        if (la < -62 && z[c] > 0) z[c] = std::min(z[c], lo > -20 || lo < -170 ? 600.0f : 50.0f);
        else if (la > 60 && la < 84 && lo < -20 && lo > -73 + (la < 70) * 13 && z[c] > 300) z[c] = 300;
    }
    return z;
}

Mask sea_of(const std::vector<float>& z) {
    Mask r(z.size());
    for (size_t i = 0; i < z.size(); i++) r[i] = z[i] <= 0;
    return r;
}
