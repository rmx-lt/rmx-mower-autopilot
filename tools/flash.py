"""Builds the firmware and puts it on the mower: over USB when its P4 board is connected, else through the server.

usage: python tools/flash.py

It works from any commit, also with changes that are not committed. The flash is never erased, so the certificates of the mower stay.
--usb and --ota force one way. The way through the server needs a token once: without it, the script says how to make it.
"""
import argparse
import datetime
import http.client
import json
import os
import pathlib
import re
import subprocess
import sys
import time
import urllib.parse

ROOT = pathlib.Path(__file__).resolve().parent.parent
IMAGE = "rmx_mower_autopilot.bin"
SERVER = "https://app.rmx.lt"
TOKEN = pathlib.Path(os.environ.get("LOCALAPPDATA") or pathlib.Path.home() / ".local/share") / "rmx-flash" / "upload-token"
P4_BOARD = (0x1A86, 0x7523)  # its CH340. The gateway board has a CH9102, so its port is never opened
TRIES, WAIT_S, POLL_S = 4, 5, 1
UNSURE = ("no_ack", "server_restarted")  # the server does not know the end, and corrects the state if the mower answers later
SILENT_S = 900  # the mower itself gives up earlier: 5 minutes for the download without a connection, and 5 for the first start


def fail(text):
    sys.exit(f"FAILED: {text}")


# ---- ESP-IDF

def idf_environment():
    """Of the ESP-IDF that the installer of Espressif selected, as its PowerShell profile sets it."""
    if os.environ.get("IDF_PATH") and os.environ.get("IDF_PYTHON_ENV_PATH"):
        return dict(os.environ)
    listed = pathlib.Path("C:/Espressif/tools/eim_idf.json")
    if not listed.exists():
        fail("ESP-IDF is not active in this terminal")
    listed = json.loads(listed.read_text(encoding="utf-8"))
    idf = next((i for i in listed["idfInstalled"] if i["id"] == listed.get("idfSelectedId")), listed["idfInstalled"][0])
    show = "import json, os; print('ENV' + json.dumps(dict(os.environ)))"
    out = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-Command",
                          f". '{idf['activationScript']}' *> $null; & '{idf['python']}' -c \"{show}\""], capture_output=True, text=True).stdout
    line = next((x for x in out.splitlines() if x.startswith("ENV")), None)
    return json.loads(line[3:]) if line else fail("ESP-IDF did not start. Open its terminal and try again")


def idf(environment, *arguments):
    environment = {k: v for k, v in environment.items() if k != "MSYSTEM"}  # ESP-IDF refuses to run in Git Bash
    python = pathlib.Path(environment["IDF_PYTHON_ENV_PATH"]) / ("Scripts/python.exe" if os.name == "nt" else "bin/python")
    command = [str(python), str(pathlib.Path(environment["IDF_PATH"]) / "tools/idf.py"), *arguments]
    if subprocess.run(command, cwd=ROOT, env=environment).returncode:
        fail(f"idf.py {arguments[-1]}")


def git(*arguments):
    return subprocess.run(["git", *arguments], cwd=ROOT, capture_output=True, text=True, check=True).stdout.strip()


def new_version(now=None):
    """Each build has its own. At most 31 characters: the image has no more room."""
    return f"dev-{git('rev-parse', 'HEAD')[:7]}-{now or datetime.datetime.now():%Y%m%d-%H%M%S}"


# ---- USB

def ports():
    from serial.tools import list_ports
    return [p.device for p in list_ports.comports() if (p.vid, p.pid) == P4_BOARD]


def choose(way, found):
    """The port, or None for the way through the server."""
    if way == "ota" or not found and way != "usb":
        return None
    if not found:
        fail("the P4 board of the mower is not on USB")
    if len(found) > 1:
        fail(f"more than one board looks like the one of the mower: {', '.join(found)}. Leave only the right one connected")
    return found[0]


def flash_usb(environment, port, version):
    idf(environment, "-p", port, "-D", f"PROJECT_VER={version}", "flash")  # it refuses a chip that is not an ESP32-P4
    from link_test import Failed, Usb
    end, runs = time.monotonic() + 30, None
    while time.monotonic() < end and runs != version:
        try:
            usb = Usb(port)
            try:
                runs = usb.ask("status", r"^firmware (\S+)")[1]
            finally:
                usb.port.close()
        except (Failed, OSError):
            time.sleep(1)
    if runs != version:
        fail(f"the flash is written, but the mower does not say over USB that it runs {version}")
    print(f"The mower runs {version}")


# ---- the server

class Refused(Exception):
    pass


class Server:
    def __init__(self, address, token):
        self.address, self.token = urllib.parse.urlsplit(address), token

    def ask(self, method, path, body=None, kind="application/json"):
        """The status and the JSON. The status is 0 without an answer. It follows no redirect, because the token would go with it."""
        connect = http.client.HTTPSConnection if self.address.scheme == "https" else http.client.HTTPConnection
        connection = connect(self.address.netloc, timeout=330 if method == "POST" else 20)
        try:
            connection.request(method, path, body, {"Origin": SERVER, "Authorization": f"Bearer {self.token}", "Content-Type": kind})
            answer = connection.getresponse()
            return answer.status, json.loads(answer.read() or b"{}")
        except ValueError:
            return answer.status, {}
        except (OSError, http.client.HTTPException):
            return 0, {}
        finally:
            connection.close()

    def try_often(self, method, path, body=None, kind="application/json", again=lambda text: False):
        """`again` says if a refusal means that an earlier try arrived and its answer was lost."""
        lost = False
        for attempt in range(TRIES):
            if attempt:
                time.sleep(WAIT_S)
            status, answer = self.ask(method, path, body, kind)
            if 200 <= status < 300:
                return answer
            if lost and status == 409 and again(answer.get("message", "")):
                return {}
            if status == 0 or status >= 500:
                lost = True
            elif status != 429:
                raise Refused(f"the server refused it: {status} {answer.get('message', '')}".strip())
        raise Refused(f"the server gives no good answer ({status or 'no connection'})")


def read_token():
    try:
        token = TOKEN.read_text(encoding="utf-8-sig").strip()
    except OSError:
        token = ""
    if not re.fullmatch(r"[\x21-\x7e]+", token):
        fail(f"there is no upload token in {TOKEN}. Make one on the server:\n"
             "  cd /opt/rmx-vps/services && docker compose exec -T app /app/rmx-server create-upload-token flash-tool\n"
             "Put it into this file as the only line, and never into the repo")
    return token


def show(update, size, started):
    """One line that stays on its place in a terminal."""
    done, text = update["percent"], {"waiting": "waits until the mower starts", "restarting": "the mower restarts into the new version",
                                     "failed": f"no answer yet ({update['error']}). The mower can still answer"}.get(update["state"])
    if not text:
        seconds = time.monotonic() - started[1]
        rate = (done - started[0]) * size / 100 / seconds if seconds > 3 else 0
        left = f", {rate / 1024:.1f} KB/s, {(100 - done) * size / 100 / rate:.0f} s left" if rate > 0 else ""
        text = f"[{'#' * int(done / 4):25}] {done:3.0f} %{left}"
    print(f"\r{text:78}", end="" if sys.stdout.isatty() else "\n", flush=True)


def follow(server, mower, version, size):
    path, started, shown, heard = f"/api/firmware/update/{mower}", None, None, time.monotonic()
    while time.monotonic() < heard + SILENT_S:
        status, now = server.ask("GET", path)
        update = now.get("update") if status == 200 else None
        if update and update["version"] == version:
            if update["state"] == "failed" and update["error"] not in UNSURE:
                print()
                fail(f"{update['error']}: {update.get('message') or 'no text'}. The mower runs {now['running']}")
            if update["state"] == "done":
                print(f"\nThe mower runs {now['running']}")
                return
            if update["state"] == "downloading" and not started:
                started = (update["percent"], time.monotonic())
            if (what := (update["state"], update["percent"])) != shown:
                heard = time.monotonic()
            if what != shown or update["state"] == "downloading" and sys.stdout.isatty():
                show(update, size, started)
            shown = what
        elif status in (401, 403, 404):
            fail(f"the server does not tell about the update: {status} {now.get('message', '')}")
        time.sleep(POLL_S)
    fail("no news of the update for 15 minutes. The app shows what the mower runs")


def flash_ota(environment, server, mower, version):
    path = f"/api/firmware/update/{mower}"
    now = server.try_often("GET", path)  # before the build, so that nobody waits for nothing
    if not now["online"]:
        raise Refused(f"{mower} is offline")
    if now["update"] and now["update"]["state"] not in ("done", "failed"):
        raise Refused(f"an update of {mower} to {now['update']['version']} runs already")
    print(f"{mower} is online and runs {now['running']}")
    idf(environment, "-D", f"PROJECT_VER={version}", "build")
    image = (ROOT / "build" / IMAGE).read_bytes()
    if image[0x30:0x50].split(b"\0")[0] != version.encode():
        fail("the build has another version than it should have")
    print(f"Upload of {version}, {len(image) / 1024:.0f} KB")
    changes = " with changes that are not committed" if git("status", "--porcelain") else ""
    notes = urllib.parse.urlencode({"notes": f"Commit {git('rev-parse', 'HEAD')[:7]}{changes}"})
    server.try_often("POST", f"/api/firmware/upload?{notes}", image, "application/octet-stream", lambda text: "exists already" in text)
    server.try_often("POST", "/api/firmware/update", json.dumps({"mower": mower, "version": version}).encode(), again=lambda text: True)
    print("The mower updates. Ctrl+C ends only this view")
    follow(server, mower, version, len(image))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    way = parser.add_mutually_exclusive_group()
    way.add_argument("--usb", dest="way", action="store_const", const="usb", help="only over USB")
    way.add_argument("--ota", dest="way", action="store_const", const="ota", help="only through the server, also with USB connected")
    parser.add_argument("--mower", default="mower-01")
    o = parser.parse_args()
    environment = idf_environment()
    python = pathlib.Path(environment["IDF_PYTHON_ENV_PATH"])
    if pathlib.Path(sys.prefix).resolve() != python.resolve():  # that Python has the modules for USB
        python = python / ("Scripts/python.exe" if os.name == "nt" else "bin/python")
        return subprocess.run([str(python), __file__, *sys.argv[1:]], env=environment).returncode
    version = new_version()
    port = choose(o.way, ports())
    print(f"Over USB, {port}" if port else "Through the server", flush=True)
    if port:
        flash_usb(environment, port, version)
    else:
        try:
            flash_ota(environment, Server(SERVER, read_token()), o.mower, version)
        except Refused as e:
            fail(e)
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        sys.exit("\nstopped")
