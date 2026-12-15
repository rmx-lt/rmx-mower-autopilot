"""Runs a test on the mower over USB, saves its record and prints the measured limits.

usage: python tools/mower_test.py <port> <command...>      e.g. COM5 run steps
       python tools/mower_test.py --file <record.csv>      only the limits of a saved record

Needs pyserial, which the Python of ESP-IDF has. Ctrl+C sends `stop`. Records go to logs/, which git ignores.
"""
import csv
import math
import pathlib
import sys
import time

SHAFTS = ("left", "right", "blade")
END = {"run": "RESULT ", "duty": "RESULT ", "drive": "RESULT ", "log": "# END"}
REFUSED = ("FAIL:", "no sequence", "busy", "not understood", "the time must", "no record")


def limits(text):
    """Printable lines: per step and shaft the steady speed, the time to 90 % of it, and how a stop went."""
    rows = list(csv.DictReader(l for l in text.splitlines() if l and not l.startswith("#")))
    for r in rows:
        r.update({k: float(v) for k, v in r.items()})
    out = []
    steps = sorted({r["step"] for r in rows})
    for shaft in SHAFTS:
        speed, duty = f"speed_{shaft}", f"duty_{shaft}"
        for step in steps:
            part = [r for r in rows if r["step"] == step]
            before = [r for r in rows if r["step"] == step - 1]
            start, end = part[0], part[-1]
            half = [r[speed] for r in part if r["ms"] - start["ms"] >= (end["ms"] - start["ms"]) / 2]
            steady = sum(half) / len(half)
            if end[duty]:
                reach = next((r["ms"] - start["ms"] for r in part if r[speed] * math.copysign(1, steady) >= 0.9 * abs(steady)), None)
                out.append(f"step {step:.0f} {shaft}: {end[duty]:.0f} % gives {steady:.1f} turns/s, 90 % after {reach:.0f} ms, "
                           f"battery min {min(r['volts'] for r in part):.2f} V")
            elif before and abs(before[-1][speed]) > 1:
                still = next((r for r in part if abs(r[speed]) < 1), None)
                if not still:
                    out.append(f"step {step:.0f} {shaft}: does not stop within the step")
                    continue
                run = [r for r in part if r["ms"] <= still["ms"]]
                turns = sum((a[speed] + b[speed]) / 2 * (b["ms"] - a["ms"]) / 1000 for a, b in zip(run, run[1:]))
                out.append(f"step {step:.0f} {shaft}: stops from {before[-1][speed]:.1f} turns/s in {still['ms'] - start['ms']:.0f} ms, "
                           f"{abs(turns):.1f} shaft turns")
    return out


def talk(port, command, seconds):
    """Sends a command and returns the text until its end line, or until nothing came for `seconds`."""
    port.reset_input_buffer()
    port.write((command + "\r\n").encode())
    end, text, last = END.get(command.split()[0]), "", time.monotonic()
    while time.monotonic() - last < seconds:
        line = port.readline().decode("utf-8", "replace")
        if not line:
            continue
        last = time.monotonic()
        text += line
        if command != "log":
            print(line, end="", flush=True)
        if (end and line.startswith(end)) or line.startswith(REFUSED):
            break
    return text


def main(argv):
    if len(argv) == 3 and argv[1] == "--file":
        print(*limits(pathlib.Path(argv[2]).read_text(encoding="utf-8")), sep="\n")
        return 0
    if len(argv) < 3:
        print(__doc__)
        return 2
    import serial
    port = serial.Serial(baudrate=115200, timeout=0.2)
    port.port, port.dtr, port.rts = argv[1], False, False  # both off: opening does not reset the board
    port.open()
    command = " ".join(argv[2:])
    runs = argv[2] in ("run", "duty", "drive")
    try:
        text = talk(port, command, 10 if runs else 1)
    except KeyboardInterrupt:
        talk(port, "stop", 2)
        return 1
    if not runs:
        return 0
    if "RESULT" not in text:
        return 1
    record = talk(port, "log", 5)
    start, stop = record.find("# LOG"), record.find("# END")
    if start < 0 or stop < 0:
        print("the record did not arrive whole")
        return 1
    path = pathlib.Path("logs") / f"{time.strftime('%Y%m%d-%H%M%S')}-{argv[3] if argv[2] == 'run' else argv[2]}.csv"
    path.parent.mkdir(exist_ok=True)
    path.write_text(record[start:stop].replace("\r", ""), encoding="utf-8")
    print(f"\nsaved {path}", *limits(path.read_text(encoding="utf-8")), sep="\n")
    return 0 if ": PASS" in text else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
