"""Runs the driving tests that move the motors. Do not start it before the owner of the mower said yes. The mower is lifted.

usage: python tools/board_drive.py --usb COM5 --motors-may-run <test>

  wifi_set      the common set over the Wi-Fi, the motors have no power
  server_set    the common set through the live server, the motors have no power
  both_set      the same, and the Wi-Fi as the other side. The PC needs a second connection to the internet, for example a cable
  wifi_all      the common set and the whole test over the Wi-Fi, with the wheels and the blade at full power
  first_drive   one slow second through the live server, then the command stop. Run it before the other tests with power
  server_drive  the common set through the live server, slow, with power
  wifi_drive    a drive over the Wi-Fi for --seconds, while somebody restarts the broker or the corrections run: no gap
  wifi_commands the commands that the other tests do not send over the Wi-Fi, and the position. No motor runs
  wifi_restart  the command restart over the Wi-Fi, without a drive
  spacing       how far apart the setpoints arrive over LTE, for 2 minutes, and the time of 20 stops. From --seconds 300 on also the data use
  lte_drop      LTE goes away during a drive through the server: the time to the stop, and the event comes once
  drop_crash    the same, with a forced crash before LTE comes back
  stream        4 x 100 values per second, the most that the mower allows, to the server during a drive over the Wi-Fi. Needs the second connection too
  server_stream the same during a drive through the server. It needs no second connection

Each test ends with a stop of all motors over USB, also after an error, Ctrl+C or the time limit. A second program, the guard, does the
same when this one hangs or is gone. It also takes the PC back to its earlier Wi-Fi network. If the stop is not confirmed, both say so:
then switch the mower off by hand. The mower also stops by itself 0.4 s after the last setpoint.

The login and the results are as in board_test.py. --dry-run starts and stops everything, but the test only waits.
"""
import argparse
import io
import json
import os
import pathlib
import re
import signal
import statistics
import subprocess
import sys
import threading
import time

import board_test as board
from link_test import OFF, TRACK, Bench, Failed, Link, Server, Usb, check, forward, position

HERE = pathlib.Path(__file__).parent
WIFI = ("wifi_set", "both_set", "wifi_all", "wifi_drive", "wifi_commands", "wifi_restart", "stream")  # the PC must join the Wi-Fi of the mower
LINK_TEST = {"wifi_set": ["--power-off"], "server_set": ["--power-off", "--through", "server"],
             "both_set": ["--power-off", "--through", "server", "--other", "wifi"], "wifi_all": [], "server_drive": ["--through", "server"]}
NO_MOTORS = ("wifi_commands",)
ONLY_SERVER = ("ntrip_set", "ntrip_clear", "ota", "path_start", "record_start", "record_stop")  # wiki Mower-Protocol 5.1
WINDOWS = os.name == "nt"


# ---- the stop, for the runner and for the guard

def stop_motors(name, seconds=15):
    """Types `stop` until the three outputs are off. Another program can hold the port for a moment."""
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        try:
            usb = Usb(name)
            try:
                usb.type("stop")
                usb.ask("outputs on", "outputs: ")
                usb.wait_outputs(OFF, 3, "after stop")
                usb.type("outputs off")
                time.sleep(0.1)
                return True
            finally:
                usb.port.close()
        except Exception:
            time.sleep(0.5)
    return False


def netsh(*words):
    return subprocess.run(["netsh", "wlan", *words], capture_output=True, text=True, errors="replace").stdout


def network():
    """The profile of the Wi-Fi network of this PC."""
    found = re.search(r"^\s+Profile\s+: (.+?)\s*$", netsh("show", "interfaces"), re.M)
    return found and found[1]


def join(profile, seconds=90):
    """After some minutes in another network, Windows needed about 40 s until it started to connect."""
    end, said = time.monotonic() + seconds, ""
    while network() != profile:
        if time.monotonic() > end:
            print(f"Windows says: {' '.join(said.split())}", flush=True)
            return False
        said = netsh("connect", f"name={profile}")
        time.sleep(3)
    return True


def kill(pid):
    """Ends a program and all that it started."""
    if WINDOWS:
        subprocess.run(["taskkill", "/PID", str(pid), "/T", "/F"], capture_output=True)
    else:
        try:
            os.killpg(pid, signal.SIGKILL)
        except OSError:
            pass


def clean(usb, profile, job):
    """Safe to run two times."""
    if job:
        kill(job)
    stopped = stop_motors(usb)
    return stopped, join(profile) if profile else True


def guard(usb, profile, limit, results):
    """Reads what the runner says: `job <pid>`, `done`. When the runner is gone, the input ends."""
    job, said = 0, threading.Event()
    done = False

    def listen():
        nonlocal job, done
        for line in sys.stdin:
            word, *rest = line.split()
            if word == "job":
                job = int(rest[0])
            done = done or word == "done"
        said.set()
    threading.Thread(target=listen, daemon=True).start()
    said.wait(limit)
    if done:
        return
    why = "the runner is gone" if said.is_set() else "the time limit is over"
    stopped, back = clean(usb, profile, job)
    board.save(pathlib.Path(results), "guard", False, why + ("" if stopped else ". THE STOP IS NOT CONFIRMED: SWITCH THE MOWER OFF BY HAND"),
               {"motors_off": stopped, "wifi_back": back}, [])


# ---- the tests of this file

def server(o):
    link = Server(argparse.Namespace(server=o.server, name=o.name, cert=None, address="", ca=None), io.StringIO(), "server")
    link.wait("state", lambda s: True, 5, "no state from the server")
    return link


def bench(link, usb):
    usb.ask("outputs on", "outputs: ")
    return Bench(link, None, usb, False)


def first_drive(o, usb, v):
    link = server(o)
    b = bench(link, usb)
    b.start(link)
    b.drive(1, (link, 0.05, 0))
    asked = time.monotonic()
    link.command("stop")
    v["motors_off_after_stop_ms"] = b.stopped(link, asked, "after stop") * 1000
    b.ignored(link, "the setpoints after stop drive the mower")


def spread(ms):
    """What to know about many times in milliseconds."""
    ms = sorted(ms)
    return {"count": len(ms), "median": round(statistics.median(ms)), "95_percent": round(ms[int(len(ms) * 0.95)]), "longest": round(ms[-1])}


def times_to_stop(link, b, count):
    way, mower = [], []
    for _ in range(count):
        b.start(link)
        b.drive(0.5, (link, 0.05, 0))
        for times, ms in zip((way, mower), b.time_to_stop(link)):
            times.append(ms)
        link.command("stop")
        link.wait_mode("idle")
    return way, mower, [a + b for a, b in zip(way, mower)]


# Which wheels turn. Each part lasts 5 setpoints, because a wheel that brakes needs some time before it can start again.
PATTERN = [wheels for wheels in ((True, True), (False, True), (True, True), (True, False)) for _ in range(5)]


def ways(sent, outputs):
    """The milliseconds that a setpoint needed, for each one that stops a wheel: the output of the wheel changes at once.
    `sent` is (time, wheels), `outputs` is what USB showed: (time, directions). The second value is how many were not seen."""
    out, missing = [], 0
    for (_, before), (start, wheels) in zip(sent, sent[1:]):
        if before == (True, True) != wheels:
            came = next((t for t, now in outputs if start < t < start + 1 and forward(now) == wheels), None)
            if came:
                out.append((came - start) * 1000)
            else:
                missing += 1
    return out, missing


def spacing(o, usb, v):
    link = server(o)
    b = bench(link, usb)
    link.command("manual_start")
    b.reach((1, 1, 0), "the mower does not drive", (link, 0.05, 0))
    b.drive(0.5, (link, 0.05, 0))
    sent = []
    while not sent or time.monotonic() < sent[0][0] + o.seconds:
        asked = time.monotonic()
        wheels = PATTERN[len(sent) % len(PATTERN)]
        link.setpoint(0.05 * sum(wheels), (wheels[1] - wheels[0]) * 0.1 / TRACK)
        sent.append((asked, wheels))
        time.sleep(max(0, asked + 0.1 - time.monotonic()))
    b.drive(0.3, (link, 0, 0))
    link.command("stop")
    link.wait_mode("idle")
    outputs = [(t, now) for t, now in usb.outputs() if sent[0][0] < t < sent[-1][0] + link.late]
    raw = pathlib.Path(o.results) / f"{time.strftime('%Y%m%d-%H%M%S')}-spacing-times.json"  # to look at it in another way later
    raw.write_text(json.dumps({"sent": sent, "outputs": outputs}))
    (came, missing), stops = ways(sent, outputs), sum(now == OFF for t, now in outputs if t < sent[-1][0])
    check(len(came) > o.seconds / 2, f"only {len(came)} setpoints were seen")
    v.update(setpoints_sent=len(sent), way_ms=spread(came), not_seen=missing, later_than_ms={ms: sum(x > ms for x in came) for ms in (100, 200, 300, 400)},
             stops_in_between=stops, stops_per_minute=round(stops * 60 / o.seconds, 2))
    if o.seconds >= 300:  # the mower reports the bytes once a minute
        board.data_use(board.App(o.server, o.name), o.seconds, v)
    way, mower, together = times_to_stop(link, b, 20)
    v.update(last_setpoint_way_ms=spread(way), mower_until_off_ms=spread(mower), stop_after_last_setpoint_ms=spread(together))


def lte_drop(o, usb, v, crash=False):
    app = board.App(o.server, o.name)
    m = app.online(0)
    check(m, "the mower is not online on the server")
    boot, known = m["boot"], {(x["boot"], x["seq"]) for x in app.events()}
    link = server(o)
    b = bench(link, usb)
    b.start(link)
    b.drive(1, (link, 0.05, 0))
    asked = time.monotonic()
    usb.type("internet radio_off")
    try:
        while usb.outputs()[-1][1] != OFF:
            check(time.monotonic() < asked + 10, "the motors still run 10 s after the radio went off")
            link.setpoint(0.05, 0)
            time.sleep(0.1)
        v["motors_off_after_radio_off_ms"] = (usb.outputs()[-1][0] - asked) * 1000
        usb.type("stop")
        board.wait(60, "the server still shows the mower as online", lambda: app.mower().get("status") == "offline")
        if crash:
            usb.ask("crash", "^crash$")
    finally:
        if not crash:
            usb.ask("internet radio_on", "^done")
    m, _ = board.wait(240, "the mower did not come back", lambda: app.online(boot + crash))
    v["fault"] = m["state"]["fault"] and m["state"]["fault"]["code"]
    time.sleep(5)
    v["new_events"] = board.once(app, boot, known)
    check(v["new_events"].count("drive_timeout") == 1, "the server does not have the event drive_timeout once")
    check(v["new_events"].count("boot") == int(crash), "the event of the start is wrong")


def drop_crash(o, usb, v):
    lte_drop(o, usb, v, True)


def wifi(o):
    link = Link(argparse.Namespace(name=f"{o.name}.direct.rmx.lt", cert=None, address=o.address, ca=o.ca), io.StringIO())
    link.wait("state", lambda s: True, 5, "no state over the Wi-Fi")
    return link


def wifi_drive(o, usb, v):
    link = wifi(o)
    b = bench(link, usb)
    v["memory_before"] = link.command("memory")["result"]["internal"]
    b.start(link)
    start, before, v["changes"] = time.monotonic(), None, []
    while time.monotonic() < start + o.seconds:
        b.drive(2, (link, 0.05, 0))
        asked = len(usb.lines)
        usb.type("status")
        b.drive(0.5, (link, 0.05, 0))
        now = dict(m.groups() for _, text in usb.lines[asked:] if (m := re.match(r"(internet|server|corrections): (on|off|no login)", text)))
        if now != before:
            before = now
            v["changes"].append({"at_s": round(time.monotonic() - start), **now})
    v["stops_in_between"] = sum(now == OFF for t, now in usb.outputs() if t > start)
    link.command("stop")
    link.wait_mode("idle")
    v.update(memory_after=link.command("memory")["result"]["internal"], usb=board.usb_status(usb))
    v["stack_free"] = {t["name"]: t["stack_free"] for t in link.command("tasks")["result"]["tasks"]}
    check(v["stops_in_between"] == 0, "the drive stopped")


def wifi_commands(o, usb, v):
    link = wifi(o)
    link.usb = usb
    before = link.command("status")["result"]["log_level"]
    other = "info" if before != "info" else "warning"
    try:
        link.command("log_level", level=other, seconds=60)
        check(link.command("status")["result"]["log_level"] == other, "log_level did not change the level")
    finally:
        link.command("log_level", level=before)
    check(link.command("status")["result"]["log_level"] == before, "the earlier level is not back")
    v["monitor"] = link.command("monitor_start", session="commands", metrics=["battery.v"], rate=100, hold=10)["result"]
    time.sleep(3)
    link.command("monitor_stop", session="commands")
    parts = [m[2] for m in link.received[:] if m[1] == "monitor"]
    v["samples"] = sum(len(p["samples"]) for p in parts)
    check(v["samples"] >= 250, f"only {v['samples']} samples in 3 s")
    check(all(a["index"] + len(a["samples"]) == b["index"] for a, b in zip(parts, parts[1:])), "a gap in the stream")
    for cmd in ONLY_SERVER:
        link.command(cmd, "unknown_cmd")
    v["unknown_over_wifi"] = ONLY_SERVER
    link.wait("telemetry", lambda t: True, 3, "no telemetry")
    v["position"] = position(link)


def wifi_restart(o, usb, v):
    link = wifi(o)
    boot, asked = link.last("state")["boot"], time.monotonic()
    link.command("restart")
    v["answer_after_s"] = time.monotonic() - asked
    board.wait(30, "the mower does not start", lambda: any(t > asked and re.search(board.START, text) for t, text in usb.lines[:]))

    def back():
        try:
            return wifi(o)
        except (OSError, Failed, TimeoutError):
            return None
    link, _ = board.wait(60, "the Wi-Fi of the mower did not come back", back)
    v["wifi_after_s"] = time.monotonic() - asked
    check(link.last("state")["boot"] == boot + 1, "the mower did not start exactly once")


def stream(o, usb, v, side=wifi):
    app, link = board.App(o.server, o.name), side(o)
    b = bench(link, usb)
    following = since = 0

    def drive():
        nonlocal following, since
        if not since:  # not before the stream is open: that takes time without setpoints
            b.start(link)
            since = time.monotonic()
        if time.monotonic() >= following:
            following = time.monotonic() + 0.1
            link.setpoint(0.05, 0)
    v.update(app.stream(["battery.v", "drive.left.speed", "drive.right.speed", "blade.rpm"], 100, min(o.seconds, 60), drive))
    stops = sum(now == OFF for t, now in usb.outputs() if t > since)
    link.command("stop")
    link.wait_mode("idle")
    v.update(board.condition(app))
    v.update(stops_in_between=stops, stops_per_minute=round(stops * 60 / min(o.seconds, 60), 2))
    check(stops == 0 or link.late, "the drive stopped during the stream")  # over LTE a late setpoint does that, and it is a result
    check(v["gaps"] == 0, f"{v['gaps']} gaps in the stream")


def server_stream(o, usb, v):
    stream(o, usb, v, server)


OWN = {f.__name__: f for f in (first_drive, wifi_drive, wifi_commands, wifi_restart, spacing, lte_drop, drop_crash, stream, server_stream)}
SECONDS = {"spacing": 120}  # of the test itself, without --seconds. The others: 60
LIMIT = {"lte_drop": 420, "drop_crash": 420}  # seconds more than --seconds. The others: 180


def job(o):
    """The test, in a program of its own so that it can be ended from outside."""
    if o.dry_run:
        print("dry run: waiting", flush=True)
        time.sleep(o.seconds)
        return 0
    if o.test in LINK_TEST:
        options = ["--usb", o.usb, "--yes", "--server", o.server, "--name", f"{o.name}.direct.rmx.lt", "--address", o.address]
        os.chdir(o.results)  # its log goes there
        return subprocess.call([sys.executable, str(HERE / "link_test.py"), *options, *(["--ca", o.ca] if o.ca else []), *LINK_TEST[o.test]])
    values, error, usb = {}, None, Usb(o.usb)
    try:
        OWN[o.test](o, usb, values)
    except Failed as e:
        error = str(e)
    except Exception as e:  # its text can hold an address. The reason of the server for a closed connection cannot
        error = f"{type(e).__name__} {getattr(getattr(e, 'rcvd', None), 'reason', '')}".strip()
    finally:
        usb.type("stop")
    return 0 if board.save(pathlib.Path(o.results), o.test, error is None, error, values, [os.environ.get("RMX_PASSWORD") or "\0"]) else 1


def own_group():
    """So that Ctrl+C in this window does not reach the program."""
    return {"creationflags": subprocess.CREATE_NEW_PROCESS_GROUP | subprocess.CREATE_NO_WINDOW} if WINDOWS else {"start_new_session": True}


def supply(o):
    usb = Usb(o.usb)
    try:
        print(f"battery {board.supply(usb, 0 if o.any_voltage else board.LOWEST_V)} V", flush=True)
    finally:
        usb.port.close()


def run(o):
    limit = o.seconds + LIMIT.get(o.test, 180)
    profile = None
    if o.test in WIFI and not o.stay:
        profile = network()
        if not profile or profile == o.wifi:
            sys.exit("This PC is in no other Wi-Fi network, so there is nothing to go back to")
    watcher = subprocess.Popen([sys.executable, __file__, "--guard", o.usb, profile or "", str(limit + 60), o.results],
                               stdin=subprocess.PIPE, text=True, **own_group())

    def tell(line):
        watcher.stdin.write(line + "\n")
        watcher.stdin.flush()
    code, child = 1, None
    try:
        if not stop_motors(o.usb):
            sys.exit("The mower does not answer over USB. Nothing started")
        supply(o)
        if profile and not o.dry_run:
            check(join(o.wifi), f"this PC did not get into the Wi-Fi network {o.wifi}")
        child = subprocess.Popen([sys.executable, __file__, *sys.argv[1:], "--job"], **({} if WINDOWS else {"start_new_session": True}))
        tell(f"job {child.pid}")
        code = child.wait(limit)
    except (Failed, KeyboardInterrupt, subprocess.TimeoutExpired) as e:
        print(f"ended: {e or type(e).__name__}", flush=True)
    finally:
        stopped, back = clean(o.usb, profile, child and child.poll() is None and child.pid)
        if stopped and back:
            tell("done")  # without it, the guard tries it again
        watcher.stdin.close()
        print("all motors are off" if stopped else "THE STOP IS NOT CONFIRMED: SWITCH THE MOWER OFF BY HAND", flush=True)
        print("" if back else "This PC is not back in its Wi-Fi network", end="", flush=True)
    good = code == 0 and stopped and back
    try:
        good and supply(o)
    except Failed as e:
        print(e)
        good = False
    print(f"RESULT: {'PASS' if good else 'FAIL'}. Results: {o.results}")
    return 0 if good else 1


def main():
    if sys.argv[1:2] == ["--guard"]:
        usb, profile, limit, results = sys.argv[2:]
        return guard(usb, profile, float(limit), results)
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("test", choices=[*LINK_TEST, *OWN], metavar="test")
    parser.add_argument("--usb", required=True)
    parser.add_argument("--motors-may-run", action="store_true", help="the owner said yes, and the mower is lifted")
    parser.add_argument("--dry-run", action="store_true")
    parser.add_argument("--name", default="mower-01")
    parser.add_argument("--server", default="https://app.rmx.lt")
    parser.add_argument("--address", default="192.168.4.1")
    parser.add_argument("--ca")
    parser.add_argument("--wifi", default="mower", help="the Wi-Fi profile of the mower on this PC")
    parser.add_argument("--stay", action="store_true", help="do not change the Wi-Fi of this PC")
    parser.add_argument("--any-voltage", action="store_true", help="a low battery reading does not end the test")
    parser.add_argument("--results", default=str(pathlib.Path.home() / "rmx-mower-results"))
    parser.add_argument("--seconds", type=int)
    parser.add_argument("--job", action="store_true", help=argparse.SUPPRESS)
    o = parser.parse_args()
    o.seconds = o.seconds or SECONDS.get(o.test, 60)
    if not o.motors_may_run and not o.dry_run and o.test not in NO_MOTORS:
        parser.error("this test runs the motors. It needs --motors-may-run")
    o.results = str(board.results_folder(o.results))
    return job(o) if o.job else run(o)


if __name__ == "__main__":
    sys.exit(main())
