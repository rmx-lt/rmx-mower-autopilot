"""Makes small images for the tests of the update. Their start has the format of ESP-IDF, and the rest is filling.

usage: python test/make_firmware.py <folder>
"""
import pathlib
import random
import struct
import sys


def image(version, project="rmx_mower_autopilot"):
    head = b"\xe9" + bytes(31) + struct.pack("<I", 0xABCD5432) + bytes(12) + version.encode().ljust(32, b"\0") + project.encode().ljust(32, b"\0")
    return head + random.Random(version).randbytes(9 * 4096 - len(head))


def main(folder):
    folder = pathlib.Path(folder)
    folder.mkdir(parents=True, exist_ok=True)
    for version in ("1.0.0", "1.1.0", "1.1.1", "1.2.0"):
        (folder / f"{version}.bin").write_bytes(image(version))
    (folder / "gateway.bin").write_bytes(image("1.1.0", "rmx_mower_gateway"))


if __name__ == "__main__":
    main(sys.argv[1])
