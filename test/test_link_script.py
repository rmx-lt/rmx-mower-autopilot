"""Runs tools/link_test.py against the firmware on the simulated mower. usage: python test_link_script.py <sim_mower> <certificates>
The encryption is the one of this script, because the simulated mower has no sockets."""
import concurrent.futures
import json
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


def usb(latitude):
    """The answer of the mower over USB, on a TCP port that pyserial can open."""
    server = socket.create_server(("127.0.0.1", 0))

    def answer():
        connection, _ = server.accept()
        with connection:
            heard = b""
            while b"position\r\n" not in heard:
                heard += connection.recv(100)
            connection.sendall(f"latitude {latitude}, longitude -45.67891234, height 60.210 m\r\nposition: single, 28 satellites\r\n".encode())
            connection.recv(100)

    threading.Thread(target=answer, daemon=True).start()
    return f"socket://127.0.0.1:{server.getsockname()[1]}"


def run(mower_program, *faults, at_full_power=None, options=()):
    mower = subprocess.Popen([mower_program], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, encoding="utf-8", bufsize=1)
    client = []
    tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    tls.load_cert_chain(CERTIFICATES / "mower.pem")
    tls.maximum_version = ssl.TLSVersion.TLSv1_2  # as the mower. With 1.3, Python 3.13.1 loses 1 of 70 connections
    parts = []

    def tell(line):
        mower.stdin.write(line + "\n")
        mower.stdin.flush()

    def to_client():
        for line in mower.stdout:
            if line.startswith("CLOSE "):
                _, code, reason = line.split()
                threading.Thread(target=client[-2].close, args=(int(code), reason)).start()
                continue
            if '"result":{"cert_until"' in line:
                with tempfile.TemporaryDirectory() as folder:
                    path = pathlib.Path(folder, "new.pem")
                    path.write_text("".join(parts), encoding="ascii", newline="\n")
                    tls.load_cert_chain(path)
            if client and line != "CLOSED\n":
                try:
                    client[-1].send(line.strip())
                except Exception:
                    pass  # the script left

    def from_client(ws):
        client.append(ws)
        tell("OPEN")
        for text in ws:
            if at_full_power and '"v": 5,' in text:
                tell(at_full_power)
            if '"cert"' in text:
                data = json.loads(text)["data"]
                if data["part"] == 1:
                    parts.clear()
                parts.append(data["data"])
            tell("SEND " + text)
        if client[-1] is ws:
            client.clear()
            tell("LEAVE")

    for fault in faults:
        tell(fault)
    threading.Thread(target=to_client, daemon=True).start()
    def only_link(connection, request):
        return None if request.path == "/link" else connection.respond(404, "")

    with serve(from_client, "127.0.0.1", 0, ssl=tls, process_request=only_link,
               origins=["https://app.rmx.lt", None]) as server, tempfile.TemporaryDirectory() as folder:
        threading.Thread(target=server.serve_forever, daemon=True).start()
        out = subprocess.run([sys.executable, str(SCRIPT), "--address", f"127.0.0.1:{server.socket.getsockname()[1]}", "--ca",
                              str(CERTIFICATES / "ca.pem"), "--cert", str(CERTIFICATES / "next.pem"), "--yes", *options],
                             cwd=folder, capture_output=True, text=True, timeout=120)
        log = next(pathlib.Path(folder, "logs").glob("*-link.jsonl")).read_text(encoding="utf-8")
        server.shutdown()
    mower.kill()
    print(out.stdout, out.stderr)
    return out.returncode, out.stdout, log


with concurrent.futures.ThreadPoolExecutor() as pool:
    whole = pool.submit(run, sys.argv[1], options=["--usb", usb("12.34567900")])
    blocked = pool.submit(run, sys.argv[1], "BLOCK 1")
    keeps = pool.submit(run, sys.argv[1], at_full_power="KEEP 2")
    elsewhere = pool.submit(run, sys.argv[1], options=["--usb", usb("12.34577891")])

code, text, log = whole.result()
assert code == 0 and "RESULT: PASS" in text
assert '"event": "drive_timeout"' in log and '"mode": "manual"' in log
assert "until 2037-01-01" in text and "PRIVATE" not in log + text
assert "USB and the link are 0.01 m apart" in text and '"gnss.fix": 1' in log
assert "12.345" not in log + text and "45.678" not in log + text and "position.alt" not in log

code, text, log = blocked.result()
assert code == 1 and "forward: FAIL" in text and "motor_stall" in log
assert '"cmd": "stop"' in log.splitlines()[-3] + log.splitlines()[-2] + log.splitlines()[-1] + "".join(log.splitlines()[-12:])

code, text, log = keeps.result()
assert code == 1 and "stop: FAIL: the wheels or the blade still run" in text

code, text, log = elsewhere.result()
assert code == 1 and "the position: FAIL: USB and the link are 11.1 m apart" in text
print("link script: all passed")
