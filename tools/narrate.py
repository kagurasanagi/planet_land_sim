"""台本（docs/台本/*.txt）から、VOICEPEAK でナレーションの音声と字幕を作る。

  uv run python tools/narrate.py docs/台本/90秒.txt                 out/voice/90秒 に、文ごとの wav、つないだ wav、字幕 srt を作る
  uv run python tools/narrate.py docs/台本/90秒.txt --speed 110     全体の速さを変える

変えた文だけを作り直す。枠に入りきらない行は、何秒はみ出すかを書き出す。VOICEPEAK の画面は閉じておく。
"""
import argparse
import hashlib
import re
import subprocess
import sys
import time
import wave
from pathlib import Path

import numpy as np

EXE = Path(r"C:\Program Files\VOICEPEAK\voicepeak.exe")
LIMIT = 140                                                    # 1回に渡せる文字数
LEAD, GAP = 0.3, 0.35                                          # 行の頭と、文と文の間の休み 秒


def parse(path: Path) -> list[dict]:
    out = []
    for s in path.read_text(encoding="utf-8").splitlines():
        if not s.strip() or s.lstrip().startswith("#"):
            continue
        when, text = (q.strip() for q in s.split("|", 1))
        a, b = map(float, when.split("-"))
        tone = {}
        if m := re.match(r"\[([^\]]*)\]\s*", text):
            tone, text = dict(q.split("=") for q in m[1].split()), text[m.end():]
        out.append(dict(a=a, b=b, tone=tone, text=[q for q in re.findall(r"[^。！？]+[。！？]?", text) if q.strip()]))
    return out


def say(text: str, tone: dict, narrator: str, to: Path) -> np.ndarray:
    voice = re.sub(r"\{[^|}]*\|([^}]*)\}", r"\1", text)
    if len(voice) > LIMIT:
        sys.exit(f"{LIMIT}文字を超えています: {voice}")
    tone = dict(tone)
    speed, pitch = tone.pop("speed", "100"), tone.pop("pitch", "0")
    feel = ",".join(f"{k}={v}" for k, v in tone.items())
    f = to / (hashlib.sha1("|".join((voice, narrator, speed, pitch, feel)).encode()).hexdigest()[:12] + ".wav")
    if not f.exists():
        cmd = [str(EXE), "-s", voice, "-o", str(f), "-n", narrator, "--speed", speed, "--pitch", pitch] + (["-e", feel] if feel else [])
        for k in range(3):                                     # ときどき何も言わずに失敗するので、少し待ってやり直す
            r = subprocess.run(cmd, stdin=subprocess.DEVNULL, capture_output=True, timeout=240)
            if r.returncode == 0 and f.exists():
                break
            f.unlink(missing_ok=True)
            time.sleep(2 + 3 * k)
        else:
            sys.exit(f"音声ができません（終了コード {r.returncode}）: {voice}\n{(r.stdout + r.stderr).decode('utf-8', 'replace')}")
    with wave.open(str(f)) as w:
        global RATE
        RATE, ch = w.getframerate(), w.getnchannels()
        if w.getsampwidth() != 2:
            sys.exit("16ビットの wav ではありません")
        x = np.frombuffer(w.readframes(w.getnframes()), np.int16).reshape(-1, ch).mean(1)
    on = np.flatnonzero(np.abs(x) > 60)                        # 前後の無音を落とす
    return x[max(on[0] - RATE // 50, 0):on[-1] + RATE // 10] if len(on) else sys.exit(f"無音です: {voice}")


def stamp(t: float) -> str:
    return f"{int(t // 3600):02}:{int(t // 60 % 60):02}:{int(t % 60):02},{int(t * 1000 % 1000):03}"


def main() -> None:
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("script", type=Path)
    a.add_argument("--narrator", default="Miyamai Moca")
    a.add_argument("--speed", default="100", help="50〜200")
    a.add_argument("--to", type=Path)
    q = a.parse_args()
    to = q.to or Path("out/voice") / q.script.stem
    (to / "文").mkdir(parents=True, exist_ok=True)
    rows, srt, clips, over = parse(q.script), [], [], 0
    for r in rows:
        t = r["a"] + LEAD
        for s in r["text"]:
            x = say(s, {"speed": q.speed, **r["tone"]}, q.narrator, to / "文")
            clips.append((t, x))
            d = len(x) / RATE
            srt.append(f"{len(srt) + 1}\n{stamp(t)} --> {stamp(t + d)}\n{re.sub(r'\{([^|}]*)\|[^}]*\}', r'\1', s)}\n")
            t += d + GAP
        left = r["b"] - (t - GAP)
        over += left < 0
        print(f"{r['a']:5.0f}-{r['b']:<4.0f} 余り {left:5.1f}秒{'  ← はみ出し' if left < 0 else ''}  {''.join(r['text'])}", flush=True)
    y = np.zeros(int(max(rows[-1]["b"], clips[-1][0] + len(clips[-1][1]) / RATE) * RATE) + 1)
    for t, x in clips:
        i = int(t * RATE)
        y[i:i + len(x)] += x[:len(y) - i]
    with wave.open(str(to / "ナレーション.wav"), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(np.clip(y, -32768, 32767).astype(np.int16).tobytes())
    (to / "字幕.srt").write_text("\n".join(srt), encoding="utf-8")
    print(f"{to}: {len(clips)}文、{len(y) / RATE:.1f}秒、最大音量 {np.abs(y).max() / 32768:.2f}、はみ出し {over}行")


if __name__ == "__main__":
    main()
