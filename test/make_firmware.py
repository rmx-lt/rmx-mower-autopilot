"""Makes small signed images for the tests of the update, with keys that nobody keeps.

usage: python test/make_firmware.py <folder>

The start of an image and its signature sector have the format of ESP-IDF and espsecure: Secure Boot V2 with RSA-3072.
The rest is filling. key.txt is the fingerprint of the right key.
"""
import hashlib
import pathlib
import random
import struct
import sys
import zlib

from cryptography.hazmat.primitives import hashes
from cryptography.hazmat.primitives.asymmetric import padding, rsa

SECTOR = 4096


def image(version, project="rmx_mower_autopilot"):
    head = b"\xe9" + bytes(31) + struct.pack("<I", 0xABCD5432) + bytes(12) + version.encode().ljust(32, b"\0") + project.encode().ljust(32, b"\0")
    return head + random.Random(version).randbytes(8 * SECTOR - len(head))


def key_part(key):
    n = key.public_key().public_numbers().n
    return n.to_bytes(384, "little") + struct.pack("<I", 65537) + pow(2, 2 * 3072, n).to_bytes(384, "little") + struct.pack("<I", -pow(n, -1, 1 << 32) % (1 << 32))


def sign(data, key):
    signature = key.sign(data, padding.PSS(padding.MGF1(hashes.SHA256()), 32), hashes.SHA256())
    block = b"\xe7\x02\0\0" + hashlib.sha256(data).digest() + key_part(key) + signature[::-1]
    return data + (block + struct.pack("<I", zlib.crc32(block)) + bytes(16)).ljust(SECTOR, b"\xff")


def main(folder):
    folder = pathlib.Path(folder)
    folder.mkdir(parents=True, exist_ok=True)
    ours, other = (rsa.generate_private_key(public_exponent=65537, key_size=3072) for _ in range(2))
    files = {
        "1.0.0": sign(image("1.0.0"), ours),
        "1.1.0": sign(image("1.1.0"), ours),
        "1.1.1": sign(image("1.1.1"), ours),
        "1.2.0": sign(image("1.2.0"), ours),
        "gateway": sign(image("1.1.0", "rmx_mower_gateway"), ours),
        "other_key": sign(image("1.1.0"), other),
        "unsigned": image("1.1.0"),
    }
    for name, data in files.items():
        (folder / f"{name}.bin").write_bytes(data)
    (folder / "key.txt").write_text(hashlib.sha256(key_part(ours)).hexdigest())


if __name__ == "__main__":
    main(sys.argv[1])
