// 国の歴史のはじめの状態を、地形・農耕の始まり・民族の分布から作る。planet/nations.py などの __init__ と同じ計算
//
// 入力（国の格子の点ごとの値。n は点の数）:
//   nb（n×6、ないところは -1）, pos（n×3）, land, crop, biome, walk, relief, elev, wet, sea_near, q（川の流量）, dens, area, landf
//   aet（実蒸発散）, T, P（月ごとの気温と降水、12×n）, farm（農耕の始まり。何年前か）, E, X（民族の番号と割合、n×4）
//   par, age, tongue（言語の系統樹の親と年代、民族ごとの言語）, res（資源、n×7）。res がなければ、heat（気温）も使って代わりを作る
//   risk, shake（地震の起きやすさ 回/年 と境目の種類。なくてもよい）
//   seed, start, seats
#include <numeric>

#include "near.h"
#include "num.h"
#include "parts.h"

namespace {
// 発明の年（何年前か）と、収容力の倍率。並びは economy.cpp の技術と同じ
constexpr int TECHS = 12;
constexpr int YEARS[TECHS] = {5000, 5000, 4700, 3900, 3200, 2900, 2600, 2200, 1400, 900, 850, 900};
constexpr double GAIN[TECHS] = {1.10, 1.15, 1.8, 1.0, 1.5, 1.0, 1.05, 1.5, 1.0, 1.1, 1.0, 1.6};
constexpr double COAST_KM = 800, ROAD_PRICE = 12;

double ramp(double v, double a, double b) { return clip((v - a) / (b - a), 0, 1); }

// 1か月ごとの、行軍のしやすさと作物の育ち
void seasons(State& w, const double* T, const double* P) {
    const int64_t K = w.K;
    for (int64_t c = 0; c < K; c++) {
        double rains[12], grow[12], four[12];
        float speed[12];
        for (int m = 0; m < 12; m++) rains[m] = P[m * K + c];
        const double wet = np_sum(rains, 12) / 12;
        for (int m = 0; m < 12; m++) {
            const double t = T[m * K + c], p = P[m * K + c];
            double snow = 1 - 0.65 * ramp(-t, -3, 6);                                  // 3℃から遅くなり、-6℃で3分の1
            double rain = 1 - 0.55 * ramp(p, 5, 12) * (t > -2);                        // 雨季のぬかるみ
            double flood = w.river[c] && p > 1.4 * wet && p > 2.5 ? 0.8 : 1.0;         // 川の増水
            double heat = 1 - 0.35 * ramp(t, 31, 38);
            w.season_T[m * K + c] = (float)t, w.season_P[m * K + c] = (float)p;
            w.season_speed[m * K + c] = speed[m] = (float)(snow * rain * flood * heat);
            grow[m] = ramp(t, 5, 20) * ramp(p, 0.2, 2.5);
        }
        const float mean = std::max(np_sum(speed, 12) / 12, 1e-6f);
        for (int m = 0; m < 12; m++) {
            w.ease[m * K + c] = w.season_ease[m * K + c] = w.season_speed[m * K + c] / mean;
            four[m] = 0;
            for (int k = 0; k < 4; k++) four[m] += grow[(m + k) % 12];                 // その月から4か月の育ち
        }
        const int64_t best = std::max_element(four, four + 12) - four;
        w.season_reap[c] = (int8_t)((best + 4) % 12);                                  // おもな収穫の月
        w.season_twice[c] = four[(best + 6) % 12] / std::max(four[best], 1e-6) > 0.6 && four[best] > 0.5;      // 1年に2度とれる土地
        w.season_food[c] = 0.6f;
    }
}

// 経済: 資源、発明の年、人口、作柄の波
void wealth(State& w, const Store& in, const Ints& cell) {
    Rng& g = w.eco_rng;
    const int64_t K = w.K;
    if (auto r = in.find("res"); r != in.end()) {
        for (int64_t c = 0; c < K; c++) std::copy_n(r->second.as<float>() + cell[c] * 7, 7, w.eco_res + c * 7);
    } else {                                                       // 地質の図がない時の代わり
        std::vector<double> u(K * 7);
        for (double& v : u) v = g.random();
        for (int64_t c = 0; c < K; c++) {
            const double rel = in.at("relief").at(cell[c]), *q = &u[c * 7];
            const bool has[7] = {rel > 250 && q[0] < .15, rel > 200 && q[1] < .02, q[2] < .30, rel > 300 && q[3] < .06, q[4] < .08, w.steppe[c], in.at("heat").at(cell[c]) > 24 && in.at("aet").at(cell[c]) > .8};
            for (int k = 0; k < 7; k++) w.eco_res[c * 7 + k] = has[k];
        }
    }
    for (int k = 0; k < TECHS; k++) {
        w.eco_when[k] = w.start - YEARS[k] + g.normal(0, YEARS[k] >= 4700 ? 40 : 130);
        w.eco_gain[k] = GAIN[k];
        w.eco_found[k * 2] = w.eco_found[k * 2 + 1] = -1;
    }
    for (int64_t c = 0; c < K; c++) w.eco_T[c * TECHS] = w.ok[c] && w.farm[c] > w.start + 1500;      // 早く農耕の始まった土地は、はじめから青銅器を持つ
    economy::skills(w, 0);
    for (int64_t c = 0; c < K; c++) {
        w.eco_N[c] = w.ok[c] ? 0.85 * w.eco_capa[c] : w.eco_capa[c];
        if (w.ok[c] && w.farm[c] < w.start) w.eco_N[c] = std::min(w.eco_N[c], (double)(0.05f * w.area[c]));
        double dry = 1 - clip(in.at("aet").at(cell[c]) / 0.6, 0, 1);
        w.eco_vary[c] = (float)(1 + 0.8 * dry - 0.4 * w.bigriver[c]);
        w.eco_sus[c] = 1, w.eco_harvest[c] = 1;
    }
    for (int64_t s = 0; s < w.S; s++) {
        w.eco_tau[s] = 0.25, w.eco_paid[s] = 1, w.eco_elite[s] = 0.8, w.eco_coin[s] = 0.95;
        for (int k = 0; k < 3; k++) w.eco_has[s * 3 + k] = 1;
    }
    double k[24][3], u[24], turn[24];                              // 作柄の波: 球の上の、なめらかな模様
    for (auto& r : k)
        for (double& v : r) v = g.normal();
    for (double& v : u) v = g.uniform(2500, 8000);
    for (int i = 0; i < 24; i++) {
        double f = 6371 * 2 * M_PI / u[i] / std::sqrt(dot3(k[i], k[i]));
        for (double& v : k[i]) v *= f;
    }
    for (double& v : turn) v = g.uniform(0, 2 * M_PI);
    const double tall = std::sqrt(2.0 / 24);
    for (int64_t c = 0; c < K; c++)
        for (int i = 0; i < 24; i++) w.eco_B[c * 24 + i] = (float)std::cos(dot3(w.pos + c * 3, k[i]) + turn[i]) * tall;
    for (int i = 0; i < 24; i++) w.eco_long[i] = g.normal();
}

// 民族: マスごとの割合と、言語の系統樹
void peoples(State& w, const Store& in, const Ints& cell) {
    const Array &E = in.at("E"), &X = in.at("X"), &par = in.at("par"), &age = in.at("age"), &tongue = in.at("tongue");
    for (int64_t i = 0; i < par.size(); i++) w.folk_par_.push_back((int64_t)par.at(i)), w.folk_age_.push_back(age.at(i));
    for (int64_t f = 0; f < FOLKS; f++) w.folk_tongue[f] = w.folk_up[f] = w.folk_root[f] = -1, w.folk_ident[f] = 0.35f, w.folk_prest[f] = 0.4f;
    w.folk_count = tongue.size();
    for (int64_t f = 0; f < w.folk_count; f++) w.folk_tongue[f] = (int32_t)tongue.at(f);
    folk::roots(w);
    std::vector<char> rim(w.K);
    for (int64_t c = 0; c < w.K; c++) {
        float *x = w.folk_X + c * 4, sum = 0;
        for (int k = 0; k < 4; k++) w.folk_E[c * 4 + k] = (int32_t)E.at(cell[c] * 4 + k), x[k] = (float)X.at(cell[c] * 4 + k), sum += x[k];
        for (int k = 0; k < 4; k++) x[k] /= std::max(sum, 1e-9f);
        const int32_t f = w.folk_E[c * 4 + (std::max_element(x, x + 4) - x)];
        w.folk_dom[c] = w.folk_was[c] = f;
        w.folk_wast[c] = w.folk_tongue[f < 0 ? FOLKS + f : f];
        w.folk_group[c] = c % 5;
        for (int k = 0; k < 6; k++)
            if (int64_t j = w.nb[c * 6 + k]; w.steppe[c] && j >= 0 && w.ok[j]) rim[j] = 1;
    }
    for (int64_t c = 0; c < w.K; c++)
        if (rim[c]) w.folk_rim.push_back(c);                       // 草原に接する農耕地
    auto& [at, dom, lang, move, lit] = w.folk_log.data;            // 年, マス, 民族, 言語, 移住で入れ替わった割合, 文字の度合い
    at.assign(cell.begin(), cell.end()), dom.assign(w.folk_dom, w.folk_dom + w.K), lang.assign(w.folk_wast, w.folk_wast + w.K);
    move.assign(w.K, 0), lit.assign(w.K, 0);
    w.folk_log.rows.push_back({0, w.K});
}

void roads_(State& w) {
    w.roads_gain = 0.3, w.roads_share = 0.03;
    std::fill_n(w.roads_eid, w.K * 6, -1);
    for (int64_t e = 0; e < w.E; e++) {
        const int64_t i = w.EI[e], j = w.EJ[e];
        const double rough = 0.5 * (w.rough[i] + w.rough[j]);
        w.roads_len[e] = arc_km(w.pos + i * 3, w.pos + j * 3);
        w.roads_time[e] = w.roads_len[e] * rough;
        w.roads_cost[e] = ROAD_PRICE * w.roads_len[e] * std::max(rough, 1.0);
        for (auto [a, b] : {std::pair{i, j}, std::pair{j, i}}) w.roads_eid[a * 6 + (std::find(w.nb + a * 6, w.nb + a * 6 + 5, b) - (w.nb + a * 6))] = e;
    }
    std::fill_n(w.roads_ease, w.K, 1.0), std::fill_n(w.roads_of, w.K, -1);
}

// 国がまだない時の、席ごと・宗教ごとの値
void seats(State& w) {
    const int64_t S = w.S;
    for (int64_t s = S - 1; s >= 0; s--) w.free.push_back(s);
    for (int64_t* a : {w.uid, w.cap, w.rul, w.parent, w.rulers_row, w.rulers_who, w.wars_lord, w.wars_foe, w.court_danger}) std::fill_n(a, S, -1);
    for (int64_t* a : {w.court_id, w.court_house, w.court_folk, w.court_seat}) std::fill_n(a, S * 9, -1);
    for (int64_t* a : {w.faith_up, w.faith_home, w.faith_folk, w.church_seat, w.church_land, w.church_rival}) std::fill_n(a, CREEDS, -1);
    for (double* a : {w.court_risk, w.wars_q, w.unions_force}) std::fill_n(a, S, 1.0);
    std::fill_n(w.leg, S, 0.5), std::fill_n(w.reach, S, 400.0), std::fill_n(w.wars_thr, S, -2.0), std::fill_n(w.armies_home, S, 0.66);
    std::fill_n(w.wars_truce, S * S, -1.0f);
    for (int64_t k = 0; k < CREEDS; k++) w.faith_root[k] = k;
    w.faith_count = 1;
    w.court_base = 0.9, w.court_even = 1.1;
    for (int64_t k = WARS - 1; k > 0; k--) w.wars_free.push_back(k);
}
}  // namespace

std::unique_ptr<State> nations::begin(const Store& in) {
    auto at = [&](const char* name, int64_t i) { return in.at(name).at(i); };
    const int64_t n = in.at("land").size();
    const int64_t start = (int64_t)at("start", 0), seed = (int64_t)at("seed", 0);
    // ---- マス。人の住める陸だけを、詰めて並べる ----
    Ints cell, back(n + 1, -1);
    for (int64_t i = 0; i < n; i++)
        if (at("land", i) && at("E", i * 4) >= 0) back[i] = cell.size(), cell.push_back(i);
    const int64_t K = cell.size();
    std::vector<double> pos(K * 3), farm(K);
    Ints nb(K * 6);
    std::vector<char> ok(K), steppe(K);
    std::vector<float> crop(K);
    for (int64_t c = 0; c < K; c++) {
        const int64_t i = cell[c], b = (int64_t)at("biome", i);
        for (int k = 0; k < 3; k++) pos[c * 3 + k] = at("pos", i * 3 + k);
        for (int k = 0; k < 6; k++) nb[c * 6 + k] = at("nb", i * 6 + k) >= 0 ? back[(int64_t)at("nb", i * 6 + k)] : -1;
        farm[c] = at("crop", i) > 0.06 ? at("farm", i) : -1;
        crop[c] = (float)at("crop", i);
        ok[c] = farm[c] > 0;
        steppe[c] = is_in(b, {11, 12, 13, 16}) && at("crop", i) < 0.25;
    }
    std::vector<int32_t> EI, EJ, SI, SJ;                           // となりどうしと、海ごしの近い岸どうし
    std::vector<double> SD;
    for (int64_t i = 0; i < K; i++)
        for (int k = 0; k < 6; k++)
            if (int64_t j = nb[i * 6 + k]; j > i && (ok[i] || steppe[i]) && (ok[j] || steppe[j])) EI.push_back((int32_t)i), EJ.push_back((int32_t)j);
    Ints shore;
    std::vector<double> there;
    for (int64_t c = 0; c < K; c++)
        if (ok[c] && at("sea_near", cell[c])) shore.push_back(c), there.insert(there.end(), &pos[c * 3], &pos[c * 3] + 3);
    // 2つのマスのあいだが、ずっと海か。両端から70kmまでは、自分の岸とみなす
    auto by_sea = [&](int64_t a, int64_t b, double km) {
        int64_t at_ = cell[a];
        auto near = [&](int64_t i, const double* p) { double s = 0; for (int k = 0; k < 3; k++) s += at("pos", i * 3 + k) * p[k]; return s; };
        for (int s = 1; s < 25; s++) {
            const double f = s / 25.0;
            double p[3];
            for (int k = 0; k < 3; k++) p[k] = pos[a * 3 + k] * (1 - f) + pos[b * 3 + k] * f;
            for (bool go = true; go;) {                             // となりへ移りながら、一番近いマスを探す
                go = false;
                const int64_t from = at_;
                for (int k = 0; k < 6; k++)
                    if (int64_t j = (int64_t)at("nb", from * 6 + k); j >= 0 && near(j, p) > near(at_, p)) at_ = j, go = true;
            }
            if (km * std::min(f, 1 - f) > 70 && at("land", at_)) return false;
        }
        return true;
    };
    for (auto [a, b] : near_pairs(there, COAST_KM / R_KM)) {
        double d[3];
        for (int k = 0; k < 3; k++) d[k] = there[a * 3 + k] - there[b * 3 + k];
        double km = std::sqrt(dot3(d, d)) * R_KM;
        if (km > 200 && by_sea(shore[a], shore[b], km)) SI.push_back((int32_t)shore[a]), SJ.push_back((int32_t)shore[b]), SD.push_back(km);
    }

    auto made = std::make_unique<State>(K, (int64_t)at("seats", 0), (int64_t)EI.size(), (int64_t)SI.size());
    State& w = *made;
    w.seed = seed, w.start = start, w.next = n, w.quiet = 6, w.cause_at = -1;
    w.par_attack = 0.25, w.par_secede = 0.080, w.par_collapse = 0.023, w.par_renew = 0.19, w.par_spread = 0.02, w.par_war = -5.0, w.on_nomads = true;
    w.armies_fall_in = 0.6, w.armies_pace = 8.0, w.armies_store = 12;
    uint64_t part[] = {1, 2, 3, 8, 5, 4, 7, 15, 12, 13, 14, 16}, *k = part;      // 乱数の列の番号。並びは fields.h の RNGS と同じ
#define F(name, path) w.name = Rng{(uint64_t)seed, *k++};
    RNGS(F)
#undef F
    w.back = back;
    std::copy(pos.begin(), pos.end(), w.pos), std::copy(nb.begin(), nb.end(), w.nb), std::copy(farm.begin(), farm.end(), w.farm), std::copy(crop.begin(), crop.end(), w.crop);
    std::copy(EI.begin(), EI.end(), w.EI), std::copy(EJ.begin(), EJ.end(), w.EJ);
    std::copy(SI.begin(), SI.end(), w.SI), std::copy(SJ.begin(), SJ.end(), w.SJ), std::copy(SD.begin(), SD.end(), w.SD);
    for (int64_t c = 0; c < K; c++) {                              // だれも住めない荒れ地は、420km以内で一番近い、人の住める所の国の土地とみなす
        w.host[c] = ok[c] || steppe[c] ? (int32_t)c : -1;
        double near = 420 / R_KM;
        for (int64_t i = 0; w.host[c] != c && i < K; i++)
            if (ok[i] || steppe[i]) {
                double d[3];
                for (int k = 0; k < 3; k++) d[k] = pos[c * 3 + k] - pos[i * 3 + k];
                if (double x = std::sqrt(dot3(d, d)); x < near) near = x, w.host[c] = (int32_t)i;
            }
    }
    std::vector<double> T(K * 12), P(K * 12);
    for (int64_t c = 0; c < K; c++) {
        const int64_t i = cell[c];
        w.cell[c] = i, w.ok[c] = ok[c], w.steppe[c] = steppe[c];
        w.walk[c] = std::max(at("walk", i), 1.0);
        w.rough[c] = std::sqrt(w.walk[c] / 1.5);
        w.def_[c] = (float)(1.1 * clip(at("relief", i) / 300, 0, 3) + 0.5 * clip(at("elev", i) / 1500, 0, 2) + 1.0 * at("wet", i));
        w.wet[c] = at("wet", i);
        w.coast[c] = at("sea_near", i), w.river[c] = at("q", i) > 400, w.bigriver[c] = at("q", i) > 1500;
        w.port_[c] = w.coast[c] || w.bigriver[c];
        w.cap0[c] = std::max(at("dens", i) * at("area", i) * at("landf", i), 30.0);      // 工業化より前の、いっぱいまで増えた人口
        w.area[c] = (float)at("area", i);
        w.own[c] = w.occ[c] = w.prev[c] = w.unions_unit[c] = w.unions_was[c] = -1;
        w.held[c] = w.was[c] = w.wars_lost[c] = -1;
        if (ok[c]) w.queue.push_back(c);
        for (int m = 0; m < 12; m++) T[m * K + c] = at("T", m * n + i), P[m * K + c] = at("P", m * n + i);
    }
    std::stable_sort(w.queue.begin(), w.queue.end(), [&](int64_t a, int64_t b) { return farm[a] > farm[b]; });
    seasons(w, T.data(), P.data());
    seats(w);
    wealth(w, in, cell);
    if (auto r = in.find("risk"); r != in.end())                   // 地震の起きやすさと、境目の種類（planet/quake.py の hazard）
        for (int64_t c = 0; c < K; c++) w.quake_rate[c] = r->second.at(cell[c]), w.quake_kind[c] = (int8_t)in.at("shake").at(cell[c]);
    std::partial_sum(w.quake_rate, w.quake_rate + K, w.quake_sum);
    peoples(w, in, cell);
    roads_(w);
    sea_links(w);
    return made;
}
