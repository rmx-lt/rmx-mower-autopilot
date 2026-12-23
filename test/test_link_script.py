"""Runs tools/link_test.py against the firmware on the simulated mower. usage: python test_link_script.py <sim_mower> <certificates>
The encryption is the one of this script, because the simulated mower has no sockets."""
import concurrent.futures
import contextlib
import json
import re
import pathlib
import socket
import ssl
import subprocess
import sys
import tempfile
import threading

from websockets.sync.server import serve

SCRIPT = pathlib.Path(__file__).parent.parent / "tools" / "link_test.py"
CERTIFICATES = pathlib.Path(sys.argv[2])


@contextlib.contextmanager
def simulated(mower_program, *faults, at_full_power=None, move_usb=False):
    """The simulated mower. Gives the addresses of its link and of its USB port, which serves one program at a time."""
    mower = subprocess.Popen(mower_program, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, encoding="utf-8", bufsize=1)
    clients, consoles = {"/link": [], "/second": []}, []
    tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    tls.load_cert_chain(CERTIFICATES / "mower.pem")
    tls.maximum_version = ssl.TLSVersion.TLSv1_2  # as the mower. With 1.3, Python 3.13.1 loses 1 of 70 connections
    parts = []

    def tell(line):
        mower.stdin.write(line + "\n")
        mower.stdin.flush()

    def to_client():
        for line in mower.stdout:
            kind, _, line = line.partition(" ")
            if kind == "USB":
                if move_usb:  # 0.0001 degrees are 11 m
                    line = re.sub(r"(?<=latitude )[-0-9.]+", lambda m: f"{float(m[0]) + 0.0001:.8f}", line)
                for console in consoles[:]:
                    with contextlib.suppress(OSError):  # the script left
                        console.sendall(line.encode())
                continue
            if kind not in ("LINK", "SECOND"):
                continue
            client = clients["/second" if kind == "SECOND" else "/link"]
            if line.startswith("CLOSE "):
                _, code, reason = line.split()
                threading.Thread(target=client[-2].close, args=(int(code), reason)).start()
                continue
            if '"result":{"cert_until"' in line:
                with tempfile.TemporaryDirectory() as folder:
                    path = pathlib.Path(folder, "new.pem")
                    path.write_text("".join(parts), encoding="ascii", newline="\n")
                    tls.load_cert_chain(path)
            if client:
                try:
                    client[-1].send(line.strip())
                except Exception:
                    pass  # the script left

    def from_client(ws):
        client, prefix = clients[ws.request.path], "SECOND_" if ws.request.path == "/second" else ""
        client.append(ws)
        tell(prefix + "OPEN")
        for text in ws:
            if at_full_power and '"v": 5,' in text:
                tell(at_full_power)
            if '"cert"' in text:
                data = json.loads(text)["data"]
                if data["part"] == 1:
                    parts.clear()
                parts.append(data["data"])
            tell(f"{prefix}SEND {text}")
        if client[-1] is ws:
            client.clear()
            tell(prefix + "LEAVE")

    def console():
        while True:
            try:
                connection, _ = usb.accept()
            except OSError:
                return  # the test is over
            consoles.append(connection)
            with connection, connection.makefile(encoding="utf-8") as lines:
                try:
                    for line in lines:
                        tell("USB " + line.strip())
                except OSError:
                    pass  # the script left
                consoles.remove(connection)

    for fault in faults:
        tell(fault)
    threading.Thread(target=to_client, daemon=True).start()
    usb = socket.create_server(("127.0.0.1", 0))
    threading.Thread(target=console, daemon=True).start()

    def only_link(connection, request):
        return None if request.path in clients else connection.respond(404, "")

    with serve(from_client, "127.0.0.1", 0, ssl=tls, process_request=only_link,
               origins=["https://app.rmx.lt", None]) as server:
        threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            yield f"127.0.0.1:{server.socket.getsockname()[1]}", f"socket://127.0.0.1:{usb.getsockname()[1]}"
        finally:
            server.shutdown()
            usb.close()
            mower.kill()


def run(mower_program, *faults, options=(), **how):
    with simulated(mower_program, *faults, **how) as (address, usb), tempfile.TemporaryDirectory() as folder:
        out = subprocess.run([sys.executable, str(SCRIPT), "--address", address, "--ca", str(CERTIFICATES / "ca.pem"),
                              "--cert", str(CERTIFICATES / "next.pem"), "--yes", *(o.format(usb=usb) for o in options)],
                             cwd=folder, capture_output=True, text=True, timeout=150)
        log = next(pathlib.Path(folder, "logs").glob("*-link.jsonl")).read_text(encoding="utf-8")
    print(out.stdout, out.stderr)
    return out.returncode, out.stdout, log


USB = ["--usb", "{usb}"]
DESK = ["BLOCK 0", "BLOCK 1", "BLOCK 2"]  # as motors without power
if __name__ == "__main__":
    with concurrent.futures.ThreadPoolExecutor() as pool:
        whole = pool.submit(run, sys.argv[1], options=[*USB, "--other", "second"])
        blocked = pool.submit(run, sys.argv[1], "BLOCK 1")
        keeps = pool.submit(run, sys.argv[1], at_full_power="KEEP 2")
        elsewhere = pool.submit(run, sys.argv[1], move_usb=True, options=USB)
        over_wifi = pool.submit(run, sys.argv[1], *DESK, options=[*USB, "--power-off", "--other", "second"])
        over_second = pool.submit(run, sys.argv[1], *DESK, options=[*USB, "--power-off", "--other", "wifi", "--through", "second"])

    code, text, log = whole.result()
    assert code == 0 and "RESULT: PASS" in text
    assert '"event": "drive_timeout"' in log and '"mode": "manual"' in log
    assert "until 2037-01-01" in text and "PRIVATE" not in log + text
    assert "USB and the link are 0.0" in text and '"gnss.fix": 1' in log
    # A time in the log has three decimals, so it can be 12.345
    assert "12.3456" not in log + text and "45.6789" not in log + text and "position.alt" not in log

    for desk in (over_wifi, over_second):
        code, text, log = desk.result()
        assert code == 0 and "RESULT: PASS" in text and "LEFT OUT" not in text and "a fault: PASS: motor_stall" in text and "was first 0 times" not in text

    code, text, log = blocked.result()
    assert code == 1 and "forward: FAIL" in text and "motor_stall" in log
    assert '"cmd": "stop"' in log.splitlines()[-3] + log.splitlines()[-2] + log.splitlines()[-1] + "".join(log.splitlines()[-12:])

    code, text, log = keeps.result()
    assert code == 1 and "stop: FAIL: the wheels or the blade still run" in text

    code, text, log = elsewhere.result()
    assert code == 1 and "the position: FAIL: USB and the link are 11.1 m apart" in text
    print("link script: all passed")
