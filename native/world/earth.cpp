#include "earth.h"

#include "mesh.h"
#include "npz.h"

static std::filesystem::path find_data(const char* name) {
    namespace fs = std::filesystem;
    for (fs::path d = fs::current_path();; d = d.parent_path()) {
        if (fs::exists(d / "data" / name)) return d / "data" / name;
        if (d == d.parent_path()) throw std::runtime_error(std::string("地球の地形のファイル data/") + name + " が見つかりません。planet_land_sim のフォルダーの中で実行してください");
    }
}

std::vector<float> earth_topo(int f) {
    const Store d = load_npz(find_data("earth_topo_05deg.npz"));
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
