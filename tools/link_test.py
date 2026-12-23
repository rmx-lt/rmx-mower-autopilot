"""Drives the mower over its own Wi-Fi and tells what works. It needs no internet.

usage: python tools/link_test.py          the laptop is in the Wi-Fi network of the mower, and the mower is lifted
       --name mower-02.direct.rmx.lt      the name in the certificate of the mower
       --ca ca.pem                        for a test certificate. Without it, only a certificate of a public CA is accepted
       --cert new.pem                     also replaces the certificate of the mower: one file with the key, then the certificates
       --usb COM5                         also compares the position with the one over USB
       --address 127.0.0.1:8000           another address
       --yes                              no question before the start

Needs websockets, and pyserial for --usb. The Python of ESP-IDF has both. Ctrl+C stops the mower.
Every message goes to logs/<time>-link.jsonl, which git ignores: one JSON object per line, t is the time in seconds.
The place of the mower is never shown and never in the log.
"""
import argparse
import json
import math
import pathlib
import re
import socket
import ssl
import statistics
import sys
import threading
import time

PART = 2048  # characters of a certificate in one message
ADVICE = """The mower does not answer at {address}: {error}
1. Is the mower on? Over USB, its log must say `network mower is open`.
2. Is this laptop in the Wi-Fi network `mower`? Windows can change back to another network that has internet.
3. Does the error say `certificate`? The mower needs one for this name, and --ca is needed if it is not from a public CA.
4. Does `ping 192.168.4.1` get an answer? If yes, restart the mower and run this again."""


class Failed(Exception):
    pass


def check(condition, text):
    if not condition:
        raise Failed(text)


def without_place(message):
    """The place of the mower is the home of a person, and logs are copied."""
    metrics = message["data"].get("metrics")
    if not metrics:
        return message
    kept = {key: value for key, value in metrics.items() if key not in ("position.lat", "position.lon", "position.alt")}
    return {**message, "data": {**message["data"], "metrics": kept}}


class Link:
    def __init__(self, options, log):
        self.usb = options.usb
        self.name, self.new_certificate, self.log, self.start = options.name, options.cert, log, time.monotonic()
        host, _, port = options.address.partition(":")
        self.address = (host, int(port or 443))
        self.tls = ssl.create_default_context(cafile=options.ca)
        self.lock = threading.Lock()
        self.sent = 0
        self.seq = 0
        self.delays = []
        self.open()

    def open(self):
        ws = self.connect()
        self.received = []  # (time, type, data)
        self.lost = None
        self.ws = ws
        threading.Thread(target=self.listen, args=(self.ws,), daemon=True).start()

    def connect(self, origin=None):
        from websockets.sync.client import connect
        return connect(f"wss://{self.name}/link", sock=socket.create_connection(self.address, 5), ssl=self.tls, origin=origin,
                       open_timeout=5, close_timeout=1, ping_interval=None, proxy=None)

    def write(self, kind, data):
        with self.lock:
            if not self.log.closed:
                self.log.write(json.dumps({"t": round(time.monotonic() - self.start, 3), kind: data}) + "\n")

    def listen(self, ws):
        try:
            for text in ws:
                message = json.loads(text)
                self.write("received", without_place(message))
                if ws is self.ws:
                    self.received.append((time.monotonic(), message["type"], message["data"]))
        except Exception as e:
            if ws is self.ws:
                self.lost = e
        self.write("link", "closed")

    def send(self, kind, data):
        message = {"type": kind, "data": data}
        hidden = {**data, "data": "not logged: it can hold the private key"} if "data" in data else data
        self.write("sent", {"type": kind, "data": hidden})
        self.ws.send(json.dumps(message))

    def last(self, kind):
        return next((m[2] for m in reversed(self.received[:]) if m[1] == kind), None)

    def wait(self, kind, fits, seconds, text):
        end = time.monotonic() + seconds
        while True:
            for when, k, data in self.received[:]:
                if k == kind and fits(data):
                    return when, data
            check(time.monotonic() < end, f"{text} (waited {seconds} s)")
            time.sleep(0.005)

    def mark(self):
        old = self.received[:]
        newest = {m[1]: m for m in old if m[1] in ("state", "telemetry")}
        self.received[:len(old)] = newest.values()

    def command(self, cmd, error=None, **parameters):
        self.sent += 1
        name = f"t{int(self.start * 1000) % 10**9}-{self.sent}"
        self.send("cmd", {"id": name, "cmd": cmd, **parameters})
        _, ack = self.wait("cmd/ack", lambda a: a["id"] == name, 3, f"no answer to {cmd}")
        got = None if ack["ok"] else ack["error"]
        check(got == error, f"{cmd} answered {got or 'ok'} {ack.get('message', '')}, expected {error or 'ok'}")
        return ack

    def setpoint(self, v, w):
        self.seq += 1
        self.send("drive", {"seq": self.seq, "v": v, "w": w})

    def steer(self, v, w, seconds):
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
        return {key: statistics.mean(r[key] for r in rows) for key in rows[0] if all(r[key] is not None for r in rows)}

    def mode(self):
        return self.last("state")["mode"]

    def wait_mode(self, mode):
        self.wait("state", lambda s: self.last("state")["mode"] == mode, 1, f"the mode is not {mode}")


def near(got, wanted, text):
    check(abs(got - wanted) <= max(0.3 * abs(wanted), 0.05), f"{text} is {got:.2f}, expected about {wanted:.2f}")


def speeds(m):
    return f"left {m['drive.left.speed']:.2f} m/s, right {m['drive.right.speed']:.2f} m/s"


def certificate_end(link):
    return ssl.cert_time_to_seconds(link.ws.socket.getpeercert()["notAfter"])


def answers(link):
    link.wait("state", lambda s: True, 2, "no state")
    _, t = link.wait("telemetry", lambda t: t["metrics"]["battery.v"], 2, "no telemetry")
    link.command("stop")
    if link.mode() == "fault":
        link.command("clear_fault")
    link.wait_mode("idle")
    state = link.last("state")
    check(state["cert_until"] == certificate_end(link), f"cert_until is {state['cert_until']}, the certificate ends at {certificate_end(link)}")
    return f"firmware {state['firmware']}, battery {t['metrics']['battery.v']:.1f} V, {t['metrics']['battery.pct']:.0f} %"


def refused(link):
    link.command("blade", "wrong_mode", on=True, rpm=1000)
    link.command("manual_stop", "wrong_mode")
    link.command("clear_fault", "wrong_mode")
    link.command("dance", "unknown_cmd")
    link.command("blade", "bad_request", on=True)
    link.command("blade", "bad_request", on=True, rpm=3001)
    _, telemetry = link.wait("telemetry", lambda t: True, 2, "no telemetry")
    link.command("stop", "expired" if telemetry["time"] else "no_clock", expires_at=1)
    link.command("cert", "bad_request", part=2, parts=2, data="x")
    link.command("cert", "bad_cert", part=1, parts=1, data="x")
    try:
        link.connect("https://example.com").close()
    except Exception as e:
        check("403" in str(e), f"a page of another address got {e!r}, expected status 403")
    else:
        raise Failed("a page of another address can open the link")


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
    reached = []
    for rpm in (2000, 1000):  # the second one while it runs
        link.command("blade", on=True, rpm=rpm)
        on = link.steer(0, 0, 5)
        reached.append(f"{on['blade.rpm']:.0f}")
        check(on["blade.on"] == 1 and abs(on["blade.rpm"] - rpm) < 0.05 * rpm, f"the blade is at {reached[-1]} rpm, expected {rpm}")
    link.command("blade", on=False)
    off = link.steer(0, 0, 4)
    check(off["blade.on"] == 0 and abs(off["blade.rpm"]) < 100, f"the blade is still at {off['blade.rpm']:.0f} rpm")
    return f"{', then '.join(reached)} rpm"


def full(link):
    before = link.last("state")["speed_limit"]
    link.command("speed_limit", limits={"max": 0, "manual": 0})
    try:
        link.steer(0.1, 0, 0.3)
        link.command("blade", on=True, rpm=3000)
        m = link.steer(5, 0, 6)
    finally:
        link.command("speed_limit", limits={k: before[k] for k in ("max", "manual")})
    check(min(m["drive.left.speed"], m["drive.right.speed"]) > 1 and m["blade.rpm"] > 2000, f"too slow: {speeds(m)}, blade {m['blade.rpm']:.0f} rpm")
    return f"{speeds(m)}, blade {m['blade.rpm']:.0f} rpm, battery {m['battery.v']:.1f} V"


def second_connection(link):
    """Two others come while the mower drives: one that asks for a page, and one that says nothing."""
    out = []

    def ask():
        start = time.monotonic()
        try:
            with link.tls.wrap_socket(socket.create_connection(link.address, 5), server_hostname=link.name) as s:
                out.append(f"encrypted after {(time.monotonic() - start) * 1000:.0f} ms")
                s.sendall(f"GET / HTTP/1.1\r\nHost: {link.name}\r\n\r\n".encode())
                out.append(s.recv(100).split(b"\r\n")[0].decode())
        except OSError as e:
            out.append(repr(e))

    link.steer(0.3, 0, 1)
    link.mark()
    asking = threading.Thread(target=ask)
    asking.start()
    link.steer(0.3, 0, 1.5)
    with socket.create_connection(link.address, 5):
        link.steer(0.3, 0, 1.5)
    asking.join(5)
    check(not any(m[1] == "event" for m in link.received[:]), f"the mower stopped while another connection opened: {link.last('event')}")
    check("404" in out[-1], f"the mower answers {out} to a question for a page, expected 404")
    return out[0]


def new_clients(link):
    """Six clients, one after the other. Each one takes the place of the one before."""
    boot, times = link.last("state")["boot"], []
    for _ in range(6):
        old, start = link.ws, time.monotonic()
        link.open()
        times.append((time.monotonic() - start) * 1000)
        link.wait("state", lambda s: s["mode"] == "idle", 2, "no state on a new connection")
        check(link.last("state")["boot"] == boot, "the mower restarted")
        end = time.monotonic() + 2
        while old.close_code is None and time.monotonic() < end:
            time.sleep(0.01)
        check((old.close_code, old.close_reason) == (4001, "replaced"), f"the older client got {old.close_code} {old.close_reason}")
    return f"open after {statistics.median(times):.0f} ms, longest {max(times):.0f} ms"


def new_certificate(link):
    if not link.new_certificate:
        return "left out, it needs --cert"
    text = pathlib.Path(link.new_certificate).read_text(encoding="ascii")
    boot, parts = link.last("state")["boot"], [text[i:i + PART] for i in range(0, len(text), PART)]
    for number, part in enumerate(parts, 1):
        ack = link.command("cert", part=number, parts=len(parts), data=part)
    until = ack["result"]["cert_until"]
    link.wait("state", lambda s: s["cert_until"] == until, 2, "no state with the new end date")
    link.command("stop")  # the open link still works
    link.open()
    link.wait("state", lambda s: s["boot"] == boot, 2, "the mower restarted")
    check(certificate_end(link) == until, "the next connection does not use the new certificate")
    return f"{len(text)} characters, until {time.strftime('%Y-%m-%d', time.gmtime(until))}"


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
    link.command("blade", on=True, rpm=2000)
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


def usb_place(name):
    """What the command `position` says over USB: (latitude, longitude), or None without a position."""
    import serial
    port = serial.serial_for_url(name, baudrate=115200, timeout=1, do_not_open=True)
    port.dtr = port.rts = False  # both off: opening does not reset the board
    with port:
        port.write(b"\r\n")  # ends a line that noise on the cable began
        time.sleep(0.1)
        port.reset_input_buffer()
        port.write(b"position\r\n")
        text, end = "", time.monotonic() + 3
        while "position: " not in text and time.monotonic() < end:
            text += port.readline().decode("utf-8", "replace")
    check("position: " in text, "no answer to `position` over USB")
    found = re.search(r"latitude (\S+), longitude (\S+),", text)
    return found and (float(found[1]), float(found[2]))


def position(link):
    link.mark()
    m = link.last("telemetry")["metrics"]
    if m["gnss.fix"] is None:
        raise Failed("the GNSS module does not answer")
    text = f"{('none', 'single', 'dgps', 'rtk_float', 'rtk_fixed')[m['gnss.fix']]}, {m['gnss.sats']} satellites"
    if m["gnss.accuracy"] is not None:
        text += f", accuracy {m['gnss.accuracy']:.3f} m"
    if not link.usb:
        return text + ". Not compared with USB, it needs --usb"
    usb = usb_place(link.usb)
    m = link.last("telemetry")["metrics"]
    check((usb is None) == (m["position.lat"] is None), "only one of USB and the link has a position")
    if usb is None:
        return text + ". USB has no position either"
    north, east = m["position.lat"] - usb[0], (m["position.lon"] - usb[1]) * math.cos(math.radians(usb[0]))
    apart = math.hypot(north, east) * 111320  # two readings. Without corrections, they moved 0.7 m within 1.5 s
    check(apart < 5, f"USB and the link are {apart:.1f} m apart")
    return text + f". USB and the link are {apart:.2f} m apart"


STEPS = (("the mower answers", answers), ("wrong commands are refused", refused), ("manual mode", manual),
         ("forward", lambda l: drive(l, 0.3)), ("backward", lambda l: drive(l, -0.3)), ("turn left on the spot", turn),
         ("another connection opens meanwhile", second_connection),
         ("blade at two speeds", blade), ("wheels and blade at full power", full), ("stop", stop),
         ("six new clients", new_clients), ("a new certificate", new_certificate),
         ("the setpoints stop", silence), ("close the link and open it again", again),
         ("the position", position))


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
    parser.add_argument("--name", default="mower-01.direct.rmx.lt")
    parser.add_argument("--address", default="192.168.4.1")
    parser.add_argument("--ca")
    parser.add_argument("--cert")
    parser.add_argument("--usb")
    parser.add_argument("--yes", action="store_true")
    options = parser.parse_args()
    if not options.yes:
        input("The wheels and the blade run at full power. Lift the mower, keep away from the blade, and press Enter. ")
    path = pathlib.Path("logs") / f"{time.strftime('%Y%m%d-%H%M%S')}-link.jsonl"
    path.parent.mkdir(exist_ok=True)
    good = False
    with path.open("w", encoding="utf-8") as log:
        try:
            link = Link(options, log)
        except (OSError, TimeoutError) as e:
            print(ADVICE.format(address=options.address, error=e))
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
