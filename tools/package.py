# /// script
# requires-python = ">=3.11"
# ///
"""頒布用の zip を作る。展開して planet.exe を押すだけで、惑星の生成まで動く形にする。

  app\\build.bat                先に planet.exe を作る
  uv run tools/package.py      out/release/planet_land_sim-版.zip ができる

中身: planet.exe（計算も、名前づくりの表も、この中に入っている）、文書、使用許諾。
"""
import hashlib
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

START = """惑星シミュレーター {v}

1. この zip を、好きな場所に全部展開してください（zip の中から直接は動きません）
2. planet.exe をダブルクリックすると始まります
3. 惑星名を入れて「生成開始」を押します

はじめて開くときに「WindowsによってPCが保護されました」と出たら、「詳細情報」→「実行」を押してください。
このアプリには、開発元を証明する電子署名を付けていないためです。

・惑星の生成には、Vulkan 1.2 に対応した GPU が必要です。動作を確かめたのは NVIDIA GeForce RTX 3060 だけです
・できた惑星（.planet）は、planet.exe と同じ場所の out フォルダーに入ります
・消すときは、このフォルダーを消すだけです

くわしい説明は README.md と docs フォルダーにあります。
ホームページ: https://github.com/kagurasanagi/planet_land_sim
"""

NOTICE = """planet.exe に組みこんでいるソフトウェアとデータ

アプリ本体は MIT License です（LICENSE）。次のものには、それぞれの使用許諾が適用されます。

・Dear ImGui: MIT License。文は licenses/imgui.txt
・NumPy の乱数: BSD License と MIT License。文は licenses の numpy-*.md
・SciPy の最短経路をもとにした部分: BSD License。文は licenses/scipy.txt
・miniz（データの圧縮）: MIT License。文は licenses/miniz.txt
・言葉と地形のデータ: README.md の「使っているデータとソフトウェア」に出どころと条件を書いています
"""


def copy(a: Path, b: Path):
    b.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(a, b)


def main():
    v = (ROOT / "VERSION").read_text(encoding="utf8").strip()
    exe = ROOT / "app/build/planet.exe"
    made = subprocess.run(["powershell", "-NoProfile", "-Command", f"(Get-Item -LiteralPath '{exe}').VersionInfo.ProductVersion"], capture_output=True, text=True).stdout.strip()
    if made != v:
        sys.exit(f"planet.exe の版（{made or 'なし'}）が VERSION（{v}）と違います。先に app\\build.bat を実行してください")
    parts = [f for d in ("app/src", "app/shaders", "native/src", "native/world", "native/gpu", "native/data", "native/third_party") for f in (ROOT / d).rglob("*") if f.is_file()]
    if exe.stat().st_mtime < max(f.stat().st_mtime for f in parts):
        sys.exit("planet.exe がソースより古いものです。先に app\\build.bat を実行してください")
    name = f"planet_land_sim-{v}"
    top = ROOT / "out/release" / name
    if any((top / "out").glob("*")):                          # アプリで生成した惑星を、作り直しで消さない
        sys.exit(f"{top / 'out'} に、生成した惑星があります。別の場所へ移してから、もう一度実行してください")
    if top.exists():
        shutil.rmtree(top)
    copy(exe, top / "planet.exe")

    # 文書（git が管理しているものだけ）
    files = subprocess.run(["git", "-c", "core.quotepath=off", "ls-files", "-z", "--", "docs", "README.md", "LICENSE"], cwd=ROOT, capture_output=True).stdout.decode("utf8").split("\0")
    for f in filter(None, files):
        copy(ROOT / f, top / f)
    copy(ROOT / "app/third_party/imgui/LICENSE.txt", top / "licenses/imgui.txt")
    for f in (ROOT / "native/third_party/numpy").glob("LICENSE-*.md"):
        copy(f, top / f"licenses/numpy-{f.stem[8:]}.md")
    copy(ROOT / "native/third_party/scipy/LICENSE.txt", top / "licenses/scipy.txt")
    copy(ROOT / "native/third_party/miniz/LICENSE", top / "licenses/miniz.txt")
    (top / "はじめに.txt").write_text(START.format(v=v), encoding="utf-8-sig", newline="\r\n")
    (top / "licenses/使用許諾について.txt").write_text(NOTICE, encoding="utf-8-sig", newline="\r\n")

    out = top.parent / f"{name}.zip"
    got = sorted(f for f in top.rglob("*") if f.is_file())
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for f in got:
            z.write(f, f"{name}/{f.relative_to(top).as_posix()}")
    print(f"{out}\n{len(got)}ファイル、展開すると {sum(f.stat().st_size for f in got) / 1e6:.0f} MB、zip は {out.stat().st_size / 1e6:.0f} MB")
    print("SHA-256:", hashlib.sha256(out.read_bytes()).hexdigest())


if __name__ == "__main__":
    main()
