"""Tests tools/flash.py with a server that this file plays, and without a board or a build.

usage: python test/test_flash.py <folder of make_firmware.py>
"""
import contextlib
import datetime
import http.server
import io
import json
import pathlib
import re
import sys
import tempfile
import threading
import types
import urllib.parse
from unittest import mock

TOOLS = pathlib.Path(__file__).resolve().parent.parent / "tools"
sys.path.insert(0, str(TOOLS))
import flash  # noqa: E402

TOKEN, VERSION = "a-test-token", "1.1.0"
CASE = types.SimpleNamespace()


class Server(http.server.BaseHTTPRequestHandler):
    """The contract of https://github.com/rmx-lt/rmx-server-app/issues/273. CASE.broken holds what goes wrong with the next POSTs."""

    def answer(self, status, body):
        data = json.dumps(body).encode()
        self.send_response(status)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def handle_one(self, body=b""):
        CASE.asked.append(f"{self.command} {self.path.partition('?')[0]}")
        if self.headers["Authorization"] != f"Bearer {TOKEN}":
            return self.answer(401, {"code": "unauthorized", "message": "no such token"})
        assert self.headers["Origin"] == "https://app.rmx.lt"
        broken = CASE.broken.pop(0) if self.command == "POST" and CASE.broken else None
        if broken == "busy":
            return self.answer(429, {"message": "another upload is running"})
        if broken == "drop":
            self.close_connection = True
            return None
        if self.path.startswith("/api/firmware/upload?"):
            CASE.notes = urllib.parse.parse_qs(self.path.partition("?")[2])["notes"][0]
            if CASE.image:
                return self.answer(409, {"message": f"the version {VERSION} exists already"})
            CASE.image = body
            status, out = 201, {"version": VERSION}
        elif self.path == "/api/firmware/update":
            order = json.loads(body)
            assert order == {"mower": "mower-01", "version": VERSION}
            if CASE.update:
                return self.answer(409, {"message": "an update runs already"})
            CASE.update = [{"version": VERSION, "error": None, "message": None, **step} for step in CASE.steps]
            status, out = 200, {}
        else:
            assert self.path == "/api/firmware/update/mower-01"
            now = CASE.update.pop(0) if len(CASE.update) > 1 else (CASE.update or [CASE.before])[0]
            done = now and now["state"] == "done"
            return self.answer(200, {"online": CASE.online, "running": VERSION if done else "1.0.0", "update": now})
        if broken == "lose":  # it arrived, and the answer never comes
            self.close_connection = True
            return None
        return self.answer(status, out)

    def do_GET(self):
        self.handle_one()

    def do_POST(self):
        self.handle_one(self.rfile.read(int(self.headers["Content-Length"])))

    def log_message(self, *_):
        pass


def run(function, *arguments):
    """The output, with FAILED in it after a failure."""
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        try:
            function(*arguments)
        except SystemExit as end:
            print(end.code)
        except flash.Refused as end:
            print("FAILED:", end)
    assert TOKEN not in out.getvalue()
    return out.getvalue()


def has(text, *wanted):
    assert all(w in text for w in wanted), f"{wanted} is not in: {text}"


DOWNLOAD = [{"state": "waiting", "percent": 0}, *({"state": "downloading", "percent": p} for p in (0, 40, 100)), {"state": "restarting", "percent": 100}]
DONE = [*DOWNLOAD, {"state": "done", "percent": 100}]


def ota_tests(firmware, folder):
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Server)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    (folder / "build").mkdir()
    (folder / "build" / flash.IMAGE).write_bytes((firmware / "1.1.0.bin").read_bytes())
    flash.ROOT, flash.WAIT_S, flash.POLL_S = folder, 0, 0

    def update(steps=DONE, broken=(), online=True, before=None, token=TOKEN, version=VERSION):
        CASE.__dict__.update(asked=[], broken=list(broken), image=None, notes=None, update=[], steps=steps, online=online, before=before, builds=[])
        with mock.patch.object(flash, "idf", lambda _, *a: CASE.builds.append(a)), \
             mock.patch.object(flash, "git", lambda *a: " M main.c" if a[0] == "status" else "c" * 40):
            return run(flash.flash_ota, {}, flash.Server(f"http://127.0.0.1:{server.server_port}", token), "mower-01", version)

    text = update()
    has(text, "mower-01 is online and runs 1.0.0", " 40 %", "restarts into", "The mower runs 1.1.0")
    assert "FAILED" not in text and CASE.builds == [("-D", "PROJECT_VER=1.1.0", "build")]
    assert CASE.image == (firmware / "1.1.0.bin").read_bytes() and CASE.notes == "Commit ccccccc with changes that are not committed"

    for broken in (["lose"], ["drop"], ["busy"], [None, "lose"], [None, "drop"], ["drop", "lose", None, "busy", "lose"]):
        text = update(broken=broken)
        assert "FAILED" not in text and "The mower runs 1.1.0" in text, (broken, text)
    has(update(broken=["drop"] * 4), "FAILED", "no good answer (no connection)")
    assert not CASE.update

    has(update([*DOWNLOAD, {"state": "failed", "percent": 100, "error": "rolled_back", "message": "The new version did not reach the server"}]),
        "FAILED: rolled_back: The new version did not reach the server. The mower runs 1.0.0")
    has(update([{"state": "failed", "percent": 0, "error": "low_signal"}]), "FAILED: low_signal", "The mower runs 1.0.0")
    for code in ("no_ack", "server_restarted"):  # the server does not know the end yet
        unsure = {"state": "failed", "percent": 0, "error": code}
        text = update([unsure, *DOWNLOAD, {**unsure, "percent": 100}, DONE[-1]])
        has(text, f"no answer yet ({code})", "The mower runs 1.1.0")
        assert "FAILED" not in text
        has(update([*DOWNLOAD, unsure, {"state": "failed", "percent": 100, "error": "rolled_back"}]), "FAILED: rolled_back")
    with mock.patch.object(flash, "SILENT_S", 0.3):
        has(update([{"state": "failed", "percent": 0, "error": "no_ack"}]), "FAILED: no news")

    # Seen before the build
    has(update(online=False), "FAILED: mower-01 is offline")
    has(update(before={"version": "0.9.0", "state": "downloading", "percent": 5}), "FAILED", "to 0.9.0 runs already")
    has(update(token="wrong"), "FAILED", "401 no such token")
    assert not CASE.builds and CASE.asked == ["GET /api/firmware/update/mower-01"]
    has(update(before={"version": "0.9.0", "state": "failed", "percent": 5}), "The mower runs 1.1.0")  # an old one is no reason
    has(update(version="1.1.1"), "FAILED", "another version")
    assert not CASE.image


def token_tests(folder):
    flash.TOKEN = folder / "secret" / "upload-token"
    has(run(flash.read_token), "FAILED", "create-upload-token", str(flash.TOKEN))
    flash.TOKEN.parent.mkdir()
    for bad in ("", "\n", "two words", "two\nlines"):
        flash.TOKEN.write_text(bad)
        has(run(flash.read_token), "FAILED", "no upload token")
    flash.TOKEN.write_bytes(b"\xef\xbb\xbf" + TOKEN.encode() + b"\r\n")  # as Notepad writes it
    assert flash.read_token() == TOKEN


def way_tests():
    port = lambda device, vid, pid: types.SimpleNamespace(device=device, vid=vid, pid=pid)  # noqa: E731
    mower, gateway, bluetooth = port("COM7", 0x1A86, 0x7523), port("COM6", 0x1A86, 0x55D4), port("COM3", None, None)
    from serial.tools import list_ports
    with mock.patch.object(list_ports, "comports", lambda: [bluetooth, gateway, mower]):
        assert flash.ports() == ["COM7"]
    with mock.patch.object(list_ports, "comports", lambda: [bluetooth, gateway]):
        assert flash.ports() == []
    assert flash.choose(None, ["COM7"]) == flash.choose("usb", ["COM7"]) == "COM7"
    assert flash.choose(None, []) is flash.choose("ota", ["COM7"]) is flash.choose("ota", ["COM7", "COM8"]) is None
    has(run(flash.choose, "usb", []), "FAILED", "not on USB")
    has(run(flash.choose, None, ["COM7", "COM8"]), "FAILED", "COM7, COM8")


def usb_tests():
    class Usb:
        says = ["", "old", "new"]  # it still starts, then the old and the new version

        def __init__(self, port):
            assert port == "COM7"
            self.port = types.SimpleNamespace(close=lambda: None)

        def ask(self, line, pattern):
            now = self.says.pop(0) if len(self.says) > 1 else self.says[0]
            if not now:
                raise link_test.Failed("no answer")
            return re.search(pattern, f"firmware {now}")
    import link_test
    calls = []
    with mock.patch.object(flash, "idf", lambda _, *a: calls.append(a)), mock.patch.object(link_test, "Usb", Usb), mock.patch.object(flash.time, "sleep"):
        has(run(flash.flash_usb, {}, "COM7", "new"), "The mower runs new")
        clock = iter(range(0, 1000, 10))
        with mock.patch.object(flash.time, "monotonic", lambda: next(clock)):
            has(run(flash.flash_usb, {}, "COM7", "newer"), "FAILED", "does not say")
    assert calls[0] == ("-p", "COM7", "-D", "PROJECT_VER=new", "flash") and "erase" not in str(calls)


def main(firmware):
    first, second = (flash.new_version(datetime.datetime(2026, 12, 23, 19, 30, s)) for s in (1, 2))
    assert first != second and re.fullmatch(r"dev-[0-9a-f]{7}-20261223-193001", first) and len(first) <= 31
    way_tests()
    usb_tests()
    with tempfile.TemporaryDirectory() as name:
        token_tests(pathlib.Path(name))
        ota_tests(pathlib.Path(firmware), pathlib.Path(name))
    print("flash: all passed")


if __name__ == "__main__":
    main(sys.argv[1])
