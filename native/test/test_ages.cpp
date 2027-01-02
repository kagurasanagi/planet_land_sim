// 太陽・二酸化炭素・氷の歴史と、生き物の歴史。見本は tools/golden_c.py ages。地球の地形での試験は、見本がなくても動く
#include <chrono>

#include "ages.h"
#include "biota.h"
#include "curve.h"
#include "diff.h"
#include "globe.h"

static double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static void range(Check& c, const std::string& what, double v, double lo, double hi) {
    c.seen++;
    if (v > lo && v < hi) return;
    c.bad++;
    printf("    %s が範囲の外: %g（%g〜%g）\n", what.c_str(), v, lo, hi);
}
static void yes(Check& c, const std::string& what, bool ok) { range(c, what, ok, 0.5, 1.5); }

struct Earth {
    Ages a = earth_ages(1000);
    std::vector<double> z, rain;
    std::vector<float> zf;
    Earth() {
        const Store d = load_npz(data_dir() / "earth_climate.npz");
        z = as_list<double>(d.at("z")), rain = as_list<double>(d.at("rain")), zf = as_list<float>(d.at("z"));
    }
    void clear() { std::fill(a.h_warm.begin(), a.h_warm.end(), 0.0f), std::fill(a.h_cold.begin(), a.h_cold.end(), 0.0f), a.fall = 0; }
    double drop() { return a.drop(a.m.area, sea_of(zf)); }
};

// 中に入れてある地球の定数が、data/earth_climate.npz から計算した値と同じか。違ったら、ここに出る値を ages.cpp に写す
static Test constants("ages.earth", [](Check& c) {
    Earth e;
    const Ages was = e.a;
    e.a.calibrate(e.z, e.rain);
    const int bad = c.bad;
    c.number("ref", was.ref, e.a.ref, 1e-12), c.number("earth", was.earth, e.a.earth, 1e-12);
    for (size_t i = 0; i < was.plain.size(); i++) c.number("plain", was.plain[i], e.a.plain[i], 1e-12);
    if (c.bad == bad) return;
    printf("constexpr double EARTH_REF = %.17g, EARTH_MEAN = %.17g;\nconstexpr double EARTH_PLAIN[NB] = {", e.a.ref, e.a.earth);
    for (size_t i = 0; i < was.plain.size(); i++) printf("%s%.17g", i ? i % 8 ? ", " : ",\n    " : "\n    ", e.a.plain[i]);
    printf("};\n");
});

static Test gold("ages.gold", [](Check& c) {
    for (auto& f : files("ages_")) {
        Store g = load_npz(f);
        Earth e, today;
        today.a.calibrate(e.z, e.rain);
        c.number("ref", today.a.ref, g["ref"].at(0), 1e-10), c.number("earth", today.a.earth, g["earth"].at(0), 1e-12);
        diff(c, "地球の反射率", today.a.plain, g["plain"], 1e-13, 1e-13), diff(c, "地球の気温", today.a.T, g["T0"], 1e-11, 1e-11);
        e.a.settle(-150, e.zf, e.rain);
        const double t = now();
        std::vector<double> got[11];
        for (int k = 0; k < 40; k++) {
            e.a.step(600 + 10 * k, 1, e.zf, e.rain, 1 + 0.5 * std::sin(k), 1 + 0.3 * std::cos(k));
            const double v[] = {e.a.co2, e.a.mean, e.a.ice_frac, e.a.edge, e.a.fall, e.a.chill, e.a.v_warm, e.a.v_cold, e.a.albedo, e.a.albedo_bare, e.a.warmer()};
            for (int i = 0; i < 11; i++) got[i].push_back(v[i]);
        }
        printf("    1回 %.0f ミリ秒\n", (now() - t) / 40 * 1e3);
        const char* name[] = {"二酸化炭素", "平均気温", "氷の広さ", "氷の縁", "海面の下がり", "氷期の冷え", "間氷期の氷", "氷期の氷", "反射率", "反射率（氷なし）", "暖かさ"};
        const double tol[] = {1e-6, 1e-9, 1e-4, 1e-9, 0.1, 0.01, 3e4, 3e4, 1e-10, 1e-10, 1e-9};           // 氷は GPU で32ビットの小数なので、わずかに違う。広さは粗い格子の1マス（約5万km2）の単位で変わる
        for (int i = 0; i < 11; i++) {
            std::vector<double> want;
            for (int k = 0; k < 40; k++) want.push_back(g["row"].at(k * 11 + i));
            diff(c, name[i], got[i], make_array(want), tol[i], tol[i]);
        }
        diff(c, "間氷期の氷の厚さ", e.a.h_warm, g["h_warm"], 20, 1), diff(c, "氷期の氷の厚さ", e.a.h_cold, g["h_cold"], 20, 1);
        c.number("急な二酸化炭素", e.a.probe(2 * e.a.co2), g["probe"].at(0), 1e-8), range(c, "海面", e.drop() - g["drop"].at(0), -0.1, 0.1);
    }
});

// 緯度ごとの気温が、南極のまわりを除いて観測と合う。今の太陽と地形なら、二酸化炭素は 280ppm のまま
static Test zonal("ages.zonal", [](Check& c) {
    Earth e;
    e.a.calibrate(e.z, e.rain);
    e.a.co2 = 280;
    for (size_t i = 0; i < ZONAL_LAT.size(); i++)
        if (ZONAL_LAT[i] > -50) range(c, "緯度ごとの気温の差", curve::interp(std::sin(ZONAL_LAT[i] * M_PI / 180), e.a.x, e.a.T) - ZONAL_T[i], -2, 2);
    e.a.step(1000, 5, e.zf, e.rain);
    range(c, "二酸化炭素", e.a.co2, 252, 308);
});

// 氷を取り除いた地球から始めて、今の氷（約1570万km2、2900万km3）と最寒期の海面（約-125〜-134m）が再現される
static Test ice("ages.ice", [](Check& c) {
    for (bool observed : {true, false}) {                                          // 気温に、観測の値を使う場合と、このモデルの値を使う場合
        Earth e;
        e.a.calibrate(e.z, e.rain);
        if (observed)
            for (size_t i = 0; i < e.a.x.size(); i++) e.a.T[i] = curve::interp(std::asin(e.a.x[i]) * 180 / M_PI, ZONAL_LAT, ZONAL_T);
        e.clear(), e.a.co2 = 280;
        const auto bed = bare_earth(e.zf, e.a.m);
        for (int k = 0; k < 8; k++) e.a.ice_step(bed, e.rain);
        e.a.look();
        const double km2 = e.a.ice_frac * 4 * M_PI * R_KM * R_KM;
        printf("    氷 %.1f 百万km2、%.1f 百万km3、最寒期の海面 -%.0fm、冷え %.2f℃\n", km2 / 1e6, e.a.v_warm / 1e6, e.drop(), e.a.chill);
        range(c, "氷の広さ", km2, 12e6, 21e6), range(c, "氷の量", e.a.v_warm, 24e6, 35e6), range(c, "最寒期の海面", e.drop(), 105, 150);
        range(c, "氷期の冷え", e.a.chill / Ages::GLACIAL, 0.95, 1.05);                // 冷え方が、氷床の広さとつじつまが合う
    }
});

// 寒くても雪が降らなければ氷は育たない。全球凍結しても、海の水が氷に吸い尽くされることはない
static Test snow("ages.snow", [](Check& c) {
    Earth e;
    std::fill(e.a.T.begin(), e.a.T.end(), -40.0), e.clear();
    e.a.ice_step(e.zf, std::vector<double>(e.rain.size()));
    c.number("雪のない氷", e.a.v_warm + e.a.v_cold, 0, 0);
    for (int k = 0; k < 20; k++) e.a.ice_step(e.zf, e.rain);
    range(c, "凍った世界の氷", e.a.v_warm, 5e7, 6e8);                                // 海水は 1.36e9 km3
});

// 太陽が暗い時代は、風化が弱まって二酸化炭素がたまり、寒さをやわらげる（Walker et al. 1981）
static Test faint("ages.faint", [](Check& c) {
    Earth e;
    e.a.calibrate(e.z, e.rain);
    e.a.co2 = 300;
    for (int k = 0; k < 6; k++) e.a.step(0, 2, e.zf, e.rain);
    range(c, "暗い太陽", e.a.solar(0) / (1361 / 1.0875), 0.99, 1.01), range(c, "二酸化炭素", e.a.co2, 700, 1e5), yes(c, "凍っていない", !e.a.frozen);
});

// 同じ二酸化炭素でも、凍った状態から始めれば凍ったまま、暖かい状態から始めれば溶けたまま
static Test snowball("ages.snowball", [](Check& c) {
    Earth e;
    e.a.calibrate(e.z, e.rain);
    for (double from : {-40.0, 25.0}) {
        std::fill(e.a.T.begin(), e.a.T.end(), from);
        e.a.solve(1251, 1000, e.a.zones(e.z), 300);
        e.a.look();
        yes(c, "凍ったまま、溶けたまま", e.a.frozen == (from < 0));
    }
});

// 陸は海より明るいので、低緯度に集まると冷え、広いほど冷える。植物のない裸地は明るい。地球の今の地形では、何も変わらない
static Test albedo("ages.albedo", [](Check& c) {
    Earth e;
    e.a.calibrate(e.z, e.rain);
    range(c, "地球の気温", e.a.earth, 14, 16), range(c, "地球の反射率", e.a.albedo, 0.28, 0.31), yes(c, "氷は明るい", e.a.albedo_bare < e.a.albedo);
    const Mesh& m = e.a.m;
    const double all = np_sum(m.area);
    auto solve = [&](double sign, double part, double ago) {
        auto o = np_argsort(m.n, [&](int64_t i) { return sign * std::abs(m.pos[i * 3 + 2]); });
        std::vector<double> z(m.n, -3000.0);
        double s = 0;
        for (size_t i = 0; i < o.size() && (s += m.area[o[i]] / all) < part; i++) z[o[i]] = 300;
        for (size_t i = 0; i < e.a.x.size(); i++) e.a.T[i] = 28 - 46 * e.a.x[i] * e.a.x[i];
        for (int k = 0; k < 2; k++) e.a.shade(z, e.rain, ago), e.a.solve(e.a.par.solar, 280, e.a.zones(z), 200);
        return std::pair(e.a.albedo_bare, np_mean(e.a.T));
    };
    auto tropic = solve(1, 0.3, 0), pole = solve(-1, 0.3, 0), wide = solve(1, 0.4, 0), rock = solve(1, 0.3, 600);
    yes(c, "低緯度の陸", tropic.first > pole.first + 0.003 && tropic.second < pole.second - 0.5);
    yes(c, "広い陸", wide.first > tropic.first && wide.second < tropic.second), yes(c, "裸地", rock.first > tropic.first && rock.second < tropic.second);
});

// 二酸化炭素が濃く暖かい時代には、氷期になっても氷床はほとんど育たない
static Test hothouse("ages.hothouse", [](Check& c) {
    Earth e;
    e.a.calibrate(e.z, e.rain);
    e.a.co2 = 4000, e.clear();
    e.a.solve(e.a.par.solar, e.a.co2, e.a.zones(e.z), 200);
    for (int k = 0; k < 4; k++) e.a.ice_step(bare_earth(e.zf, e.a.m), e.rain);
    range(c, "暖かい時代の気温", np_mean(e.a.T), 22, 40), range(c, "暖かい時代の海面の下がり", e.drop(), -1, 25);
});

static Test life("biota", [](Check& c) {
    // 植物の上陸より前は岩だけ。種子植物が出てから乾いた内陸も緑になる
    auto at = [](double ago) { return std::array{green(25, 2.0, 100, ago), green(18, 0.45, 500, ago)}; };
    auto early = at(FORESTS + 1), forest = at(SEEDS + 1), today = at(0), bare = at(PLANTS + 1);
    yes(c, "植物の前", bare[0] == 0 && bare[1] == 0), yes(c, "森", 0 < early[0] && early[0] < forest[0] && forest[0] <= today[0]), yes(c, "内陸", forest[1] < 0.5 * today[1]);
    // 寒い森とツンドラは、雨が少なくても緑。同じ雨でも暑い土地は砂漠になる。極地には植物がない
    yes(c, "寒い森", green(0, 0.4, 200, 0) > 0.9 && green(-6, 0.25, 200, 0) > 0.9), yes(c, "砂漠", green(26, 0.1, 200, 0) < 0.1 && green(26, 1.2, 200, 0) > 0.9), yes(c, "極地", green(-20, 0.2, 200, 0) == 0);
    // 緑は、上陸から1億年以上かけて少しずつ広がる。湿った低地が先で、乾いた土地と高地が後になる
    const double P[] = {2.0, 0.9, 0.4, 2.0}, z[] = {50, 300, 300, 2500};
    double half[4];
    for (int k = 0; k < 4; k++) {
        const double last = green(22, P[k], z[k], 300);
        double was = 0;
        half[k] = 0;
        for (double ago = PLANTS + 5; ago > 299; ago--) {
            const double g = green(22, P[k], z[k], ago);
            range(c, "100万年での広がり", g - was, -1e-9, 0.04);
            if (!half[k] && g > last / 2) half[k] = PLANTS + 5 - ago;
            was = g;
        }
        yes(c, "広がりきる", last > 0.4);
    }
    yes(c, "広がる順", half[0] < half[1] && half[1] < half[2] && half[0] < half[3]);
    // 生き物の節目は、決まった時刻に1回ずつ知らせる。短い歴史では、はじめから過ぎていることになる
    Life L(1000);
    std::vector<double> got;
    for (double t = -150; t < 1000; t += 3)
        for (auto& n : L.news(t)) yes(c, "節目の時刻", t - 3 < n.t && n.t <= t && !n.why.empty()), got.push_back(n.t);
    yes(c, "節目の数", got == std::vector<double>{1000 - ANIMALS, 1000 - PLANTS, 1000 - FORESTS, 1000 - SEEDS});
    for (auto& n : Life(300).news(0)) yes(c, "短い歴史", n.t < 0);
    // 動物は決まった年代より後に現れ、上限へ近づき、噴火で減って、また戻る
    L = Life(1000);
    yes(c, "動物の前", L.step(1000 - ANIMALS - 10, 2, 1) == 0);
    for (int t = 500; t < 700; t += 2) L.step(t, 2, 1);
    const double full = L.n;
    range(c, "多様さの上限", full, 0.9, 1.05), yes(c, "絶滅", L.step(700, 2, 1, 0.6) < 0.5 * full);
    for (int t = 702; t < 760; t += 2) L.step(t, 2, 1);
    yes(c, "戻る", L.n > 0.9 * full), c.number("絶滅の割合", extinction(0), 0.0473), yes(c, "巨大噴火", extinction(4) > 0.8);
});
