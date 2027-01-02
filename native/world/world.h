// 気候・氷床・植生・川・湖・湿地（planet/world.py）
#pragma once
#include "refine.h"
#include "climate.h"

struct Built { Store world, climate; };            // world.npz と climate.npz と同じ中身
Built run_world(const Store& terrain, Say say);
