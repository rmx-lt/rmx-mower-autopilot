"""Runs tools/board_drive.py against the firmware on the simulated mower, and tests what tools/board_test.py keeps out of its results.
usage: python test_board_scripts.py <sim_mower> <certificates>"""
import argparse
import datetime
import json
import logging
import pathlib
import random
import re
import subprocess
import sys
import tempfile
import time
from unittest import mock

from test_link_script import CERTIFICATES, simulated

TOOLS = pathlib.Path(__file__).parent.parent / "tools"
sys.path.insert(0, str(TOOLS))
import board_drive  # noqa: E402
import board_test  # noqa: E402
from link_test import OFF, Usb, without_place  # noqa: E402


def start(address, usb, folder, *options):
    return subprocess.Popen([sys.executable, str(TOOLS / "board_drive.py"), "--usb", usb, "--address", address, "--ca",
                             str(CERTIFICATES / "ca.pem"), "--stay", "--results", folder, *options],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)


def result(folder, name):
    path, = pathlib.Path(folder).glob(f"*-{name}.json")
    return json.loads(path.read_text(encoding="utf-8"))


def changes(usb):
    port = Usb(usb)
    port.ask("outputs on", "outputs: ")
    time.sleep(1)
    port.port.close()
    return [now for _, now in port.outputs()]


def test_drive(address, usb, folder):
    refused = start(address, usb, folder, "wifi_drive")
    assert refused.wait(20) == 2 and "--motors-may-run" in refused.stdout.read()
    p = start(address, usb, folder, "wifi_drive", "--motors-may-run", "--seconds", "5")
    text = p.communicate(timeout=60)[0]
    assert p.returncode == 0 and "all motors are off" in text and text.count("battery ") == 2 and "RESULT: PASS" in text, text
    assert result(folder, "wifi_drive")["values"]["stops_in_between"] == 0
    assert "12.345" not in text and not list(pathlib.Path(folder).glob("*-guard.json"))


def test_commands(address, usb, folder):
    p = start(address, usb, folder, "wifi_commands")  # without --motors-may-run
    text = p.communicate(timeout=60)[0]
    assert p.returncode == 0 and "RESULT: PASS" in text, text
    got = result(folder, "wifi_commands")
    assert got["values"]["samples"] >= 250 and "12.345" not in text + json.dumps(got), got


def test_guard(address, usb, folder):
    """The runner is killed, and its test drives on. The guard ends it."""
    p = start(address, usb, folder, "wifi_drive", "--motors-may-run", "--seconds", "60")
    time.sleep(8)
    p.kill()
    end = time.monotonic() + 30
    while not list(pathlib.Path(folder).glob("*-guard.json")):
        assert time.monotonic() < end, "the guard did nothing"
        time.sleep(0.2)
    time.sleep(0.5)
    got = result(folder, "guard")
    assert got["error"] == "the runner is gone" and got["values"]["motors_off"], got
    assert changes(usb) == [OFF], "the test still drives"


def test_through_server(address, usb, folder):
    """These tests drive through the server and never open the Wi-Fi. A stand-in for the server reads the stream."""
    class App:
        def __init__(self, *_):
            pass

        def stream(self, metrics, rate, seconds, meanwhile):
            end = time.monotonic() + seconds
            while time.monotonic() < end:
                meanwhile()
                time.sleep(0.01)
            return {"gaps": 0}

        def send(self, cmd):
            return {"internal": dict.fromkeys(("free", "min_free", "largest"), 0), "tasks": []}

    o = argparse.Namespace(name="mower-01", address=address, ca=str(CERTIFICATES / "ca.pem"), server="", seconds=2)
    wifi, port, values = board_drive.wifi, Usb(usb), {}
    with mock.patch.multiple(board_drive, server=wifi, wifi=None), mock.patch.object(board_test, "App", App):
        board_drive.first_drive(o, port, values)
        assert 0 < values["motors_off_after_stop_ms"] < 500, values
        board_drive.server_stream(o, port, values)
    port.wait_outputs(OFF, 1, "after the stop")
    outputs = [now for _, now in port.outputs()]
    assert values["stops_in_between"] == 0 and (1, 1, 0) in outputs, (values, outputs)
    port.port.close()


def test_slow_answers(address, usb, folder):
    """Over LTE an answer can need longer than the mower drives without a setpoint. The drive goes on."""
    link, port = board_drive.wifi(argparse.Namespace(name="mower-01", address=address, ca=str(CERTIFICATES / "ca.pem"))), Usb(usb)
    fast = link.command

    def slow(*words, **parameters):
        answer = fast(*words, **parameters)
        time.sleep(delay)
        return answer
    link.command = slow
    bench = board_drive.bench(link, port)
    for delay in (0.5, 1):
        before = len(port.outputs())
        bench.start(link, blade=True)
        outputs = [now for _, now in port.outputs()[before:]]
        assert OFF not in outputs and outputs[-1] == (1, 1, 1), outputs
        link.command("stop")
        port.wait_outputs(OFF, 1, "after stop")
    port.port.close()


def test_without_place():
    stream = {"type": "monitor", "data": {"metrics": ["battery.v", "position.lat"], "samples": [[12.1, 12.345]]}}
    assert "12.345" not in json.dumps(without_place(stream))
    stream["data"]["metrics"] = ["battery.v"]
    assert without_place(stream) == stream


def test_ways():
    """Setpoints with known ways, in bursts too. The mower looks for a new one every 20 ms."""
    rng = random.Random(1)
    sent = [(0.1 * k, board_drive.PATTERN[k % 20]) for k in range(3000)]
    came, outputs, now = [], [], (1, 1, 0)
    for t, (left, right) in sent:
        came.append(max(came[-1:] + [t + rng.uniform(0.1, 0.45)]))
        new = (1 if left else -1, 1 if right else -1, 0)
        if new != now:
            outputs.append(((came[-1] // 0.02 + 1) * 0.02, new))
            now = new
    true = [(c - t) * 1000 for k, ((t, _), c) in enumerate(zip(sent, came)) if k % 10 == 5]
    got, missing = board_drive.ways(sent, outputs)
    assert missing == 0 and len(got) == len(true) and all(0 <= g - t <= 21 for g, t in zip(got, true))


def test_supply():
    class Port:
        lines = []

        def ask(self, line, pattern):  # as the real one: it returns at the line that fits, and the others come later
            for text in ("firmware 1", f"battery {self.volts} V, level 0 %", "position: single, 9 satellites", "time: 12:00"):
                self.lines.append((0, text))
                if found := re.search(pattern, text):
                    return found
    port = Port()
    port.volts = "11.00"
    assert board_test.supply(port) == 11
    assert port.lines[-1][1].startswith("time: "), "a part of the answer comes later"
    port.volts = "10.99"
    try:
        board_test.supply(port)
    except board_test.Failed as e:
        assert "No test counts" in str(e)
    else:
        raise AssertionError("a test with a low battery")


def test_log_limit():
    lines = [{"part": "server", "text": "x" * 54}] * 25  # 3500 bytes: one full message before the last line
    assert board_test.log_limit(lines[:1]) == 6 and board_test.log_limit(lines) == 14.6


def test_results():
    for text, kind in (("-----BEGIN PRIVATE", "certificate or key"), ("password=abc", "password"), ("type AB12-CD34 now", "code"),
                       ("imei 123456789012345", "identity"), ("at 12.34567891", "position"), ("from 203.0.113.7", "address")):
        assert board_test.found_in(text) == [kind], text
    assert board_test.found_in("battery 12.61 V, 192.168.4.1, 1.0.0, password=[removed], free 200000") == []
    assert board_test.found_in("user is abcd", ["abcd"]) == ["a value of this mower"]
    try:
        board_test.results_folder(TOOLS)
    except SystemExit:
        pass
    else:
        raise AssertionError("results in the repo")
    with tempfile.TemporaryDirectory() as folder:
        assert not board_test.save(pathlib.Path(folder), "x", True, None, {"text": "abcd"}, ["abcd"])
        assert "abcd" not in json.dumps(result(folder, "x"))


class Server(board_test.App):
    """An hour of stored values and log lines, as the live server gives them."""
    ahead = 0

    def __init__(self, lines=6000):
        now = time.time()
        self.text = [{"boot": 1, "line": n, "part": "gnss", "text": f"line {n}", "time": stamp(now - 3500 + n / 2)} for n in range(lines)]

    def get(self, path="", body=None, device=True, **query):
        if path == "/logs":
            fits = [x for x in self.text if query["from"] <= x["time"] <= query.get("to", "9")]
            return {"lines": fits[-query["limit"]:]}
        step = {"usage.total.up": 5000, "usage.total.down": 2000}[query["metric"]]
        return {"points": [{"time": stamp(time.time() - 3580 + n * 60), "value": step * n} for n in range(60) if n != 30]}


def stamp(seconds):
    return datetime.datetime.fromtimestamp(seconds, datetime.timezone.utc).isoformat()


def test_stored():
    v = {}
    board_test.data_use(Server(), 3600, v)
    assert v["usage.total.up_mb_per_hour"] == 0.3 and v["minutes"] == 59, v

    class Port:
        lines = []

        def ask(self, line, pattern):
            self.lines = [(0, "latitude 12.34567891, longitude 45.67891234, height 1.0 m"), (0, "position: single")]
    app, v = Server(), {}
    board_test.secrets(app, Port(), argparse.Namespace(hidden=["abcd"]), v)
    assert v["stored_lines"] == 6000 and v["position_known"], v
    for n, text in ((3, "at 12.345"), (5500, "user abcd")):  # in the older page, and in the newest
        app.text[n]["text"], v = text, {}
        try:
            board_test.secrets(app, Port(), argparse.Namespace(hidden=["abcd"]), v)
        except board_test.Failed:
            assert v["found_in_stored"][0]["line"] == n and text not in json.dumps(v), v
        else:
            raise AssertionError(text)
        app.text[n]["text"] = ""


if __name__ == "__main__":
    logging.getLogger("websockets.server").setLevel(logging.CRITICAL)  # a killed client leaves a traceback
    test_results()
    test_supply()
    test_ways()
    test_without_place()
    test_log_limit()
    test_stored()
    for test in (test_drive, test_commands, test_guard, test_through_server, test_slow_answers):
        with simulated(sys.argv[1]) as (address, usb), tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as folder:
            test(address, usb, folder)
        print(f"{test.__name__}: passed", flush=True)
