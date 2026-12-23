"""Runs a test on the mower over USB, saves its record and prints the measured limits.

usage: python tools/mower_test.py <port> <command...>      e.g. COM5 run steps
       python tools/mower_test.py <port> wifi              asks for the Wi-Fi password and stores it on the mower
       python tools/mower_test.py <port> cert <files...>   stores the key and the certificates of the link, PEM files in this
                                                           order: the key, the certificate of the mower, the intermediates
       python tools/mower_test.py <port> modem             tests the gateway board and the modem
       python tools/mower_test.py --file <record.csv>      the limits and chart files of a saved record

Needs pyserial, which the Python of ESP-IDF has. Ctrl+C sends `stop`. Records go to logs/, which git ignores.
Each record gets two files for charts: -time.csv (one row per 40 ms) and -steps.csv (one row per step and shaft).
"""
import csv
import getpass
import math
import pathlib
import sys
import time

SHAFTS = ("left", "right", "blade")
END = {"run": "RESULT ", "duty": "RESULT ", "drive": "RESULT ", "log": "# END", "modem": "RESULT "}
REFUSED = ("FAIL:", "no sequence", "busy", "not understood", "the time must", "no record")


def read(text):
    """The rows as numbers, and the settings of the run."""
    rows = [{k: float(v) for k, v in r.items()}
            for r in csv.DictReader(l for l in text.splitlines() if l and not l.startswith("#"))]
    settings = dict(l[6:].split("=") for l in text.splitlines() if l.startswith("# set "))
    return rows, {k: float(v) for k, v in settings.items()}


def rate(rows, key):
    """Change per second from the first to the last row."""
    return (rows[-1][key] - rows[0][key]) / (rows[-1]["ms"] - rows[0]["ms"]) * 1000


def charts(text):
    """Rows for the two chart files. Motor volts are duty x battery voltage, not a measurement.
    Ground speed is calculated from the wheel turns: it is the real speed only if no wheel slips."""
    rows, settings = read(text)
    if "wheel_ratio" not in settings:  # recorded by a firmware before the benchmark
        return [], []
    around, track = math.pi * settings["wheel_diameter"], settings["track_width"]
    shaft_turns = {"left": settings["wheel_ratio"], "right": settings["wheel_ratio"], "blade": 1}  # for one wheel or blade turn
    times, steps = [], []
    for i, r in enumerate(rows):
        near = rows[max(0, i - 2):i + 3]  # 160 ms
        out = {"time_s": r["ms"] / 1000, "step": r["step"], "fault": r["fault"], "battery_v": r["volts"]}
        for s in SHAFTS:
            out[f"duty_{s}_pct"] = r[f"duty_{s}"]
            out[f"motor_{s}_v"] = r[f"duty_{s}"] / 100 * r["volts"]
            out[f"shaft_{s}_turns_s"] = r[f"speed_{s}"]
            out[f"rpm_{s}"] = (rate(near, f"turns_{s}") if len(near) > 1 else 0) / shaft_turns[s] * 60
        left, right = (out[f"rpm_{s}"] / 60 * around for s in SHAFTS[:2])
        out.update(left_m_s=left, right_m_s=right, ground_m_s=(left + right) / 2, turn_rad_s=(right - left) / track,
                   target_left_m_s=r["target_left"] / shaft_turns["left"] * around,
                   target_right_m_s=r["target_right"] / shaft_turns["right"] * around,
                   distance_m=(r["turns_left"] + r["turns_right"]) / 2 / shaft_turns["left"] * around)
        times.append({k: round(v, 4) for k, v in out.items()})
    for step in sorted({r["step"] for r in rows}):
        part = [r for r in rows if r["step"] == step]
        half = part[len(part) // 2:]
        if len(half) < 2:
            continue
        for s in SHAFTS:
            steady, duty = rate(half, f"turns_{s}"), half[-1][f"duty_{s}"]
            volts = sum(r["volts"] for r in half) / len(half)
            reach = next((r["ms"] - part[0]["ms"] for r in part if steady and r[f"speed_{s}"] / steady >= 0.9), 0) if duty else 0
            rpm = steady / shaft_turns[s] * 60
            steps.append({"step": int(step), "shaft": s, "duty_pct": duty, "battery_v": round(volts, 3),
                          "battery_min_v": min(r["volts"] for r in part), "motor_v": round(duty / 100 * volts, 3),
                          "shaft_turns_s": round(steady, 3), "rpm": round(rpm, 2),
                          "speed_m_s": "" if s == "blade" else round(rpm / 60 * around, 4), "ms_to_90_pct": reach})
    return times, steps


def save_charts(path):
    for name, rows in zip(("time", "steps"), charts(path.read_text(encoding="utf-8"))):
        if not rows:
            print("no chart files: the record has no settings")
            return
        out = path.with_name(f"{path.stem}-{name}.csv")
        with out.open("w", encoding="utf-8", newline="") as f:
            writer = csv.DictWriter(f, rows[0])
            writer.writeheader()
            writer.writerows(rows)
        print(f"saved {out}")


def limits(text):
    """Printable lines: per step and shaft the steady speed, the time to 90 % of it, and how a stop went."""
    rows, _ = read(text)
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
    port.write(b"\r\n")  # ends a line that noise on the cable began
    time.sleep(0.1)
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


def certificate(paths):
    """The lines that the mower takes: the PEM blocks without the text around them."""
    lines, inside = [], False
    for line in "\n".join(pathlib.Path(p).read_text(encoding="utf-8") for p in paths).splitlines():
        inside = inside or line.startswith("-----BEGIN ")
        if inside:
            lines.append(line.strip())
        inside = inside and not line.startswith("-----END ")
    if not lines or "PRIVATE KEY" not in lines[0] or not any("BEGIN CERTIFICATE" in line for line in lines):
        sys.exit("the first file must be the private key, and the next ones the certificates, in PEM format")
    return lines


def main(argv):
    if len(argv) == 3 and argv[1] == "--file":
        path = pathlib.Path(argv[2])
        print(*limits(path.read_text(encoding="utf-8")), sep="\n")
        save_charts(path)
        return 0
    if len(argv) < 3:
        print(__doc__)
        return 2
    lines = certificate(argv[3:]) if argv[2] == "cert" else []
    import serial
    port = serial.Serial(baudrate=115200, timeout=0.2)
    port.port, port.dtr, port.rts = argv[1], False, False  # both off: opening does not reset the board
    port.open()
    command = " ".join(argv[2:])
    if command == "wifi":
        command += " " + getpass.getpass("new Wi-Fi password, 12 to 63 characters without spaces: ")
    if lines:
        command = "\r\n".join(["cert", *lines, "end"])
    runs = argv[2] in ("run", "duty", "drive")
    try:
        text = talk(port, command, 210 if argv[2] == "modem" else 10 if runs else 2 if lines else 1)
    except KeyboardInterrupt:
        talk(port, "stop", 2)
        return 1
    if argv[2] == "modem":
        return 0 if "RESULT modem: PASS" in text else 1
    if not runs:
        return 0 if not lines or "the certificate is saved" in text else 1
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
    save_charts(path)
    return 0 if ": PASS" in text else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
