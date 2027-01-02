"""軍が通ってよい土地と、退き方。"""
from types import SimpleNamespace

import numpy as np
from planet.armies import GONE, MARCH, RETREAT, STUCK, Armies
from planet.nations import by_sea
from test_roads import world


def test_armies_stay_out_of_other_countries(monkeypatch):
    """軍が新しく入るのは、自分の側、同盟国、国のない土地、占領しながら進む敵の土地だけ。"""
    W, _ = world(3)
    count = dict(move=0, foe=0, home=0)
    march = Armies.march

    def watched(self, h, foes, m):
        V, S = self.W.wars, self.W.S
        side, pal = V.side[h.w].copy(), set(np.flatnonzero(V.ally[h.s]).tolist())
        before, path, mode = h.c, list(h.path), h.mode
        march(self, h, foes, m)
        if h.c == before:
            return
        gone = path[:path.index(h.c) + 1]
        stranger = lambda c: 0 <= self.land(c) < S and not side[self.land(c)] and self.land(c) not in pal
        count["move"] += 1
        for c in gone:
            o = self.holder(c)
            assert not stranger(c), "ほかの国の土地に入った"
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


def test_stranded_armies_surrender():
    """同盟国でない国の中に取り残された軍は、動けずに弱り、降伏して捕虜になる。捕虜は、帰るか、奴隷にされる。"""
    W, _ = world(3)
    A, V = W.armies, W.wars
    for y in range(400):
        W.step(y)
        hosts = [h for v in A.at.values() for side in v for h in side]
        if y > 150 and hosts:
            break
    h = max(hosts, key=lambda h: h.men)
    other = [s for s in np.flatnonzero(W.alive) if not V.side[h.w, s] and not V.ally[h.s, s]]
    h.c = next(c for s in other for c in np.flatnonzero(W.own == s) if W.occ[c] < 0 and all(W.own[j] == s and W.occ[j] < 0 for j in A.nb[c]))      # まわりも同じ国の、奥のマス
    other = [int(W.own[h.c])]
    r, men, n = V.id[h.w], float(V.men[h.s]), 0
    A.taken = []
    while h.mode != GONE:
        at, old = h.c, h.men
        A.order(h, r, A.at[h.w][2 - h.side], 5)
        if h.mode != GONE:
            A.march(h, [], 5)
            A.feed(h, 5)
            assert h.mode == STUCK and h.c == at and h.men < old, "ほかの国の中で動いた"
        n += 1
        assert n < 60
    assert A.taken and A.taken[0][:4] == [W.uid[h.s], h.s, W.uid[other[0]], other[0]] and V.men[h.s] < men
    men, held = float(V.men[h.s]), A.taken[0][4]
    for _ in range(600):
        W.mon += 1
        A.captives()
    assert not A.taken and men <= V.men[h.s] <= men + 0.9 * held + 1e-6


def test_ships_cross_only_the_sea():
    """海をわたる道は、あいだがずっと海の岸どうしだけ。"""
    k = np.arange(40000) + 0.5                                              # 球の上に、ほぼ等しい間隔で並べた点（約110kmおき）
    z, t = 1 - 2 * k / 40000, np.pi * (1 + 5 ** 0.5) * k
    pos = np.stack([(1 - z * z) ** 0.5 * np.cos(t), (1 - z * z) ** 0.5 * np.sin(t), z], 1)
    lon = lambda x: np.array([[np.cos(x / 6371), np.sin(x / 6371), 0.0]])      # 赤道の上の、東へ x km の所
    east = np.arctan2(pos[:, 1], pos[:, 0]) * 6371 * (1 - z * z) ** 0.5
    L = SimpleNamespace(m=SimpleNamespace(pos_np=pos), land=abs(east - 200) > 200)      # 0〜400km が海、ほかは陸
    assert by_sea(L, lon(-20), lon(420), np.array([440.0]))[0], "海峡をわたれない"
    assert not by_sea(L, lon(-420), lon(-20), np.array([400.0]))[0], "陸の上を船で進んだ"
    assert not by_sea(L, lon(-300), lon(420), np.array([720.0]))[0], "海の手前の陸を船で進んだ"


def test_armies_do_not_skip_cells():
    """軍の記録には、1か月に何マスも進んだときの途中のマスも残る。"""
    W, _ = world(3)
    sea = {(a, b) for a in range(W.K) for b, _ in W.armies.sea[a]}
    for y in range(251):
        W.step(y)
    back, last, steps = {int(c): i for i, c in enumerate(W.cell)}, {}, 0
    for h, t, c, *_ in W.armies.track:
        a, b = last.get(h, back[c]), back[c]
        last[h] = b
        if a != b:
            steps += 1
            assert b in W.nb[a] or (a, b) in sea, "途中のマスをとばした"
    assert steps > 200, steps
