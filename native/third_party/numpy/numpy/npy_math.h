/* numpy の同じ名前のファイルの代わり（planet_land_sim で足したファイル） */
#pragma once
#include <math.h>
#include <limits.h>
#define NPY_NAN ((double)NAN)
#define npy_isnan(x) isnan(x)
#define npy_log1p log1p
#define npy_log1pf log1pf
