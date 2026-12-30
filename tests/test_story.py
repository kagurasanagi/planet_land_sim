import json

import numpy as np
import pytest

from planet.pipeline import make_tectonics
from planet.tectonics import NEW


@pytest.fixture(scope="module")
def T():
    T = make_tectonics(32, 3, 120.0, run_in=20.0)
    while T.t < 50:
        T.step()
    return T


def test_origin_is_kept(T):
    """海には出身がなく、大陸の粒子は、はじめのかけらの番号か「後からできた」のどちらかをもつ。"""
    kind, prov = T.kind.numpy(), T.prov.numpy()
    assert (prov[kind == 0] == 0).all() and (prov[kind == 1] > 0).all()
    assert set(np.unique(prov[kind == 1])) <= set(range(1, T.par.n_plates + 1)) | {NEW}
    assert (prov == NEW).any()


def test_events_move_with_plates(T):
    """出来事の印は、その下のプレートと同じだけ動く。一覧はそのまま JSON にできる。"""
    x = T.m.pos_np[T.kind.numpy().argmax()].astype(float)
    T.note("lip", "ためし", x)
    c = int((T.m.pos_np @ x).argmax())
    p = T.plate.numpy()[c]
    before = T.w[p].copy()
    T.step()
    e = T.events[-1] if T.events[-1]["text"] == "ためし" else next(e for e in T.events if e["text"] == "ためし")
    moved = np.linalg.norm(e["x"] - x)
    assert np.linalg.norm(e["x"]) == pytest.approx(1) and moved < 0.05 and (moved > 0 or np.linalg.norm(before) == 0)
    L = json.loads(json.dumps(T.event_list(), default=float))
    assert [e["id"] for e in L] == list(range(len(L))) and all(-90 <= e["lat"] <= 90 for e in L if "lat" in e)


def test_events_tell_why(T):
    """どの出来事にも、起きた理由と、乱数の関わり方（why.py）が付いている。"""
    e = [e for e in T.event_list() if e["text"] != "ためし"]
    assert len(e) > 5 and all(len(x["why"]) > 5 and x["luck"] in (0, 1, 2, 3) for x in e)
    for x in e:
        kind = "comet" if x["text"].startswith("彗星") else x["kind"]
        assert "nan" not in x["why"] and x["luck"] == dict(rift=1, crack=1, trench=1, lip=2, life=3, impact=2, comet=1, nova=2, burst=2, star=2).get(kind, 0)


def test_water_is_shared_with_ice(T):
    """氷床が増えると、その分だけ海面が下がる。"""
    T.ice_km3 = 0.0
    T.update_elevation()
    a = T.sea
    T.ice_km3 = 3.0e7
    T.update_elevation()
    assert 50 < a - T.sea < 120
    T.ice_km3 = 0.0


def test_frames(T):
    """7種類の絵が、同じ大きさで作れる。"""
    from planet.debugview import LAYERS, tect
    d = tect(T, 256)
    assert tuple(d) == LAYERS and all(im.size == (256, 128) for im in d.values())
    a = np.asarray(d["living"].convert("RGB")).reshape(-1, 3)
    assert len(np.unique(a, axis=0)) > 50


def test_live_session(tmp_path):
    """ライブ画面: 1コマごとに、数値・出来事・絵がそろう。"""
    from planet.live import Session
    S = Session(32, 1, 4.0, 128, 1, tmp_path, story=False)
    from planet.pipeline import make_tectonics
    t = make_tectonics(32, 1, 4.0, run_in=2.0)
    S.record(t, 0)
    t.step()
    S.record(t, 0)
    S.record(t, 99)                                        # 別の種に切りかえたあとの古い計算は捨てる
    assert len(S.frames) == len(S.stats) == 2 and S.stats[1]["ch"] == 1
    assert S.frame(1, "mantle")[:2] == b"\xff\xd8"
    json.dumps(S.stats, default=float)
