// 国の歴史の記録の中の番号 → 画面に出す言葉。planet/ の armies, court, economy, faith, rulers, wars の表。出来事と政体の番号は src/forms.h
#pragma once
#include "utf8.h"

namespace tables {
extern const Texts MODE, TYPE, SKY, LAND;      // 軍のすること、会戦の種類、天気、地形
extern const Texts ROLE, OUT;                  // 家臣の役、いなくなったわけ
extern const Texts TECH, RES;                  // 技術、資源
extern const Texts CREED;                      // 宗教の種類
extern const Texts SUCC, HOW, EXIT;            // 継承法、君主になったわけ、終わり方
extern const Texts STANCE, CB, PACT;           // 国の方針、戦争の目的、国どうしの約束
}
