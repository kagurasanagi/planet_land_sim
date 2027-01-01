// あとで起こす出来事の番号。Python の planet/acts.py の ACTS と、名前も順も同じにする（tests/test_native.py が比べる）
#pragma once

#define ACTS(F)                                                                                          \
    F(parliament) F(turn) F(move) F(revolt) F(collapse) F(seize)                                         \
    F(famine) F(bankrupt) F(road) F(end) F(law)                                                          \
    F(tie) F(submit) F(part_ways) F(befriend) F(coalition) F(aim)                                        \
    F(rise) F(grant) F(unite) F(part) F(secede) F(one) F(join) F(league)                                 \
    F(give) F(widen) F(bless) F(expel) F(settle_war) F(rival) F(reunite) F(crusade)                      \
    F(turned) F(slain) F(desert)

enum ActNo {
#define F(name) ACT_##name,
    ACTS(F)
#undef F
    ACT_COUNT
};
