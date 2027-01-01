import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))


def pytest_addoption(parser):
    parser.addoption("--native", default="", help="C++ に差しかえる部品（例: roads,way）。native/build.bat でビルドしておく")


def pytest_configure(config):
    names = [n for n in config.getoption("--native").split(",") if n]
    if names:
        from planet.native import use
        use(names)
