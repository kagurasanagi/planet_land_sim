// まだ C++ に移していない関数。移したら、その行を消す。全部なくなれば、このファイルもいらない
//
// outside の引数は、Python の関数の引数と同じ順。tools/golden.py は、ここにある名前の関数のうち、ほかの組から呼ばれたものを見本に記録する。
#include <stdexcept>

#include "outside.h"

static Say none(State&, const std::string& name, const Say&) { throw std::runtime_error(name + " は、まだ C++ にない"); }
Say (*on_outside)(State&, const std::string&, const Say&) = none;
