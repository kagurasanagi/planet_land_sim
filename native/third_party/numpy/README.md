# numpy の乱数

numpy 2.6.0 の `numpy/random/src/` から、分布（distributions）と PCG64 の C のソースを、そのまま入れています。Python 版と同じ乱数を出すためです。

- もとのまま: `distributions.c`、`ziggurat_constants.h`、`logfactorial.c`、`logfactorial.h`、`pcg64.c`、`pcg64.h`、`numpy/random/distributions.h`、`numpy/random/bitgen.h`
- ここで足したもの: `Python.h`、`numpy/npy_common.h`、`numpy/npy_math.h`（numpy 本体なしでビルドするための、小さな代わり）
- 許諾: `LICENSE-*.md`

`native/src/rng.cpp` の種の混ぜ方（SeedSequence）と、`choice`・`permutation`・`dirichlet` は、numpy の Cython のソースを C++ に書き直したものです。
