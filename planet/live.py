"""シミュレーションの進み方をブラウザでリアルタイムに見る。

  uv run python -m planet.live            # 自分のPCの中だけで開く（127.0.0.1）
計算は別スレッドで進み、1ステップごとに絵を作って残すので、過去の時代へ戻して見られる。
大地の歴史が終わると、氷期、人の広がり、国の移り変わりまで続けて計算する。
"""
from __future__ import annotations

import argparse
import io
import json
import tempfile
import threading
import time
import traceback
import webbrowser
from concurrent.futures import ThreadPoolExecutor
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

import numpy as np
HTML = Path(__file__).with_name("live.html")


class Session:
    """計算と、作った絵の保管。絵は一時ファイルに書き足していく（10億年で約0.7GB。終わると消える）。"""

    def __init__(self, f, seed, total, width, every, out=None, story=True):
        self.f, self.total, self.width, self.every, self.out, self.story = f, total, width, every, out, story
        self.lock = threading.Lock()
        self.pool = ThreadPoolExecutor(3)
        self.run, self.seed = 0, seed
        self.paused = False
        self.clear()

    def clear(self):
        self.frames: list[dict[str, tuple[int, int]]] = []       # 絵ごとの、一時ファイルの中の場所と長さ
        self.file = tempfile.TemporaryFile()
        self.stats: list[dict] = []
        self.events: list = []
        self.error, self.done, self.note, self.atlas = "", False, "", None

    def restart(self, seed):
        with self.lock:
            self.run += 1
            self.seed, self.paused = seed, False
            self.clear()

    def add(self, run, imgs, stat, events=None):
        """1コマを加える。imgs: 絵の名前 → 画像。"""
        def jpeg(im):
            b = io.BytesIO()
            im.save(b, "JPEG", quality=84)
            return b.getvalue()
        data = list(self.pool.map(jpeg, imgs.values()))
        with self.lock:
            if run != self.run:
                return
            at = self.file.seek(0, 2)
            place = {}
            for k, d in zip(imgs, data):
                self.file.write(d)
                place[k] = (at, len(d))
                at += len(d)
            self.frames.append(place)
            self.stats.append(dict(stat, layers=list(imgs)))
            if events is not None:
                self.events = events

    def frame(self, i, layer):
        with self.lock:
            at, n = self.frames[i][layer]
            self.file.seek(at)
            return self.file.read(n)

    # ---- 第1章 大地 -----------------------------------------------------
    def record(self, T, run):
        from . import debugview as dv
        s = {k: (round(v, 4) if isinstance(v, float) else v) for k, v in T.stats().items()}
        ev = T.event_list()
        s["ch"] = 1
        s["marks"] = [[e["id"], e["lon"], e["lat"]] for e in ev if "lon" in e and T.t - e["t"] < 60]
        p = T.mantle.path(60.0)[::3]
        s["path"] = np.round(np.degrees(np.c_[np.arctan2(p[:, 1], p[:, 0]), np.arcsin(np.clip(p[:, 2], -1, 1))]), 1).tolist()
        self.add(run, dv.tect(T, self.width), s, ev)

    # ---- 第2章 氷期、第3章 人と国 ---------------------------------------
    def later(self, T, run):
        """目的の時代の細かい地形・氷期・人と国まで続ける。粗め（15km格子）なので、数分で終わる。"""
        from . import debugview as dv
        from . import pipeline as pl
        out = self.out or Path("out") / f"live_{self.seed}"
        out.mkdir(parents=True, exist_ok=True)
        T.save(out / "tect.npz")

        def frame(r, label, cool, sea):
            if run != self.run:
                raise Stop
            z = r.z.numpy()
            land = r.land_at(sea)
            rows = [["陸地", f"{land:.1%}"], ["海面", f"いまより {-sea:.0f} m 低い" if sea < 0 else "いまと同じ"]]
            self.add(run, dv.fine(r, z, cool, sea, self.width), dict(ch=2, label=label, t=self.total, rows=rows))
        self.note = "細かい地形と氷期を計算しています"
        pl.run_terrain(out, self.seed, 512, on_frame=frame)
        for text, f in (("気候と川を計算しています", lambda: pl.run_world(out)), ("人の広がりと国を計算しています", lambda: pl.run_people(out, self.seed))):
            if run != self.run:
                raise Stop
            self.note = text
            f()
        self.note = "人と国の歴史の絵を作っています"
        for label, rows, imgs in dv.nations(out, self.width):
            self.add(run, imgs, dict(ch=3, label=label, t=self.total, rows=rows))
        if run == self.run:
            self.note = "地図帳を作っています"
            (out / "history").mkdir(exist_ok=True)
            for f in (out / "history").glob("*.jpg"):       # 前に同じフォルダーへ作った絵
                f.unlink()
            for i, s in enumerate(self.stats):
                if s["ch"] == 1 and s["t"] > 0 and i % max(1, int(5 / self.every)) == 0:
                    (out / "history" / f"{int(s['t']):05d}.jpg").write_bytes(self.frame(i, "living"))
            pl.run_map(out)
            self.atlas = out / "atlas.html"
        self.note = ""

    def loop(self):
        while True:
            run, seed = self.run, self.seed
            try:
                from .pipeline import make_tectonics

                def warm_up(T):
                    if run != self.run:
                        raise Stop
                    self.note = f"慣らし計算中です。沈んだ板がマントルに行きわたるまで、あと{-T.t:.0f}百万年ぶん"
                    while self.paused and run == self.run:
                        time.sleep(0.05)
                T = make_tectonics(self.f, seed, self.total, watch=warm_up)
                self.note = ""
                self.record(T, run)
                while run == self.run and T.t < self.total:
                    if self.paused:
                        time.sleep(0.05)
                        continue
                    T.step()
                    if T.step_no % self.every == 0:
                        self.record(T, run)
                if self.story and run == self.run:
                    self.later(T, run)
                self.done = run == self.run
            except Stop:
                pass
            except Exception as e:                  # 画面にも出し、端末には詳しく出す
                traceback.print_exc()
                self.error = f"エラーで止まりました: {e}"
            while run == self.run:
                time.sleep(0.1)


class Stop(Exception):
    """別の種で最初からやり直すときに、途中の計算をやめる。"""


def handler(S: Session):
    class H(BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def send(self, body: bytes, kind: str, code=200, cache="no-store"):
            self.send_response(code)
            self.send_header("Content-Type", kind)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", cache)
            self.end_headers()
            self.wfile.write(body)

        def local(self):
            """ほかのサイトのページから操作されないよう、宛先と送り元を確かめる。"""
            host = (self.headers.get("Host") or "").rsplit(":", 1)[0]
            org = self.headers.get("Origin")
            return host in ("127.0.0.1", "localhost") and (org is None or urlparse(org).netloc == self.headers["Host"])

        def do_GET(self):
            u = urlparse(self.path)
            q = {k: v[0] for k, v in parse_qs(u.query).items()}
            if not self.local():
                return self.send(b"", "text/plain", 403)
            if u.path == "/":
                return self.send(HTML.read_bytes(), "text/html; charset=utf-8")
            if u.path == "/favicon.ico":
                return self.send(b"", "image/x-icon", 204)
            if u.path == "/state":
                with S.lock:
                    have = int(q.get("have") or 0) if q.get("run") == str(S.run) else 0
                    d = dict(run=S.run, stats=S.stats[have:], events=S.events, paused=S.paused, done=S.done,
                             error=S.error, total=S.total, seed=S.seed, note=S.note, atlas=bool(S.atlas))
                return self.send(json.dumps(d, default=float).encode(), "application/json")
            if u.path == "/frame":
                with S.lock:
                    i = int(q.get("i") or 0)
                    ok = q.get("run") == str(S.run) and 0 <= i < len(S.frames) and q.get("layer") in S.frames[i]
                b = S.frame(i, q["layer"]) if ok else None
                return self.send(b, "image/jpeg") if b else self.send(b"", "text/plain", 404)
            if u.path == "/atlas" and S.atlas:
                return self.send(S.atlas.read_bytes(), "text/html; charset=utf-8")
            self.send(b"", "text/plain", 404)

        def do_POST(self):
            u = urlparse(self.path)
            q = {k: v[0] for k, v in parse_qs(u.query).items()}
            if not self.local() or u.path != "/ctl":
                return self.send(b"", "text/plain", 403)
            c = q.get("cmd")
            if c in ("pause", "resume"):
                S.paused = c == "pause"
            elif c == "restart":
                try:
                    S.restart(abs(int(q.get("seed") or 1)))
                except ValueError:
                    return self.send("種は整数で入れてください".encode(), "text/plain; charset=utf-8", 400)
            self.send(b"{}", "application/json")

    return H


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--f", type=int, default=128, help="格子の細かさ（128=約60km、256=約30km）")
    a.add_argument("--seed", type=int, default=1)
    a.add_argument("--total", type=float, default=1000, help="計算する長さ（百万年）")
    a.add_argument("--every", type=int, default=1, help="何ステップごとに絵を残すか")
    a.add_argument("--width", type=int, default=1440)
    a.add_argument("--port", type=int, default=8737)
    a.add_argument("--no-story", action="store_true", help="大地の歴史だけで止める（氷期・人と国へ進まない）")
    a.add_argument("--out", type=Path, help="氷期より後の結果を置くフォルダー（既定は out/live_種）")
    a.add_argument("--no-open", action="store_true", help="ブラウザを自動で開かない")
    o = a.parse_args()
    S = Session(o.f, o.seed, o.total, o.width, o.every, o.out, not o.no_story)
    srv = ThreadingHTTPServer(("127.0.0.1", o.port), handler(S))
    srv.daemon_threads = True
    threading.Thread(target=S.loop, daemon=True).start()
    url = f"http://127.0.0.1:{o.port}/"
    print("表示:", url, "（終わるときは Ctrl+C）", flush=True)
    if not o.no_open:
        webbrowser.open(url)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
