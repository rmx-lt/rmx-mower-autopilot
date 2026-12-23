"""Publishes a firmware version. .github/workflows/publish.yml runs it, and build.yml runs check on a pull request to production.

python tools/release.py check                         the version in the file VERSION is not published yet
python tools/release.py sign <image> <signed image>   with the key in FIRMWARE_SIGNING_KEY. Needs espsecure
python tools/release.py publish <signed image> <elf>  with the token in FIRMWARE_UPLOAD_TOKEN. Needs gh

A published version is a GitHub release v<version> with the ELF file, which crash reports need. Before the upload, it is a
draft with the ELF file and the signed image. So a second run after a break sends the same file again.
"""
import http.client
import json
import os
import pathlib
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import urllib.parse

ROOT = pathlib.Path(__file__).resolve().parent.parent
PROJECT = "rmx_mower_autopilot"
SERVER = "https://app.rmx.lt"
TRIES = 4
WAIT_S = 20


def fail(text):
    sys.exit(f"FAILED: {text}")


def read_version():
    version = (ROOT / "VERSION").read_text().strip()
    if not re.fullmatch(r"\d{1,5}\.\d{1,5}\.\d{1,5}", version):
        fail("the file VERSION must hold three numbers, for example 0.1.0")
    return version


def check_image(image, version):
    def text(at):
        return image[at:at + 32].split(b"\0")[0].decode(errors="replace")

    if image[:1] != b"\xe9" or text(0x50) != PROJECT:
        fail(f"the image is not a firmware of {PROJECT}")
    if text(0x30) != version:
        fail(f"the image has the version {text(0x30)}, and the file VERSION says {version}")


# ---- GitHub releases


def gh(*arguments):
    return subprocess.run(["gh", *arguments], capture_output=True, text=True, encoding="utf-8")


def gh_or_fail(*arguments):
    result = gh(*arguments)
    if result.returncode:
        fail(f"gh {arguments[0]} {arguments[1]}: {result.stderr.strip()}")
    return result.stdout


def find_release(version):
    result = gh("release", "view", f"v{version}", "--json", "isDraft,targetCommitish,assets")
    if result.returncode == 0:
        return json.loads(result.stdout)
    if "release not found" in result.stderr:
        return None
    return fail(f"GitHub does not tell if the version {version} is published: {result.stderr.strip()}")


def check():
    version = read_version()
    release = find_release(version)
    if release and not release["isDraft"]:
        fail(f"the version {version} is published already. Put a new one into the file VERSION")
    print(f"the version {version} is new")


# ---- signature


def espsecure(*arguments):
    """Its output stays here: nothing about the key goes into a log."""
    if subprocess.run([sys.executable, "-m", "espsecure", *map(str, arguments)], capture_output=True).returncode:
        fail(f"espsecure {arguments[0]} does not work with this key and image")


def read_fingerprint():
    return re.search(r'#define FIRMWARE_KEY_SHA256 "(.*)"', (ROOT / "main/firmware_key.h").read_text()).group(1)


def sign(image, signed):
    key = os.environ.pop("FIRMWARE_SIGNING_KEY", "")
    if not key.strip():
        fail("the secret FIRMWARE_SIGNING_KEY is missing")
    fingerprint = read_fingerprint()
    if not fingerprint:
        fail("main/firmware_key.h has no fingerprint, so no mower would take this version")
    check_image(pathlib.Path(image).read_bytes(), read_version())
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(1))  # a cancelled run also removes the key
    folder = pathlib.Path(os.environ.get("RUNNER_TEMP") or tempfile.gettempdir()) / "firmware-key"
    folder.mkdir(mode=0o700)
    try:
        file, digest = folder / "key.pem", folder / "digest.bin"
        with open(os.open(file, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "w", newline="\n") as out:
            out.write(key.strip() + "\n")
        espsecure("digest-sbv2-public-key", "--keyfile", file, "--output", digest)
        if digest.read_bytes().hex() != fingerprint:
            fail("the key does not fit the fingerprint in main/firmware_key.h")
        espsecure("sign-data", "--version", "2", "--keyfile", file, "--output", signed, image)
        espsecure("verify-signature", "--version", "2", "--keyfile", file, signed)
    finally:
        shutil.rmtree(folder)
    print("signed with the key of main/firmware_key.h")


# ---- upload


def post(image, token, notes):
    """The status and the text of the server. 0 without an answer."""
    server = urllib.parse.urlsplit(os.environ.get("FIRMWARE_SERVER", SERVER))
    connect = http.client.HTTPSConnection if server.scheme == "https" else http.client.HTTPConnection
    connection = connect(server.netloc, timeout=330)
    try:
        connection.request("POST", "/api/firmware/upload?" + urllib.parse.urlencode({"notes": notes}), image, {
            "Origin": SERVER, "Authorization": f"Bearer {token}", "Content-Type": "application/octet-stream"})
        answer = connection.getresponse()
        text = answer.read().decode(errors="replace")
        try:
            text = json.loads(text)["message"]
        except (ValueError, KeyError, TypeError):
            text = text[:200]
        return answer.status, text
    except (OSError, http.client.HTTPException) as error:
        return 0, type(error).__name__
    finally:
        connection.close()


def upload(image, version, token, notes, sent_before):
    """Returns None if the server has this image now, or why not and if that is sure."""
    for attempt in range(TRIES):
        if attempt:
            time.sleep(WAIT_S)
        status, text = post(image, token, notes)
        print(f"upload: {status or 'no answer'} {text if status != 201 else ''}".rstrip())
        if status == 201:
            return None
        if status == 409 and f"version {version} exists already" in text:
            if sent_before:
                return None  # the answer to an earlier try was lost
            return f"the server has the version {version} already, from another upload. Put a new one into the file VERSION", True
        if status == 429:
            continue
        if status == 0 or status >= 500:
            sent_before = True
            continue
        return f"the server refused the file: {status} {text}", not sent_before
    return "the server gave no good answer. Run the failed job again: it sends the same file", False


def publish(signed, elf):
    token = os.environ.pop("FIRMWARE_UPLOAD_TOKEN", "").strip()
    if not token:
        fail("the secret FIRMWARE_UPLOAD_TOKEN is missing")
    version, commit = read_version(), os.environ["GITHUB_SHA"]
    tag, names = f"v{version}", (f"{PROJECT}-{version}.bin", f"{PROJECT}-{version}.elf")
    with tempfile.TemporaryDirectory() as folder:
        files = [pathlib.Path(folder) / name for name in names]
        release = find_release(version)
        if release and not release["isDraft"]:
            fail(f"the version {version} is published already. Put a new one into the file VERSION")
        if release and release["targetCommitish"] != commit:
            fail(f"an earlier run for another commit left the draft release {tag}, and the server can have its file. Put a new version "
                 "into the file VERSION, or delete the draft if the server does not have the version")
        sent_before = bool(release) and {a["name"] for a in release["assets"] if a.get("state", "uploaded") == "uploaded"} >= set(names)
        if sent_before:
            print(f"the draft release {tag} of an earlier run is here: its files are sent again")
            gh_or_fail("release", "download", tag, "--dir", folder, *(f"--pattern={name}" for name in names))
        else:
            shutil.copy(signed, files[0])
            shutil.copy(elf, files[1])
        check_image(files[0].read_bytes(), version)
        if not sent_before:
            if release:
                gh_or_fail("release", "delete", tag, "--yes")
            gh_or_fail("release", "create", tag, "--draft", "--target", commit, "--title", f"Firmware {version}",
                       "--notes", "The ELF file is for crash reports. The mowers get the version from the server.", *map(str, files))
        problem = upload(files[0].read_bytes(), version, token, f"Commit {commit[:7]}", sent_before)
        if problem:
            text, sure = problem
            if sure:  # nothing of this run is on the server
                gh_or_fail("release", "delete", tag, "--yes")
            fail(text)
        gh_or_fail("release", "edit", tag, "--draft=false")
    print(f"the version {version} is on the server, and its ELF file is in the release {tag}")


if __name__ == "__main__":
    commands = {"check": (check, 0), "sign": (sign, 2), "publish": (publish, 2)}
    command, count = commands.get(sys.argv[1] if len(sys.argv) > 1 else "", (None, 0))
    if not command or len(sys.argv) != 2 + count:
        sys.exit(__doc__)
    command(*sys.argv[2:])
