"""初期設定: 名前とシードから決まる乱数の種、範囲の外の値、記録ファイルの読み戻し。"""
import json
import struct
import zlib

import numpy as np

from planet.engine import Writer, quat
from planet.setting import Setting


def test_name_and_seed_decide_the_number():
    n = lambda a, b="": Setting(name=a, seed=b).number()
    assert n("アオバ") == n("アオバ") == n(" アオバ ")               # 同じ名前なら同じ惑星
    assert len({n("アオバ"), n("アオバ", "1"), n("アオバ", "2"), n("ミドリ"), n("アオ", "バ")}) == 5
    assert n("", "7") == 7 and n("") == 1                            # 名前がなければ、これまでの --seed と同じ
    assert n("", "ねこ") != n("", "いぬ")
    assert all(0 <= n("x", str(i)) < 2 ** 31 for i in range(200))


def test_values_are_kept_in_range():
    s = Setting.of(dict(name="A", total="99999", plates=-3, tilt="30", unknown=1, water=None))
    assert (s.total, s.plates, s.tilt, s.water) == (3000.0, 5, 30.0, 1.0)
    assert isinstance(s.plates, int)
    assert Setting().naming == 0 and Setting.of(dict(naming=5)).naming == 1
    assert Setting(name="A", naming=1).number() == Setting(name="A").number()          # 名前の付け方では、惑星は変わらない
    assert Setting().people == 0 and Setting(name="A", people=1).number() == Setting(name="A").number()


def test_recording_can_be_read_back(tmp_path):
    rng = np.random.default_rng(0)
    A = dict(z=rng.integers(-5000, 5000, 1000).astype(np.int16), i=rng.integers(0, 600000, 500).astype(np.int32),
             u=np.cumsum(rng.integers(0, 3, 800)).astype(np.uint8), x=(rng.normal(size=60).astype(np.float32), False))
    w = Writer(tmp_path / "a.planet")
    w.add("TEST", dict(name="惑星"), **A)
    w.close()
    b = (tmp_path / "a.planet").read_bytes()
    assert b[:12] == b"PLANET01TEST"
    n, size = struct.unpack("<IQ", b[12:24])
    js, data = json.loads(b[24:24 + n]), b[24 + n:]
    assert js["name"] == "惑星" and len(data) == size
    for i in js["arrays"]:
        t = np.dtype("<" + i["type"])
        r = np.frombuffer(zlib.decompress(data[i["at"]:i["at"] + i["size"]]), np.uint8).reshape(t.itemsize, -1).T.copy().view(t).ravel()
        want = A[i["name"]][0] if isinstance(A[i["name"]], tuple) else A[i["name"]]
        assert np.array_equal(np.cumsum(r, dtype=t) if i["d"] else r, want)


def test_quaternion_matches_rotation():
    from planet.mantle import rotation
    rng = np.random.default_rng(1)
    for v in [*rng.normal(size=(20, 3)), np.zeros(3), np.array([0, 0, np.pi])]:
        R, q, x = rotation(v), quat(rotation(v)), rng.normal(size=3)
        assert np.allclose(R @ x, x + 2 * np.cross(q[:3], np.cross(q[:3], x) + q[3] * x), atol=1e-6)


def test_engine_reads_every_module_first():
    """計算役は、始めに全部のプログラムを読みこむ。長い計算の途中でファイルが変わっても止まらない。"""
    import ast
    import re
    from pathlib import Path
    src = {p.stem: p.read_text(encoding="utf8") for p in Path("planet").glob("*.py")}

    def names(node):
        return [n.split(".")[0] for x in ast.walk(node) if isinstance(x, ast.ImportFrom) and x.level == 1 for n in ([x.module] if x.module else [a.name for a in x.names])]

    first = re.search(r"from \. import (atlas, .*?)  #", src["engine"]).group(1).split(", ")
    have, todo = set(), first + ["pipeline", "setting"]
    while todo:                                                        # ファイルの先頭の import をたどる
        m = todo.pop()
        if m not in have:
            have.add(m)
            todo += [n for x in ast.parse(src[m]).body for n in names(x) if isinstance(x, ast.ImportFrom)]
    late = {n for m in have | {"engine"} for n in names(ast.parse(src[m]))} - have
    assert late <= {"viewer"}                                          # ブラウザー版だけで使う
