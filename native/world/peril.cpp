#include "peril.h"

#include "biota.h"
#include "num.h"
#include "text.h"

using std::format;
using namespace peril;

namespace peril {
// 溶岩 km3/年（Green et al. 2022 の図から: 約3.4、2.8、1.7）
std::string rank(double r) { return r >= 4.6 ? "シベリア・トラップを超える規模" : r >= 3.1 ? "シベリア・トラップ級" : r >= 2.3 ? "中央大西洋の巨大噴火級" : r >= 1.3 ? "デカン・トラップ級" : ""; }

// シベリア級の約2080ppm（426→2507。Wu et al. 2021）に合わせた。速さの2乗に比例させたのは自分で決めた式で、中央大西洋級で約1.7倍、
// デカン級で約2〜3℃となり、地球の記録（約2倍、2〜4℃）に近い。ゆっくり出た分は、噴火の間に海と岩が吸う
double gas(double r) { return std::min(2080.0 * ((r / 3.4) * (r / 3.4)), 8000.0); }

double airless(double warm) { return 1 - std::exp(-0.16 * std::max(warm, 0.0)); }              // シベリア級で76%減（Penn et al. 2018）に合わせた、自分で決めた式

// 7℃で35%、10℃で約46%（Kaiho 2022 のオルドビス紀末 40〜52%）。5℃では約1割（石炭紀の氷河時代の始まりは13〜15%。Stanley 2016）。間は自分で決めた
double shiver(double cool) { return interp(cool, std::vector{4.0, 5.0, 7.0, 10.0, 20.0}, std::vector{0.0, 0.10, 0.35, 0.46, 0.70}); }

double crater(double d) { return 180.0 * std::pow(d / 11.0, 0.9); }                            // 約11kmで180km（白亜紀末のチクシュルーブ）

// 落ちた場所による、威力の倍率（自分で決めた）。大量絶滅になるのは、硫黄とすすを大量に出す厚い堆積岩（地表の約13%）に落ちたときだけとする計算がある（Kaiho & Oshima 2017）
static double power(Rock rock) { return rock == Rock::thick ? 1.0 : rock == Rock::land ? 0.4 : 0.25; }

// 直径10kmが厚い堆積岩に落ちて40%（白亜紀末）、上限は60%。直径100km未満のクレーターでは、地球の絶滅との関係が見つからない
double strike(double d, Rock rock) {
    const double e = 0.60 * (1 - std::exp(-1.1 * std::pow(d / 10.0, 4))) * power(rock);
    return e > 0.05 ? e : 0;
}

static std::vector<double> logs(std::vector<double> v) {
    for (double& x : v) x = std::log(x);
    return v;
}
// 10〜20パーセクで約62〜65%、100パーセクで2%。50パーセクは、17%と10%の2つの計算の間をとる
double ozone_nova(double pc) { return interp(std::log(pc), logs({10, 20, 50, 100}), std::vector{0.65, 0.62, 0.135, 0.02}); }
double ozone_burst(double kj) { return interp(std::log(kj), logs({10, 100, 1000}), std::vector{0.145, 0.33, 0.65}); }

// 絶滅を起こした証拠はまだないので、控えめに決めた。オゾンが約半分になると、紫外線は約2倍
double scorch(double ozone, double near) { return interp(ozone, std::vector{0.45, 0.62, 0.65}, std::vector{0.0, 0.15, 0.30}) * near; }
}  // namespace peril

constexpr double LY = 3.2616;                                      // 1パーセクは何光年か
constexpr double NOVA = 2.5e-3, NOVA_PC = 30;                      // 20パーセク以内の回数 /Myr と、記録する距離
static const std::vector<double> BURST_KJ{10, 100, 1000, 3000}, BURST_N{6.0e-3, 1.39e-3, 8.2e-5, 1.2e-5};      // 届くエネルギー kJ/m2 と、それを超える回数 /Myr（5億年で95%、50%、4%から）
constexpr double ROCKS = 0.025, ROCK_KM = 5;                       // 直径5kmを超える小惑星の衝突 /Myr
constexpr double STARS = 4.2e-3, STAR_AU = 3000;

void Perils::hit(double share, std::string text) {
    if (share > 0) toll.push_back({share, std::move(text)});
}
void Perils::jump(double dT, double co2) {
    if (std::abs(dT) > std::abs(jolt)) jolt = dT;
    puff = std::max(puff, co2);
}
std::pair<double, std::string> Perils::take() {
    auto v = std::exchange(toll, {});
    std::sort(v.rbegin(), v.rend());
    double live = 1;
    std::string s, more;
    for (size_t i = 0; i < v.size(); i++) {
        live *= 1 - v[i].first;
        if (!i) s = v[i].second;
        else if (v[i].first > 0.08) more += (more.empty() ? "" : "、") + v[i].second;
    }
    return {1 - live, s + (more.empty() ? "" : "。" + more + "も重なった")};
}
std::string Perils::then(const std::string& text, double share, bool alive) {
    return text + (alive && share > 0 ? "。海の動物の属の約" + percent(share) + "が消失" : alive ? "。生き物への影響は小さい" : "");
}

void Perils::erupt(const Scene& g, double r, bool land, Happening* event) {
    const bool alive = g.total - g.t <= ANIMALS;
    if (!land) {                                                   // 絶滅との関係が見つかっているのは、大陸の噴火だけ
        if (event) event->then = "海の中の噴火で、気候と生き物への影響は小さい";
        return;
    }
    const double top = g.co2 + gas(r), warm = g.frozen ? 0 : g.probe(top), dead = event ? extinction(r) : 0;
    jump(warm, top);
    const double air = airless(warm);
    if (event) {
        std::string s = format("二酸化炭素が約{}から{}ppmに増え", why::round2(g.co2), why::round2(top)) +
                        (warm > 0.3 ? format("、数十万年にわたって気温が約{:.1f}℃上がった", warm) : g.frozen ? "たが、凍った惑星を溶かすほどではなかった" : "た");
        if (warm < 0.5 && !g.frozen)
            s = g.co2 > 3000 ? format("もともと二酸化炭素が多い時代（約{}ppm）で、噴き出した分による温暖化は小さかった", why::round2(g.co2)) : "噴き出した二酸化炭素は少なく、温暖化は小さかった";
        if (air > 0.3) s += format("。海の酸素が約{}減り、{}", percent(air), air > 0.6 ? "広い範囲が酸欠になった" : "所々で酸欠になった");
        if (alive && dead > 0 && warm < 0.5) s += "が、火山ガスで環境が悪化した";         // 消える割合は噴火の規模との統計なので、気温がほとんど変わらなくても0にはならない
        event->then = then(s, dead, alive);
    }
    const std::string kind = rank(r);
    hit(dead, format("大陸での巨大噴火（{}溶岩 約{:.1f} km³/年）による、", kind.empty() ? "" : kind + "、", r) + (air > 0.3 ? "急な温暖化と海の酸欠" : warm >= 0.5 ? "急な温暖化" : "火山ガスでの環境の悪化"));
}

void Perils::impact(const Scene& g, double t, bool comet) {
    const double d = std::min(ROCK_KM * std::pow(rng.uniform(1e-3, 1), -1.0 / 3), 40.0);
    Vec3 x{rng.normal()};
    x.y = rng.normal(), x.z = rng.normal();
    x = x / norm(x);
    const Ground c = g.at(x);
    const Rock rock = !c.land ? Rock::sea : c.sed > 2.0 ? Rock::thick : Rock::land;
    const double dead = strike(d, rock), hole = crater(d), cool = 10.0 * (d / 10.0) * power(rock);
    const char* where = rock == Rock::thick ? "厚い堆積岩の上に落ち、硫黄とすすが空をおおった" : rock == Rock::land ? "古く硬い岩の上に落ち、硫黄とすすは少なかった" : "深い海に落ち、巻き上がったちりは少なかった";
    const std::string s = (c.land ? format("直径約{:.0f}kmのクレーターができた。", rounded(hole, -1)) : "大津波が海岸をおそった。") + where + format("。日光がさえぎられ、数年間、気温が約{:.0f}℃下がった", cool);
    const bool alive = g.total - t <= ANIMALS;
    jump(-cool);
    const char* name = comet ? "彗星" : "小惑星";
    Happening e{t, "impact", format("{}の衝突（直径 約{:.0f}km、{}）", name, d, c.z > 0 ? "陸" : c.land ? "浅い海" : "海"), x};
    e.size = std::nearbyint(c.land ? hole : 0.0), e.then = then(s, dead, alive), e.luck = comet ? why::CHANCE : why::DICE;
    e.why = comet ? "恒星の接近で乱された彗星が、惑星に向かってきた。時期・場所・大きさは乱数" : "小惑星の軌道が、偶然に惑星と交わった。時期・場所・大きさは乱数";
    g.note(e);
    if (alive) hit(dead, format("直径約{:.0f}kmの{}の衝突による、数年の闇と寒さ", d, name));
}

void Perils::nova(const Scene& g, double t) {
    const double pc = NOVA_PC * std::pow(rng.uniform(0.004, 1), 1.0 / 3), o = ozone_nova(std::max(pc, 10.0)), dead = scorch(o, interp(pc, std::vector{5.0, 10.0}, std::vector{1.8, 1.0}));
    const bool alive = g.total - t <= ANIMALS;
    Happening e{t, "nova", format("近くの超新星爆発（約{:.0f}光年）", pc * LY)};
    e.then = then(format("オゾン層が約{}失われ、数百〜数千年のあいだ紫外線が強まった", percent(o)), dead, alive);
    e.why = "寿命の尽きた重い恒星が、近くにあった。時期と距離は乱数", e.luck = why::DICE;
    g.note(e);
    if (alive) hit(dead, format("約{:.0f}光年先の超新星爆発による、オゾン層の破壊と強い紫外線", pc * LY));
}

static double often(double kj) { return interp(std::log(kj), logs(BURST_KJ), logs(BURST_N)); }          // kj を超えるガンマ線バーストの回数 /Myr の対数

void Perils::burst(const Scene& g, double t) {
    auto a = logs(BURST_KJ), n = logs(BURST_N);
    const double u = std::max(often(30.0) + std::log(rng.uniform(1e-6, 1)), n.back());
    std::reverse(a.begin(), a.end()), std::reverse(n.begin(), n.end());
    const double kj = std::exp(interp(u, n, a)), o = ozone_burst(kj), dead = scorch(o);
    const bool alive = g.total - t <= ANIMALS;
    Happening e{t, "burst", format("ガンマ線バーストの直撃（約{} kJ/m²）", why::round2(kj))};
    e.then = then(format("数秒の閃光で、オゾン層が約{}失われ、約10年にわたって紫外線が強まった", percent(o)), dead, alive);
    e.why = "銀河の中の遠い恒星の爆発で、放たれたビームが偶然こちらを向いていた。時期と強さは乱数", e.luck = why::DICE;
    g.note(e);
    if (alive) hit(dead, "ガンマ線バーストによる、オゾン層の破壊と強い紫外線");
}

// 惑星の軌道はほとんど変わらない（100天文単位以内でも約92%は今に近いまま。Raymond et al. 2024）
void Perils::visitor(const Scene& g, double t) {
    const double au = STAR_AU * std::pow(rng.uniform(0.001, 1), 0.5), mass = clip(rng.lognormal(std::log(0.35), 0.7), 0.08, 3.0), speed = rng.uniform(20, 60);
    const double kick = 1774.0 * mass / (au * speed) * 1000.0;     // 太陽が受ける速度の変化 m/s（Fouchard et al.、Kaib & Quinn 2009）
    const int64_t n = rng.poisson(std::min(0.25 * kick / 17.5, 3.0));             // 直径5kmを超える彗星の数。2km超が最強の群れで2〜3個という値から決めた
    for (int64_t i = 0; i < n; i++) comets.push_back(rounded(t + rng.uniform(0.2, 3.0), 1));
    Happening e{t, "star", format("恒星の接近（太陽の約{:.1f}倍の重さ）", mass)};
    e.then = (au >= 100 ? format("約{:.2f}光年（{:.0f}天文単位）まで近づいた", au * 1.496e8 / 9.461e12, rounded(au, -2)) : format("約{:.0f}天文単位まで近づいた", au)) + "。惑星の軌道は変わらず、" +
             (n ? "外側の彗星の群れが乱され、衝突が増えた" : "彗星の群れが少し乱れただけだった");
    e.why = "銀河の中を動く恒星が、偶然に近くを通った。時期と距離は乱数", e.luck = why::DICE;
    g.note(e);
}

void Perils::step(const Scene& g, double dt) {
    const double t0 = g.t - dt;
    struct Todo { double t; int what; };
    std::vector<Todo> todo;
    for (double t : comets)
        if (t <= g.t) todo.push_back({t, 0});
    std::erase_if(comets, [&](double t) { return t <= g.t; });
    const double rate[] = {ROCKS, NOVA * std::pow(NOVA_PC / 20, 3), std::exp(often(30.0)), STARS};
    for (int k = 0; k < 4; k++)
        for (int64_t n = rng.poisson(rate[k] * dt); n > 0; n--) todo.push_back({rounded(t0 + rng.uniform(0, dt), 1), k + 1});
    std::stable_sort(todo.begin(), todo.end(), [](auto& a, auto& b) { return a.t < b.t; });
    for (auto& [t, what] : todo) {
        if (t < 0) continue;
        if (what <= 1) impact(g, t, what == 0);
        else what == 2 ? nova(g, t) : what == 3 ? burst(g, t) : visitor(g, t);
    }
}
