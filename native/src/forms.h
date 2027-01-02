// 政体の一覧と違い（planet/forms.py）、出来事の種類（planet/nations.py の KINDS）
#pragma once
#include <cstdint>
#include <initializer_list>
#include <string_view>

enum Form { CHIEF, KING, EMPIRE, REPUBLIC, THEO, KHAN, DUCHY, MARCH, PAPAL, FED, USA, UNITED };
constexpr bool is_in(int64_t f, std::initializer_list<int> v) {
    for (int x : v)
        if (f == x) return true;
    return false;
}
constexpr bool elected(int64_t f) { return is_in(f, {REPUBLIC, THEO, PAPAL, FED, USA}); }      // 治める人を選ぶ政体
constexpr bool royal(int64_t f) { return is_in(f, {KING, DUCHY, MARCH, UNITED}); }             // 王とそれに近い君主の国
constexpr bool league(int64_t f) { return is_in(f, {FED, USA}); }                              // 州の集まった国
//                             首長  王国  帝国  共和  神権  汗国  公国  侯国  教皇  連邦  合衆  連合王
constexpr double F_ATT[] = {0.8, 1.0, 1.1, 0.9, 0.8, 1.35, 0.95, 0.9, 0.5, 0.85, 1.0, 1.0};
constexpr double F_DEF[] = {1.0, 1.0, 1.0, 1.2, 1.1, 0.85, 1.05, 1.1, 1.2, 1.2, 1.15, 1.05};
constexpr double F_REACH[] = {0.6, 1.0, 1.2, 0.8, 1.0, 1.4, 0.9, 0.8, 0.8, 1.1, 1.2, 1.1};
constexpr double F_TAX[] = {0.7, 1.0, 1.05, 1.1, 1.0, 0.6, 1.0, 1.0, 1.0, 0.95, 1.05, 1.0};
constexpr int TITLES[] = {5, 14};                                                              // 公国、王国を名のれる広さ（マス）
constexpr Form crown_of(int64_t n) { return n >= TITLES[1] ? KING : n >= TITLES[0] ? DUCHY : MARCH; }

constexpr std::string_view KINDS[] = {
    "建国", "滅亡", "即位", "幼君", "女王", "王朝交代", "共和制", "断絶", "暗殺", "戦死", "継承法", "継承戦争", "称帝", "政体", "遷都", "離反", "独立", "崩壊", "分割相続",
    "宣戦", "参戦", "講和", "首都陥落", "同盟", "朝貢", "属国", "併合", "合同", "連合", "破綻", "飢饉", "疫病", "冷害", "技術", "大移動", "民族分岐", "言語交替",
    "言語消滅", "宮廷語", "改名", "議会", "侵入", "鎮圧", "離脱", "内乱終結", "革命", "開教", "国教", "分派", "正当化", "断念", "会戦", "引き分け", "寝返り", "占領",
    "封土", "連合王国", "連邦", "加盟", "脱退", "教皇", "寄進", "戴冠", "不承認", "破門", "仲裁", "聖戦の呼びかけ", "対立教皇", "教皇の合一", "街道", "降伏", "捕虜の帰国", "捕虜の奴隷化", "地震"};
// 出来事の種類の番号。kind("建国") のように書く。一覧にない名前は、ビルドのときにエラーになる
struct Kind {
    int no;
    template <size_t N> consteval Kind(const char (&name)[N]) : no(-1) {
        for (int i = 0; i < (int)std::size(KINDS); i++)
            if (KINDS[i] == std::string_view(name, N - 1)) no = i;
        if (no < 0) throw "知らない出来事";
    }
    constexpr explicit Kind(int n) : no(n) {}
};
