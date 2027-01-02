#include "territory.h"

#include <numeric>
#include <stdexcept>
#include <unordered_set>

#include "num.h"

namespace {
constexpr int HOLD = 5;                            // この歩数（年）続いた変化だけを採る
constexpr int RISE = 5, FALL = 3;                  // この数のマス（約6万km2）に届いたら領土を出し、これを下回ったら消す
constexpr int HUES = 30, TONES = 4, COLORS = HUES * TONES;

struct Paint { double rgb[COLORS][3], lab[COLORS][3], far[COLORS][COLORS]; };
// 選べる色の一覧。OKLCh（明るさ、あざやかさ、色合い）で等間隔に作る
Paint paints() {
    Paint p;
    const double tone[TONES] = {0.54, 0.66, 0.78, 0.86};
    for (int i = 0; i < COLORS; i++) {
        const double L = tone[i % TONES], h = (double)(i / TONES) / HUES * 2 * M_PI + L * 7, C = L > 0.8 ? 0.10 : L > 0.7 ? 0.13 : 0.145, a = C * std::cos(h), b = C * std::sin(h);
        auto cube = [](double x) { return x * x * x; };
        const double l = cube(L + 0.3963377774 * a + 0.2158037573 * b), m = cube(L - 0.1055613458 * a - 0.0638541728 * b), s = cube(L - 0.0894841775 * a - 1.2914855480 * b);
        const double v[3] = {4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s, -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s, -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s};
        for (int k = 0; k < 3; k++) {
            const double x = clip(v[k], 0, 1);
            p.rgb[i][k] = x < 0.0031308 ? 12.92 * x : 1.055 * std::pow(x, 1 / 2.4) - 0.055;
        }
        p.lab[i][0] = L, p.lab[i][1] = a, p.lab[i][2] = b;
    }
    for (int i = 0; i < COLORS; i++)
        for (int j = 0; j < COLORS; j++) {
            double d[3];
            for (int k = 0; k < 3; k++) d[k] = p.lab[i][k] - p.lab[j][k];
            p.far[i][j] = std::sqrt(dot3(d, d));
        }
    return p;
}

// 国ごとの色。広く長く続いた国から順に、境を接した国と一番違う色を選ぶ。同じ時代（from〜to が重なる）の国の色も散らばらせる
std::vector<uint8_t> colors(const std::vector<Ints>& contact, const std::vector<double>& weight, const Ints& from, const Ints& to) {
    const auto p = std::make_unique<Paint>(paints());
    const int64_t n = weight.size();
    Ints pick(n, -1);
    for (int64_t i : np_argsort(n, [&](int64_t k) { return -weight[k]; })) {
        double same[COLORS] = {}, used[COLORS] = {}, most = 0, best = -1e9;
        for (int64_t j = 0; j < n; j++)
            if (pick[j] >= 0 && from[j] <= to[i] && to[j] >= from[i]) same[pick[j]]++;
        for (int k = 0; k < COLORS; k++) {
            for (int j = 0; j < COLORS; j++) used[k] += std::exp(-(p->far[k][j] / 0.10) * (p->far[k][j] / 0.10)) * same[j];
            most = std::max(most, used[k]);
        }
        for (int k = 0; k < COLORS; k++) {
            double s = 0.30;
            for (int64_t j : contact[i])
                if (pick[j] >= 0) s = std::min(s, p->far[pick[j]][k]);
            if (s -= 0.02 * used[k] * (5 / std::max(most, 1.0)); s > best) best = s, pick[i] = k;
        }
    }
    std::vector<uint8_t> r(n * 3);
    for (int64_t i = 1; i < n; i++)
        for (int k = 0; k < 3; k++) r[i * 3 + k] = (uint8_t)std::nearbyint(p->rgb[pick[i]][k] * 255);
    return r;
}
}  // namespace

Territory territory(const State& st, const Mesh& m, const Ints& keep, const Ints& host, const Ints& uids) {
    auto& [log_cell, log_own, log_mon] = st.log.data;
    Ints log_at{0};
    for (auto& r : st.log.rows) log_at.push_back(log_at.back() + r[0]);
    const int64_t T = log_at.size() - 1;
    // ---- 1年ごとの持ち主の表。値は 0 = 国なし、1〜 = ids の番号＋1 ----
    Ints cells(log_cell.begin(), log_cell.end()), ids;
    for (int32_t o : log_own) if (o >= 0) ids.push_back(o);
    for (Ints* v : {&cells, &ids}) std::sort(v->begin(), v->end()), v->erase(std::unique(v->begin(), v->end()), v->end());
    const int64_t C = cells.size(), G = ids.size();
    if (G >= 65535) throw std::runtime_error("国が多すぎます");
    Ints back(m.n, C), no(ids.empty() ? 1 : ids.back() + 1);
    for (int64_t i = 0; i < C; i++) back[cells[i]] = i;
    for (int64_t i = 0; i < G; i++) no[ids[i]] = i + 1;
    std::vector<uint16_t> H(T * C), D(T * C), row(C);
    for (int64_t t = 0; t < T; t++) {
        for (int64_t i = log_at[t]; i < log_at[t + 1]; i++) row[back[log_cell[i]]] = log_own[i] >= 0 ? (uint16_t)no[log_own[i]] : 0;
        std::copy(row.begin(), row.end(), &H[t * C]);
    }
    // ---- すぐ元に戻った変化を取りのぞく。変化の時期は、続いた変化の始まりに合わせる ----
    std::vector<char> sure(G + 1), live(G + 1);                    // sure: 軍を出したことのある国。変化をすぐ採る
    for (auto& h : st.armies_hosts) if (h[1] >= 0 && h[1] < (int64_t)no.size()) sure[no[h[1]]] = no[h[1]] > 0;
    constexpr int NONE = 65535;
    std::vector<int> cand(C, NONE), count(C);
    std::vector<uint16_t> now(H.begin(), H.begin() + C);
    std::copy(now.begin(), now.end(), D.begin());
    for (int64_t t = 1; t < T; t++) {
        const uint16_t* h = &H[t * C];
        uint16_t* d = &D[t * C];
        std::fill(live.begin(), live.end(), 0);
        for (int64_t i = 0; i < C; i++) live[h[i]] = 1;
        for (int64_t i = 0; i < C; i++) {
            count[i] = h[i] == now[i] ? 0 : h[i] == cand[i] ? count[i] + 1 : 1;
            cand[i] = h[i] == now[i] ? NONE : h[i];
            const uint16_t was = now[i];
            if (count[i] >= HOLD) {
                now[i] = h[i], count[i] = 0, cand[i] = NONE;
                for (int64_t k = t - HOLD + 1; k < t; k++) D[k * C + i] = h[i];
            } else if (was != h[i] && (!live[was] || sure[was] || sure[h[i]])) now[i] = h[i], count[i] = 0, cand[i] = NONE;      // 滅びた国の名と色を、残さない
            d[i] = now[i];
        }
    }
    if (T) std::copy(&H[(T - 1) * C], &H[(T - 1) * C] + C, &D[(T - 1) * C]);
    H.clear(), H.shrink_to_fit();
    // ---- 番号をアプリのものに替え、小さな国を隠す ----
    Territory r;
    r.order = keep;
    const Ints kept = [&] { Ints k = keep; std::sort(k.begin(), k.end()); return k; }();
    for (int64_t u : uids) if (!std::binary_search(kept.begin(), kept.end(), u)) r.order.push_back(u);
    const int64_t L = r.order.size();
    std::vector<uint16_t> to(G + 1);
    std::vector<char> last(G + 1), shown(G + 1);
    for (int64_t i = 0; i < L; i++)
        if (const int64_t u = r.order[i]; u < (int64_t)no.size() && no[u]) to[no[u]] = (uint16_t)(i + 1), last[no[u]] = i < (int64_t)keep.size();
    std::vector<int32_t> nb(C * 6);
    for (int64_t i = 0; i < C * 6; i++) nb[i] = m.nb[cells[i / 6] * 6 + i % 6] >= 0 ? (int32_t)back[m.nb[cells[i / 6] * 6 + i % 6]] : (int32_t)C;
    std::vector<uint16_t> s(C + 1);
    for (int64_t t = 0; t < T; t++) {
        uint16_t* d = &D[t * C];
        Ints n(G + 1);
        std::vector<double> area(G + 1);
        for (int64_t i = 0; i < C; i++) n[d[i]]++, area[d[i]] += m.area[cells[i]] * (float)(R_KM * R_KM);
        int64_t big = 0, small = 0;
        double top = 0;
        for (int64_t g = 1; g <= G; g++) {
            shown[g] = t == T - 1 ? last[g] : (n[g] >= RISE || (shown[g] && n[g] >= FALL)) && to[g];
            big += shown[g], small += n[g] > 0 && !shown[g], top = std::max(top, area[g]);
        }
        r.states.push_back((uint16_t)big), r.cities.push_back((uint16_t)small), r.top.push_back((uint16_t)std::nearbyint((float)top / 1e4f));
        for (int64_t i = 0; i < C; i++) s[i] = shown[d[i]] ? to[d[i]] : 0;
        s[C] = 0;
        for (int64_t i = 0; i < C; i++) {
            uint16_t v = s[i];
            if (t < T - 1 && !v && d[i] && s[nb[i * 6]]) {          // 大きな国に囲まれた都市国家は、穴に見えないように周りの色にする
                bool all = true;
                for (int k = 1; k < 6; k++) all &= s[nb[i * 6 + k]] == s[nb[i * 6]];
                if (all) v = s[nb[i * 6]];
            }
            d[i] = v;
        }
    }
    // ---- 境を接したことのある国の組と、色 ----
    std::unordered_set<uint32_t> pairs;
    auto meet = [&](uint16_t a, uint16_t b) { if (a && b && a != b) pairs.insert((uint32_t)std::min(a, b) << 16 | std::max(a, b)); };
    auto at = [&](int64_t t, int64_t i) { return i == C ? (uint16_t)0 : D[t * C + i]; };
    for (int64_t t = 0; t < T; t++) {
        const bool all = t % 20 == 0 || t == T - 1;
        for (int64_t i = 0; i < C; i++) {
            const uint16_t d = at(t, i);
            const bool turned = t && d != at(t - 1, i);             // 短いあいだだけの国も、まわりの国、前の持ち主と違う色にする
            if (all || turned) for (int k = 0; k < 6; k++) meet(d, at(t, nb[i * 6 + k]));
            if (turned) meet(d, at(t - 1, i));
            if (all) meet(d, at(std::max<int64_t>(t - 20, 0), i));  // 同じ土地を続けて治めた国どうしも、違う色にする
        }
    }
    std::vector<Ints> contact(L + 1);
    for (uint32_t p : pairs) contact[p >> 16].push_back(p & 65535), contact[p & 65535].push_back(p >> 16);
    std::vector<double> weight(L + 1);
    Ints from(L + 1, T), till(L + 1, -1);
    for (int64_t t = 0; t < T; t += 5)
        for (int64_t i = 0; i < C; i++) {
            const uint16_t d = at(t, i);
            weight[d]++, from[d] = std::min(from[d], t), till[d] = t;
        }
    weight[0] = -1;
    r.rgb = colors(contact, weight, from, till);
    // ---- 変わったマスだけを、年の順に並べる ----
    Ints full = cells, src(C);
    std::iota(src.begin(), src.end(), 0);
    for (int64_t c = 0; c < (int64_t)host.size(); c++)              // 国のない土地のうち、となりの国の領土として塗るマス
        if (host[c] >= 0 && host[c] != c && back[host[c]] < C) full.push_back(c), src.push_back(back[host[c]]);
    std::vector<uint16_t> was(full.size());
    std::vector<uint8_t> when(C);                                   // その年の、持ち主が変わった月
    r.at.push_back(0);
    for (int64_t t = 0; t < T; t++) {
        std::fill(when.begin(), when.end(), 0);
        for (int64_t i = log_at[t]; i < log_at[t + 1]; i++) when[back[log_cell[i]]] = log_mon[i];
        for (size_t i = 0; i < full.size(); i++)
            if (const uint16_t d = at(t, src[i]); d != was[i]) r.cell.push_back((uint16_t)full[i]), r.own.push_back(d), r.mon.push_back(when[src[i]]), was[i] = d;
        r.at.push_back((uint32_t)r.cell.size());
    }
    return r;
}
