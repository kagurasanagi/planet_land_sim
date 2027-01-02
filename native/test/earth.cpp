#include "earth.h"

std::filesystem::path data_dir() {                                                 // ソースの場所から探す（見本のフォルダーを変えても動くように）
    return std::filesystem::path((const char8_t*)__FILE__).parent_path() / "../../data";
}

std::vector<float> earth_topo(int f) {
    const Store d = load_npz(data_dir() / "earth_topo_05deg.npz");
    const auto z = as_list<float>(d.at("z"));
    const int64_t wide = d.at("z").shape[1];
    const Mesh& m = get_mesh(f);
    const float deg = (float)(180 / M_PI);
    const double s = std::max(m.dx_km / 111.0 * 2, 1.0);                           // マスの大きさに合わせて平均する
    std::vector<float> r(m.n);
    for (int64_t c = 0; c < m.n; c++) {
        const float la = m.lat[c] * deg, lo = m.lon[c] * deg, y = (90 - la) * 2, x = (lo + 180) * 2;
        for (int i = -2; i <= 2; i++)
            for (int j = -2; j <= 2; j++) {
                const int64_t yy = (int64_t)clip(std::nearbyint(y + 0.2 * i * s), 0, 360), xx = (int64_t)std::nearbyint(x + 0.2 * j * s);
                r[c] += z[yy * wide + (xx % 720 + 720) % 720];
            }
        r[c] /= 25;
        if (std::abs(lo - 51) < 5 && std::abs(la - 42) < 6 && r[c] < 0) r[c] = 5;      // カスピ海
    }
    return r;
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
