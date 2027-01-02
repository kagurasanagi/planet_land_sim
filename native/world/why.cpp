#include "why.h"

#include "text.h"

using std::format;

double rounded(double x, int digits) {
    if (digits >= 0) return std::stod(format("{:.{}f}", x, digits));
    const double k = std::pow(10.0, -digits);
    return std::nearbyint(x / k) * k;
}

namespace why {
std::string span(double my) {
    const int64_t n = (int64_t)std::nearbyint(my * 100);
    return (n >= 10000 ? format("{}億", n / 10000) : "") + (n % 10000 || n < 10000 ? format("{}万", n % 10000) : "") + "年";
}
double angle(const Vec3& a, const Vec3& b) { return std::acos(std::min(1.0, std::abs(dot(a, b)))) * (180 / M_PI); }
static Vec3 top(const Mat3& I) { return eigh(I).v[2]; }

std::string pole(const Pull& old, const Pull& now, const Mat3& fresh, double gap) {
    const Mat3 was = old.slab + old.hot;
    const Vec3 a = top(was);
    // それだけが変わったときに、安定な軸が動く角度
    std::pair<double, std::string> turn[] = {{angle(top(was + fresh), a), "新しく沈み込んだ板の重さで、"},
                                             {angle(top(now.slab - fresh + old.hot), a), "前に沈んだ板がマントルの深くへ落ちて重さの効き方が変わり、"},
                                             {angle(top(old.slab + now.hot), a), "マントルの底の熱い塊が育って、"}};
    const std::string s = std::max_element(std::begin(turn), std::end(turn))->second + format("自転の安定な軸が{:.0f}度動いた", angle(top(now.slab + now.hot), a));
    gap /= 0.78e-5;
    return s + (gap < 0.5 ? format("。1位と2位の軸の差が地球の{:.2g}倍まで縮まり、順位が入れかわりやすかった", std::max(gap, 0.01)) : "") + "。板の沈む場所しだいで、乱数は使わない";
}

std::string merge(double km, double my, double v) {
    return format("大陸どうしが約{:.0f}kmにわたって接し、{}押し合った", rounded(km, -2), span(my)) + (v < 8 ? "。近づく動きがほぼ止まり、縫い合わさった" : format("。まだ年{:.1f}cmで近づいている", v / 10));
}

static std::string crowd(int plates, int aim, double lack) {
    if (lack <= 1.25 && lack >= 0.8) return "";
    return format("。プレートが{}枚と、目安の{}枚より{}時期（通常の{:.1f}倍）", plates, aim, lack > 1 ? "少なく、起きやすい" : "多く、起きにくい", lack);
}
constexpr const char* DRAWN = "。時期と割れ目の位置は乱数";

std::string rift(double warm, double share, double cold, double heat, double wide, int plates, int aim, double lack) {
    const int q = std::max({std::pair(heat, 0), std::pair(cold, 1), std::pair(wide, 2)}).second;
    return (q == 0 ? format("大陸の下のマントルに熱がたまっていた（割れやすくなる目安の{:.1f}倍）", warm / 0.25) : q == 1 ? "大陸が広く、割れやすかった（下の熱は少ない）" : format("プレートが広すぎた（地表の{}）", percent(share))) +
           crowd(plates, aim, lack) + DRAWN;
}
std::string crack(double share, double wide, double heat, int plates, int aim, double lack) {
    return (wide >= heat ? format("プレートが広すぎた（地表の{}）", percent(share)) : "大陸の下の熱で割れやすくなり、割れ目は薄くて弱い海の側を通った") + crowd(plates, aim, lack) + DRAWN;
}
std::string trench(double age, double old, double want) {
    return format("約{}たって冷えた海底が、重くなって沈み始めた。古い海底が全体の{}あり、起きやすさは地球の{:.1f}倍。時期と場所は乱数", span(rounded(age, -1)), percent(old), want);
}
std::string plume(double heat) {
    return format("前のホットスポットが消え、マントルの{}から新しい熱い柱が上がってきた。時期・場所・大きさは乱数", 0.15 < heat && heat < 0.85 ? "底の熱い塊の縁" : heat >= 0.85 ? "底の熱い塊の中" : "熱い塊から離れた所");
}
std::string round2(double x) { return format("{:.0f}", std::stod(format("{:.2g}", x))); }

std::string climate(const Era& now, const Era& old) {
    const bool colder = now.ice >= old.ice;
    const double sign = colder ? 1 : -1;
    std::vector<std::pair<double, std::string>> s;
    const double r = std::log(now.co2 / old.co2);
    if (sign * r < -0.10) {
        const double v = std::log(now.volcano / old.volcano), w = std::log(now.wear / old.wear);
        std::string by;
        if (sign * v < -0.05) by = colder ? "火山活動の低下" : "火山活動の活発化";
        if (sign * w > 0.05) by += std::string(by.empty() ? "" : "、") + (colder ? "山の侵食と風化の増加" : "山の侵食と風化の減少");
        s.push_back({std::abs(r) / 0.10, format("二酸化炭素が約{}から{}ppmに{}", round2(old.co2), round2(now.co2), colder ? "減った" : "増えた") + (by.empty() ? "" : "（" + by + "）")});
    }
    double d = now.polar - old.polar;
    if (sign * d > 0.03)
        s.push_back({std::abs(d) / 0.03, format("高緯度の陸が{}から{}に{}", percent(old.polar), percent(now.polar), colder ? "増えた" : "減った") + (now.pole > 10 ? format("（極が{:.0f}度移動）", now.pole) : "")});
    d = now.high - old.high;
    if (sign * d > 150) s.push_back({std::abs(d) / 150, format("高緯度の陸が{:.0f}m{}なった", std::abs(d), colder ? "高く" : "低く")});
    if (s.empty()) return "はっきりした変化はなく、氷が残るかどうかの境目をわずかに越えた";
    std::stable_sort(s.begin(), s.end(), [](auto& a, auto& b) { return a.first > b.first; });
    return s[0].second + (s.size() > 1 ? "。" + s[1].second : "");
}
}  // namespace why
