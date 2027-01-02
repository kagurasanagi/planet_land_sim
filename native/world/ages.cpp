// 地質時代の気候: 太陽・二酸化炭素・氷の歴史と、氷の分だけ下がる海面
//   1. 太陽は今より暗く、10億年で約9%明るくなる（Gough 1981）
//   2. 緯度ごとのエネルギー収支で気温を解く。前の時代の気温から始めるので、同じ条件でも凍った状態と溶けた状態の両方が残る
//      （係数は、地球の緯度ごとの年平均気温に、南緯50度より北で合わせた。誤差は1.5℃以内。南極は、まわりを回る海流で
//      切り離されている効果が入らないので、4〜12℃暖かく出る）
//   3. 二酸化炭素は、火山が出し、岩の風化が減らす（Walker et al. 1981）。暖かく雨の多い陸が多いほど風化が進む
//      （Donnadieu et al. 2004: 大陸の分裂で雨が増えると寒冷化する）。侵食が速いほど新しい岩が地表に出て、風化も速い
//      （West et al. 2005）。植物が陸に広がる前は、根や土の酸がないので風化が遅い。地球の今の地形と侵食の速さで 280ppm になるように合わせてある
//   4. 氷河時代には、約10万年ごとの氷期と間氷期がある。1ステップ（100万年）より短いので、両方の氷と海面を求める
//      氷の量は、降る雪と融ける量から氷床の流れを解いて決める（ice.cpp）。氷期の氷は、間氷期の氷から始めて9万年かけて
//      寒くなる間に育った分、間氷期の氷は、それが2万1千年の間に融け残った分（どちらも地球の最近の氷期の長さ）
//      氷期の冷え方は、二酸化炭素が濃い時代や、氷床の広がる陸がない時代には小さい
//   5. 日光をはね返す割合（反射率、アルベド）は、陸・海・植物・雪・氷の広さと、それがある緯度で変わる。陸は海より明るいので、
//      日ざしの強い低緯度に陸が集まると冷える。雲と空気が間にあるので、地表の明るさの違いは約3分の1に弱まって効く
//      （Donohoe & Battisti 2011）。雲の量は緯度だけで決め、大陸の配置では変えない。地球の今の地形で、足し引きが0になる
#include "ages.h"

#include "biota.h"
#include "curve.h"

namespace {
constexpr int NB = 60;                             // 緯度の帯の数。どの帯も面積が等しい
constexpr double SPHERE = 4 * M_PI * (R_KM * R_KM);
constexpr double ALBEDO = 0.270, ALBEDO2 = 0.017;  // 反射率 = a + b (3x^2 - 1) / 2（雲を含む。x は緯度の正弦）
constexpr double SNOW = 0.51, SEA_ICE = 0.56;      // 雪に覆われた陸と、氷の張った海の反射率（同上）
constexpr double SEA = 0.06, LEAF = 0.15, SOIL = 0.17, SAND = 0.38;       // 地表だけの反射率: 海、植物におおわれた陸、湿った裸地、乾いた裸地（よく使われる値の範囲から決めた）
constexpr double THROUGH = 0.32;                   // 地表の反射率の違いのうち、宇宙から見える割合（Donohoe & Battisti 2011: 雲と空気が、全球平均で68%弱める）
constexpr double SPREAD_LAND = 0.45, SPREAD_SEA = 0.30, SPREAD_WARM = 0.56;      // 熱の南北の運ばれやすさ W/m2/K: 陸、海、低緯度の海への上乗せ
constexpr double OUTGAS = 21000.0;                 // 火山が出す二酸化炭素のうち、大気に残る分 ppm/Myr（全球凍結が数百万年続くように逆算した値）
constexpr double WEAR = 0.42;                      // 風化の速さ ∝ 侵食の速さの何乗か（West et al. 2005 の 0.42±0.15）
constexpr double BARE = 0.25;                      // 植物がないときの風化の速さ（今を1とする。GEOCARB III の値。COPSE は 0.15。Lenton et al. 2018）
const std::vector<double> SPREAD_AGO{-470, -445, -400, -350}, SPREAD_BY{0.0, 0.15, 0.15, 1.0};      // 何百万年前に、植物の働きが今の何割まで広がったか（同上）
constexpr double GAS = 0.35, DUST = 0.25, ICE = 0.40;     // 氷期に下がる気温の内訳: 二酸化炭素など、ちりと植生、氷床と海面（IPCC 2007 の 2.8、約2、3.2 W/m2 の比）
constexpr double LGM_ICE = 26e6;                   // 地球の最寒期に増えていた氷床の広さ km2。氷床の分は、この惑星で増えた氷の広さに比例させる（地球の最寒期を上限とする）
constexpr double POLAR_A = 0.56, POLAR_B = 2.2;    // 寒くなり方の、緯度による違い = a + b |sin(緯度)|^4（全球平均が1）
constexpr double LAND = 1.50;                      // 陸は海より冷えやすい。全球平均に対する陸の倍率（地球の最寒期の海面に合わせた）
constexpr double GROW = 90000.0;                   // 間氷期から最寒期までの年数（地球の最近の氷期）
constexpr double MELT = 21000.0;                   // 最寒期から今までの年数（同上）。最寒期の氷がこの間に融け、残ったものが間氷期の氷になる
constexpr float SEASON_A = -5.0f, SEASON_B = 34.0f;       // 季節の気温の振れ幅 ℃ = sin(緯度) × (a + b × 半径約2000km内の陸の割合)。climate.cpp の結果に合わせた

// 地球の今の地形と雨（data/earth_climate.npz）での calibrate の答え。作り直すときは core_test ages.earth の出す値を写す
constexpr double EARTH_REF = 1.394674547586763, EARTH_MEAN = 14.990140875389644;
constexpr double EARTH_PLAIN[NB] = {
    0.097775123944816467, 0.097775123944816467, 0.097775123944816467, 0.063355998313208386, 0.060740688704800323, 0.061798974228223079, 0.062553717050149379, 0.062548386404371853,
    0.063499392728020715, 0.064496748984267313, 0.06448307966374861, 0.066157165905287321, 0.068770763620745093, 0.075806802770097118, 0.085130794823367634, 0.091326998268114926,
    0.096818292558802102, 0.10501330422024986, 0.10975883547288089, 0.112469565006298, 0.1093216761014839, 0.11255965682979531, 0.10283475684786712, 0.09588684899706959,
    0.085865260512525909, 0.083214735621888539, 0.084760991207661882, 0.081697528603332348, 0.08209090509521684, 0.081874345339246188, 0.079276759199242486, 0.079037985131220581,
    0.079999124955433043, 0.086103200063864432, 0.09177402252938166, 0.10397874510596085, 0.11228038510914769, 0.12254339478256727, 0.12528292430463167, 0.13256379773471941,
    0.13780117828630153, 0.14374705185398681, 0.14241570850469604, 0.14149141424454081, 0.1324370607386505, 0.12220969982364541, 0.10721089574891879, 0.10183217825162721,
    0.10350491881927791, 0.10571037996410777, 0.10421611582235001, 0.10906694616691126, 0.11150312293670327, 0.11445744634659154, 0.11178675138147622, 0.10571279873594254,
    0.1267722944934867, 0.14148970740263375, 0.097775123944816467, 0.097775123944816467};

std::vector<int> bands(const Mesh& m) {
    std::vector<int> r(m.n);
    for (int64_t c = 0; c < m.n; c++) r[c] = std::min((int)((std::sin(m.lat[c]) + 1.0f) / 2.0f * (float)NB), NB - 1);
    return r;
}
// 陸が雪に、海が氷におおわれる割合。T: 海面の気温、high: 陸の平均の高さ m
double snowy(double T, double high) { return clip((-1 - T + 0.006 * high) / 10, 0, 1); }
double icy(double T) { return clip((-1 - T) / 5, 0, 1); }
double moisture(double T) { return clip(1 + 0.025 * (T - 15), 0.05, 2); }        // 寒いほど雨が少なく、水のめぐりが弱い

// 格子16の点から、まわり約2000kmに占める陸の割合を求める重み
const std::vector<double>& around() {
    static const std::vector<double> w = [] {
        const Mesh& c = get_mesh(16);
        std::vector<double> w(c.n * c.n);
        for (int64_t i = 0; i < c.n; i++) {
            double s = 0;
            for (int64_t j = 0; j < c.n; j++) s += w[i * c.n + j] = std::exp((dot3(&c.pos[i * 3], &c.pos[j * 3]) - 1) / (1 - std::cos(2000 / R_KM))) * c.area[j];
            for (int64_t j = 0; j < c.n; j++) w[i * c.n + j] /= s;
        }
        return w;
    }();
    return w;
}
}  // namespace

// 濃いほど、対数よりも強く効く（Byrne & Goldblatt 2014）
double greenhouse(double co2) {
    const double x = std::log(co2 / 280.0);
    return 5.32 * x + 0.39 * x * std::abs(x);
}

Ages::Ages(int f, double total) : m(get_mesh(f)), total(total), x(NB), T(NB), h_warm(sheet.m.n), h_cold(sheet.m.n), plain(NB), band_(bands(m)), band32_(bands(sheet.m)), dry_(NB), wet_(NB) {
    for (int i = 0; i < NB; i++) x[i] = (i + 0.5) / NB * 2 - 1, T[i] = 28.0 - 46.0 * (x[i] * x[i]);
    look();
}

void Ages::solve(double S, double co2, const Zones& on, int n) {
    constexpr double CAP = 6.0;                                            // 1回に進む幅（W/m2/K。小さいほど速い）
    auto s2 = [](double deg) { const double s = std::sin(deg * (M_PI / 180)); return 2 - 3 * (s * s); };
    const double tilt = 0.477 * (s2(par.obliquity) / s2(23.44));           // 緯度による日射の差（傾きが大きいほど小さくなる）
    const double ghg = greenhouse(co2);
    double q[NB], dry[NB], wet[NB], al[NB], k[NB + 1], c[NB], d[NB], w[NB];
    for (int i = 0; i < NB; i++) {
        const double base = ALBEDO + ALBEDO2 * (1.5 * x[i] * x[i] - 0.5);
        q[i] = S / 4 * (1 - tilt * 0.5 * (3 * x[i] * x[i] - 1)), dry[i] = base + dry_[i], wet[i] = base + wet_[i];
    }
    for (int i = 0; i <= NB; i++) {                                        // となりの帯との熱のやりとり
        const double e = -1 + i * (2.0 / NB), lf = curve::interp(e, x, on.land), D = SPREAD_LAND * lf + (SPREAD_SEA + SPREAD_WARM * (1 - e * e)) * (1 - lf);
        k[i] = i % NB ? D * (1 - e * e) / ((2.0 / NB) * (2.0 / NB)) : 0;
    }
    for (int i = 0; i < NB; i++) {                                         // 三重対角の式を、前から消していく
        w[i] = k[i] + k[i + 1] + par.olr_b + CAP - (i ? k[i] * c[i - 1] : 0);
        c[i] = k[i + 1] / w[i];
    }
    for (int turn = 0; turn < n; turn++) {
        for (int i = 0; i < NB; i++) {
            const double high = on.high[i], land = on.land[i];
            al[i] = (dry[i] + snowy(T[i], high) * (SNOW - dry[i]) + 0.16 * clip((-18 - T[i] + 0.006 * high) / 12, 0, 1)) * land + (wet[i] + icy(T[i]) * (SEA_ICE - wet[i])) * (1 - land);
            d[i] = (q[i] * (1 - al[i]) - par.olr_a + ghg + CAP * T[i] + (i ? k[i] * d[i - 1] : 0)) / w[i];
        }
        for (int i = NB - 1; i >= 0; i--) T[i] = d[i] + (i < NB - 1 ? c[i] * T[i + 1] : 0);
    }
    double all = 0, a = 0, b = 0;
    for (int i = 0; i < NB; i++) all += q[i], a += q[i] * al[i], b += q[i] * (dry[i] * on.land[i] + wet[i] * (1 - on.land[i]));
    albedo = a / all, albedo_bare = b / all;
}

// 雪と氷のない地表の反射率を、緯度の帯ごとに求める。大陸の位置と広さ、砂漠と植物の広がりで変わる
template <class Z> std::vector<double> Ages::paint(const std::vector<Z>& z, const std::vector<double>& rain, double ago) const {
    const Flora flora(ago);
    const double wet = moisture(np_mean(T));
    std::vector<double> s(NB), a(NB);
    for (int64_t c = 0; c < m.n; c++) {
        if (!(z[c] > 0)) continue;
        const int b = band_[c];
        const double P = rain[c] * wet, g = flora.green(T[b] - (Z)0.006 * z[c], P, z[c]);
        s[b] += m.area[c] * (LEAF * g + (SOIL + (SAND - SOIL) * clip(1 - P / 0.6, 0, 1)) * (1 - g)), a[b] += m.area[c];
    }
    for (int b = 0; b < NB; b++) s[b] /= std::max(a[b], 1e-12);
    return s;
}

// 地表の反射率の、地球の今との差を、気温の式に渡す
template <class Z> void Ages::shade(const std::vector<Z>& z, const std::vector<double>& rain, double ago) {
    auto v = paint(z, rain, ago);
    for (int i = 0; i < NB; i++) dry_[i] = THROUGH * (v[i] - plain[i]), wet_[i] = THROUGH * (SEA - plain[i]);
}

// 岩の風化の速さ（地球の今を1とする）
template <class Z> double Ages::weather(const std::vector<Z>& z, const std::vector<double>& rain) const {
    const double wet = moisture(np_mean(T));
    std::vector<double> w;
    for (int64_t c = 0; c < m.n; c++) {
        if (!(z[c] > 0)) continue;
        const double t = T[band_[c]] - (Z)0.006 * z[c], p = rain[c] * 1000 * wet;
        if (!(t > -8)) {
            w.push_back(0);
            continue;
        }
        const double l = std::max(300 + 25 * t + 0.05 * (t * t * t), 200.0);
        const double runoff = std::max(p - p / std::sqrt(0.9 + (p / l) * (p / l)), 0.02 * p) / 1000;       // 蒸発散は Turc の式（surface.cpp と同じ）
        w.push_back(std::pow(runoff, 0.65) * std::exp((t - 15) / 13.7) * m.area[c]);
    }
    return np_sum(w) / ref;
}

template <class Z> Ages::Zones Ages::zones(const std::vector<Z>& z) const {
    std::vector<double> a(NB), l(NB), h(NB);
    for (int64_t c = 0; c < m.n; c++) {
        const int b = band_[c];
        a[b] += m.area[c];
        if (z[c] > 0) l[b] += m.area[c], h[b] += m.area[c] * z[c];
    }
    for (int b = 0; b < NB; b++) h[b] /= std::max(l[b], 1e-9), l[b] /= a[b];
    return {l, h};
}

void Ages::calibrate(const std::vector<double>& z, const std::vector<double>& rain) {
    for (int i = 0; i < NB; i++) T[i] = 28.0 - 46.0 * (x[i] * x[i]), dry_[i] = wet_[i] = 0;
    const Zones on = zones(z);
    solve(par.solar, 280.0, on, 200);
    // 地球の今の、雪と氷のない所の平均の反射率。これとの差だけを足すので、ALBEDO を合わせ直さなくてよい
    auto v = paint(z, rain, 0.0);
    double rs = 0, ws = 0;
    for (int i = 0; i < NB; i++) {
        const double w = on.land[i] * (1 - snowy(T[i], on.high[i])), s = (1 - on.land[i]) * (1 - icy(T[i]));
        plain[i] = w * v[i] + s * SEA, v[i] = w + s;
        rs += plain[i], ws += v[i];
    }
    for (int i = 0; i < NB; i++) plain[i] = (plain[i] + 0.02 * rs / ws) / (v[i] + 0.02);      // 一面が雪の帯（南極）では、全体の平均に近づける
    shade(z, rain, 0.0);
    solve(par.solar, 280.0, on, 200);
    ref = 1.0, earth = np_mean(T);
    ref = weather(z, rain);
}

void Ages::step(double t, double dt, const std::vector<float>& z, const std::vector<double>& rain, double volcano, double wear) {
    constexpr int N = 24;
    S_ = solar(t + dt), on_ = zones(z);
    shade(z, rain, std::max(total - t - dt, 0.0));
    const double speed = std::pow(wear, WEAR) * (BARE + (1 - BARE) * curve::interp(t + dt - total, SPREAD_AGO, SPREAD_BY)), a = OUTGAS * dt / N;
    for (int i = 0; i < N; i++) {
        solve(S_, co2, on_, 6);
        const double w = weather(z, rain) * std::pow(co2 / 280.0, 0.3) * speed;
        co2 = clip((co2 + a * volcano) / (1 + a * w / co2), 5.0, 4e5);
    }
    ice_step(z, rain);
    look();
}

double Ages::probe(double other) {
    const auto keep = std::tuple(T, albedo, albedo_bare);
    solve(S_, co2, on_, 200);
    const double a = np_mean(T);
    solve(S_, other, on_, 200);
    const double b = np_mean(T);
    std::tie(T, albedo, albedo_bare) = keep;
    return b - a;
}

void Ages::settle(double t, const std::vector<float>& z, const std::vector<double>& rain) {
    co2 = 3000.0;
    for (int i = 0; i < NB; i++) T[i] = 28.0 - 46.0 * (x[i] * x[i]);
    for (int k = 0; k < 20; k++) step(t, 1.0, z, rain);
}

void Ages::ice_step(const std::vector<float>& z_fine, const std::vector<double>& rain) {
    const Mesh& g = sheet.m;
    const int64_t n = g.n;
    const auto z = to_mesh(z_fine, m.f, g.f), p = to_mesh(std::vector<float>(rain.begin(), rain.end()), m.f, g.f);
    std::vector<float> land(n);
    for (int64_t c = 0; c < n; c++) land[c] = z[c] > 0;
    land = to_mesh(land, g.f, 16);
    const auto& w = around();
    std::vector<float> near(land.size());
    for (size_t i = 0; i < near.size(); i++) {
        double s = 0;
        for (size_t j = 0; j < land.size(); j++) s += w[i * land.size() + j] * land[j];
        near[i] = (float)s;
    }
    near = to_mesh(near, 16, g.f);
    const double mean_T = np_mean(T);
    std::vector<float> s(n), amp(n), t(n), rainy(n), cool(n);
    for (int64_t c = 0; c < n; c++) {
        s[c] = std::abs(std::sin(g.lat[c])), amp[c] = s[c] * std::max(SEASON_A + SEASON_B * near[c], 0.0f);
        t[c] = (float)T[band32_[c]], rainy[c] = (float)(p[c] * moisture(mean_T));
    }
    auto area = [&](auto pick) {
        std::vector<float> v;
        for (int64_t c = 0; c < n; c++)
            if (pick(c)) v.push_back((float)sheet.km2[c]);
        return (double)np_sum(v);
    };
    auto volume = [&](const std::vector<float>& h) {
        std::vector<float> v(n);
        for (int64_t c = 0; c < n; c++) v[c] = h[c] * (float)sheet.km2[c];
        return (double)np_sum(v) / 1000;
    };
    h_warm = sheet.grow(h_cold, z, t, amp, rainy, MELT);
    // 氷期の冷え方の全球平均。氷床が広がらなければ、氷の反射による分は冷えない（広さは前のステップの答えを使う）
    const double more = area([&](int64_t c) { return h_cold[c] > 10 && h_warm[c] <= 10; });
    const double gas = std::log(std::max(1 - 90 / co2, 190.0 / 280)) / std::log(190.0 / 280);              // 下がる量は 90ppm。もとが濃いほど効かない
    chill = GLACIAL * (GAS * gas + DUST + ICE * std::min(more / LGM_ICE, 1.0));
    for (int64_t c = 0; c < n; c++) cool[c] = (float)(chill * LAND * ((float)POLAR_A + (float)POLAR_B * std::pow(s[c], 4.0f)));      // 高緯度ほど大きい
    // 最寒期には海が引いて、浅い海の底も陸になる（引く深さは、前のステップの答えを使う）
    h_cold = sheet.grow(h_warm, z, t, amp, rainy, GROW, -fall, cool, 1 - moisture(mean_T - chill) / moisture(mean_T));
    v_warm = volume(h_warm), v_cold = volume(h_cold);
    fall = std::min(drop_of(area([&](int64_t c) { return z[c] <= 0; })), 1000.0);
}

void Ages::look() {
    std::vector<float> v;
    for (int64_t c = 0; c < sheet.m.n; c++)
        if (h_warm[c] > 10) v.push_back((float)sheet.km2[c]);
    const auto cold = std::count_if(T.begin(), T.end(), [](double t) { return t < -2.0; });
    ice_frac = np_sum(v) / (float)SPHERE;
    edge = std::asin(clip(1 - (double)cold / NB, 0, 1)) * (180 / M_PI);     // 海の氷の縁の緯度（南北の平均）
    frozen = cold == NB;
    mean = np_mean(T);
}

double Ages::warmer() const { return clip(mean - earth, -3, 6); }
double Ages::drop_of(double sea_km2) const { return std::max(v_cold - v_warm, 0.0) * ICE_TO_WATER / std::max(sea_km2, 1.0) * 1000.0; }
double Ages::drop(const std::vector<float>& area, const Mask& ocean) const {
    std::vector<float> v;
    for (size_t c = 0; c < area.size(); c++)
        if (ocean[c]) v.push_back(area[c]);
    return drop_of(np_sum(v) / np_sum(area) * (float)SPHERE);
}

template Ages::Zones Ages::zones(const std::vector<float>&) const;
template Ages::Zones Ages::zones(const std::vector<double>&) const;
template void Ages::shade(const std::vector<float>&, const std::vector<double>&, double);
template void Ages::shade(const std::vector<double>&, const std::vector<double>&, double);

// 二酸化炭素の収支は、地球の今の地形で 280ppm になるように合わせてある。調整は地球の値で行い、ここからこの惑星の値にする
Ages earth_ages(double total) {
    Ages a(64, total);
    a.plain.assign(EARTH_PLAIN, EARTH_PLAIN + NB), a.ref = EARTH_REF, a.earth = EARTH_MEAN;
    a.par = here(64, true);
    return a;
}
