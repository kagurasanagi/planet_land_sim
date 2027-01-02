// 0以上の整数の集まり。並ぶ順は、Python の set と同じ決まりにしてある。国の歴史のいくつかの場所で、この順が結果に効く（wars.end_state など）
#pragma once
#include <cstdint>
#include <vector>

class PySet {
public:
    PySet() : slot_(8, -1) {}
    template <class V> explicit PySet(const V& v) : PySet() { for (auto x : v) add((int64_t)x); }

    bool add(int64_t x) {                                          // 新しく入ったら true
        int64_t* p = find(x);
        if (*p == x) return false;
        *p = x;
        uint64_t mask = slot_.size() - 1;
        if (++used_ * 5 >= mask * 3) grow(used_ > 50000 ? used_ * 2 : used_ * 4);
        return true;
    }
    bool has(int64_t x) const { return *const_cast<PySet*>(this)->find(x) == x; }
    size_t size() const { return used_; }
    std::vector<int64_t> list() const {
        std::vector<int64_t> r;
        for (int64_t x : slot_)
            if (x >= 0) r.push_back(x);
        return r;
    }

private:
    std::vector<int64_t> slot_;                                    // -1 は空き
    uint64_t used_ = 0;

    int64_t* find(int64_t x) {                                     // x のある所か、x を入れる空き
        const uint64_t mask = slot_.size() - 1;
        uint64_t i = x & mask, perturb = x;
        while (true) {
            int near = i + 9 <= mask ? 9 : 0;                      // 続く9つまでを、順に見る
            for (int k = 0; k <= near; k++)
                if (slot_[i + k] == x || slot_[i + k] < 0) return &slot_[i + k];
            perturb >>= 5;
            i = (i * 5 + 1 + perturb) & mask;
        }
    }
    void grow(uint64_t least) {
        uint64_t n = 8;
        while (n <= least) n *= 2;
        std::vector<int64_t> old(n, -1);
        old.swap(slot_);
        for (int64_t x : old)
            if (x >= 0) *find(x) = x;
    }
};
