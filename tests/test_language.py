import re

import numpy as np

from planet.language import RULES, Lang, _apply, kana


def test_kana():
    for a, b in {"karuma": "カルマ", "shinto": "シント", "tsuba": "ツバ", "nyoka": "ニョカ", "fumi": "フミ", "vena": "ヴェナ", "tompe": "トンペ",
                 "chai": "チャイ", "baan": "バーン", "wiyu": "ウィユ", "thal": "サル",
                 "kyong": "キョン", "ryo": "リョ", "shu": "シュ", "byul": "ビュル", "gwok": "グウォク"}.items():
        assert kana(a) == b
    # どの単語も、カタカナだけになる（ローマ字が残らない）
    rng = np.random.default_rng(0)
    for _ in range(20):
        g = Lang.proto(rng, 5000).modern(rng)
        for w in list(g.words.values()) + [g.endonym(rng), g.city(rng, "港"), g.feature(rng, "山"), g.country(rng, "Karu")]:
            assert re.fullmatch("[ァ-ヴー]+", kana(w)), w


def test_sound_change_is_regular():
    """娘の言語の単語は、同じ規則を祖語に当てはめたもの（入れ替わった単語をのぞく）。"""
    rng = np.random.default_rng(4)
    p = Lang.proto(rng, 3000)
    d = p.daughter(rng, 2000)
    table = {n: s for n, s in RULES}
    same = 0
    for c, w in p.words.items():
        for r in d.rules:
            w = _apply(table[r], w)
        same += w == d.words[c]
    assert same / len(p.words) > 0.7                       # 1000年で入れ替わるのは14%


def test_closer_languages_share_more_words():
    rng = np.random.default_rng(1)
    p = Lang.proto(rng, 6000)
    near, far = p.daughter(rng, 1500), p.daughter(rng, 1500)
    a, b = near.daughter(rng, 500), near.daughter(rng, 500)
    f = lambda x, y: np.mean([x.words[c] == y.words[c] for c in x.words])
    assert f(a, b) > f(a, far)
