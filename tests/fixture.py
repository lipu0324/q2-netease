"""Loopback HTTPS oracle for the direct client. Uses only disposable keys and original tones."""

import argparse
import json
import os
import ssl
import subprocess
import tempfile
import threading
import time
import urllib.parse as uri
from base64 import b64decode
from contextlib import contextmanager
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import padding, rsa

ROOT = Path(__file__).resolve().parents[1]
TITLES = [
    "风吹过旷野",
    "晚班列车",
    "漂流电台",
    "夜空下的岛",
    "雾与远山",
    "Sunday on the Lake",
]
ARTISTS = ["原野", "慢行线", "岛屿录音室", "折光", "林间来信", "Little Hours"]


def test_media():
    base = ROOT / "build/samples"
    base.mkdir(parents=True, exist_ok=True)
    try:
        import imageio_ffmpeg

        ffmpeg = imageio_ffmpeg.get_ffmpeg_exe()
    except ImportError:
        ffmpeg = "ffmpeg"
    for i, ext in enumerate(("mp3", "flac", "m4a", "wav", "aac")):
        path = base / ("song." + ext)
        if not path.exists():
            subprocess.run(
                [
                    ffmpeg,
                    "-loglevel",
                    "error",
                    "-f",
                    "lavfi",
                    "-i",
                    f"sine=frequency={330+i*70}:sample_rate={48000 if i%2 else 44100}:duration=9",
                    "-ac",
                    str(i % 2 + 1),
                    "-threads",
                    "1",
                    str(path),
                ],
                check=True,
            )
    for i, ext in enumerate(("jpg", "png")):
        cover = base / ("cover." + ext)
        if not cover.exists():
            subprocess.run(
                [
                    ffmpeg,
                    "-loglevel",
                    "error",
                    "-f",
                    "lavfi",
                    "-i",
                    "gradients=s=192x192:c0=0x071F46:c1=0x008B93:c2=0xFFEAB6:n=3:x0=12:y0=42:x1=128:y1=184:speed=0.001:seed=8",
                    "-frames:v",
                    "1",
                    "-threads",
                    "1",
                    str(cover),
                ],
                check=True,
            )
    artwork = base / "tide.png"
    source = ROOT / "tests/tide.png"
    if not artwork.exists() or artwork.read_bytes() != source.read_bytes():
        with tempfile.NamedTemporaryFile(dir=base, delete=False) as f:
            f.write(source.read_bytes())
        Path(f.name).replace(artwork)
    return base


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        self.handle_request()

    do_POST = do_GET

    def handle_request(self):
        s = self.server
        try:
            u = uri.urlsplit(self.path)
            if u.path.startswith("/files/"):
                return self.media(u.path.split("/")[-1])
            if not u.path.startswith("/openapi/music/basic/"):
                return self.send_error(404)
            op = u.path.removeprefix("/openapi/music/basic/")
            form = (
                self.rfile.read(int(self.headers.get("Content-Length", "0"))).decode()
                if self.command == "POST"
                else u.query
            )
            args = dict(uri.parse_qsl(form, strict_parsing=True))
            sign = b64decode(args.pop("sign"), validate=True)
            msg = "&".join(k + "=" + args[k] for k in sorted(args))
            s.key.verify(sign, msg.encode(), padding.PKCS1v15(), hashes.SHA256())
            assert args["signType"] == "RSA_SHA256" and args["appId"] == "fixture"
            assert abs(int(args["timestamp"]) - time.time() * 1000) < 300000
            device = json.loads(args["device"])
            assert device["deviceId"].isalnum() and device["appVer"] == "0.4.3"
            assert 0 < len(device["deviceId"]) <= 64
            biz = json.loads(args["bizContent"])
            s.calls.append((op, biz))
            out = self.route(op, biz, args.get("accessToken", ""))
            body = json.dumps(out, ensure_ascii=False).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
        except (BrokenPipeError, ConnectionResetError, ssl.SSLError):
            pass
        except Exception as e:
            s.errors.append((self.command, type(e).__name__, str(e)))
            self.send_error(400)

    def route(self, op, b, token):
        s = self.server

        def ok(data):
            return {"code": 200, "data": data}

        def token_pair():
            return {
                "accessToken": s.token,
                "refreshToken": "test-refresh+/=",
                "expireTime": 604800,
            }

        if op in s.failures:
            return {"code": s.failures.pop(op)}
        if op == "oauth2/login/anonymous":
            assert not token and b == {"clientId": "fixture"}
            return ok({"accessToken": "test-anon+/="})
        if op == "user/oauth2/qrcodekey/get/v2":
            assert b == {"type": 2, "expiredKey": "300"}
            s.polls = 0
            return ok(
                {"qrCodeUrl": "https://example.invalid/music", "uniKey": "test-key"}
            )
        if op == "oauth2/device/login/qrcode/get":
            assert token == "test-anon+/=" and b == {
                "clientId": "fixture",
                "key": "test-key",
            }
            s.polls += 1
            status = 800 if s.expire else min(800 + s.polls, 803)
            return ok(
                {
                    "status": status,
                    "accessToken": token_pair() if status == 803 else None,
                }
            )
        if op == "user/oauth2/token/refresh/v2":
            assert b == {
                "refreshToken": "test-refresh+/=",
                "clientId": "fixture",
                "clientSecret": "dummy",
            }
            return ok(token_pair())
        if token != s.token:
            return {"code": 1406}
        if op == "user/profile/get/v2":
            return ok({"nickname": "云端旅人"})

        def song(i):
            j = i % len(TITLES)
            return {
                "name": TITLES[j],
                "id": str(i),
                "artists": [{"name": ARTISTS[j]}],
                "duration": 9000,
                "coverImgUrl": s.url + "/files/cover." + ("png" if i % 2 else "jpg"),
                "album": {"name": "沿海公路"},
                "liked": str(i) in s.hearts,
                "alg": "test-reco",
                "playFlag": i != 6,
            }

        if op == "recommend/songlist/get/v2":
            assert self.command == "GET" and b["limit"] == 30
            return ok([song(i) for i in range(7)])
        if op == "song/play/intelligence/get":
            assert b["playlistId"] == "star" and b["count"] == 20
            if b["type"] == "fromPlayOne":
                assert b["songId"] == "0"
            else:
                assert b["type"] == "fromPlayAll" and b["songId"] in s.hearts
            return ok([song(6), dict(song(4), alg="heartbeat-test"), song(2)])
        if op == "playlist/star/get/v2":
            return ok({"id": "star"})
        if op in ("playlist/created/get/v2", "playlist/subed/get/v2"):
            assert b == {"limit": 30, "offset": 0}
            records = [{"id": "a", "name": "来自海边的信", "trackCount": 33}]
            if "created" in op:
                records.append({"id": "b", "name": "安静的周末", "trackCount": 3})
            return ok({"records": records, "recordCount": len(records)})
        if op == "playlist/song/list/get/v5":
            p = b["playlistId"]
            songs = (
                [song(int(i)) for i in sorted(s.hearts)]
                if p == "star"
                else [song(i) for i in range(33 if p == "a" else 3)]
            )
            return ok(
                {
                    "trackCount": len(songs),
                    "tracks": songs[b["offset"] : b["offset"] + b["limit"]],
                }
            )
        if op == "playlist/song/like/v2":
            assert type(b["isLike"]) is bool
            (s.hearts.add if b["isLike"] else s.hearts.discard)(b["songId"])
            return ok(None)
        if op == "search/song/get/v3":
            assert b["keyword"]
            records = [song(0), song(3)] if b["keyword"] != "empty" else []
            return ok({"recordCount": len(records), "records": records})
        if op == "private/fm/roaming/category":
            return ok(
                {
                    "categoryList": [
                        {"type": "mode", "detailList": [{"code": "DEFAULT"}]}
                    ]
                }
            )
        if op == "private/fm/roaming/song/list":
            assert b == {"limit": 3, "code": "DEFAULT", "type": "mode"}
            n = s.fm
            s.fm += 3
            return ok([song(n + i) for i in range(3)])
        if op == "song/lyric/get/v2":
            return ok(
                {
                    "lyric": "[00:00.00]风吹过旷野\n[00:01.35]我听见远方的列车\n[00:03:500]雨点追着灯火\n[00:05.20]我们在此刻相逢\n[00:07.300]带着晚风出发"
                }
            )
        if op == "song/playurl/get/v2":
            sid = b["songId"]
            assert b["bitrate"] in (128, 192, 320, 999)
            if sid == "blocked":
                return {"code": 200, "subCode": "10003", "data": None}
            ext = (
                ("mp3", "flac", "m4a", "wav", "aac")[int(sid) % 5]
                if sid.isnumeric()
                else "mp3"
            )
            name = "song." + ext
            return ok(
                {
                    "url": s.url + "/files/" + name,
                    "br": b["bitrate"] * 1000,
                    "size": (s.media / name).stat().st_size,
                    "freeTrail": (
                        {"start": 6, "end": 8} if sid == "trial" or sid == "5" else None
                    ),
                }
            )
        if op == "play/data/record":
            assert b["action"] in ("play", "startplay") and b["type"] == "song"
            if b["action"] == "play":
                assert b["time"] > 0 and b["end"] in (
                    "playend",
                    "ui",
                    "interrupt",
                    "exception",
                )
            s.reports.append(b)
            return ok(None)
        raise AssertionError("Unknown operation " + op)

    def media(self, name):
        s = self.server
        if name not in (
            "song.mp3",
            "song.aac",
            "song.flac",
            "song.wav",
            "song.m4a",
            "cover.jpg",
            "cover.png",
            "tide.png",
        ):
            return self.send_error(404)
        body = (s.media / name).read_bytes()
        total = len(body)
        start = 0
        if self.headers.get("Range") and not s.no_range:
            start = int(self.headers["Range"].split("=")[1].split("-")[0])
            if start >= total:
                return self.send_error(416)
            self.send_response(206)
            self.send_header("Content-Range", f"bytes {start}-{total-1}/{total}")
        else:
            self.send_response(200)
        self.send_header("Content-Length", str(total - start))
        self.send_header("Accept-Ranges", "bytes")
        self.end_headers()
        if name.startswith("song."):
            s.ranges.append((name, start))
            if s.drop:
                s.drop -= 1
                body = body[: start + max(1, (total - start) // 3)]
            if s.delay:
                time.sleep(s.delay)
        self.wfile.write(body[start:])


@contextmanager
def oracle():
    media = test_media()
    with tempfile.TemporaryDirectory(prefix="q2n-") as tmp:
        root = Path(tmp)
        data = root / "userdata"
        data.mkdir()
        assets = root / "assets"
        assets.mkdir()
        for name in ("noto.otf", "pinyin.txt", "dusk.png"):
            (assets / name).symlink_to(ROOT / "build/assets" / name)
        private = rsa.generate_private_key(public_exponent=65537, key_size=2048)
        (data / "private.pem").write_bytes(
            private.private_bytes(
                serialization.Encoding.PEM,
                serialization.PrivateFormat.PKCS8,
                serialization.NoEncryption(),
            )
        )
        (data / "config.json").write_text(
            json.dumps(
                {
                    "appId": "fixture",
                    "appSecret": "dummy",
                    "mode": "iot",
                    "device": {
                        "channel": "fixture",
                        "deviceType": "simulator",
                        "brand": "test",
                        "model": "test",
                        "os": "linux",
                    },
                }
            )
        )
        cert = assets / "ca.pem"
        subprocess.run(
            [
                "openssl",
                "req",
                "-x509",
                "-newkey",
                "rsa:2048",
                "-nodes",
                "-days",
                "1",
                "-subj",
                "/CN=localhost",
                "-addext",
                "subjectAltName=IP:127.0.0.1",
                "-keyout",
                str(root / "test.key"),
                "-out",
                str(cert),
            ],
            check=True,
            stderr=subprocess.DEVNULL,
        )
        with ThreadingHTTPServer(("127.0.0.1", 0), Handler) as s:
            s.key = private.public_key()
            s.media = media
            s.token = "session+/="
            s.calls, s.reports, s.errors, s.ranges = [], [], [], []
            s.polls, s.fm, s.drop, s.delay = 0, 0, 0, 0
            s.hearts = {"1", "2"}
            s.failures = {}
            s.expire = s.no_range = False
            tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            tls.load_cert_chain(cert, root / "test.key")
            s.socket = tls.wrap_socket(s.socket, server_side=True)
            s.url = f"https://127.0.0.1:{s.server_port}"
            s.root = root
            thread = threading.Thread(target=s.serve_forever, daemon=True)
            thread.start()
            try:
                yield s
            finally:
                s.shutdown()
                thread.join()
                assert not s.errors, s.errors


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("binary")
    parser.add_argument("--demo", action="store_true")
    args = parser.parse_args()
    with oracle() as server:
        cmd = [args.binary, str(server.root), server.url]
        if args.demo:
            cmd = [args.binary, "--fixture", server.url]
        subprocess.run(
            cmd,
            env=dict(
                os.environ,
                Q2_APP_DIR=str(server.root),
                NO_PROXY="127.0.0.1",
                no_proxy="127.0.0.1",
            ),
            check=True,
        )
        if not args.demo:
            assert len(server.reports) == 2
            print(len(server.calls), "signed requests verified")
