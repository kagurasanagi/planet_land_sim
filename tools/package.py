"""頒布用の zip を作る。展開して planet.exe を押すだけで、惑星の生成まで動く形にする。

  app\\build.bat                     先に planet.exe を作る
  native\\build.bat                  国の歴史の計算（core.dll）を作る
  uv run python tools/package.py     out/release/planet_land_sim-版.zip ができる

中身: planet.exe、計算プログラム（planet/ と native/build/core.dll）、Python と計算に使うパッケージ（python/）、文書、使用許諾。
Python は、いま使っている環境のもとになった本体を写す。パッケージの一覧は、pyproject.toml ではなく下の PACKS に書く（計算に使うものだけにして、小さくするため）。
"""
import hashlib
import re
import shutil
import subprocess
import sys
import zipfile
from importlib.metadata import distribution
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PACKS = ("numpy", "scipy", "pillow", "warp-lang")
NO_LIB = {"site-packages", "test", "idlelib", "tkinter", "turtledemo", "ensurepip", "venv", "pydoc_data", "__pycache__", "lib2to3"}      # Python 本体のうち、計算に使わないもの
NO_DLL = re.compile(r"(_test|_ctypes_test|_tkinter|tcl|tk|xxlimited).*", re.I)
NO_PACK = re.compile(r"(^|/)(tests?|__pycache__)/|^warp/examples/|^\.\./|\.(pyi|lib|pdb)$")      # 試験、見本、ほかのプログラムを作るための部品

START = """惑星シミュレーター {v}

1. この zip を、好きな場所に全部展開してください（zip の中から直接は動きません）
2. planet.exe をダブルクリックすると始まります
3. 惑星名を入れて「生成開始」を押します

はじめて開くときに「WindowsによってPCが保護されました」と出たら、「詳細情報」→「実行」を押してください。
このアプリには、開発元を証明する電子署名を付けていないためです。

・惑星の生成には、NVIDIA の GPU が必要です。できた惑星（.planet）を見るだけなら要りません
・planet.exe だけを別の場所へ移すと、生成できなくなります。フォルダーごと移してください
・できた惑星は、out フォルダーに入ります。消すときは、このフォルダーを消すだけです

くわしい説明は README.md と docs フォルダーにあります。
ホームページ: https://github.com/kagurasanagi/planet_land_sim
"""

NOTICE = """同梱しているソフトウェアとデータ

アプリ本体は MIT License です（LICENSE）。次のものには、それぞれの使用許諾が適用されます。

{list}
・Dear ImGui（planet.exe に組みこみ）: MIT License。文は licenses/imgui.txt
・NumPy の乱数と、SciPy の最短経路をもとにした部分（native/build/core.dll に組みこみ）: BSD License と MIT License。文は licenses の numpy-*.md と scipy.txt
・言葉と地形のデータ: README.md の「使っているデータとソフトウェア」に出どころと条件を書いています

Warp には、NVIDIA の CUDA の部品が組みこまれています。使用許諾は warp_lang の licenses フォルダーの cuda-LICENSE.txt、nvrtc-LICENSE.txt、libmathdx-LICENSE.txt です。
これらの部品は、このアプリの計算のためだけに入れています。取り出して別の用途に使うことはできません。
"""


def copy(a: Path, b: Path):
    b.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(a, b)


def main():
    v = re.search(r'^version = "(.+?)"', (ROOT / "pyproject.toml").read_text(encoding="utf8"), re.M)[1]
    exe = ROOT / "app/build/planet.exe"
    made = subprocess.run(["powershell", "-NoProfile", "-Command", f"(Get-Item -LiteralPath '{exe}').VersionInfo.ProductVersion"], capture_output=True, text=True).stdout.strip()
    if made != v:
        sys.exit(f"planet.exe の版（{made or 'なし'}）が pyproject.toml（{v}）と違います。先に app\\build.bat を実行してください")
    core = ROOT / "native/build/core.dll"
    parts = [f for d in ("src", "third_party") for f in (ROOT / "native" / d).rglob("*") if f.suffix in (".cpp", ".h", ".c")]
    if not core.exists() or core.stat().st_mtime < max(f.stat().st_mtime for f in parts):
        sys.exit("core.dll がないか、ソースより古いものです。先に native\\build.bat を実行してください")
    name = f"planet_land_sim-{v}"
    top = ROOT / "out/release" / name
    if any((top / "out").glob("*")):                          # アプリで生成した惑星を、作り直しで消さない
        sys.exit(f"{top / 'out'} に、生成した惑星があります。別の場所へ移してから、もう一度実行してください")
    if top.exists():
        shutil.rmtree(top)
    copy(exe, top / "planet.exe")

    # リポジトリのファイル（git が管理しているものだけ）
    files = subprocess.run(["git", "-c", "core.quotepath=off", "ls-files", "-z", "--", "planet", "native/data", "data", "docs", "README.md", "LICENSE"], cwd=ROOT, capture_output=True).stdout.decode("utf8").split("\0")
    for f in filter(None, files):
        copy(ROOT / f, top / f)
    copy(core, top / "native/build/core.dll")
    copy(ROOT / "app/third_party/imgui/LICENSE.txt", top / "licenses/imgui.txt")
    for f in (ROOT / "native/third_party/numpy").glob("LICENSE-*.md"):
        copy(f, top / f"licenses/numpy-{f.stem[8:]}.md")
    copy(ROOT / "native/third_party/scipy/LICENSE.txt", top / "licenses/scipy.txt")

    # Python 本体
    base, py = Path(sys.base_prefix), top / "python"
    tag = f"python{sys.version_info.major}{sys.version_info.minor}"
    for f in ("python.exe", "python3.dll", f"{tag}.dll", "vcruntime140.dll", "vcruntime140_1.dll", "LICENSE.txt"):
        copy(base / f, py / f)
    for f in (base / "DLLs").iterdir():
        if f.is_file() and not NO_DLL.match(f.name):
            copy(f, py / "DLLs" / f.name)
    for f in (base / "Lib").rglob("*"):
        r = f.relative_to(base / "Lib")
        if f.is_file() and not NO_LIB & set(r.parts):
            copy(f, py / "Lib" / r)
    # 読みこむ場所をここに書いたものだけにする。利用者のパソコンにある、別の Python やパッケージの影響を受けない
    (py / f"{tag}._pth").write_text("..\nLib\nDLLs\nLib\\site-packages\n", encoding="utf8", newline="\r\n")

    # パッケージ
    rows = [f"・Python {sys.version.split()[0]}: PSF License。文は python/LICENSE.txt"]
    for p in PACKS:
        d = distribution(p)
        for f in d.files:
            if not NO_PACK.search(f.as_posix()) and f.locate().is_file():
                copy(Path(f.locate()), py / "Lib/site-packages" / f)
        info = next(f.parts[0] for f in d.files if f.parts[0].endswith(".dist-info"))
        kind = d.metadata.get("License-Expression") or (d.metadata.get("License") or "").strip().split("\n")[0][:60] or "使用許諾の文を見てください"
        rows.append(f"・{d.metadata['Name']} {d.version}: {kind}。文は python/Lib/site-packages/{info} の中")
    (top / "はじめに.txt").write_text(START.format(v=v), encoding="utf-8-sig", newline="\r\n")
    (top / "licenses/同梱物の使用許諾.txt").write_text(NOTICE.format(list="\n".join(rows)), encoding="utf-8-sig", newline="\r\n")

    out = top.parent / f"{name}.zip"
    got = sorted(f for f in top.rglob("*") if f.is_file())
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for f in got:
            z.write(f, f"{name}/{f.relative_to(top).as_posix()}")
    longest = max(len(f"{name}/{f.relative_to(top)}") for f in got)
    print(f"{out}\n{len(got)}ファイル、展開すると {sum(f.stat().st_size for f in got) / 1e6:.0f} MB、zip は {out.stat().st_size / 1e6:.0f} MB、一番長いパス {longest}字")
    print("SHA-256:", hashlib.sha256(out.read_bytes()).hexdigest())


if __name__ == "__main__":
    main()
