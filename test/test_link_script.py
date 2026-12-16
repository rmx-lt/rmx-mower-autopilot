"""Runs tools/link_test.py against the firmware on the simulated mower. usage: python test_link_script.py <sim_mower>"""
import pathlib
import subprocess
import sys
import tempfile
import threading

from websockets.sync.server import serve

SCRIPT = pathlib.Path(__file__).parent.parent / "tools" / "link_test.py"


def run(mower_program, *faults, at_full_power=None):
    mower = subprocess.Popen([mower_program], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, encoding="utf-8", bufsize=1)
    client = []

    def tell(line):
        mower.stdin.write(line + "\n")
        mower.stdin.flush()

    def to_client():
        for line in mower.stdout:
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
            tell("SEND " + text)
        if client[-1] is ws:
            client.clear()
            tell("LEAVE")

    for fault in faults:
        tell(fault)
    threading.Thread(target=to_client, daemon=True).start()
    with serve(from_client, "127.0.0.1", 0) as server, tempfile.TemporaryDirectory() as folder:
        threading.Thread(target=server.serve_forever, daemon=True).start()
        url = f"ws://127.0.0.1:{server.socket.getsockname()[1]}/link"
        out = subprocess.run([sys.executable, str(SCRIPT), "--url", url, "--yes"], cwd=folder, capture_output=True, text=True, timeout=120)
        log = next(pathlib.Path(folder, "logs").glob("*-link.jsonl")).read_text(encoding="utf-8")
        server.shutdown()
    mower.kill()
    print(out.stdout, out.stderr)
    return out.returncode, out.stdout, log


code, text, log = run(sys.argv[1])
assert code == 0 and "RESULT: PASS" in text
assert '"event": "drive_timeout"' in log and '"mode": "manual"' in log

code, text, log = run(sys.argv[1], "BLOCK 1")
assert code == 1 and "forward: FAIL" in text and "motor_stall" in log
assert '"cmd": "stop"' in log.splitlines()[-3] + log.splitlines()[-2] + log.splitlines()[-1] + "".join(log.splitlines()[-12:])

code, text, log = run(sys.argv[1], at_full_power="KEEP 2")
assert code == 1 and "stop: FAIL: the wheels or the blade still run" in text
print("link script: all passed")
