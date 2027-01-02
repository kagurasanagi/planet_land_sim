// 小数の並びどうしの差。GPU の計算は最後の数桁が変わるので、一番大きい差と、ふつうの差（二乗平均）のそれぞれで決める
#pragma once
#include <cstdio>

#include "gold.h"

template <class A> void diff(Check& c, const std::string& what, const A& got, const Array& want, double most, double usual) {
    if ((int64_t)got.size() != want.size()) return c.number(what + " の個数", (double)got.size(), (double)want.size(), 0);
    double top = 0, sum = 0;
    int64_t at = 0;
    for (int64_t i = 0; i < want.size(); i++) {
        const double e = std::abs((double)got[i] - want.at(i));
        if (!(e <= top)) top = e, at = i;
        sum += e * e;
    }
    const double rms = std::sqrt(sum / want.size());
    c.seen += want.size();
    const bool ok = top <= most && rms <= usual;
    c.bad += !ok;
    printf("    %-20s 差は最大 %.2e、二乗平均 %.2e%s\n", what.c_str(), top, rms, ok ? "" : " [違い]");
    if (!ok) printf("      %lld 番: %.9g（見本 %.9g）\n", (long long)at, (double)got[at], want.at(at));
}
