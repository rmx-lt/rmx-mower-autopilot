"""Drives the mower over its own Wi-Fi and tells what works. It needs no internet.

usage: python tools/link_test.py          the laptop is in the Wi-Fi network of the mower, and the mower is lifted
       python tools/link_test.py --url ws://127.0.0.1:8000/link --yes      another address, and no question before the start

Needs websockets, which the Python of ESP-IDF has. Ctrl+C stops the mower.
Every message goes to logs/<time>-link.jsonl, which git ignores: one JSON object per line, t is the time in seconds.
"""
import argparse
import json
import pathlib
import statistics
import sys
import threading
import time

ADVICE = """The mower does not answer at {url}: {error}
1. Is the mower on? Over USB, its log must say `network mower is open`.
2. Is this laptop in the Wi-Fi network `mower`? Windows can change back to another network that has internet.
3. Does `ping 192.168.4.1` get an answer? If yes, restart the mower and run this again."""


class Failed(Exception):
    pass


def check(condition, text):
    if not condition:
        raise Failed(text)


class Link:
    def __init__(self, url, log):
        self.url, self.log, self.start = url, log, time.monotonic()
        self.lock = threading.Lock()
        self.sent = 0
        self.seq = 0
        self.delays = []
        self.open()

    def open(self):
        from websockets.sync.client import connect
        self.received = []  # (time, type, data)
        self.lost = None
        self.ws = connect(self.url, open_timeout=5, close_timeout=1, ping_interval=None, proxy=None)
        threading.Thread(target=self.listen, args=(self.ws,), daemon=True).start()

    def write(self, kind, data):
        with self.lock:
            if not self.log.closed:
                self.log.write(json.dumps({"t": round(time.monotonic() - self.start, 3), kind: data}) + "\n")

    def listen(self, ws):
        try:
            for text in ws:
                message = json.loads(text)
                self.write("received", message)
                if ws is self.ws:
                    self.received.append((time.monotonic(), message["type"], message["data"]))
        except Exception as e:
            self.lost = e
        self.write("link", "closed")

    def send(self, kind, data):
        message = {"type": kind, "data": data}
        self.write("sent", message)
        self.ws.send(json.dumps(message))

    def last(self, kind):
        return next((m[2] for m in reversed(self.received[:]) if m[1] == kind), None)

    def wait(self, kind, fits, seconds, text):
        """The first message since the last mark that fits, and its time."""
        end = time.monotonic() + seconds
        while True:
            for when, k, data in self.received[:]:
                if k == kind and fits(data):
                    return when, data
            check(time.monotonic() < end, f"{text} (waited {seconds} s)")
            time.sleep(0.005)

    def mark(self):
        """Forgets the old messages, but keeps the newest state and telemetry."""
        old = self.received[:]
        newest = {m[1]: m for m in old if m[1] in ("state", "telemetry")}
        self.received[:len(old)] = newest.values()

    def command(self, cmd, error=None, **parameters):
        self.sent += 1
        name = f"t{int(self.start * 1000) % 10**9}-{self.sent}"
        self.send("cmd", {"id": name, "cmd": cmd, **parameters})
        _, ack = self.wait("cmd/ack", lambda a: a["id"] == name, 2, f"no answer to {cmd}")
        got = None if ack["ok"] else ack["error"]
        check(got == error, f"{cmd} answered {got or 'ok'} {ack.get('message', '')}, expected {error or 'ok'}")
        return ack

    def setpoint(self, v, w):
        self.seq += 1
        self.send("drive", {"seq": self.seq, "v": v, "w": w})

    def steer(self, v, w, seconds):
        """Ten setpoints per second. Returns the mean of each metric in the last second."""
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            asked = time.monotonic()
            self.setpoint(v, w)
            pong = self.ws.ping()
            check(pong.wait(1), "the link is silent for 1 s")
            self.delays.append((time.monotonic() - asked) * 1000)
            self.write("delay_ms", round(self.delays[-1], 1))
            check(self.mode() == "manual", f"the mower left the mode manual: {self.last('state')}")
            time.sleep(max(0, asked + 0.1 - time.monotonic()))
        rows = [m[2]["metrics"] for m in self.received[:] if m[1] == "telemetry" and m[0] > end - 1]
        check(rows, "no telemetry for 1 s")
        return {key: statistics.mean(r[key] for r in rows) for key in rows[0] if rows[0][key] is not None}

    def mode(self):
        return self.last("state")["mode"]

    def wait_mode(self, mode):
        self.wait("state", lambda s: self.last("state")["mode"] == mode, 1, f"the mode is not {mode}")


def near(got, wanted, text):
    check(abs(got - wanted) <= max(0.3 * abs(wanted), 0.05), f"{text} is {got:.2f}, expected about {wanted:.2f}")


def speeds(m):
    return f"left {m['drive.left.speed']:.2f} m/s, right {m['drive.right.speed']:.2f} m/s"


def answers(link):
    link.wait("state", lambda s: True, 2, "no state")
    _, t = link.wait("telemetry", lambda t: t["metrics"]["battery.v"], 2, "no telemetry")
    link.command("stop")
    if link.mode() == "fault":
        link.command("clear_fault")
    link.wait_mode("idle")
    state = link.last("state")
    return f"firmware {state['firmware']}, battery {t['metrics']['battery.v']:.1f} V, {t['metrics']['battery.pct']:.0f} %"


def refused(link):
    link.command("blade", "wrong_mode", on=True)
    link.command("manual_stop", "wrong_mode")
    link.command("clear_fault", "wrong_mode")
    link.command("dance", "unknown_cmd")
    link.command("blade", "bad_request")
    link.command("stop", "no_clock", expires_at=1)


def manual(link):
    link.command("manual_start")
    link.wait_mode("manual")
    check(link.last("state")["control"] == "link", "the state does not say that the link controls the mower")


def drive(link, v):
    m = link.steer(v, 0, 3)
    near(m["drive.left.speed"], v, "the left speed")
    near(m["drive.right.speed"], v, "the right speed")
    return speeds(m)


def turn(link):
    m = link.steer(0, 0.8, 3)
    check(m["drive.left.speed"] < -0.05 and m["drive.right.speed"] > 0.05, f"the mower does not turn left: {speeds(m)}")
    return speeds(m)


def blade(link):
    link.steer(0, 0, 0.3)
    link.command("blade", on=True)
    on = link.steer(0, 0, 4)
    check(on["blade.on"] == 1 and on["blade.rpm"] > 500, f"the blade is at {on['blade.rpm']:.0f} rpm")
    link.command("blade", on=False)
    off = link.steer(0, 0, 4)
    check(off["blade.on"] == 0 and abs(off["blade.rpm"]) < 100, f"the blade is still at {off['blade.rpm']:.0f} rpm")
    return f"{on['blade.rpm']:.0f} rpm"


def full(link):
    before = link.last("state")["speed_limit"]
    link.command("speed_limit", limits={"max": 0, "manual": 0})
    try:
        link.steer(0.1, 0, 0.3)
        link.command("blade", on=True)
        m = link.steer(5, 0, 6)
    finally:
        link.command("speed_limit", limits={k: before[k] for k in ("max", "manual")})
    check(min(m["drive.left.speed"], m["drive.right.speed"]) > 1 and m["blade.rpm"] > 500, f"too slow: {speeds(m)}")
    return f"{speeds(m)}, blade {m['blade.rpm']:.0f} rpm, battery {m['battery.v']:.1f} V"


def rest(link, text):
    def still(_):
        m = link.last("telemetry")["metrics"]
        return not m["blade.on"] and abs(m["blade.rpm"]) < 100 and all(
            abs(m[f"drive.{side}.speed"]) < 0.05 for side in ("left", "right"))
    link.wait("telemetry", still, 5, text)


def stop(link):
    asked = time.monotonic()
    link.command("stop")
    link.wait_mode("idle")
    rest(link, "the wheels or the blade still run after stop")
    return f"wheels and blade still after {time.monotonic() - asked:.1f} s"


def silence(link):
    link.command("manual_start")
    link.steer(0.3, 0, 1)
    link.command("blade", on=True)
    link.steer(0.3, 0, 2)
    link.mark()
    last = time.monotonic()
    link.setpoint(0.3, 0)
    when, _ = link.wait("event", lambda e: e["event"] == "drive_timeout", 2, "no drive_timeout: the mower did not stop by itself")
    check(0.4 < when - last < 0.8, f"the mower stopped {when - last:.2f} s after the last setpoint, expected 0.5 s")
    rest(link, "the wheels or the blade still run after the timeout")
    check(link.mode() == "manual", "the mode changed")
    return f"motors off {when - last:.2f} s after the last setpoint"


def again(link):
    link.steer(0.3, 0, 1)
    link.ws.close()
    link.open()
    link.wait("state", lambda s: s["mode"] == "idle", 2, "the mower is not idle after the link closed")
    rest(link, "the wheels or the blade still run after the link closed")


STEPS = (("the mower answers", answers), ("wrong commands are refused", refused), ("manual mode", manual),
         ("forward", lambda l: drive(l, 0.3)), ("backward", lambda l: drive(l, -0.3)), ("turn left on the spot", turn),
         ("blade on and off", blade), ("wheels and blade at full power", full), ("stop", stop),
         ("the setpoints stop", silence), ("close the link and open it again", again))


def run(link):
    passed = 0
    for number, (name, step) in enumerate(STEPS, 1):
        link.write("step", name)
        link.mark()
        try:
            text = step(link)
            passed += 1
            result = "PASS" + (f": {text}" if text else "")
        except Exception as e:
            if not isinstance(e, Failed):
                e = f"{link.lost or e!r}"
            result = f"FAIL: {e}"
        link.write("result", result)
        print(f"{number:2} {name}: {result}", flush=True)
        if "FAIL" in result:
            break  # the next steps need this one
    return passed == len(STEPS)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--url", default="ws://192.168.4.1/link")
    parser.add_argument("--yes", action="store_true")
    options = parser.parse_args()
    if not options.yes:
        input("The wheels and the blade run at full power. Lift the mower, keep away from the blade, and press Enter. ")
    path = pathlib.Path("logs") / f"{time.strftime('%Y%m%d-%H%M%S')}-link.jsonl"
    path.parent.mkdir(exist_ok=True)
    good = False
    with path.open("w", encoding="utf-8") as log:
        try:
            link = Link(options.url, log)
        except (OSError, TimeoutError) as e:
            print(ADVICE.format(url=options.url, error=e))
            return 1
        try:
            good = run(link)
        except KeyboardInterrupt:
            print("\nstopped by Ctrl+C")
        finally:
            try:
                link.command("stop")
            except Exception as e:
                good = False
                print(f"`stop` got no answer ({e}). Without the link, the mower stops by itself after 0.5 s")
            if link.delays:
                ordered = sorted(link.delays)
                print(f"delay of the link: middle {statistics.median(ordered):.0f} ms, 99 % below "
                      f"{ordered[int(len(ordered) * 0.99)]:.0f} ms, longest {ordered[-1]:.0f} ms, {len(ordered)} measurements")
            link.ws.close()
    print(f"RESULT: {'PASS' if good else 'FAIL'}. Log: {path}")
    return 0 if good else 1


if __name__ == "__main__":
    sys.exit(main())
