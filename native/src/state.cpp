#include "state.h"

template <class T> const char* code();
template <> const char* code<bool>() { return "b1"; }
template <> const char* code<int8_t>() { return "i1"; }
template <> const char* code<int32_t>() { return "i4"; }
template <> const char* code<int64_t>() { return "i8"; }
template <> const char* code<float>() { return "f4"; }
template <> const char* code<double>() { return "f8"; }

std::vector<Field> fields(State& w) {
    const int64_t K = w.K, S = w.S, E = w.E, N = w.N;
    return {
#define F(type, name, path, size) {#name, path, code<type>(), size, sizeof(type), (void**)&w.name},
        FIELDS(F)
#undef F
    };
}

bool set_number(State& w, const std::string& p, double v) {
#define F(type, name, path) \
    if (p == path) return w.name = (type)v, true;
    NUMBERS(F)
#undef F
    return false;
}
