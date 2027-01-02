// 誕生の場面。微惑星の集積 → 大きな衝突 → マグマの海 → 地殻 → 雨と海 → 大陸。
// よく知られている順番に沿って描いた演出で、計算の結果ではない（画面にもそう書く）。
#include "app.h"
#include <algorithm>

namespace atlas {

static float hash(int i, int k) {
    uint32_t x = (uint32_t)i * 374761393u + (uint32_t)k * 668265263u + 1013904223u;
    x = (x ^ (x >> 13)) * 1274126177u; x ^= x >> 16; x = x * 2246822519u; x ^= x >> 13;
    return (x >> 8) / 16777216.0f;
}
static V3 onSphere(int i, int k) {
    float z = hash(i, k) * 2 - 1, a = hash(i, k + 1) * 2 * PI, r = std::sqrt(std::fmax(1 - z * z, 0.0f));
    return {r * std::cos(a), r * std::sin(a), z};
}
static float smooth(float a, float b, float x) { float t = clampf((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); }
static float keys(std::initializer_list<std::pair<float, float>> k, float t) {
    auto p = k.begin();
    if (t <= p->first) return p->second;
    for (auto q = p + 1; q != k.end(); p = q++) if (t <= q->first) return mixf(p->second, q->second, smooth(p->first, q->first, t));
    return p->second;
}

struct Fall { float t, size, heat, span; V3 dir, side; };
static const std::vector<Fall>& falls() {
    static std::vector<Fall> f;
    if (f.empty()) {
        for (int i = 0; i < 84; i++) {
            float u = (i + hash(i, 1)) / 84;
            bool late = i >= 66;                                    // 地殻ができてからの、まばらな落下
            Fall a;
            a.t = late ? 0.47f + 0.24f * ((i - 66 + hash(i, 1)) / 18) : 0.005f + 0.25f * u * 84 / 66;
            a.size = 0.05f + 0.20f * std::pow(hash(i, 2), 3.0f); a.heat = 0.6f + 0.9f * hash(i, 3); a.span = 0.022f + 0.02f * hash(i, 4);
            if (late) a.size *= 0.6f;
            a.dir = onSphere(i, 5); a.side = onSphere(i, 8);
            f.push_back(a);
        }
        f.push_back({0.285f, 1.05f, 3.2f, 0.11f, normalize({0.55f, -0.72f, 0.42f}), {0.4f, 0.5f, 0.1f}});     // 大きな衝突
        std::sort(f.begin(), f.end(), [](auto& a, auto& b) { return a.t < b.t; });
    }
    return f;
}

Birth birthAt(float t) {
    Birth b;
    b.t = t;
    b.radius = keys({{0, 0.30f}, {0.26f, 0.95f}, {0.30f, 1}}, t);
    b.heat = keys({{0, 0.02f}, {0.20f, 0.20f}, {0.282f, 0.32f}, {0.300f, 1.0f}, {0.42f, 0.92f}, {0.52f, 0.50f}, {0.62f, 0.20f}, {0.72f, 0.05f}, {0.80f, 0}}, t);
    b.sea = keys({{0.62f, -5600}, {0.66f, -3900}, {0.78f, -2850}, {0.85f, -2200}, {0.94f, 0}}, t);
    b.grow = keys({{0.78f, 0}, {0.97f, 1}}, t);
    b.dust = keys({{0, 1}, {0.20f, 0.6f}, {0.34f, 0.3f}, {0.50f, 0}}, t);
    b.air = keys({{0.24f, 0}, {0.36f, 0.45f}, {0.50f, 1.0f}, {0.62f, 1.1f}, {0.72f, 0.75f}, {0.95f, 1}}, t);
    b.top = t < 0.30f ? 26000 : 9500;
    float k = smooth(0.60f, 0.86f, t);                                                       // 赤くにごった空 → 青い空
    const float murky[4] = {0.20f, 0.135f, 0.085f, 0.16f}, clear[4] = {0.046f, 0.108f, 0.265f, 0.030f};
    for (int i = 0; i < 4; i++) b.scatter[i] = mixf(murky[i], clear[i], k);
    float g = b.heat * b.heat * 0.42f * clampf(b.air, 0, 1);
    b.glow[0] = g; b.glow[1] = g * 0.26f; b.glow[2] = g * 0.05f;
    for (auto& f : falls()) {
        float age = (t - f.t) / 0.05f, u = (f.t - t) / f.span;
        if (age >= 0 && age < 6) {
            if (b.hits.size() == 32) b.hits.erase(b.hits.begin());
            b.hits.push_back({f.dir, f.size, age, f.heat, {0, 0}});
        } else if (u > 0 && u < 1 && b.rocks.size() < 32 * 4) {
            float r = f.size > 1 ? 0.42f : 0.10f * f.size + 0.006f;
            V3 p = f.dir * (1 + u * 4.5f) + f.side * (u * 2.2f);
            for (float x : {p.x, p.y, p.z, r / std::sqrt(b.radius)}) b.rocks.push_back(x);
        }
    }
    return b;
}

const char* birthText(float t) {
    static const std::pair<float, const char*> s[] = {{0.0f, "原始惑星を生成中…"}, {0.24f, "巨大衝突を生成中…"}, {0.31f, "マグマの海を生成中…"}, {0.47f, "地殻を生成中…"}, {0.64f, "海を生成中…"}, {0.79f, "大陸を生成中…"}};
    const char* r = s[0].second;
    for (auto& x : s) if (t >= x.first) r = x.second;
    return r;
}
}  // namespace atlas
