"""C++ と Python で、状態と出来事の表がそろっているか。ビルドはいらない。"""
import re
from pathlib import Path

from planet.acts import ACTS
from planet.state import TABLES, pack
from test_people import world

SRC = Path(__file__).parent.parent / "native" / "src"
CODE = dict(int8_t="i1", uint8_t="u1 b1", int16_t="i2", uint16_t="u2", int32_t="i4", int64_t="i8", float="f4", double="f8", bool="b1")      # 長さの変わる真偽の配列は、uint8_t で持つ


def test_acts_have_the_same_numbers():
    text = (SRC / "acts.h").read_text(encoding="utf8")
    assert re.findall(r"F\((\w+)\)(?!\n#undef)", text.split("enum")[0].split("ACTS(F)")[1]) == [a[0] for a in ACTS]


def test_fields_have_the_same_types():
    text = (SRC / "fields.h").read_text(encoding="utf8")
    want = {path: CODE[t] for t, path in re.findall(r'F\((\w+), \w+, "([\w.]+)"', text)}
    want |= dict.fromkeys(re.findall(r'F\(\w+, "([\w.]+)"\)', text), "u8")                # 乱数の状態
    tables = (SRC / "state.cpp").read_text(encoding="utf8")
    W, _ = world(3)
    for y in range(-1, 3):                                                                   # 国がまだ1つもない年も
        if y >= 0:
            W.step(y)
        for name, a in pack(W).items():
            if name in want:
                assert a.dtype.str[1:] in want[name] or not a.size, (y, name, a.dtype)
            elif name not in ("K", "S"):
                table = next((t for t in TABLES if name == t or name.startswith(t + ".")), None)
                assert table and f'("{table}", w.' in tables, name
