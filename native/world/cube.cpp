#include "cube.h"

#include <map>

std::vector<F3> cube_points(int n, int face) {
    std::vector<F3> r;
    r.reserve((size_t)n * n);
    for (int j = 0; j < n; j++)
        for (int i = 0; i < n; i++) {
            const double u = (i + 0.5) / n * 2 - 1, v = (j + 0.5) / n * 2 - 1, l = std::sqrt(1 + u * u + v * v);
            const double p[6][3] = {{1, -v, -u}, {-1, -v, u}, {u, 1, v}, {u, -1, -v}, {u, -v, 1}, {-u, -v, -1}};
            r.push_back({(float)(p[face][0] / l), (float)(p[face][1] / l), (float)(p[face][2] / l)});
        }
    return r;
}

namespace {
Mesh::Spot locate_all(const Mesh& m, int n) {
    Mesh::Spot r;
    for (int k = 0; k < 6; k++) {
        const Mesh::Spot s = m.locate(cube_points(n, k));
        r.tri.insert(r.tri.end(), s.tri.begin(), s.tri.end()), r.wt.insert(r.wt.end(), s.wt.begin(), s.wt.end());
    }
    return r;
}
std::map<std::pair<int, int>, std::unique_ptr<const Cube>> made;
}  // namespace

Cube::Cube(int f, int n) : n(n), spot(locate_all(get_mesh(f), n)), near_(spot.near()) {}
const Cube& Cube::get(int f, int n) {
    auto& c = made[{f, n}];
    if (!c) c.reset(new Cube(f, n));
    return *c;
}
void Cube::forget() { made.clear(); }
