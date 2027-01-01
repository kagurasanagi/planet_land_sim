import re
import types

import numpy as np
import pytest
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components

from planet.mesh import get_mesh
from planet.nations import KINDS, Nations
from planet.people import partition, spread


def toy(f=32, seed=0, edge=0.2):
    m = get_mesh(f)
    rng = np.random.default_rng(seed)
    land = m.pos_np[:, 0] > edge
    n = m.n
    return types.SimpleNamespace(m=m, f=f, land=land, walk=np.ones(n), crop=np.where(land, .6, 0), relief=np.zeros(n), elev=np.zeros(n), wet=np.zeros(n), lake=np.zeros(n), ice=np.zeros(n),
                                 q=np.zeros(n), bio=np.zeros((10, n)), biome=np.where(land, 5, 0), dens=np.where(land, 5.0, 0), area=m.area_np * 6371 ** 2, landf=land.astype(float),
                                 sea_near=land & (~land[np.maximum(m.nb_np, 0)]).any(1)), rng


def world(seed=1, mountains=False, tongues=40, **par):
    """平らな丸い大陸に、語族8つ・言語40の人々が住んでいる世界。"""
    L, rng = toy(32, seed, 0.45)
    x = L.m.pos_np
    if mountains:
        L.relief = np.where(L.land & (x[:, 2] > 0), 900.0, 0)
        L.walk = np.where(L.relief > 0, 4.0, 1.0)
    c = x[rng.choice(np.flatnonzero(L.land), tongues, replace=False)]
    E, X = np.full((L.m.n, 4), -1), np.zeros((L.m.n, 4))
    E[L.land, 0], X[L.land, 0] = (x[L.land] @ c.T).argmax(1), 1
    par_, age = np.r_[np.full(8, -1), np.arange(tongues - 8) % 8], np.r_[np.full(8, 7000.0), np.linspace(5200, 6800, tongues - 8)]
    return Nations(L, np.where(L.land, 9000.0, -1), E, X, (par_, age, np.arange(tongues)), seed, None, start=1500, **par), L


@pytest.fixture(scope="module")
def history():
    W, L = world()
    for y in range(1501):
        W.step(y)
        if y % 50 == 0:
            W.check()
    W.finish(W.start)
    W.close()
    return W


def test_language_regions_cover_land_and_are_connected():
    L, rng = toy()
    cells = np.flatnonzero(L.land)
    order = np.arccos(np.clip(L.m.pos_np[:, 0], -1, 1))
    lab, parent, _ = partition(cells, order, np.ones(L.m.n), lambda: rng.lognormal(3, .5), L, rng)
    assert (lab[cells] >= 0).all() and (lab[~L.land] < 0).all()
    assert parent[0] == -1 and (parent[1:] < np.arange(1, len(parent))).all() and (parent[1:] >= 0).all()
    i, j = np.repeat(np.arange(L.m.n), 6), L.m.nb_np.ravel()
    k = (j >= 0) & (lab[i] >= 0) & (lab[i] == lab[np.maximum(j, 0)])
    n, comp = connected_components(coo_matrix((np.ones(k.sum()), (i[k], j[k])), shape=(L.m.n,) * 2), directed=False)
    assert len(np.unique(comp[cells])) == lab.max() + 1


def test_history_is_whole(history):
    """国・君主・戦争の記録に、食い違いがない。"""
    W = history
    assert (W.alive & (W.n >= 5)).sum() > 5 and W.n.max() > 12
    s = W.states
    for u, (a, b, up, folk, by, top) in s.items():
        assert b < 0 or a <= b
        assert up < 0 or (up in s and s[up][0] <= a)
        assert by < 0 or by in s
    R = np.array([r[:4] for r in W.rulers.reign])
    assert (R[:, 3] >= 0).sum() > 500 and (R[R[:, 3] >= 0, 3] >= R[R[:, 3] >= 0, 2]).all()
    for u in np.unique(R[:, 0])[:200]:                                    # 1つの国に、同時に2人の君主はいない
        r = R[R[:, 0] == u]
        assert (r[1:, 2] >= r[:-1, 3]).all() and s[u][0] <= r[0, 2]
    assert all(w[2] <= w[3] and w[0] in s and w[1] in s and w[0] != w[1] for w in W.wars.wlog)
    y = [(e[0], m) for e, m in zip(W.events, W.evm)]
    assert y == sorted(y) and len(W.evm) == len(W.events) and set(W.evm) == set(range(12))      # 月の順に並び、どの月にも出来事がある


def test_every_event_has_a_reason(history):
    """どの出来事にも、起きた理由と乱数の関わり方が付いている。目立った条件がないものは、乱数とする。"""
    from planet.cause import NONE
    W = history
    assert len(W.whys) == len(W.events)
    for e, (text, luck) in zip(W.events, W.whys):
        assert text and "nan" not in text and luck in (0, 1, 2), KINDS[e[1]]
        assert luck == 2 or not text.endswith(NONE)
    assert len({t for t, _ in W.whys}) > 200


def test_reigns_and_wars_have_sensible_length(history):
    R = np.array([[r[2], r[3], r[13]] for r in history.rulers.reign])
    k = (R[:, 1] >= 0) & (R[:, 2] != 5)
    assert 9 < (R[k, 1] - R[k, 0]).mean() < 20
    w = np.array([(w[2], w[3]) for w in history.wars.wlog])
    assert 1.5 < (w[:, 1] - w[:, 0]).mean() < 7


def test_new_dynasty_can_take_a_new_name(history):
    """国号が替わるとき、前の国は滅び、新しい国が同じ年に続く。"""
    e = [e for e in history.events if KINDS[e[1]] == "革命"]
    assert e
    for y, _, new, old, *_ in e:
        a, b = history.states[new], history.states[old]
        assert a[0] == y == b[1] and a[2] == old and b[4] == new


def test_a_year_of_months_keeps_the_yearly_rate():
    """月ごとの率を12回くり返すと、1年の率になる。月の長さの書き方も確かめる。"""
    from planet.wars import long, part
    p = np.array([0.0, 0.05, 0.4, 0.95, 1.0])
    assert np.allclose(1 - (1 - part(p, 12)) ** 12, p)
    assert (long(0.5), long(1), long(3 + 2 / 12)) == ("6か月", "1年", "3年2か月")


def test_seasons(history):
    """冬は行軍しにくく、北と南で季節が逆になる。食べ物の蓄えは、収穫のあとに増える。"""
    S, W = history.season, history
    north, south = W.pos[:, 2] > 0.6, W.pos[:, 2] < -0.6
    assert S.speed[0, north].mean() < 0.7 * S.speed[6, north].mean() and S.speed[6, south].mean() < 0.7 * S.speed[0, south].mean()
    assert np.allclose(S.ease.mean(0), 1, atol=1e-5) and S.speed.min() > 0.05 and S.speed.max() <= 1
    assert abs(np.median(S.reap[north]) - 8) <= 2 and np.isin(S.reap[south], (0, 1, 2, 3, 4, 11)).mean() > 0.9
    food, ratio = S.food.copy(), np.full(W.K, 1.0)
    seen = []
    for q in range(8):
        S.quarter(q * 3 % 12, ratio)
        seen.append(S.food.copy())
    d = np.diff(np.array(seen[3:]), axis=0)
    assert ((d > 0).sum(0) <= 2).all() and np.isfinite(S.food).all()
    S.food = food


def test_months_reach_the_app(history):
    """領土の変わった月が、アプリに渡す記録に残る。君主と戦争の月も同じ。"""
    from planet.chronicle import Chronicle
    from planet.realms import history as realms
    W = history
    r = realms(W, W.uid[np.flatnonzero(W.alive & (W.n >= 5))].astype(np.int64), np.where(W.L.land, np.arange(W.L.m.n), -1), np.array(sorted(W.states)), 32)
    assert len(r["mon"]) == len(r["cell"]) and set(np.unique(r["mon"])) == set(range(12))
    _, A = Chronicle(W, 1, lambda *a: None).pack(r["order"])
    for a, b, m, n in (("rg_from", "rg_to", "rg_fm", "rg_tm"), ("wr_from", "wr_to", "wr_fm", "wr_tm")):
        k = A[b] >= 0
        assert (A[b][k] * 12 + A[n][k] >= A[a][k] * 12 + A[m][k]).all() and set(np.unique(A[m])) == set(range(12))
    t = A["ev_y"] * 12 + A["ev_mon"]
    assert (np.diff(t) >= 0).all()


def test_courtiers(history):
    """家臣: 席は1人ずつで、途中で途切れない。君主になった家臣は、君主の記録とつながり、同じ名になる。"""
    from planet.chronicle import Chronicle
    from planet.court import LEAST, OUT
    W = history
    C, R = W.court, W.rulers.reign
    a = W.alive & (W.n >= LEAST + 3)
    assert (C.id[a, 0] >= 0).mean() > 0.8 and (C.id[~W.alive] < 0).all()
    live = {int(i) for i in C.id[C.id >= 0]}
    for i, p in enumerate(C.people):
        assert (p[3] < 0) == (i in live) and (p[3] < 0 or p[2] <= p[3]) and 0 <= p[17] < len(OUT)
        assert W.states[p[0]][0] * 12 <= p[2] and p[19] < i
    was = [r for r in R if r[19] >= 0]
    assert len(was) > 50
    for r in was:
        p = C.people[r[19]]
        assert p[17] in (OUT.index("君主になる"), OUT.index("離反に加わる"), OUT.index("領地をもらう")) and p[3] <= r[2] * 12 + r[17] + 1       # 小さな国は、3マスになってから君主の記録を残す
    N = Chronicle(W, 1, lambda *a: None)
    for i, r in enumerate(R):
        if r[19] >= 0 and "世" not in N.rname[i][0]:
            assert N.oname[r[19]][0] in N.rname[i][0]
    house = {}
    for p, n in zip(C.people, N.oname):                                     # 同じ家は、同じ家名を使う
        assert house.setdefault(p[5], n[1]) == n[1]


def test_armies_and_battles(history):
    """軍は1か月ずつ隣のマスへ動き、会戦の損害は兵の数を超えない。弱い側が勝つこともある。"""
    from planet.armies import BIG, GONE, TYPE
    W, A = history, history.armies
    assert len(A.battles) > 200 and not A.at
    big = [w for w in W.wars.wlog if w[10]]
    assert len(big) > 50 and all(max(w[6], w[7]) >= BIG[1] * 0.5 for w in big)
    at = {}
    for h, t, c, men, mode, gen, king in A.track:
        war, uid, side, a, b = A.hosts[h]
        assert a <= t and W.L.land[c] and men >= 0
        if h in at:
            t0, c0 = at[h]
            far = A.km(int(W.back[c0]), int(W.back[c]))
            assert t >= t0 and far < 750 * max(t - t0, 1) + 850                # 1か月に進める道のりと、1度の船旅
        at[h] = (t, c)
    assert all(h[4] >= h[3] and -1 <= h[0] < len(W.wars.wlog) for h in A.hosts)
    less = 0
    for b in A.battles:
        assert 0 <= b["la"] <= b["na"] and 0 <= b["lb"] <= b["nb"] and b["win"] in (-1, 0, 1) and 2 <= len(b["steps"]) <= 8
        w = W.wars.wlog[b["war"]]
        assert w[2] * 12 - 1 <= b["t"] <= w[3] * 12 + 1
        n = (b["na"], b["nb"])
        less += b["win"] >= 0 and n[b["win"]] < n[1 - b["win"]]
    assert 0.1 < less / len(A.battles) < 0.5 and len({b["kind"] for b in A.battles}) >= 4
    y, c, g = A.guards[-1]
    assert y % 10 == 0 and len(c) == len(g) > 20 and np.isin(W.own[W.back[c]], np.flatnonzero(W.alive)).mean() > 0.9     # 年の初めの守備。その年のうちに動いた土地は除く


def test_battles_reach_the_app(history):
    """会戦・軍・家臣の表が、たがいに正しい行を指す。"""
    from planet.chronicle import Chronicle
    W = history
    order = np.array(sorted(W.states))
    meta, A = Chronicle(W, 1, lambda *a: None).pack(order)
    text = bytes(A["text"]).decode("utf8").split("\n")
    nw, nr, ng, nb = (len(A[k]) for k in ("wr_a", "rt_state", "rg_state", "bt_war"))
    assert nb > 100 and (0 <= A["bt_war"]).all() and (A["bt_war"] < nw).all() and all(text[i].endswith("の戦い") for i in A["bt_name"])
    assert A["hs_war"].max() < nw and A["ar_host"].max() < len(A["hs_war"]) and A["ar_gen"].max() < nr and A["ar_king"].max() < ng and A["rt_king"].max() < ng and A["rt_prev"].max() < nr
    assert (np.diff(A["ar_t"]) >= 0).all() and (np.diff(A["rt_state"]) >= 0).all() and A["gd_at"][-1] == len(A["gd_cell"]) == len(A["gd_men"])
    k = A["ev_kind"] == meta["kinds"].index("会戦")
    i = A["ev_n"][k]
    assert k.sum() > 50 and (A["bt_t"][i] == A["ev_y"][k] * 12 + A["ev_mon"][k]).all() and (A["bt_name"][i] == A["ev_c"][k]).all()
    won = np.where(A["bt_win"][i] == 0, A["bt_a"][i], A["bt_b"][i])
    assert (won == A["ev_a"][k]).all() and not any("会戦#" in t for t in text)


def test_forms_follow_size_and_lord(history):
    """公国・侯国・封土・同君連合。王国でない小さな国は公国か侯国になり、封土は主君から離れるまで従う。"""
    from planet.forms import DUCHY, EMPIRE, KING, MARCH, TITLES, UNITED, USA
    from planet.nations import KINDS
    from planet.wars import PACT
    W = history
    n = {k: sum(KINDS[e[1]] == k for e in W.events) for k in KINDS}
    assert n["封土"] > 5 and n["合同"] > 5 and n["連合王国"] + n["連邦"] > 3 and n["政体"] > 20
    a = W.alive & np.isin(W.form, (DUCHY, MARCH))
    assert a.sum() > 5 and W.n[a].mean() < W.n[W.alive & np.isin(W.form, (KING, EMPIRE, UNITED))].mean()
    king = [(u, y) for u, y, f in W.forms_log if f == KING and W.states[u][0] == y and W.states[u][5] < TITLES[1]]
    assert len(king) < 0.2 * len(W.states)                                   # 小さな国が、はじめから王国を名のることは少ない
    fief = [p for p in W.wars.pacts if PACT[p[0]] == "封土"]
    assert len(fief) >= n["封土"] and all(p[3] <= p[4] for p in fief) and set(p[0] for p in W.wars.pacts) <= set(range(len(PACT)))
    ten = [u for u, *_ in ((r[0], r[12]) for r in W.rulers.reign if r[12] == 10)]
    assert len(ten) > 5 and all(W.states[u][2] >= 0 for u in ten)               # 封土の初代には、主君の国がある
    assert not [1 for u, y, f in W.forms_log if f == USA and y < W.start - 1200]


def test_units_of_unions(history):
    """連合王国と連邦の州: マスは、その国のもの。州の記録は、国と時期がつながる。"""
    from planet.forms import EMPIRE, LEAGUE, UNITED
    W, U = history, history.unions
    U.tidy(W.y)
    assert len(U.units) > 10
    c = np.flatnonzero(U.unit >= 0)
    assert all(U.units[u][0] == W.uid[W.own[k]] and U.units[u][3] < 0 for k, u in zip(c, U.unit[c]))
    for r in U.units:
        assert W.states[r[0]][0] <= r[2] and (r[3] < 0 or r[2] <= r[3]) and set(r[5:]) <= {0, 1}
    for s in np.flatnonzero(W.alive & np.isin(W.form, (*LEAGUE, UNITED))):
        assert len(U.mine(s)) >= 2 and W.form[s] != EMPIRE and 0.3 < U.force[s] <= 1


def test_occupation_and_area_reach_the_app(history):
    """占領の移り変わりと、マスごとの広さを足した面積が、表に入る。"""
    from planet.chronicle import Chronicle
    W = history
    _, A = Chronicle(W, 1, lambda *a: None).pack(np.array(sorted(W.states)))
    assert A["oc_at"][-1] <= len(A["oc_t"]) == len(A["oc_cell"]) == len(A["oc_state"]) > 1000
    assert (np.diff(A["oc_t"]) >= 0).all() and (A["oc_state"] == 0).sum() > 100
    now = np.zeros(W.L.m.n, int)
    now[A["oc_cell"]] = A["oc_state"]                                      # 同じマスは、後の行が残る
    assert ((now[W.cell] > 0) == (W.occ >= 0)).all()
    k = A["sr_y"] == W.y
    assert k.any() and np.allclose(A["sr_area"][k] / A["sr_n"][k], W.area.mean(), rtol=0.5) and A["sr_area"][k].sum() > 0.5 * W.area[W.own >= 0].sum()


def test_places_reach_the_app(history):
    """マスごとの、月の気温と雨、海までの距離、近くで採れるものが、表に入る。"""
    from planet.chronicle import Chronicle
    from planet.economy import RES
    W = history
    meta, A = Chronicle(W, 1, lambda *a: None).pack(np.array(sorted(W.states)))
    n = W.L.m.n
    t = A["pl_temp"].reshape(n, 12)
    assert t[W.cell].min() > -900 and t[W.cell].max() < 600 and np.ptp(t[W.cell], axis=1).max() > 50
    assert len(A["pl_rain"]) == n * 12 and A["pl_sea"][W.cell[W.coast]].mean() < A["pl_sea"][W.cell[~W.coast]].mean()
    assert meta["goods"] == RES and A["pl_res"].max() < 1 << len(RES) and (A["pl_res"] > 0).any() and set(np.unique(A["pl_reap"][W.cell])) <= set(range(1, 13))


def test_dead_state_leaves_the_map():
    """5年続かない持ち主でも、もとの国が滅びていれば、地図ではすぐに新しい持ち主になる。"""
    from planet.realms import settle
    H = np.full((20, 3), 1, np.uint16)
    H[5:8, 0] = 2                                                          # 3年だけの反乱。もとの国は残っている
    assert (settle(H.copy()) == 1).all()
    H[10:, :] = 3                                                          # 1の国が滅びる
    H[10:12, 1] = 2
    D = settle(H.copy())
    assert (D[10:] != 1).all() and D[10, 1] == 2 and D[19, 1] == 3 and (D[:10] == 1).all()


def test_popes_are_chosen(history):
    """教皇領の長は選ばれ、子は継がない。教皇の座は、その教えの土地にある。"""
    from planet.forms import PAPAL
    from planet.nations import KINDS
    from planet.rulers import HOW
    W, H = history, history.church
    assert H.log and all(k < W.faith.count and (b < 0 or a <= b) for k, a, b, *_ in H.log)
    assert any(KINDS[e[1]] == "教皇" for e in W.events)
    land = {u for u, y, f in W.forms_log if f == PAPAL}
    assert {HOW[r[12]] for r in W.rulers.reign if r[16] == PAPAL} <= {"選出", "簒奪", "建国"}
    for k in np.flatnonzero(H.land >= 0):
        assert int(H.land[k]) in land and W.faith.f[H.seat[k]] >= 0


def test_unions_reach_the_app(history):
    """州と教皇の座が、アプリに渡す表に入る。出来事の文に、埋まらないところがない。"""
    from planet.chronicle import SAYS, Chronicle
    C = Chronicle(history, 1, lambda *a: None)
    meta, A = C.pack(np.array(sorted(C.sname)))
    n = len(A["un_state"])
    assert n > 10 and A["ul_unit"].max() <= n and len(A["ul_cell"]) == len(A["ul_unit"]) == A["ul_at"][-1]
    assert len(A["ps_faith"]) == len(history.church.log) and len(A["ft_pope"]) == history.faith.count
    assert len(meta["forms"]) == len(meta["titles"]) == len(meta["queens"]) == 12 and "封土" in meta["pacts"]
    for e in C.events():
        say = meta["says"][e[1]]
        assert ("{A}" not in say or e[2] >= 0) and ("{B}" not in say or e[3] >= 0) and ("{C}" not in say or e[5]), (SAYS[e[1]], e)


def test_same_seed_same_history():
    out = []
    for _ in range(2):
        W, _ = world(3)
        W.run(lambda *a: None, 300)
        out.append((np.stack([W.log_own, W.log_mon]), W.events, W.rulers.reign, W.evm))
    assert out[0][3] == out[1][3] and np.array_equal(out[0][0], out[1][0]) and out[0][1] == out[1][1] and out[0][2] == out[1][2]


def test_mountains_keep_small_states():
    W, L = world(2, mountains=True)
    W.run(lambda *a: None, 1200)
    high = L.relief[W.cell] > 0
    n = np.where(W.own < W.S, W.n[np.minimum(W.own, W.S - 1)], 1)
    k = W.own >= 0
    assert n[k & ~high].mean() > 1.3 * n[k & high].mean()


def test_names_follow_the_people(history):
    """国・君主・町に名が付き、話す言葉が替わった土地では名も移る。"""
    from planet.chronicle import Chronicle
    from planet.names import AVOID, FAMOUS
    C = Chronicle(history, 1, lambda *a: None)
    for y in (1500, 3000, 4500):                                              # 同じ時代に同じ名の国はない
        n = [C.name_at(u, y).text for u, r in history.states.items() if r[0] <= y and (r[1] < 0 or r[1] > y)]
        assert len(n) == len(set(n))
    ok = re.compile("[ァ-ヴー一-鿿々〇ぁ-ん・ （）]+")
    names = [n.text for h in C.sname.values() for _, n in h]
    assert all(ok.fullmatch(n) for n in names) and not set(names) & set(AVOID)
    kings = [n for n, _ in C.rname]
    assert all(kings) and all(ok.fullmatch(n) for n in kings) and not set(kings) & set(FAMOUS)
    moved = 0
    for k in range(0, history.K, 3):
        h = C.town(k)
        assert h[0][2] == 0 and all(a[0] <= b[0] for a, b in zip(h, h[1:])) and all(ok.fullmatch(n.text) for _, n, _ in h)
        moved += len(h) > 1
    assert moved > 0
    order = np.array(sorted(C.sname))
    meta, A = C.pack(order)
    text = bytes(A["text"]).decode("utf8").split("\n")
    assert len(text) == meta["strings"]
    for t in ("st", "nm", "fm", "cp", "tw", "rg", "sr", "ev", "wr", "pc", "fk"):
        assert len({len(v) for k, v in A.items() if k.startswith(t + "_") and not k.endswith("_rgb")}) == 1, t
    for t in ("nm", "fm", "cp", "rg", "sr"):
        assert (np.diff(A[t + "_state"]) >= 0).all() and A[t + "_state"].min() >= 1 and A[t + "_state"].max() <= len(order)
    assert (np.diff(A["ev_y"]) >= 0).all() and A["ev_kind"].max() < len(meta["says"]) and A["nm_text"].max() < len(text)
    assert {x["family"] for x in meta["tongues"]} <= set(range(len(meta["families"])))
    want = {"日本語族", "シナ・チベット語族", "朝鮮語族", "ドラヴィダ語族"}               # 地球の言語も、この惑星で話される
    assert want <= set(meta["families"])


def test_wars_need_a_cause(history):
    """国境・征服・資源・朝貢の戦争は、口実を整えるか、前の口実を使うか、大義のないまま始める。口実には1年以上かかる。"""
    from planet.nations import KINDS
    from planet.wars import CB
    W, made, seen = history, {}, set()
    for (y, k, a, b, cell, val, size), why, mon in zip(W.events, W.whys, W.evm):
        k = KINDS[k]
        if k == "正当化":
            assert CB[int(val)] not in ("奪回", "同胞", "聖戦", "独立", "内戦", "連合")
            made[a, b] = y + mon / 12
        elif k == "宣戦" and CB[int(val)] in ("国境", "征服", "資源", "朝貢"):
            m = re.match(r"(\d+年(?:\d+か月)?)かけて口実を整えた|(前に整えた口実を使った)|(大義のないまま攻めこんだ)", why[0])
            assert m, why
            seen.add(m.lastindex)
            if m[1]:
                n = [int(x) for x in re.findall(r"\d+", m[1])] + [0]
                t = n[0] + n[1] / 12
                assert 1 <= t <= 10
                if (a, b) in made:                                            # 小さい国どうしのものは、年表に残さない
                    assert y + mon / 12 - made[a, b] == pytest.approx(t)
    assert seen == {1, 2, 3} and len(made) > 100


def test_claims_run_out():
    """整えた口実は、期限の年まではすぐ宣戦に使え、過ぎると作り直しになる。"""
    from types import SimpleNamespace as Bag
    from planet.wars import CLAIM, Wars
    for y, direct in ((CLAIM, True), (CLAIM + 1, False)):
        began = []
        off = np.full((2, 2), False)
        w = Bag(war=off, ally=off, lord=np.array([-1, -1]), truce=np.full((2, 2), -1.0), W=Bag(now=y, alive=np.array([True, True]), hand=np.zeros(2), uid=np.array([7, 9]), n=np.array([9, 9]), rulers=Bag(eff=np.zeros((2, 6))), form=np.zeros(2, int), event=lambda *a, **k: None), rng=np.random.default_rng(0),
                claim={(7, 9): CLAIM}, plot={}, gr=np.zeros((2, 2)), choose=lambda *a: ("国境", np.array([3])), begin=lambda *a: began.append(a[-1]))
        Wars.aim(w, 0, 1, y, 1.0)                                             # 力の差が小さいので、大義のないまま攻めることはない
        assert bool(began) == direct and bool(w.plot) != direct


def test_noun_table_is_clean():
    """一般名詞の表: 重なりがなく、漢字の語にはよみがあり、使わない名が入っていない。"""
    from planet.names import AVOID, FAMOUS, SECTS
    from planet.nouns import PLACE, table
    T = table()
    J = {a for v in T[PLACE].values() for a, _ in v}
    assert {"薩摩", "長野", "横浜"} <= J and not J & {"琉球", "日本", "中央", "北"} and len(J) > 1500
    w = [x for s in T.values() for v in s.values() for x in v]
    assert len(T) >= 12 and min(len(v) for s in T.values() for v in s.values()) >= 12
    assert len({a for a, _ in w}) == len(w)
    for a, y in w:
        assert re.fullmatch("[ァ-ヶー一-鿿々ぁ-ん]+", a) and bool(re.search("[一-鿿々]", a)) == bool(y) and re.fullmatch("[ぁ-んー]*", y), a
        assert a in J or not {a, y} & {*AVOID, *FAMOUS, *SECTS}, a


def test_names_from_nouns(history, monkeypatch):
    """一般名詞から名を付けても歴史は変わらず、同じ時代に同じ名の国はない。君主の名は、国の名とは別の分類から選ぶ。"""
    from planet.chronicle import Chronicle
    from planet.names import AVOID, FAMOUS
    from planet.nouns import PLACE, table
    from planet.setting import HERE
    a = Chronicle(history, 1, lambda *a: None)
    monkeypatch.setattr(HERE, "naming", 1)
    b, c = (Chronicle(history, 1, lambda *a: None) for _ in range(2))
    order = np.array(sorted(a.sname))
    (ma, A), (mb, B) = a.pack(order), b.pack(order)
    for k in A:                                                               # 名前のほかは、同じ記録になる
        if k[:3] in ("st_", "fm_", "cp_", "sr_", "wr_", "pc_", "sf_", "fc_", "fh_") or k in ("rg_from", "rg_to", "rg_age", "fk_born", "fk_pop", "ft_y"):
            assert np.array_equal(A[k], B[k]), k
    assert b.sname == c.sname and b.rname == c.rname                          # 何度作っても同じ名
    for y in range(0, 1501, 100):
        n = [b.name_at(u, y).text for u, r in history.states.items() if r[0] <= y and (r[1] < 0 or r[1] > y)]
        assert len(n) == len(set(n))
    names = {n.text for h in b.sname.values() for _, n in h}
    J = {w for v in table()[PLACE].values() for w, _ in v}
    assert not (names - J) & {*AVOID, *FAMOUS} and not any("第3" in n for n in names) and any(n.endswith("第2") for n in names)
    folk = [n.text for n in b.fname]
    old, heirs = {}, 0
    for u in sorted(b.sname):                                                 # 昔の国の名は、同じ民族か同じ都の国だけが受けつぐ。ほかの民族の名は使わない
        _, d, _, e, _, top = history.states[u]
        k = b.caps[u][0][1]
        e = e if e >= 0 else b.folk_at(k, b.sname[u][0][0])
        y, n = b.sname[u][0]
        assert n.text == folk[e] or n.text not in folk, n.text
        if n.mean.startswith("昔の"):
            heirs += 1
            base = n.mean[2:-4]
            assert any(z >= 0 and y - 1000 < z <= y and t >= 12 and (e in q or k in c) and base in m for z, t, q, c, m in old.values()), n.text
        else:
            assert not n.text.endswith("第2"), n.text
        turn = [(q, c) for v, _, q, c, _ in history.rulers.dynasty if v == u]      # 途中で支配する民族が替わって、名を変えることがある
        old[u] = (d, top, {e} | {q for q, _ in turn}, {k} | {c for _, c in turn}, " ".join(x.text for _, x in b.sname[u]))
    assert heirs
    for i, r in enumerate(history.rulers.reign):                               # 君主は「名・家名」。王朝の名は家名
        nm, house = b.rname[i]
        assert nm.count("・") == 1, nm
        if house and r[12] != 6:
            assert house[:-1] in nm, (nm, house)
    assert len(set(folk)) == len(folk) and len(set(t.name for t in b.tongues.values())) == len(b.tongues)
    from planet.names import Name, label
    assert label(Name("化粧水", "けしょうすい", "", "", "", "", 0), "川") == "化粧水川" and label(Name("白川", "しらかわ", "", "", "", "", 0), "川") == "白川"
    T = table()
    place = [t for t in b.tongues.values() if t.family == PLACE]               # 日本の地名は、どれか1つの語族で使う
    assert place and names & J and {w for t in b.tongues.values() for w, _ in t.more}.isdisjoint(J)
    for t in b.tongues.values():
        assert not {w for w, _ in t.more} & {w for w, _ in t.wide} and {w for w, _ in t.near} <= {w for w, _ in t.wide} and t.family in T
    assert (ma["people"], mb["people"]) == ("人", "民族") and len(ma["says"]) == len(mb["says"])
    text = bytes(B["text"]).decode("utf8").split("\n")
    revolt = B["ev_kind"] == mb["kinds"].index("離反")
    assert revolt.any() and {text[i] for i in B["ev_c"][revolt]} <= set(folk)


def test_samurai_names(history, monkeypatch):
    """人名だけを戦国武将風にしても、歴史も国の名も変わらない。通字を受けつぎ、実在の武将の名は使わず、同じ名の人はいない。"""
    from planet import samurai as Z
    from planet.chronicle import Chronicle
    from planet.forms import ELECTED
    from planet.setting import HERE
    a = Chronicle(history, 1, lambda *a: None)
    monkeypatch.setattr(HERE, "people", 1)
    b = Chronicle(history, 1, lambda *a: None)
    order = np.array(sorted(a.sname))
    (ma, A), (_, B) = a.pack(order), b.pack(order)
    for k in A:
        if k not in ("text", "ev_why", "ev_c") and not k.endswith(("_name", "_house", "_yomi", "_text", "_mean", "_sect", "_who")) and A[k].dtype.kind in "iu" and k[:3] in ("st_", "fm_", "cp_", "sr_", "wr_", "pc_", "bt_", "hs_", "ar_", "rg_", "rt_"):
            assert np.array_equal(A[k], B[k]), k
    assert a.sname == b.sname and a.fname == b.fname
    men, R = history.court.people, history.rulers.reign
    n = [b.officer(i) for i, p in enumerate(men) if p[19] < 0]
    assert len(n) > 1000 and len(set(n)) > 0.995 * len(n)
    own = [b.rname[i][0] for i, r in enumerate(R) if r[19] < 0 and r[12] != 6]
    assert len(set(own)) > 0.995 * len(own) and len(set(own) & set(n)) < 5
    assert not {x for x in own + n} & Z.REAL and not {g for g, _ in b.oname} & Z.GIVEN and not {h for _, h in b.oname} & Z.CLANS
    assert all(Z.HIRA.fullmatch(x) for x in b.ryomi + b.oyomi)
    share = []
    for u, rows in b.rows.items():                                             # 同じ王朝の続く2人が、同じ字を持つ割合
        for i, j in zip(rows, rows[1:]):
            if R[i][1] == R[j][1] and not R[i][5] and not R[j][5] and R[j][16] not in ELECTED and R[j][19] < 0 and R[i][16] not in ELECTED and b.rname[i][1] == b.rname[j][1]:
                share.append(bool(set(b.rname[i][0][-2:]) & set(b.rname[j][0][-2:])))
    assert len(share) > 200 and np.mean(share) > 0.5
    assert b.N.people.gift


def test_same_name_at_the_same_time_uses_directions(history, monkeypatch):
    """昔の国の名を継ぐとき、同じ名の国が同時にあれば方角を、なければ番号などを付ける。"""
    from planet.chronicle import Chronicle
    from planet.nouns import COMPASS
    from planet.setting import HERE
    monkeypatch.setattr(HERE, "naming", 1)
    C, W = Chronicle(history, 1, lambda *a: None), history
    way = tuple(w.split(":")[0] for w in COMPASS)
    end = lambda u: W.states[u][1] if W.states[u][1] >= 0 else 1 << 30
    use = [(u, y, C.sname[u][i + 1][0] if i + 1 < len(C.sname[u]) else end(u), n.mean[2:-4] if n.mean.startswith("昔の") else n.text, n) for u in C.sname for i, (y, n) in enumerate(C.sname[u])]
    seen = 0
    for u, y, z, base, n in use:
        if n.mean.startswith("昔の"):
            with_me = [v for v, a, b, q, _ in use if v != u and q == base and (a < y < b or a == y)]
            assert bool(with_me) == (n.text in [w + base for w in way]), (n.text, base, with_me)
            seen += bool(with_me)
    print("方角の名", seen, "継いだ名", sum(n.mean.startswith("昔の") for *_, n in use))
    P = W.L.m.pos_np
    at = lambda lon, lat: int(np.argmax(P @ [np.cos(np.radians(lat)) * np.cos(np.radians(lon)), np.cos(np.radians(lat)) * np.sin(np.radians(lon)), np.sin(np.radians(lat))]))
    o = at(105, 6)
    assert [C.compass(at(*q), [o])[0][0] for q in ((125, 6), (85, 6), (105, -14), (105, 26))] == list("東西南北")
    three = [at(90, 0), at(105, 1), at(120, 0)]
    assert [C.compass(k, three)[0][:2] for k in three] == ["西:", "中央", "東:"]


def test_capitals_are_not_called_villages(history, monkeypatch):
    """町が国の都になると、名から「村」「町」などが取れる。それより前の名は変わらない。"""
    from planet.chronicle import Chronicle
    from planet.setting import HERE
    monkeypatch.setattr(HERE, "naming", 1)
    C = Chronicle(history, 1, lambda *a: None)
    for u, v in C.caps.items():
        for y, k in v:
            assert C.town_at(k, y).text not in C.N.stem, (u, y, C.town_at(k, y).text)
    was = [(h[0][1].text, h[1][1].text) for h in (C.town(k) for k in C.seat) if len(h) > 1 and h[1][2] == 4]
    print("都になって変わった名", len(was), was[:8])
    assert len(was) > 20 and all(a.startswith(b) or b[-1] in "京城府" for a, b in was)
    assert sum(C.town(k)[-1][1].text in C.N.stem for k in range(history.K) if k not in C.seat) > 50


def test_faiths_spread_and_are_recorded(history):
    """宗教の記録をたどると、最後の分布になる。国教と分派の番号にも食い違いがない。"""
    from planet.chronicle import Chronicle
    from planet.names import FAMOUS, SECTS
    W, R = history, history.faith
    assert R.count > 2 and (R.f > 0).mean() > 0.1
    f = np.zeros(W.K, int)
    for y, c, v in R.log:
        assert y % 5 == 0
        f[W.back[c]] = v
    assert np.array_equal(f, R.f)
    k = np.arange(1, R.count)
    assert (R.up[k] < k).all() and (R.born[R.up[k][R.up[k] > 0]] <= R.born[k][R.up[k] > 0]).all()
    now = {}
    for u, y, v in R.slog:
        assert W.states[u][0] <= y and 0 <= v < R.count
        now[u] = v
    assert all(now.get(int(W.uid[s]), 0) == R.sf[s] for s in np.flatnonzero(W.alive))
    assert R.near(1, 1) == 1 and R.near(0, 0) == 0 and R.clash(1, 1) == 0 and R.clash(0, 1) == 0
    C = Chronicle(W, 1, lambda *a: None)
    names = [a for a, _ in C.creed[1:]]
    assert len(set(names)) == len(names) and not {n[:-1] for n in names} & (SECTS | FAMOUS)
    meta, A = C.pack(np.array(sorted(C.sname)))
    assert len(A["ft_rgb"]) == len(A["ft_y"]) == R.count and A["fh_at"][-1] == len(A["fh_cell"]) == len(A["fh_faith"])
    assert (np.diff(A["sf_state"]) >= 0).all() and A["sf_state"].min() >= 1


def test_neighbours_get_different_colours(history):
    """国の番号と色: 記録をたどると最後の領土になり、境を接した国どうしは色が違う。"""
    from planet.realms import history as realms
    W = history
    keep = W.uid[np.flatnonzero(W.alive & (W.n >= 5))].astype(np.int64)
    r = realms(W, keep, np.where(W.L.land, np.arange(W.L.m.n), -1), np.array(sorted(W.states)), 32)
    now = np.zeros(W.L.m.n, int)
    now[r["cell"]] = r["own"]                                             # 年の順に並んでいるので、後の値が残る
    at = {int(u): i + 1 for i, u in enumerate(r["order"])}
    for s in np.flatnonzero(W.alive & (W.n >= 5)):
        c = W.cell[W.cells_of(s)]
        assert (now[c] == at[int(W.uid[s])]).mean() > 0.95
    assert len(r["contact"]) > 20
    for a, b in r["contact"].items():
        for c in b:
            assert np.abs(r["rgb"][a].astype(int) - r["rgb"][c]).sum() > 0


def test_borders_follow_rivers():
    """2つの国の間に大河があれば、国境は川の線にそろう。"""
    m = get_mesh(64)
    x = m.pos_np
    w = dict(f=64, z=np.full(m.n, 100, np.float32))
    a, b = np.argmax(x @ [np.cos(.30), np.sin(.30), 0]), np.argmax(x @ [np.cos(-.20), np.sin(-.20), 0])
    river = np.abs(x[:, 1] - 0.10) < m.dx * 0.6                          # 真ん中（0.05）からずれた所に川
    cost = np.where(river, 60.0, 1.0)
    l, d = spread(w, np.array([a, b]), np.array([0, 1]), cost, iters=80)
    near = (x[:, 0] > 0.9) & (np.abs(x[:, 2]) < 0.1) & (np.abs(x[:, 1]) < 0.3)
    side = np.where(x[:, 1] > 0.10, 0, 1)
    ok = near & ~river
    assert (l[ok] == side[ok]).mean() > 0.97


def test_people_and_crops_cross_a_wide_sea():
    """2400km ほどの海の向こうの大陸にも、5000年前からの船で人が住み、作物が届く。船で運ぶ年数より早くは着かない。"""
    from planet.people import SAIL, Land, People
    m = get_mesh(32)
    x = m.pos_np[:, 0]
    L, rng = toy(32)
    L.land = (x > 0.55) | (x < 0.2) & (x > -0.2) & (m.pos_np[:, 1] > 0)            # 一番大きい、出発点の丸い大陸と、海の向こうの大陸
    L.crop, L.biome = np.where(L.land, .6, 0), np.where(L.land, 3, 0)
    L.landf = L.bridge = L.land.astype(float)
    L.bio[4], L.bio[6], L.bio[7] = 4000, .55, 500
    L.graph = types.MethodType(Land.graph, L)
    P = People.__new__(People)
    P.L, P.rng, P.say = L, rng, print
    P.disperse()
    P.farming()
    near, far = x > 0.55, L.land & (x < 0.2)
    assert P.arrive[near].min() > 5000 and (P.arrive[far] > 0).mean() > .9 and (P.farm[far] > 0).mean() > .5
    gap = (np.arccos(0.2) - np.arccos(0.55)) * 6371
    assert P.arrive[far].max() < 5000 - 0.8 * gap / SAIL and P.farm[far].max() < 5000 - 0.8 * gap / SAIL
    ok = far & (P.farm > 0)
    assert (P.farm_src[ok] >= 0).all() and (P.farm[ok] <= P.arrive[ok] + 1).all()


def test_no_second_emperor_nearby():
    """近くに見劣りしない皇帝がいる間は、王は帝を名のれない。いなければ名のれる。"""
    from planet import acts
    from planet.forms import EMPIRE, KING
    from planet.nations import CROWN
    for rival in (True, False):
        W, _ = world(seed=2)
        for y in range(60):
            W.step(y)
        a = np.flatnonzero(W.alive & (W.n >= 3))
        s, e = a[0], a[(W.pos[W.cap[a]] @ W.pos[W.cap[a[0]]]).argsort()[-2]]             # 一番近い国
        W.form[a] = KING
        W.form[e] = EMPIRE if rival else KING
        got = False
        for y in range(60, 260):
            W.alive[:] = False
            W.alive[[s, e]] = True
            W.n[s], W.n[e], W.leg[s], W.foreign[s], W.foreign[e] = CROWN, CROWN, .9, .5, 0
            W.agenda = [[] for _ in range(12)]
            W.govern(y)
            for q, _, *act in sum(W.agenda, []):                              # 決まったことを、その月に起こす
                if q == s:
                    acts.run(W, y, act)
            got |= W.form[s] == EMPIRE
        assert got != rival


def test_worst_harvest_is_zero():
    """寒さが極端でも、収穫・歳入・国庫は負にならない。"""
    W, _ = world(seed=3)
    for y in range(80):
        W.step(y)
    W.eco.cold = 5.0
    W.step(80)
    a = W.alive
    assert W.eco.harvest.min() == 0 and (W.eco.rev[a] >= 0).all() and (W.eco.gold[a] >= 0).all()
