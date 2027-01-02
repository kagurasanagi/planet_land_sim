// 計算の結果が、先に決めた目標の範囲に入るかを確かめる
//
//   judge nations フォルダー 5 9 21 [--years 1500] [--save フォルダー] [--set 項目=値 …]
//       国の歴史だけを、計算ずみの地形の上で計算し直す。フォルダーは planet.exe --generate … --keep で残したもの。--set は native/src/fields.h の NUMBERS の項目
//   judge earth 1 2 3 [--f 64] [--total 1000] [--set 係数=値 …]
//       大地の歴史が、地球らしいか。判定は本番の格子（256）で見る
//   judge plates
//       今の地球のプレートの形と、沈んだ板を入れて、力の釣り合いの式が実際の動きを出せるか
//   judge climate
//       地球の地形での気候・植生・川を、観測と比べる
//
// plates と climate と earth は、data/ の地球のデータを使う。目標の範囲は、係数を調整する前に決めた。docs/モデル.md の「国家の歴史の較正」と「地球との比較」
#include "judge.h"

#include <windows.h>

int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);
    try {
        Job o;
        std::string mode;
        auto text = [](const wchar_t* w) {
            std::string s(wcslen(w) * 3, 0);
            s.resize(WideCharToMultiByte(CP_UTF8, 0, w, (int)wcslen(w), s.data(), (int)s.size(), nullptr, nullptr));
            return s;
        };
        for (int i = 1; i < argc; i++) {
            const std::wstring a = argv[i];
            auto value = [&] {
                if (i + 1 >= argc) throw std::runtime_error("値がありません: " + text(argv[i]));
                return std::wstring(argv[++i]);
            };
            if (a == L"--years") o.years = std::stoi(value());
            else if (a == L"--jobs") o.jobs = std::stoi(value());
            else if (a == L"--f") o.f = std::stoi(value());
            else if (a == L"--total") o.total = std::stod(value());
            else if (a == L"--save") o.save = value();
            else if (a == L"--set")
                for (; i + 1 < argc && argv[i + 1][0] != L'-'; i++) {
                    const std::string s = text(argv[i + 1]);
                    const size_t k = s.find('=');
                    if (k == std::string::npos) throw std::runtime_error("項目=値 の形にしてください: " + s);
                    o.set.push_back({s.substr(0, k), std::stod(s.substr(k + 1))});
                }
            else if (mode.empty()) mode = text(argv[i]);
            else if (mode == "nations" && o.folder.empty()) o.folder = a;
            else o.seeds.push_back(std::stoi(a));
        }
        if (mode == "plates") return judge_plates(o);
        if (mode == "climate") return judge_climate();
        if (mode == "nations" && !o.seeds.empty()) return judge_nations(o);
        if (mode == "earth" && !o.seeds.empty()) return judge_earth(o);
        return fputs("judge nations フォルダー 種…、judge earth 種…、judge plates、judge climate のどれかを指定してください\n", stderr), 2;
    } catch (const std::exception& e) {
        fprintf(stderr, "エラー: %s\n", e.what());
        return 2;
    }
}
