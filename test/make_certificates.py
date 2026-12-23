"""Makes certificates for tests, with an own CA. Never use them for a real mower.

usage: python test/make_certificates.py <folder> [name]

Each <folder>/<file>.pem is what the mower takes: the private key, its certificate, and three intermediate ones. The size
is the one of a real chain, about 5 KB. ca.pem is the CA for tools/link_test.py --ca. Needs cryptography.
  mower: the first one     next: the same name, a later end     other: for another name     foreign: not under direct.rmx.lt
  mixed: the key does not fit     large: 8192 bytes     ended: the same as mower, but it ended
"""
import datetime
import pathlib
import sys

from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec

PEM = serialization.Encoding.PEM


def certificate(subject, key, issuer, issuer_key, until, ca, name=None):
    builder = (x509.CertificateBuilder().subject_name(subject).issuer_name(issuer).public_key(key.public_key())
               .serial_number(x509.random_serial_number()).not_valid_before(datetime.datetime(2026, 1, 1)).not_valid_after(until)
               .add_extension(x509.BasicConstraints(ca=ca, path_length=None), critical=True)
               .add_extension(x509.SubjectKeyIdentifier.from_public_key(key.public_key()), critical=False)
               .add_extension(x509.AuthorityKeyIdentifier.from_issuer_public_key(issuer_key.public_key()), critical=False)
               .add_extension(x509.KeyUsage(not ca, False, False, False, False, ca, ca, False, False), critical=True)
               # As much as the entries that a public CA adds
               .add_extension(x509.UnrecognizedExtension(x509.ObjectIdentifier("1.3.6.1.4.1.55555.1"), bytes(425)), critical=False))
    if name:
        builder = builder.add_extension(x509.SubjectAlternativeName([x509.DNSName(name)]), critical=True)
    return builder.sign(issuer_key, hashes.SHA256()).public_bytes(PEM)


def text(key):
    return key.private_bytes(PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption())


def title(name):
    return x509.Name([x509.NameAttribute(x509.NameOID.COMMON_NAME, name)])


def main(folder, name="mower-01.direct.rmx.lt"):
    folder = pathlib.Path(folder)
    folder.mkdir(parents=True, exist_ok=True)
    far = datetime.datetime(2046, 1, 1)
    root, mower, following = (ec.generate_private_key(ec.SECP256R1()) for _ in range(3))
    root_name, no_name = title("test root"), x509.Name([])
    (folder / "ca.pem").write_bytes(certificate(root_name, root, root_name, root, far, True))
    issuer_name, issuer, chain = root_name, root, b""
    for number in range(3):
        own_name, key = title(f"test issuer {number}"), ec.generate_private_key(ec.SECP256R1())
        chain = certificate(own_name, key, issuer_name, issuer, far, True) + chain
        issuer_name, issuer = own_name, key
    until, later = datetime.datetime(2036, 2, 29, 12, 34, 56), datetime.datetime(2037, 1, 1)

    def leaf(key, end, for_name):
        return certificate(no_name, key, issuer_name, issuer, end, False, for_name)

    first = leaf(mower, until, name)
    files = {
        "mower": text(mower) + first + chain,
        "next": text(following) + leaf(following, later, name) + chain,
        "other": text(mower) + leaf(mower, later, "mower-77.direct.rmx.lt") + chain,
        "foreign": text(mower) + leaf(mower, later, "mower-01.example.com") + chain,
        "mixed": text(following) + first + chain,
        "ended": text(mower) + leaf(mower, datetime.datetime(2026, 1, 2), name) + chain,
        "large": text(mower) + first + chain + chain[:chain.index(b"-----BEGIN", 1)] * 2,
    }
    files["large"] += b"\n" * (8192 - len(files["large"]))
    for file, data in files.items():
        (folder / f"{file}.pem").write_bytes(data)


if __name__ == "__main__":
    main(*sys.argv[1:])
