// 組C（経済、民族、宗教）の中の関数のうち、native/test/test_life.cpp が1つずつ確かめるもの。ほかの組からは呼ばない
#pragma once
#include "parts.h"

namespace economy {
void tech(State& w, int64_t y);
void epidemic(State& w, int64_t y);
void supply(State& w, int64_t y);
}
namespace folk {
void add(State& w, int64_t c, int64_t e, float m);                          // マス1つ分
void majority(State& w, int64_t y);
void feel(State& w, int64_t y);
void branch(State& w, int64_t y);
void court(State& w, int64_t y);
void riders(State& w, int64_t y);
}
namespace faith {
void rise(State& w, int64_t y);
void split(State& w, int64_t y);
void spread(State& w, int64_t y);
void states(State& w, int64_t y);
}
