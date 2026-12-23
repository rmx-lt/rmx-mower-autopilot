"""Tests tools/release.py with a throwaway key, a GitHub and a server that this file plays.

usage: python test/test_release.py <folder of make_firmware.py>
"""
import contextlib
import http.server
import io
import json
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import threading
import types

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import release  # noqa: E402

COMMIT = "c" * 40
TOKEN = "a-test-token"


class GitHub:
    """What gh does with the one release of the version."""

    def __init__(self):
        self.release, self.files, self.broken = None, {}, False

    def __call__(self, _, command, tag, *more):
        def answer(code=0, out="", error=""):
            return types.SimpleNamespace(returncode=code, stdout=out, stderr=error)

        assert tag == "v1.1.0"
        if self.broken:
            return answer(1, error="HTTP 502")
        if command == "create":
            assert self.release is None and "--draft" in more
            files = [pathlib.Path(f) for f in more if f.endswith((".bin", ".elf"))]
            self.files = {f.name: f.read_bytes() for f in files}
            self.release = {"isDraft": True, "targetCommitish": more[more.index("--target") + 1], "assets": [{"name": n} for n in self.files]}
            return answer()
        if self.release is None:
            return answer(1, error="release not found")
        if command == "view":
            return answer(out=json.dumps(self.release))
        if command == "download":
            for name, data in self.files.items():
                (pathlib.Path(more[more.index("--dir") + 1]) / name).write_bytes(data)
        elif command == "delete":
            self.release = None
        elif command == "edit":
            assert more == ("--draft=false",)
            self.release["isDraft"] = False
        else:
            raise AssertionError(command)
        return answer()


class Server(http.server.BaseHTTPRequestHandler):
    answers, got, stored = [], [], set()

    def do_POST(self):
        body = self.rfile.read(int(self.headers["Content-Length"]))
        assert self.headers["Origin"] == "https://app.rmx.lt" and self.headers["Authorization"] == f"Bearer {TOKEN}"
        assert self.path == "/api/firmware/upload?notes=Commit+ccccccc"
        self.got.append(body)
        what = self.answers.pop(0) if self.answers else "take"
        if what in ("lose", "drop"):  # the file arrives or not, and the answer never comes
            if what == "lose":
                self.stored.add(body[0x30:0x50])
            self.close_connection = True
            return
        if what == "take" and body[0x30:0x50] in self.stored:
            what = 409, "the version 1.1.0 exists already"
        elif what == "take":
            self.stored.add(body[0x30:0x50])
            what = 201, ""
        data = json.dumps({"code": "x", "message": what[1]}).encode()
        self.send_response(what[0])
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, *_):
        pass


def run(function, *arguments, **environment):
    """The output, with FAILED in it after a failure."""
    out = io.StringIO()
    os.environ.update(environment)
    with contextlib.redirect_stdout(out):
        try:
            function(*map(str, arguments))
        except SystemExit as end:
            print(end.code)
    return out.getvalue()


def has(text, *wanted):
    assert all(w in text for w in wanted), f"{wanted} is not in: {text}"


def sign_tests(firmware, folder):
    image, signed = firmware / "unsigned.bin", folder / "signed.bin"
    keys = []
    for name in ("ours", "other"):
        subprocess.run([sys.executable, "-m", "espsecure", "generate-signing-key", "--version", "2", "--scheme", "rsa3072", str(folder / name)],
                       check=True, capture_output=True)
        keys.append((folder / name).read_text())
    subprocess.run([sys.executable, "-m", "espsecure", "digest-sbv2-public-key", "--keyfile", str(folder / "ours"), "--output", str(folder / "print")],
                   check=True, capture_output=True)
    header = release.ROOT / "main/firmware_key.h"

    def sign(key):
        text = run(release.sign, image, signed, FIRMWARE_SIGNING_KEY=key, RUNNER_TEMP=str(folder))
        assert not (folder / "firmware-key").exists() and "FIRMWARE_SIGNING_KEY" not in os.environ
        assert not any(line in text for line in key.splitlines() if line.strip()), "the key is in the output"
        return text

    header.write_text(header.read_text().replace('SHA256 ""', f'SHA256 "{(folder / "print").read_bytes().hex()}"'))
    has(sign(keys[0]), "signed with the key")
    assert len(signed.read_bytes()) == len(image.read_bytes()) + 4096
    has(sign(keys[0].replace("\n", "\r\n")), "signed with the key")
    signed.unlink()
    has(sign(keys[1]), "FAILED", "does not fit the fingerprint")
    has(sign("not a key"), "FAILED", "espsecure digest-sbv2-public-key")
    has(sign(" "), "FAILED", "FIRMWARE_SIGNING_KEY is missing")
    (release.ROOT / "VERSION").write_text("1.2.0\n")
    has(sign(keys[0]), "FAILED", "the image has the version 1.1.0, and the file VERSION says 1.2.0")
    (release.ROOT / "VERSION").write_text("1.1.0\n")
    shutil.copy(ROOT / "main/firmware_key.h", header)
    if not release.read_fingerprint():
        has(sign(keys[0]), "FAILED", "no fingerprint")
    assert not signed.exists()


def publish_tests(firmware, folder):
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Server)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    os.environ.update(FIRMWARE_SERVER=f"http://127.0.0.1:{server.server_port}", GITHUB_SHA=COMMIT)
    signed, elf = folder / "first.bin", folder / "first.elf"
    shutil.copy(firmware / "1.1.0.bin", signed)
    elf.write_bytes(b"elf")
    again = folder / "again.bin"  # the same version from a second build
    again.write_bytes((firmware / "other_key.bin").read_bytes())
    release.WAIT_S = 0

    def fresh(*answers):
        release.subprocess = types.SimpleNamespace(run=lambda command, **_: github(*command[1:]))
        Server.answers[:], Server.got[:] = answers, []
        Server.stored.clear()
        github.release, github.broken = None, False

    def publish(file=signed):
        text = run(release.publish, file, elf, FIRMWARE_UPLOAD_TOKEN=TOKEN)
        assert TOKEN not in text
        return text

    github = GitHub()
    is_public = lambda: github.release is not None and not github.release["isDraft"]  # noqa: E731
    fresh()
    has(run(release.check), "is new")
    has(publish(), "is on the server")
    assert is_public() and Server.got == [signed.read_bytes()] and github.files["rmx_mower_autopilot-1.1.0.elf"] == b"elf"
    has(run(release.check), "FAILED", "published already")
    has(publish(), "FAILED", "published already")
    assert len(Server.got) == 1

    fresh((429, "another upload is running, try again"), (503, "x"))
    has(publish(), "is on the server")
    fresh("lose")  # the server has it, and says so at the second try
    has(publish(), "no answer", "is on the server")
    assert is_public()

    fresh("lose", "drop", "drop", "drop")  # a second run sends the file of the first one
    has(publish(), "FAILED", "Run the failed job again")
    assert not is_public()
    has(run(release.check), "is new")
    has(publish(again), "of an earlier run", "is on the server")
    assert is_public() and set(Server.got) == {signed.read_bytes()}

    fresh()  # somebody else uploaded this version
    Server.stored.add(signed.read_bytes()[0x30:0x50])
    has(publish(), "FAILED", "from another upload")
    assert github.release is None
    for status, text in ((409, "this server has no key to check firmware with (FIRMWARE_KEY_SHA256)"), (400, "the image is signed with another key"), (401, "x")):
        fresh((status, text))
        has(publish(), "FAILED", str(status), text)
        assert github.release is None and len(Server.got) == 1

    fresh("drop", "drop", "drop", "drop")
    publish()
    os.environ["GITHUB_SHA"] = "d" * 40
    has(publish(), "FAILED", "another commit")
    assert github.release
    os.environ["GITHUB_SHA"] = COMMIT
    github.release["assets"].pop()  # the first run stopped before the upload
    has(publish(), "is on the server")

    fresh()
    github.broken = True
    has(run(release.check), "FAILED", "HTTP 502")
    has(publish(), "FAILED", "HTTP 502")
    fresh()
    has(publish(firmware / "1.2.0.bin"), "FAILED", "the image has the version 1.2.0")
    has(run(release.publish, signed, elf, FIRMWARE_UPLOAD_TOKEN=""), "FAILED", "FIRMWARE_UPLOAD_TOKEN is missing")
    assert not Server.got and github.release is None
    for wrong in ("1.0", "v1.0.0", "1.0.0-dev", ""):
        (release.ROOT / "VERSION").write_text(wrong)
        has(run(release.check), "FAILED", "three numbers")


def main(firmware):
    release.read_version()  # the real file
    with tempfile.TemporaryDirectory() as name:
        folder = pathlib.Path(name)
        release.ROOT = folder / "project"
        (release.ROOT / "main").mkdir(parents=True)
        shutil.copy(ROOT / "main/firmware_key.h", release.ROOT / "main")
        (release.ROOT / "VERSION").write_text("1.1.0\n")
        sign_tests(pathlib.Path(firmware), folder)
        publish_tests(pathlib.Path(firmware), folder)
    print("release: all passed")


if __name__ == "__main__":
    main(sys.argv[1])
