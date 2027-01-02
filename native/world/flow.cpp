// 水の流れの経路、流量の集計、河川侵食（GPU）。
//
// - 窪地の処理: Jain et al. 2024 (FastFlow) と同じく、Boruvka 法で窪地どうしを一番低い峠でつなぎ、流路を逆向きにする
// - 集計と陰解法: 流路の木を「2^k 歩先」へ倍々にたどる。どちらも O(log n) 回で終わる
// - 侵食と堆積: Yuan et al. 2019 の式（n=1）
//       dh/dt = U - K Q^m S + G Qs / Q
// - マスより細かい谷: マスの平均の標高は、そこを通る川の高さよりも、支流の谷の高低差のぶんだけ高い。この差は侵食の速さ E に比例する
//   （定常の川の式を、源流からマスの幅まで積分した形）ので、z = h + γE として一緒に解く。これがないと、粗い格子ほど陸が低くなる
// 足し算は整数で行うので、同じ入力なら毎回同じ結果になる。
#include "flow.h"

namespace {
constexpr uint32_t NONE = 0xffffffff;
constexpr int SLOTS = 32, LEFT = SLOTS - 1;           // 印の置き場所。0から順に「何回めの jump で変わったか」、最後は「海につながっていない窪地が残っている」
constexpr float TRAP = 0.95f;                         // flow.hlsl と同じ
}  // namespace

Flow::Flow(const Mesh& mesh) : m(mesh) {
    std::vector<float> a(m.n);
    for (int64_t i = 0; i < m.n; i++) a[i] = m.area[i] * (float)(R_KM * R_KM);
    area_km2 = gpu().array(a);
    for (auto* b : {&rec, &zfill, &lake, &keep, &part}) *b = m.zeros();
    for (auto& b : spare) b = m.zeros();
    for (auto* b : {&sum_[0], &sum_[1], &room_}) *b = m.zeros<int64_t>();
    flag_ = gpu().buffer(SLOTS * 4);
}

Flow& Flow::route(const Gpu::Buf& z, const Gpu::Buf& base_, bool fill) {
    auto& g = gpu();
    base = base_;
    auto [root, tmp, tag, saddle, outlet, low, edge] = spare;
    auto jump = [&](int turn) { run("k_flow_jump", {root, tmp, flag_}, {turn}), std::swap(root, tmp); };
    run("k_receiver", {z, base, m.g_pos, m.g_nb, rec});
    int jumps = 0;
    for (size_t it = 0; it < 40; it++) {
        if (guess_.size() <= it) guess_.push_back(it ? jumps : 10);
        // 根（行き止まり）を求める。GPU から読むのは遅いので、前に呼ばれたときと同じ回数だけ進め、次の峠探しまで済ませてから、足りていたかを確かめる。
        // 根に着いたあとは、何回進めても変わらない
        int to = guess_[it], done = 0;
        g.copy(root, rec), g.fill(flag_);
        for (;;) {
            for (; done < to; done++) jump(done);
            if (fill) {
                g.fill(low, NONE), g.fill(edge, NONE), g.fill(tag);
                run("k_saddle", {z, m.g_nb, root, base, low, edge}), run("k_saddle_edge", {z, m.g_nb, root, base, low, edge});
                run("k_link", {m.g_nb, root, base, edge, saddle, outlet, tag, flag_}, {LEFT});
            }
            auto f = g.list<int32_t>(flag_);
            jumps = (int)(std::find(f.begin(), f.begin() + to, 0) - f.begin()) + 1;
            if (jumps <= to) {
                fill = f[LEFT];
                break;
            }
            to += 2;
        }
        guess_[it] = jumps;
        if (!fill) break;
        g.copy(root, rec);                             // 峠から谷底までの道に印を付ける
        for (int k = 0; k < jumps; k++) run("k_tag", {tag, root}), jump(0);
        g.copy(tmp, rec);
        run("k_reverse", {tag, rec, tmp}), run("k_outlet", {saddle, outlet, tmp});
        g.copy(rec, tmp);
    }
    // 2^k 歩先の表。根まで 2^(jumps-1) 歩以内なので、その手前までは確かめずに作れる
    levels = std::max(jumps - 1, 1);
    while ((int)anc_.size() <= levels) anc_.push_back(m.zeros<int32_t>());
    run("k_anc0", {rec, anc_[0]});
    for (int k = 1; k <= levels; k++) {
        if (k == levels) g.fill(flag_);
        run("k_anc", {anc_[k - 1], anc_[k], flag_});
    }
    levels += g.list<int32_t>(flag_)[0];
    // 水面の高さ = 出口までの道で一番高い所
    auto a = spare[0], b = spare[1];
    g.copy(a, z);
    for (int k = 0; k < levels; k++) run("k_maxup", {a, anc_[k], b}), std::swap(a, b);
    g.copy(zfill, a);
    return *this;
}

Gpu::Buf Flow::accumulate(const Gpu::Buf& v, Gpu::Buf out) {
    auto [a, b] = sum_;
    run("k_to_fix", {v, a});
    for (int k = 0; k < levels; k++) gpu().copy(b, a), run("k_scatter", {a, anc_[k], b}), std::swap(a, b);
    if (!out) out = m.zeros();
    run("k_from_fix", {a, out});
    return out;
}

void Flow::solve(Gpu::Buf a, Gpu::Buf b, const Gpu::Buf& out) {
    auto a2 = spare[2], b2 = spare[3];
    for (int k = 0; k < levels; k++) run("k_affine", {a, b, anc_[k], a2, b2}), std::swap(a, a2), std::swap(b, b2);
    gpu().copy(out, a);
}

// 湖の番号と、水面までの体積
void Flow::lakes(const Gpu::Buf& z0) {
    auto a = spare[2], b = spare[3];
    run("k_lake0", {z0, zfill, base, rec, a});
    for (int k = 0; k < levels; k++) run("k_flow_jump", {a, b, flag_}, {0}), std::swap(a, b);          // 湖の中の道は、流路より短い
    gpu().fill(room_);
    run("k_lake1", {z0, zfill, base, area_km2, a, lake, room_});
    gpu().fill(keep, Gpu::Num(TRAP).i);
}

// s: 前の回に求めた、マスごとの削れた土砂。上流の湖でたまる分を引いて、湖に入る土砂と、埋まる割合を求める
void Flow::trap(const Gpu::Buf& s, double phi) {
    auto [a, b] = sum_;
    auto w = spare[2], w2 = spare[3];
    run("k_trap0", {lake, s, keep, a, w});
    for (int k = 0; k < levels; k++) gpu().copy(b, a), run("k_trap", {a, w, anc_[k], b, w2}), std::swap(a, b), std::swap(w, w2);
    run("k_trap1", {lake, a, room_, keep, part}, {phi});
}

void Flow::erode(const Gpu::Buf& z0, const Gpu::Buf& kq, const Gpu::Buf& ga, const Gpu::Buf& gam, double dt, double phi, const Gpu::Buf& z1, const Gpu::Buf& qs, int iters) {
    auto a = spare[0], b = spare[1], w = spare[4], s = spare[5], zp = spare[6];
    run("k_sp_setup", {z0, zfill, rec, base, m.g_pos, kq, gam, w}, {phi, dt});
    gpu().fill(qs), gpu().fill(s);
    lakes(z0);
    for (int k = 0; k < iters; k++) {
        trap(s, phi);
        run("k_sp_rhs", {z0, zfill, w, base, qs, ga, area_km2, lake, part, zp, a, b}, {phi});
        solve(a, b, z1);
        run("k_sp_mean", {zp, gam, z1}, {phi, dt});
        run("k_supply", {z0, z1, area_km2, base, s}, {phi});
        accumulate(s, qs);
    }
}
