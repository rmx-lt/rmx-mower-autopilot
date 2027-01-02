"""Drives the mower over one connection and tells what works.

usage: python tools/link_test.py          the laptop is in the Wi-Fi network of the mower, and the mower is lifted
       --usb COM5                         also runs the set of tests that is the same for every connection. It reads the motor
                                          outputs over USB. Also compares the position with the one over USB
       --power-off                        the motors have no power: only the common set, and a stall as the fault. Needs --usb
       --through server                   the common set over another connection. Needs --usb
       --other server                     the connection that takes part as the other side. Without it, those tests are left out
       --name mower-02.direct.rmx.lt      the name in the certificate of the mower
       --ca ca.pem                        for a test certificate. Without it, only a certificate of a public CA is accepted
       --cert new.pem                     also replaces the certificate of the mower: one file with the key, then the certificates
       --address 127.0.0.1:8000           another address
       --server https://app.rmx.lt        the server. It asks for your user name and password, or reads them from RMX_USER and RMX_PASSWORD
       --yes                              no question before the start

Needs websockets, and pyserial for --usb. The Python of ESP-IDF has both. Ctrl+C stops the mower.
Every message goes to logs/<time>-link.jsonl, which git ignores: one JSON object per line, t is the time in seconds.
The place of the mower is never shown and never in the log.
"""
import argparse
import concurrent.futures
import getpass
import itertools
import json
import math
import os
import pathlib
import re
import socket
import ssl
import statistics
import sys
import threading
import time
import urllib.error
import urllib.request

# The name of the side in the state. `second` goes to the broker without the server, and only the simulated mower has it.
CONNECTIONS = {"wifi": "link", "second": "server", "server": "server"}
CONDITION = {"status": "uptime reset clock temperature load gateway log_level crash_report parts", "tasks": "count tasks",
             "memory": "internal psram nvs", "network": "lte server ntrip wifi", "geometry": "outline wheels antenna blades cut_width"}
TIMEOUT = 0.4  # seconds from the last setpoint until the mower stops by itself
TRACK = 0.375  # metres between the wheels, wiki Mower-Hardware
OFF = (0, 0, 0)  # the directions of the left wheel, the right wheel and the blade
PART = 2048  # characters of a certificate in one message
ADVICE = """The mower does not answer at {address}: {error}
1. Is the mower on? Over USB, its log must say `network mower is open`.
2. Is this laptop in the Wi-Fi network `mower`? Windows can change back to another network that has internet.
3. Does the error say `certificate`? The mower needs one for this name, and --ca is needed if it is not from a public CA.
4. Does `ping 192.168.4.1` get an answer? If yes, restart the mower and run this again."""


class Failed(Exception):
    pass


def forward(directions):
    """Which wheels turn forward."""
    return directions[0] > 0, directions[1] > 0


def check(condition, text):
    if not condition:
        raise Failed(text)


def without_place(message):
    """The place of the mower is the home of a person, and logs are copied."""
    metrics = message["data"].get("metrics")
    if not metrics:
        return message
    if isinstance(metrics, list):  # a stream: names here, values in the samples
        return {**message, "data": {**message["data"], "samples": "not logged"}} if any(m.startswith("position.") for m in metrics) else message
    kept = {key: value for key, value in metrics.items() if key not in ("position.lat", "position.lon", "position.alt")}
    return {**message, "data": {**message["data"], "metrics": kept}}


class Usb:
    """The console of the mower. What it says is not logged, because it can hold the place."""

    def __init__(self, name):
        import serial
        self.port = serial.serial_for_url(name, baudrate=115200, timeout=0.05, do_not_open=True)
        self.port.dtr = self.port.rts = False  # both off: opening does not reset the board
        self.port.open()
        self.lines = []  # (time, text)
        threading.Thread(target=self.listen, daemon=True).start()
        self.type("")  # ends a line that noise on the cable began

    def listen(self):
        rest = b""
        try:
            while True:
                rest += self.port.read(self.port.in_waiting or 1)
                *lines, rest = rest.split(b"\n")
                self.lines += [(time.monotonic(), line.decode("utf-8", "replace").strip()) for line in lines]
        except Exception:
            pass  # the port is closed. A test that waits for a line says so

    def type(self, line):
        self.port.write(line.encode() + b"\r\n")

    def ask(self, line, pattern):
        """The first answer that fits, as a match."""
        asked = len(self.lines)
        self.type(line)
        end = time.monotonic() + 10  # a slow test runner starts six mowers at once
        while time.monotonic() < end:
            for _, text in self.lines[asked:]:
                if found := re.search(pattern, text):
                    return found
            time.sleep(0.005)
        raise Failed(f"no answer to `{line}` over USB")

    def outputs(self):
        """(time, directions) of each change."""
        found = ((when, re.search(r"outputs: left (\S+), right (\S+), blade (\S+)$", text)) for when, text in self.lines[:])
        return [(when, tuple((float(v) > 0) - (float(v) < 0) for v in m.groups())) for when, m in found if m]

    def wait_outputs(self, wanted, seconds, text):
        """The time of the change to these directions."""
        end = time.monotonic() + seconds
        while True:
            when, now = self.outputs()[-1]
            if now == wanted:
                return when
            check(time.monotonic() < end, f"{text}: left, right, blade are {now}, expected {wanted} (waited {seconds} s)")
            time.sleep(0.005)


class Link:
    path = "/link"
    raw = True  # the mower gets each message as it is here
    late = 0  # seconds that a setpoint can need more than over a cable
    lock = threading.Lock()  # of the log, for all connections
    start = time.monotonic()
    sent = 0  # commands of all connections: the mower runs an id only once

    def __init__(self, options, log, through="wifi"):
        self.through, self.side = through, CONNECTIONS[through]
        self.usb = None
        self.name, self.new_certificate, self.log = options.name, options.cert, log
        host, _, port = options.address.partition(":")
        self.address = (host, int(port or 443))
        self.tls = ssl.create_default_context(cafile=options.ca)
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
        return connect(f"wss://{self.name}{self.path}", sock=socket.create_connection(self.address, 5), ssl=self.tls, origin=origin,
                       open_timeout=5, close_timeout=1, ping_interval=None, proxy=None)

    def write(self, kind, data):
        with self.lock:
            if not self.log.closed:
                self.log.write(json.dumps({"t": round(time.monotonic() - self.start, 3), "through": self.through, kind: data}) + "\n")

    def listen(self, ws):
        try:
            for text in ws:
                message = self.read(json.loads(text))
                if not message:
                    continue
                self.write("received", without_place(message))
                if ws is self.ws:
                    self.received.append((time.monotonic(), message["type"], message["data"]))
        except Exception as e:
            if ws is self.ws:
                self.lost = e
        self.write("link", "closed")

    def read(self, message):
        return message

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
        Link.sent += 1
        name = f"t{int(self.start * 1000) % 10**9}-{Link.sent}"
        self.send("cmd", {"id": name, "cmd": cmd, **parameters})
        _, ack = self.wait("cmd/ack", lambda a: a["id"] == name, 3, f"no answer to {cmd}")
        got = None if ack["ok"] else ack["error"]
        check(got == error, f"{cmd} answered {got or 'ok'} {ack.get('message', '')}, expected {error or 'ok'}")
        return ack

    def setpoint(self, v, w):
        self.seq += 1
        self.send("drive", {"seq": self.seq, "v": v, "w": w})

    def meanwhile(self, v, w, cmd, error=None, by=None, **parameters):
        """A command, perhaps by another side, during a drive. The answer can need longer than the mower drives without a setpoint."""
        with concurrent.futures.ThreadPoolExecutor(1) as pool:
            answer = pool.submit((by or self).command, cmd, error, **parameters)
            while not answer.done():
                self.setpoint(v, w)
                concurrent.futures.wait([answer], 0.1)
        return answer.result()

    def steer(self, v, w, seconds):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            asked = time.monotonic()
            self.setpoint(v, w)
            pong, following = self.ws.ping(), asked + 0.1
            while not pong.wait(max(0, following - time.monotonic())):  # the setpoints do not wait for it
                check(time.monotonic() < asked + 1, "the link is silent for 1 s")
                following += 0.1
                self.setpoint(v, w)
            self.delays.append((time.monotonic() - asked) * 1000)
            self.write("delay_ms", round(self.delays[-1], 1))
            check(self.mode() == "manual", f"the mower left the mode manual: {self.last('state')}")
            time.sleep(max(0, following - time.monotonic()))
        rows = [m[2]["metrics"] for m in self.received[:] if m[1] == "telemetry" and m[0] > end - 1]
        check(rows, "no telemetry for 1 s")
        return {key: statistics.mean(r[key] for r in rows) for key in rows[0] if all(r[key] is not None for r in rows)}

    def mode(self):
        return self.last("state")["mode"]

    def wait_mode(self, mode):
        self.wait("state", lambda s: self.last("state")["mode"] == mode, 1, f"the mode is not {mode}")


class Second(Link):
    path = "/second"


class Server(Link):
    """The mower through the server, with the messages of the app: wiki Server-App, Live driving."""
    raw = False  # the server gives the ids, the counter and the times, and refuses some commands itself
    late = 1  # the mower drops an older one: wiki Mower-Protocol, 9

    def __init__(self, options, log, through):
        self.url, self.device, self.cookie, self.requests = options.server.rstrip("/"), options.name.split(".")[0], None, itertools.count(1)
        super().__init__(options, log, through)

    def connect(self):
        from websockets.sync.client import connect
        if not self.cookie:
            user = os.environ.get("RMX_USER") or input("User name on the server: ")
            password = os.environ.get("RMX_PASSWORD") or getpass.getpass("Password: ")
            login = urllib.request.Request(self.url + "/api/auth/login", json.dumps({"username": user, "password": password}).encode(),
                                           {"Content-Type": "application/json", "Origin": self.url})
            with urllib.request.urlopen(login, timeout=10) as answer:
                self.cookie = answer.headers["Set-Cookie"].split(";")[0]
        return connect("ws" + self.url.removeprefix("http") + "/ws", origin=self.url, additional_headers={"Cookie": self.cookie},
                       open_timeout=5, close_timeout=1, proxy=None)

    def open(self):
        super().open()
        self.ask({"op": "device", "name": self.device})

    def ask(self, request):
        number = str(next(self.requests))  # a drive asks from two threads
        self.write("sent", request)
        self.ws.send(json.dumps({"request_id": number, "request": request}))
        return number

    def read(self, message):
        """Only what is about this mower and not about its place or a person."""
        kind = message["type"]
        if kind == "mower_state" and message["device"] == self.device:
            return {"type": "state", "data": message["state"]}
        if kind == "command" and message["command"]["device"] == self.device:
            c = message["command"]
            if c["state"] in ("done", "failed", "unknown"):
                return {"type": "cmd/ack", "data": {"id": c["id"], "ok": c["state"] == "done", **{k: c[k] for k in ("error", "message", "result")}}}
        if kind == "response":
            number, result = message["response"]["request_id"], message["response"]["result"]
            if result["status"] == "error":
                return {"type": "refused", "data": {"request": number, **result["error"]}}
            if result["data"]["kind"] == "command":
                return {"type": "taken", "data": {"request": number, "id": result["data"]["command"]["id"]}}
            if result["data"]["kind"] == "device" and result["data"]["state"]:
                return {"type": "state", "data": result["data"]["state"]}
        return None

    def command(self, cmd, error=None, **parameters):
        number, end = self.ask({"op": "command", "device": self.device, "cmd": cmd, "params": parameters}), time.monotonic() + 3
        while time.monotonic() < end:
            if refused := next((m[2] for m in self.received[:] if m[1] == "refused" and m[2]["request"] == number), None):
                check(error in ("bad_request", "unknown_cmd"), f"the server refused {cmd}: {refused['message']}, expected {error or 'ok'}")
                return refused
            if taken := next((m[2] for m in self.received[:] if m[1] == "taken" and m[2]["request"] == number), None):
                _, ack = self.wait("cmd/ack", lambda a: a["id"] == taken["id"], 5, f"no answer to {cmd}")
                got = None if ack["ok"] else ack["error"]
                check(got == error, f"{cmd} answered {got or 'ok'} {ack['message'] or ''}, expected {error or 'ok'}")
                return ack
            time.sleep(0.005)
        raise Failed(f"the server did not take {cmd}")

    def setpoint(self, v, w):
        self.ask({"op": "drive", "device": self.device, "v": v, "w": w, "at": time.monotonic() * 1000})


def near(got, wanted, text):
    check(abs(got - wanted) <= max(0.3 * abs(wanted), 0.05), f"{text} is {got:.2f}, expected about {wanted:.2f}")


def speeds(m):
    return f"left {m['drive.left.speed']:.2f} m/s, right {m['drive.right.speed']:.2f} m/s"


def certificate_end(link):
    return ssl.cert_time_to_seconds(link.ws.socket.getpeercert()["notAfter"])


def answers(link):
    link.wait("state", lambda s: True, 5, "no state")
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
        link.meanwhile(0, 0, "blade", on=True, rpm=rpm)
        on = link.steer(0, 0, 5)
        reached.append(f"{on['blade.rpm']:.0f}")
        check(on["blade.on"] == 1 and abs(on["blade.rpm"] - rpm) < 0.05 * rpm, f"the blade is at {reached[-1]} rpm, expected {rpm}")
    link.meanwhile(0, 0, "blade", on=False)
    off = link.steer(0, 0, 4)
    check(off["blade.on"] == 0 and abs(off["blade.rpm"]) < 100, f"the blade is still at {off['blade.rpm']:.0f} rpm")
    return f"{', then '.join(reached)} rpm"


def full(link):
    before = link.last("state")["speed_limit"]
    link.command("speed_limit", limits={"max": 0, "manual": 0})
    try:
        link.steer(0.1, 0, 0.3)
        link.meanwhile(0.1, 0, "blade", on=True, rpm=3000)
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
        return "LEFT OUT: it needs --cert"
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
    link.meanwhile(0.3, 0, "blade", on=True, rpm=2000)
    link.steer(0.3, 0, 2)
    link.mark()
    last = time.monotonic()
    link.setpoint(0.3, 0)
    when, _ = link.wait("event", lambda e: e["event"] == "drive_timeout", 2, "no drive_timeout: the mower did not stop by itself")
    check(TIMEOUT - 0.1 < when - last < TIMEOUT + 0.3, f"the mower stopped {when - last:.2f} s after the last setpoint, expected {TIMEOUT} s")
    rest(link, "the wheels or the blade still run after the timeout")
    check(link.mode() == "manual", "the mode changed")
    return f"motors off {when - last:.2f} s after the last setpoint"


def again(link):
    link.steer(0.3, 0, 1)
    link.ws.close()
    link.open()
    link.wait("state", lambda s: s["mode"] == "idle", 2, "the mower is not idle after the link closed")
    rest(link, "the wheels or the blade still run after the link closed")


def usb_place(usb):
    """What the command `position` says over USB: (latitude, longitude), or None without a position."""
    asked = len(usb.lines)
    usb.ask("position", "position: ")
    found = re.search(r"latitude (\S+), longitude (\S+),", "\n".join(text for _, text in usb.lines[asked:]))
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


class Bench:
    """What the common set needs: the connection under test, perhaps another one, and the motor outputs over USB."""

    def __init__(self, this, other, usb, power_off):
        self.this, self.other, self.usb, self.power_off = this, other, usb, power_off

    def drive(self, seconds, *setpoints):
        """Each one is (connection, v, w). Returns the time of the last one."""
        end = time.monotonic() + seconds
        while True:
            asked = time.monotonic()
            for link, v, w in setpoints:
                link.setpoint(v, w)
            if asked + 0.1 >= end:
                return asked
            time.sleep(max(0, asked + 0.1 - time.monotonic()))

    def time_to_stop(self, link):
        """The milliseconds that the last setpoint needs to the mower, and from there to the stop. The mower drives forward already.
        The last setpoint stops the left wheel, so the outputs show when it comes."""
        time.sleep(0.1)
        sent = time.monotonic()
        link.setpoint(0.05, 0.05 / (TRACK / 2))
        limit = TIMEOUT + max(0.3, link.late)
        came = off = None
        while not off:
            check(time.monotonic() < sent + limit + 0.5, "the motors do not stop without setpoints")
            time.sleep(0.005)
            after = [(t, now) for t, now in self.usb.outputs() if t > sent]
            came = next((t for t, now in after if forward(now) == (False, True)), None)
            off = came and next((t for t, now in after if t > came and now == OFF), None)
        check(off - sent <= limit, f"the motors stopped {off - sent:.2f} s after the last setpoint was sent, allowed are {limit} s")
        check(off - came <= TIMEOUT + 0.05, f"the mower stopped {off - came:.3f} s after the last setpoint came, expected {TIMEOUT} s")
        return (came - sent) * 1000, (off - came) * 1000

    def reach(self, wanted, text, *setpoints):
        """Drives until the outputs have these directions. It does not wait without setpoints: then the mower stops."""
        end = time.monotonic() + 0.4 + max(link.late for link, _, _ in setpoints)
        while (now := self.usb.outputs()[-1][1]) != wanted:
            check(time.monotonic() < end, f"{text}: left, right, blade are {now}, expected {wanted}")
            for link, v, w in setpoints:
                link.setpoint(v, w)
            time.sleep(0.1)

    def start(self, link, blade=False):
        """Slow and short, so that motors without power do not count as blocked."""
        link.command("manual_start")
        self.drive(0.3, (link, 0.05, 0))
        self.reach((1, 1, 0), "the mower does not drive", (link, 0.05, 0))
        if blade:
            self.blade_on(link)
            self.drive(0.3, (link, 0.05, 0))

    def blade_on(self, link):
        """A setpoint that comes too late switches the blade off again. Where that can happen, there are three tries."""
        for left in (2, 1, 0) if link.late else (0,):
            try:
                link.meanwhile(0.05, 0, "blade", on=True, rpm=60)
                return self.reach((1, 1, 1), "the blade is on", (link, 0.05, 0))
            except Failed:
                if not left:
                    raise

    def ignored(self, link, text):
        self.drive(0.4, (link, 0.05, 0))
        check(self.usb.outputs()[-1][1] == OFF, text)

    def stopped(self, link, asked, text):
        when = self.usb.wait_outputs(OFF, 1, text)
        link.wait_mode("idle")
        return when - asked


def set_idle(b):
    link = b.this
    link.wait("state", lambda s: True, 5, "no state")
    link.command("stop")
    if link.mode() == "fault":
        link.command("clear_fault")
    link.wait_mode("idle")
    link.command("stop")
    for cmd, error, parameters in (
            ("manual_stop", "wrong_mode", {}), ("clear_fault", "wrong_mode", {}), ("blade", "wrong_mode", {"on": False}),
            ("blade", "wrong_mode", {"on": True, "rpm": 60}), ("blade", "bad_request", {}), ("blade", "bad_request", {"on": True}),
            ("blade", "bad_request", {"on": True, "rpm": 3001}), ("speed_limit", "bad_request", {}),
            ("speed_limit", "bad_request", {"limits": {"manual": -1}}), ("speed_limit", "bad_request", {"limits": {"other": 1}}),
            ("dance", "unknown_cmd", {})):
        link.command(cmd, error, **parameters)
    for cmd, fields in CONDITION.items():
        result = link.command(cmd)["result"]
        check(list(result) == fields.split(), f"the answer to {cmd} has the fields {' '.join(result)}")
    check(len(link.command("tasks")["result"]["tasks"]) >= 10, "the answer to tasks has only a few tasks")
    before = link.last("state")["speed_limit"]["manual"]
    for value in (0.4, before):
        link.command("speed_limit", limits={"manual": value})
        link.wait("state", lambda s: link.last("state")["speed_limit"]["manual"] == value, 1, "the state does not have the new limit")
    if link.raw:
        try:
            link.command("manual_start", "expired", expires_at=1)
        except Failed:
            link.command("manual_start", "no_clock", expires_at=1)
    b.ignored(link, "the mower drives in the mode idle")


def set_manual(b):
    link = b.this
    link.command("manual_start")
    link.wait_mode("manual")
    check(link.last("state")["control"] == link.side, f"the state says that {link.last('state')['control']} controls the mower")
    for cmd in ("manual_start", "restart", "clear_fault"):
        link.command(cmd, "wrong_mode")
    link.command("blade", "bad_request", on=True)
    link.command("blade", "failed", on=True, rpm=60)  # no setpoints
    for v, w, wanted in ((0.05, 0, (1, 1, 0)), (-0.05, 0, (-1, -1, 0)), (0, 0.3, (-1, 1, 0)), (0, -0.3, (1, -1, 0))):
        b.drive(0.6, (link, v, w))
        b.reach(wanted, f"v {v}, w {w}", (link, v, w))
        b.drive(0.2, (link, 0, 0))
    b.drive(0.3, (link, 0.05, 0))
    b.reach((1, 1, 0), "forward again", (link, 0.05, 0))
    b.blade_on(link)
    b.drive(0.4, (link, 0.05, 0))
    link.meanwhile(0.05, 0, "blade", on=False)
    b.drive(0.3, (link, 0.05, 0))
    b.reach((1, 1, 0), "the blade is off", (link, 0.05, 0))
    link.command("manual_stop")
    b.stopped(link, 0, "after manual_stop")


def set_stop(b):
    b.start(b.this, blade=True)
    asked = time.monotonic()
    b.this.command("stop")
    took = b.stopped(b.this, asked, "after stop")
    b.ignored(b.this, "the setpoints after stop drive the mower")
    b.start(b.this, blade=True)
    b.usb.type("stop")
    b.stopped(b.this, 0, "after stop over USB")
    return f"motors off after {took * 1000:.0f} ms"


def set_silence(b):
    took, parts = [], []
    for number in range(5):
        b.start(b.this, blade=number == 0)
        b.this.mark()
        last = b.drive(0.2, (b.this, 0.05, 0))
        if b.this.late:
            parts.append(b.time_to_stop(b.this))
            took.append(sum(parts[-1]) / 1000)
            b.this.command("stop")
            b.this.wait_mode("idle")
            continue
        for _ in range(2 if b.this.raw else 0):  # an old setpoint does not count
            time.sleep(0.1)
            b.this.seq -= 1
            b.this.setpoint(0.05, 0)
        took.append(b.usb.wait_outputs(OFF, 2, "without setpoints") - last)
        check(TIMEOUT - 0.05 < took[-1] < TIMEOUT + 0.3, f"the motors stopped {took[-1]:.2f} s after the last setpoint, expected {TIMEOUT} s")
        if b.this.side == "link":  # shortcut: the server gets no events until rmx-mower-autopilot issue 92
            b.this.wait("event", lambda e: e["event"] == "drive_timeout", 1, "no event drive_timeout")
        check(b.this.mode() == "manual", "the mode changed")
        b.this.command("stop")
        b.this.wait_mode("idle")
    return f"motors off {statistics.median(took) * 1000:.0f} ms after the last setpoint, longest {max(took) * 1000:.0f} ms, {len(took)} times" + (
        f". Way of the setpoint and time of the mower in ms: {', '.join(f'{way:.0f}+{mower:.0f}' for way, mower in parts)}" if parts else "")


def set_control(b):
    for one, two in ((b.this, b.other), (b.other, b.this)):
        b.start(one)
        since = time.monotonic()
        for cmd, error, parameters in (("manual_start", "not_in_control", {}), ("manual_stop", "not_in_control", {}),
                                       ("blade", "not_in_control", {"on": True, "rpm": 60}), ("restart", "not_in_control", {}),
                                       ("clear_fault", "wrong_mode", {}), ("tasks", None, {}), ("network", None, {})):
            one.meanwhile(0.05, 0, cmd, error, two, **parameters)
        b.drive(0.5, (one, 0.05, 0), (two, -0.05, 0))
        check(not any(when > since and -1 in now for when, now in b.usb.outputs()), f"the setpoints of {two.through} drive the mower")
        b.reach((1, 1, 0), "with setpoints of both sides", (one, 0.05, 0))
        two.command("stop")
        b.stopped(one, 0, f"after stop from {two.through}")
        b.ignored(one, "the setpoints after stop drive the mower")


def set_same_moment(b):
    won = {b.this: 0, b.other: 0}
    head = 0  # seconds that the other side starts earlier. The winner starts later the next time, so the commands arrive close together
    for _ in range(12):
        both, results = threading.Barrier(2), {}

        def ask(link):
            both.wait()
            time.sleep(max(0, head if link is b.this else -head))
            try:
                link.command("manual_start")
                results[link] = True
            except Failed as e:
                results[link] = str(e)
        threads = [threading.Thread(target=ask, args=(link,)) for link in won]
        for t in threads:
            t.start()
        for t in threads:
            t.join()
        winners = [link for link in won if results[link] is True]
        check(len(winners) == 1, f"{len(winners)} sides are in control: {list(results.values())}")
        winner, = winners
        loser = b.other if winner is b.this else b.this
        check("not_in_control" in results[loser], results[loser])
        won[winner] += 1
        head += 0.02 if winner is b.this else -0.02
        winner.wait_mode("manual")
        check(winner.last("state")["control"] == winner.side, "the state names the wrong side")
        since = time.monotonic()
        b.drive(0.3, (loser, -0.05, 0), (winner, 0.05, 0))
        b.reach((1, 1, 0), "after both sides started", (winner, 0.05, 0))
        check(not any(when > since and -1 in now for when, now in b.usb.outputs()), f"{loser.through} drives without control")
        loser.command("stop")
        b.stopped(winner, 0, "after stop")
    return ", ".join(f"{link.through} was first {count} times" for link, count in won.items())


def set_drop(b):
    b.start(b.this, blade=True)
    asked = time.monotonic()
    b.this.ws.close()
    took = b.usb.wait_outputs(OFF, TIMEOUT + max(0.5, b.this.late), "after the connection closed") - asked
    b.this.open()
    mode = "idle" if b.this.side == "link" else "manual"
    b.this.wait("state", lambda s: s["mode"] == mode, 5, f"the mower is not {mode} after the connection closed")
    if b.this.through != "second":  # nothing decides there who drives
        b.ignored(b.this, "the setpoints of the new connection drive the mower")
    b.this.command("stop")
    b.this.wait_mode("idle")
    return f"motors off after {took * 1000:.0f} ms"


def set_other_drops(b):
    b.start(b.this)
    b.drive(0.2, (b.this, 0.05, 0))
    since = time.monotonic()
    b.other.ws.close()
    b.drive(0.5, (b.this, 0.05, 0))
    b.other.open()
    b.drive(0.3, (b.this, 0.05, 0))
    check(not any(when > since and now == OFF for when, now in b.usb.outputs()), f"the mower stopped when {b.other.through} closed")
    check(b.this.mode() == "manual", "the mode changed")
    b.this.command("stop")
    b.stopped(b.this, 0, "after stop")


def set_fault(b):
    link = b.this
    link.command("manual_start")
    end = time.monotonic() + 8
    while link.mode() != "fault":
        check(time.monotonic() < end, "no fault, although the motors have no power")
        b.drive(0.1, (link, 0.3, 0))
        time.sleep(0.1)
    b.usb.wait_outputs(OFF, 0.5, "in the mode fault")
    code = link.last("state")["fault"]["code"]
    for cmd in ("manual_start", "manual_stop"):
        link.command(cmd, "wrong_mode")
    link.command("stop")
    check(link.mode() == "fault", "stop ended the fault")
    b.ignored(link, "the mower drives in the mode fault")
    link.command("clear_fault")
    link.wait_mode("idle")
    return code


def needs_other(step):
    return lambda b: step(b) if b.other else "LEFT OUT: it needs --other"


COMMON = (("each command, right and wrong, in idle", set_idle), ("each command and direction in manual", set_manual),
          ("stop, also over USB", set_stop), ("the setpoints stop", set_silence),
          ("one side in control", needs_other(set_control)), ("both sides start at the same moment", needs_other(set_same_moment)),
          ("the connection drops", set_drop), ("the other connection drops", needs_other(set_other_drops)),
          ("a fault", lambda b: set_fault(b) if b.power_off else "LEFT OUT: it needs --power-off"))
WIFI = (("the mower answers", answers), ("wrong commands are refused", refused), ("manual mode", manual),
        ("forward", lambda l: drive(l, 0.3)), ("backward", lambda l: drive(l, -0.3)), ("turn left on the spot", turn),
        ("another connection opens meanwhile", second_connection),
        ("blade at two speeds", blade), ("wheels and blade at full power", full), ("stop", stop),
        ("six new clients", new_clients), ("a new certificate", new_certificate),
        ("the setpoints stop with the blade", silence), ("close the link and open it again", again),
        ("the position", position))


def run(link, steps):
    for number, (name, step, subject) in enumerate(steps, 1):
        link.write("step", name)
        link.mark()
        try:
            text = step(subject)
            result = text if text and text.startswith("LEFT OUT") else "PASS" + (f": {text}" if text else "")
        except Exception as e:
            if not isinstance(e, Failed):
                e = f"{link.lost or e!r}"
            result = f"FAIL: {e}"
        link.write("result", result)
        print(f"{number:2} {name}: {result}", flush=True)
        if result.startswith("FAIL"):
            return False  # the next steps need this one
    return True


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--name", default="mower-01.direct.rmx.lt")
    parser.add_argument("--address", default="192.168.4.1")
    parser.add_argument("--ca")
    parser.add_argument("--cert")
    parser.add_argument("--usb")
    parser.add_argument("--through", choices=CONNECTIONS, default="wifi")
    parser.add_argument("--other", choices=CONNECTIONS)
    parser.add_argument("--server", default="https://app.rmx.lt")
    parser.add_argument("--power-off", action="store_true")
    parser.add_argument("--yes", action="store_true")
    options = parser.parse_args()
    if not options.usb and (options.through != "wifi" or options.other or options.power_off):
        parser.error("--through, --other and --power-off need --usb")
    if options.other == options.through:
        parser.error("--other must be another connection than --through")
    if not options.yes and options.power_off:
        input("Take the power from the motors: the test makes a stall. Then press Enter. ")
    elif not options.yes:
        input("The wheels and the blade run at full power. Lift the mower, keep away from the blade, and press Enter. ")
    path = pathlib.Path("logs") / f"{time.strftime('%Y%m%d-%H%M%S')}-link.jsonl"
    path.parent.mkdir(exist_ok=True)
    good = False
    with path.open("w", encoding="utf-8") as log:
        try:
            kinds = {"wifi": Link, "second": Second, "server": Server}
            link, other = (kinds[name](options, log, name) if name else None for name in (options.through, options.other))
        except (OSError, TimeoutError) as e:
            print(f"The server does not let the test in: {e}" if isinstance(e, urllib.error.HTTPError) else
                  ADVICE.format(address=options.address, error=e))
            return 1
        steps = []
        try:
            if options.usb:
                link.usb = Usb(options.usb)
                link.usb.ask("outputs on", "outputs: ")
                bench = Bench(link, other, link.usb, options.power_off)
                steps += [(name, step, bench) for name, step in COMMON]
            if options.through == "wifi" and not options.power_off:
                steps += [(name, step, link) for name, step in WIFI]
            good = run(link, steps)
        except KeyboardInterrupt:
            print("\nstopped by Ctrl+C")
        finally:
            try:
                link.command("stop")
            except Exception as e:
                good = False
                print(f"`stop` got no answer ({e}). Without the link, the mower stops by itself after {TIMEOUT} s")
            if link.usb:
                link.usb.type("outputs off")
            if link.delays:
                ordered = sorted(link.delays)
                print(f"delay of the link: middle {statistics.median(ordered):.0f} ms, 99 % below "
                      f"{ordered[int(len(ordered) * 0.99)]:.0f} ms, longest {ordered[-1]:.0f} ms, {len(ordered)} measurements")
            link.ws.close()
    print(f"RESULT: {'PASS' if good else 'FAIL'}. Log: {path}")
    return 0 if good else 1


if __name__ == "__main__":
    sys.exit(main())
