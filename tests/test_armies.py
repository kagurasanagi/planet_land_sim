"""軍が通ってよい土地と、退き方。"""
import numpy as np
from planet.armies import MARCH, RETREAT, Armies
from test_roads import world


def test_armies_stay_out_of_other_countries(monkeypatch):
    """軍が新しく入るのは、自分の側、同盟と主従の国、国のない土地、占領しながら進む敵の土地だけ。"""
    W, _ = world(3)
    count = dict(move=0, foe=0, home=0)
    march = Armies.march

    def watched(self, h, foes, m):
        V, S = self.W.wars, self.W.S
        side, pal = V.side[h.w].copy(), set(np.flatnonzero(V.ally[h.s] | (V.lord == h.s)).tolist()) | {int(V.lord[h.s])}
        before, path, mode = h.c, list(h.path), h.mode
        march(self, h, foes, m)
        if h.c == before:
            return
        gone = path[:path.index(h.c) + 1]
        stranger = lambda c: 0 <= self.holder(c) < S and not side[self.holder(c)] and self.holder(c) not in pal
        count["move"] += 1
        for a, c in zip([before, *gone], gone):
            o = self.holder(c)
            assert not stranger(c) or stranger(a), "ほかの国の土地に入った"
            if 0 <= o < S and side[o] == 3 - h.side:
                count["foe"] += 1
                assert mode == MARCH and c == h.c, "敵の土地を、占領しないで通り抜けた"
            elif 0 <= o < S and side[o] == h.side:
                count["home"] += 1
    monkeypatch.setattr(Armies, "march", watched)
    for y in range(301):
        W.step(y)
    assert count["move"] > 200 and count["foe"] > 50 and count["home"] > 50, count


def test_beaten_armies_do_not_slip_through(monkeypatch):
    """都で負けた軍は城壁の中に残る。退く軍は、敵の軍のいるマスに入らない。"""
    W, _ = world(3)
    count = dict(walls=0, retreat=0)
    march, back = Armies.march, Armies.back

    def marched(self, h, foes, m):
        before, mode, full = h.c, h.mode, {f.c for f in foes}
        march(self, h, foes, m)
        if mode == RETREAT and h.c != before:
            count["retreat"] += 1
            assert h.c not in full, "退く軍が、敵の軍のいるマスに入った"

    def backed(self, h, far):
        at, home = h.c, h.c == self.W.cap[h.s] and self.W.occ[h.c] < 0
        back(self, h, far)
        if home:
            count["walls"] += 1
            assert h.c == at and not h.path, "囲まれた都から抜け出した"
    monkeypatch.setattr(Armies, "march", marched)
    monkeypatch.setattr(Armies, "back", backed)
    for y in range(301):
        W.step(y)
    assert count["walls"] > 10 and count["retreat"] > 20, count
