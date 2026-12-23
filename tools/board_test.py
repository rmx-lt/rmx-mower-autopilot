"""Checks the real mower on the live server. No motor runs and no person is needed: no check sends a command that drives.

usage: python tools/board_test.py --usb COM5 all            the checks marked with *, one after the other, about 6 minutes
       python tools/board_test.py --usb COM5 online crash   only these

 * online     the catalogue, a value and a history for each measurement, the sizes, the condition of the mower
 * stream     100 values of battery.v per second, without a gap
 * lte_loss   the radio of the modem off and on again: offline, online, the log lines of the time between, and how fast a line arrives
 * restart    a restart from the server
 * crash      a forced crash and its report on the server. With --elf, in a terminal of ESP-IDF, also the function in it
 * secrets    searches the stored log lines of the last hour, and what USB said in this run
   debug_on   log lines of the level `debug` for one hour. Run `secrets` after some minutes
   watch      writes down each change for --seconds, while somebody restarts the broker or takes the antenna off
   update     updates to --version, and with --rollback expects that the old version comes back

It asks for your user name and password, or reads them from RMX_USER and RMX_PASSWORD. RMX_HIDDEN can hold more values that must
not be in a log, one per line, for example the login of the NTRIP server. The results go to one file per check in
%USERPROFILE%/rmx-mower-results, or --results, never into the repo. They hold no position, password, code, certificate or address.
Needs websockets and pyserial. The Python of ESP-IDF has both. Close each other program on the serial port first.
"""
import argparse
import datetime
import email.utils
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.parse
import urllib.request

from link_test import CONDITION, Failed, Server, Usb, check, usb_place

START = r"rmx-mower-autopilot (\S+)\. Type help"
LOWEST_V = 11
FORBIDDEN = {  # never in a log and never in a result
    "certificate or key": r"-----BEGIN|\bMII[A-Za-z0-9+/]{20}",
    "password": r"(?i)\b(?:password|passwd|pwd|token|secret)\s*[=:]\s*(?!\[removed\]|\*)\S+",
    "code": r"\b[A-Z0-9]{4}-[A-Z0-9]{4}\b",
    "identity": r"(?<![\d.])\d{14,20}(?!\d)",
    "position": r"(?<![\d.])\d{1,3}\.\d{5,}",
    "address": r"(?<![\d.])(?!192\.168\.4\.|127\.0\.0\.1)\d{1,3}(?:\.\d{1,3}){3}(?![\d.])",
}


def found_in(text, hidden=()):
    """The kinds of forbidden values in the text, never the values."""
    kinds = [kind for kind, pattern in FORBIDDEN.items() if re.search(pattern, text)]
    return kinds + (["a value of this mower"] if any(value in text for value in hidden) else [])


def when(text):
    """A time of the server in seconds."""
    return datetime.datetime.fromisoformat(re.sub(r"(\.\d{6})\d+", r"\1", text)).timestamp()


def wait(seconds, text, ready, every=0.5):
    """Asks until the answer is true. Returns it with the seconds that it took."""
    start = time.monotonic()
    while True:
        if answer := ready():
            return answer, round(time.monotonic() - start, 1)
        check(time.monotonic() - start < seconds, f"{text} (waited {seconds} s)")
        time.sleep(every)


class App(Server):
    """The live server, with the requests of the app."""

    def __init__(self, url, device):
        self.url, self.device, self.cookie = url.rstrip("/"), device, None
        with self.connect():  # the login
            pass
        self.ahead = 0  # seconds that the clock of the server is ahead of the one of this PC

    def get(self, path="", body=None, device=True, **query):
        """None when the server does not have it. Raises OSError when the server does not answer."""
        path = (f"/api/devices/{self.device}" if device else "/api") + path + ("?" + urllib.parse.urlencode(query) if query else "")
        request = urllib.request.Request(self.url + path, body and json.dumps(body).encode(),
                                         {"Cookie": self.cookie, "Origin": self.url, "Content-Type": "application/json"})
        try:
            with urllib.request.urlopen(request, timeout=10) as answer:
                self.ahead = email.utils.parsedate_to_datetime(answer.headers["Date"]).timestamp() + 0.5 - time.time()
                data = answer.read()
                return json.loads(data) if answer.headers["Content-Type"].startswith("application/json") else data
        except urllib.error.HTTPError as e:
            if e.code == 404:
                return None
            raise Failed(f"the server answered {e.code} to {path.split('?')[0]}") from None

    def mower(self):
        """What the server knows. Empty while the server does not answer."""
        try:
            return self.get() or {}
        except OSError:
            return {}

    def online(self, boot):
        """What the server knows, when the mower is online after this start."""
        m = self.mower()
        return m if m.get("status") == "online" and m["state"] and m["state"]["boot"] == m["boot"] >= boot else None

    def send(self, cmd, error=None, seconds=20, **params):
        """The result of the command."""
        sent = self.get("/commands", {"cmd": cmd, "params": params or None})
        check(sent, "the server does not know the mower")

        def ended():
            try:
                c = self.get(f"/commands/{sent['id']}")
            except OSError:
                return None
            return c if c["state"] not in ("sent", "accepted") else None
        c, _ = wait(seconds, f"no answer to {cmd}", ended, 0.2)
        check((None if c["state"] == "done" else c["error"]) == error, f"{cmd}: {c['state']} {c['error'] or ''}, expected {error or 'done'}")
        return c["result"]

    def lines(self, seconds, limit=5000):
        """The stored log lines of the last seconds."""
        return self.get("/logs", limit=limit, **{"from": datetime.datetime.fromtimestamp(
            time.time() + self.ahead - seconds, datetime.timezone.utc).isoformat()})["lines"]

    def events(self):
        return self.get("/events", limit=100)["events"]

    def stream(self, metrics, rate, seconds, meanwhile=lambda: time.sleep(0.002)):
        """Reads one stream. Returns the samples, the gaps and the seconds to the first one."""
        first, following, samples, gaps, asked = None, {}, 0, 0, 0
        start = time.monotonic()
        with self.connect() as ws:
            while time.monotonic() < (first or start + 15) + (seconds if first else 0):
                if time.monotonic() - asked > 5:
                    asked = time.monotonic()
                    ws.send(json.dumps({"request_id": "1", "request": {"op": "monitor_watch", "device": self.device, "metrics": metrics, "rate": rate}}))
                try:
                    m = json.loads(ws.recv(timeout=0.01))
                except TimeoutError:
                    meanwhile()
                    continue
                meanwhile()
                if m["type"] == "response" and m["response"]["result"]["status"] == "error":
                    raise Failed(f"the server refused the stream: {m['response']['result']['error']['code']}")
                if m["type"] == "monitor" and m["stream"]["device"] == self.device and m["stream"]["state"] == "failed":
                    raise Failed(f"the mower refused the stream: {m['error']}")
                if m["type"] != "monitor_samples" or m["device"] != self.device or sorted(m["metrics"]) != sorted(metrics) or m["rate"] != rate:
                    continue
                first = first or time.monotonic()
                gaps += following.get(m["session"], m["index"]) != m["index"]
                following[m["session"]] = m["index"] + len(m["samples"])
                samples += len(m["samples"])
        check(first, "no stream")
        check(len(following) == 1, "the stream started again")
        return {"samples": samples, "gaps": gaps, "first_after_s": round(first - start, 2)}


def supply(usb, lowest=LOWEST_V):
    """The battery voltage. Below 11 V the GNSS module restarts and the I2C bus fails, so no result counts."""
    asked = len(usb.lines)
    usb.ask("status", "^time: ")  # the last line: the rest of an answer would look like the answer to the next question
    volts = next(float(m[1]) for _, text in usb.lines[asked:] if (m := re.match(r"battery ([\d.]+) V", text)))
    check(volts >= lowest, f"the battery has {volts} V. No test counts below {lowest} V")
    return volts


def usb_status(usb):
    """The lines of `status` that hold numbers for the wiki. It does not show the place."""
    asked = len(usb.lines)
    usb.ask("status", "^time: ")
    text = "\n".join(line for _, line in usb.lines[asked:])
    out = {}
    for name, pattern in (("firmware", r"^firmware (\S+)"), ("longest_cycle_ms", r"longest cycle ([\d.]+)"), ("internet", r"^internet: (\w+)"),
                          ("server", r"^server: (\w+)"), ("lines_waiting", r"^log: (\d+)"), ("lines_lost", r"wait for the server, (\d+) lost"),
                          ("corrections", r"^corrections: (on|off|no login)")):
        if m := re.search(pattern, text, re.M):
            out[name] = m[1]
    return out


def condition(app):
    """What to read before and after a check: the memory and the unused stacks."""
    memory, tasks = app.send("memory")["internal"], app.send("tasks")["tasks"]
    return {"free": memory["free"], "min_free": memory["min_free"], "largest": memory["largest"],
            "stack_free": {t["name"]: t["stack_free"] for t in tasks}}


def online(app, usb, o, v):
    m = app.mower()
    check(m, "the server does not know the mower")
    check(m["status"] == "online", f"the mower is {m['status']} on the server")
    v.update(protocol=m["state"]["protocol"], mode=m["state"]["mode"], boot=m["boot"], usb=usb_status(usb))
    check(m["protocol_supported"], "the server does not support the protocol version of the mower")
    catalogue = m["catalogue"]
    names = [x["name"] for part in catalogue["parts"] for x in part["metrics"]]
    v.update(revision=catalogue["revision"], measurements=len(names), keys_not_linked=[k["key"] for k in m["keys"] if k["state"] != "linked"])
    check(names and not catalogue["missing_parts"], "the catalogue is not complete")
    latest = {x["metric"]: x["value"] for x in m["latest"]}

    def same(name):
        return [x for x in latest if x == name or name.endswith("*") and x.startswith(name[:-1])]
    v["never_sent"] = [n for n in names if not same(n)]
    v["value_not_known"] = [n for n in names if same(n) and all(latest[x] is None for x in same(n))]
    v["no_history"] = [n for n in names if n not in v["value_not_known"] and same(n)
                       and not any(app.get("/history", metric=x, rate="false", limit=10)["points"] for x in same(n))]
    geometry = app.get("/geometry")
    v["sizes_from"] = geometry and geometry["source"]
    for cmd, fields in CONDITION.items():
        check(set(app.send(cmd)) == set(fields.split()), f"the answer to {cmd} has other fields")
    app.send("pause", "unknown_cmd")  # the server knows it, this firmware does not
    app.send("stop")
    v.update(condition(app))
    v["usb"] = usb_status(usb)
    check(not v["never_sent"], "a measurement of the catalogue never came")
    check(not v["no_history"], "a measurement has no history")
    check(v["sizes_from"] == "mower", "the sizes are not from the mower")


def debug_on(app, usb, o, v):
    app.send("log_level", level="debug", seconds=3700)
    check(app.send("status")["log_level"] == "debug", "the level did not change")


def stream(app, usb, o, v):
    v.update(app.stream(["battery.v"], 100, o.seconds))
    v.update(condition(app))
    check(v["gaps"] == 0, f"{v['gaps']} gaps in the stream")
    check(v["samples"] > 95 * (o.seconds - 1), f"only {v['samples']} samples")


def log_limit(lines):
    """The seconds until the last of these waiting lines must be on the server. The mower sends messages of up to 2048 bytes, and
    16 KB per minute at most: wiki Mower-Protocol 19.1. A line without others before it needs 5 s at most."""
    size = sum(len(x["part"]) + len(x["text"]) + 80 for x in lines)
    return 6 + size // 2048 * 8.6  # the clock of the server is known to 0.5 s


def offline_lines(app, boot, start, end):
    """The lines of this start of the mower that it wrote between two times of this PC."""
    return [x for x in app.lines(time.time() - start + 5) if x["boot"] == boot and start < when(x["time"]) - app.ahead < end]


def once(app, boot, known):
    """The new events. Fails when the server has one of them two times."""
    new = [(x["boot"], x["seq"], x["event"]) for x in app.events() if x["boot"] >= boot]
    check(len({x[:2] for x in new}) == len(new), "an event is two times on the server")
    return [x[2] for x in new if x[:2] not in known]


def lte_loss(app, usb, o, v):
    m = app.online(0)
    check(m, "the mower is not online on the server")
    boot, corrections = m["boot"], usb_status(usb).get("corrections")
    known = {(x["boot"], x["seq"]) for x in app.events()}
    level = app.send("status")["log_level"]
    app.send("log_level", level="debug", seconds=600)
    start = time.time()
    usb.ask("internet radio_off", "^done")
    try:
        _, v["offline_after_s"] = wait(60, "the server still shows the mower as online", lambda: app.mower().get("status") == "offline")
        v["usb_while_offline"] = usb_status(usb)
        time.sleep(max(0, start + o.seconds - time.time()))
    finally:
        usb.ask("internet radio_on", "^done")
    back = time.time()
    m, v["online_after_s"] = wait(180, "the mower did not come back", lambda: app.online(boot))
    check(m["boot"] == boot, "the mower restarted")

    def online_line():
        return next((x for x in app.lines(300) if x["boot"] == boot and x["text"] == "online" and when(x["time"]) - app.ahead > back - 1), None)
    line, _ = wait(30, "no log line of the new login", online_line, 0.2)
    v["line_after_s"] = round(time.time() + app.ahead - when(line["time"]), 1)
    v["line_limit_s"] = log_limit([x for x in app.lines(time.time() - start + 5) if x["boot"] == boot and x["line"] <= line["line"]
                                   and when(x["time"]) - app.ahead > start])
    app.send("log_level", level=level)
    lines, _ = wait(30, "no log line from the time without LTE", lambda: usb_status(usb).get("lines_waiting") == "0" and offline_lines(app, boot, start, back))
    v.update(lines_from_offline=len(lines), lines_missing=sum(x["missing_before"] for x in lines), new_events=once(app, boot, known))
    if corrections == "on":
        _, v["corrections_after_s"] = wait(90, "the corrections did not come back", lambda: usb_status(usb).get("corrections") == "on")
    v["usb"] = usb_status(usb)
    check(v["lines_missing"] == 0, "log lines are missing")
    check(v["line_after_s"] < v["line_limit_s"], "a line came later than the contract allows")


def started_again(app, usb, boot, asked, v):
    """Waits until the mower is online after a restart that began at `asked`."""
    def start_line():
        return next((t for t, text in usb.lines[:] if t > asked and re.search(START, text)), None)
    started, _ = wait(30, "the mower does not start", start_line, 0.05)
    v["console_after_s"] = round(started - asked, 1)
    status = usb_status(usb)  # before the internet is there
    check(status.get("corrections") != "no login", "the login of the NTRIP server is lost")
    m, _ = wait(180, "the mower did not come back", lambda: app.online(boot + 1))
    v["online_after_s"] = round(time.monotonic() - asked, 1)
    v["gnss_module_started_again"] = any("the module started again" in text for t, text in usb.lines[:] if t > asked)
    check(m["boot"] == boot + 1, f"the mower started {m['boot'] - boot} times")

    def boots():
        return [x for x in app.events() if x["boot"] == boot + 1 and x["event"] == "boot"]
    events, _ = wait(20, "no event of the start", boots)
    v.update(boot_events=len(events), reason=events[0]["data"].get("reason"))
    check(len(events) == 1, "the event of the start is more than once on the server")


def restart(app, usb, o, v):
    m = app.online(0)
    check(m and m["state"]["mode"] == "idle", "the mower is not online in the mode idle")
    asked = time.monotonic()
    app.send("restart")
    v["answer_after_s"] = round(time.monotonic() - asked, 1)
    started_again(app, usb, m["boot"], asked, v)


def crash(app, usb, o, v):
    check(not o.elf or shutil.which("riscv32-esp-elf-gdb"), "--elf needs GDB: run this in a terminal of ESP-IDF")
    m = app.online(0)
    check(m and m["state"]["mode"] == "idle", "the mower is not online in the mode idle")
    reports = {x["sha256"] for x in app.get("/crash-reports")["reports"]}
    uptime, read = app.send("status")["uptime"], time.monotonic()
    said = usb.ask("crash", "^(crash|busy.*)$")[1]
    check(said == "crash", said)
    asked = time.monotonic()
    started_again(app, usb, m["boot"], asked, v)

    def new_report():
        return next((x for x in app.get("/crash-reports")["reports"] if x["sha256"] not in reports and x["received_at"]), None)
    report, _ = wait(180, "no crash report on the server", new_report)
    v.update(report_after_s=round(time.monotonic() - asked, 1), report_bytes=report["size"], task=report["task"], secrets_removed=report["secrets_removed"])
    wait(20, "the mower still says that it has a crash report", lambda: not app.send("status")["crash_report"])
    old = [x for x in app.lines(600) if x["boot"] == m["boot"]]
    if old:
        v["last_line_before_crash_s"] = round(uptime + asked - read - old[-1]["uptime"], 1)
    v.update(lines_missing=sum(x["missing_before"] for x in old), usb=usb_status(usb))
    if o.elf:
        with tempfile.TemporaryDirectory() as folder:  # the stacks can hold secrets
            path = pathlib.Path(folder, "report")
            path.write_bytes(app.get(f"/crash-reports/{report['sha256']}"))
            for _ in range(2):  # the first start of GDB can be too slow
                out = subprocess.run([sys.executable, str(pathlib.Path(__file__).parent / "crash_report.py"), str(path), o.elf],
                                     capture_output=True, text=True, errors="replace", timeout=120).stdout
        v["names_the_function"] = "crash_on_command" in out
        check(v["names_the_function"], "the report does not name crash_on_command. Is the ELF file from the same build?")


def secrets(app, usb, o, v):
    place = usb_place(usb)
    hidden = o.hidden + ([re.match(r"-?\d+\.\d{3}", f"{x:.8f}")[0] for x in place] if place else [])
    page, lines = app.lines(3600), {}
    while page:  # the newest 5000, then those before them
        lines.update({(x["boot"], x["line"]): f"{x['part']}: {x['text']}" for x in page})
        page = len(page) == 5000 and [x for x in app.get("/logs", limit=5000, to=page[0]["time"], **{"from": datetime.datetime.fromtimestamp(
            time.time() + app.ahead - 3600, datetime.timezone.utc).isoformat()})["lines"] if (x["boot"], x["line"]) not in lines]
    spoken = [text for _, text in usb.lines[:] if not text.startswith("latitude ")]
    v.update(position_known=place is not None, hidden_values=len(o.hidden), stored_lines=len(lines), usb_lines=len(spoken))
    v["found_in_stored"] = [{"boot": boot, "line": line, "kinds": kinds} for (boot, line), text in lines.items() if (kinds := found_in(text, hidden))][:50]
    v["found_over_usb"] = sorted({kind for text in spoken for kind in found_in(text, hidden)})
    check(lines, "the server has no log line of the last hour")
    check(not v["found_in_stored"], "a stored log line holds a forbidden value")
    check(not set(v["found_over_usb"]) - {"address"}, "USB said a forbidden value")


def points(app, metric, seconds):
    """The stored values of the last seconds, as (time, value)."""
    start = datetime.datetime.fromtimestamp(time.time() + app.ahead - seconds, datetime.timezone.utc).isoformat()
    return [(when(p["time"]), p["value"]) for p in app.get("/history", metric=metric, rate="false", limit=10000, **{"from": start})["points"]]


def data_use(app, seconds, v):
    for metric in ("usage.total.up", "usage.total.down"):
        p = points(app, metric, seconds)
        check(len(p) > 1 and p[-1][1] >= p[0][1], f"{metric} does not cover the time, or the mower restarted")
        v[metric + "_mb_per_hour"] = round((p[-1][1] - p[0][1]) / (p[-1][0] - p[0][0]) * 3600 / 1e6, 3)
        v["minutes"] = round((p[-1][0] - p[0][0]) / 60)


def watch(app, usb, o, v):
    start, before, v["changes"] = time.monotonic(), None, []
    while time.monotonic() - start < o.seconds:
        m = app.mower()
        now = {"server_answers": bool(m), "status": m.get("status"), "boot": m.get("boot"), "mode": (m.get("state") or {}).get("mode")}
        if now != before:
            before = now
            v["changes"].append({"at_s": round(time.monotonic() - start, 1), **now})
            print(f"   {v['changes'][-1]}", flush=True)
        time.sleep(0.5)
    check(before["status"] == "online", "the mower is not online at the end")


def update(app, usb, o, v):
    check(o.version, "--version is missing")
    m = app.online(0)
    check(m and m["state"]["mode"] == "idle", "the mower is not online in the mode idle")
    v.update(old=m["state"]["firmware"], new=o.version)
    asked = time.monotonic()
    app.send("ota", "rolled_back" if o.rollback else None, 1500, version=o.version)
    v["ended_after_s"] = round(time.monotonic() - asked)
    m, _ = wait(180, "the mower did not come back", lambda: app.online(0))
    check(m["state"]["firmware"] == (v["old"] if o.rollback else o.version), f"the mower runs {m['state']['firmware']}")


CHECKS = {f.__name__: f for f in (online, stream, lte_loss, restart, crash, secrets, debug_on, watch, update)}
ALL = list(CHECKS)[:6]


def rounded(x):
    if isinstance(x, dict):
        return {k: rounded(y) for k, y in x.items()}
    return [rounded(y) for y in x] if isinstance(x, list) else round(x, 3) if isinstance(x, float) else x


def results_folder(text):
    folder = pathlib.Path(text).resolve()
    if any((f / ".git").exists() for f in (folder, *folder.parents)):
        sys.exit("The results must not go into a repo. Choose another folder with --results")
    folder.mkdir(parents=True, exist_ok=True)
    return folder


def save(folder, name, good, error, values, hidden):
    """Writes one file, or only the verdict when a value looks like something that must stay secret."""
    result = {"check": name, "at": time.strftime("%Y-%m-%d %H:%M:%S"), "passed": good, "error": error, "values": rounded(values)}
    if kinds := found_in(json.dumps(result, ensure_ascii=False), hidden):
        result = {"check": name, "passed": False, "error": f"not saved, the result holds: {', '.join(kinds)}"}
    path = folder / f"{time.strftime('%Y%m%d-%H%M%S')}-{name}.json"
    path.write_text(json.dumps(result, indent=2, ensure_ascii=False), encoding="utf-8")
    print(json.dumps({k: x for k, x in result.items() if k != "at"}, ensure_ascii=False), flush=True)
    return result["passed"]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("checks", nargs="+", choices=["all", *CHECKS], metavar="check")
    parser.add_argument("--usb", required=True)
    parser.add_argument("--name", default="mower-01")
    parser.add_argument("--server", default="https://app.rmx.lt")
    parser.add_argument("--results", default=str(pathlib.Path.home() / "rmx-mower-results"))
    parser.add_argument("--seconds", type=int, default=60, help="how long stream, lte_loss and watch take")
    parser.add_argument("--elf", help="build/rmx_mower_autopilot.elf of the firmware on the mower")
    parser.add_argument("--version")
    parser.add_argument("--rollback", action="store_true")
    o = parser.parse_args()
    folder = results_folder(o.results)
    app = App(o.server, o.name)
    o.hidden = [x for x in (os.environ.get("RMX_PASSWORD", ""), *os.environ.get("RMX_HIDDEN", "").splitlines()) if len(x) > 3]
    usb = Usb(o.usb)
    good = True
    for name in ALL if "all" in o.checks else o.checks:
        print(f"-- {name}", flush=True)
        values, error, start = {}, None, time.monotonic()
        try:
            values["battery_v"] = [supply(usb)]
            CHECKS[name](app, usb, o, values)
            values["battery_v"].append(supply(usb))
        except Failed as e:
            error = str(e)
        except Exception as e:  # its text can hold an address
            error = f"{type(e).__name__} in line {e.__traceback__.tb_next.tb_lineno if e.__traceback__.tb_next else 0}"
        values["took_s"] = round(time.monotonic() - start)
        good = save(folder, name, error is None, error, values, o.hidden) and good
    print(f"RESULT: {'PASS' if good else 'FAIL'}. Results: {folder}")
    return 0 if good else 1


if __name__ == "__main__":
    sys.exit(main())
