// 地形の区分けと名前: 大陸・島・山脈・砂漠・平原・森・湿原・氷原・海・湖・川（planet/places.py）
//
// 名前はその土地の言語で付ける。住む人の言葉が替わると、名前も移り変わる（names.h の history）
#pragma once
#include "json.h"
#include "people.h"

Json places(People& P);                                // 惑星ファイルの features と同じ形の、地形の一覧。P の乱数の続きを使う
