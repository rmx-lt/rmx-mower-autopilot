"""Publishes a firmware version. .github/workflows/publish.yml runs it, and build.yml runs check on a pull request to production.

python tools/release.py check                   the version in the file VERSION is not published yet
python tools/release.py publish <image> <elf>   needs gh

A published version is a GitHub release v<version> with the image and the ELF file, which crash reports need. The server reads
the releases and takes the image. The release is a draft until both files are in it, so nobody sees half a version.
"""
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
PROJECT = "rmx_mower_autopilot"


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
        fail(f"the image has the version {text(0x30)}, not {version}")


def gh(*arguments):
    return subprocess.run(["gh", *arguments], capture_output=True, text=True, encoding="utf-8")


def gh_or_fail(*arguments):
    result = gh(*arguments)
    if result.returncode:
        fail(f"gh {arguments[0]} {arguments[1]}: {result.stderr.strip()}")


def find_release(version):
    result = gh("release", "view", f"v{version}", "--json", "isDraft,targetCommitish")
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


def publish(image, elf):
    version, commit = read_version(), os.environ["GITHUB_SHA"]
    tag = f"v{version}"
    check_image(pathlib.Path(image).read_bytes(), version)
    release = find_release(version)
    if release and not release["isDraft"]:
        if release["targetCommitish"] == commit:  # the job ran again
            print(f"the version {version} is published already from this commit")
            return
        fail(f"the version {version} is published already. Put a new one into the file VERSION")
    if release:  # an earlier run stopped halfway
        gh_or_fail("release", "delete", tag, "--yes")
    with tempfile.TemporaryDirectory() as folder:
        files = [shutil.copy(file, pathlib.Path(folder) / f"{PROJECT}-{version}{pathlib.Path(file).suffix}") for file in (image, elf)]
        gh_or_fail("release", "create", tag, "--draft", "--target", commit, "--title", f"Firmware {version}",
                   "--notes", "The server takes the image for the mowers. The ELF file is for crash reports.", *map(str, files))
    gh_or_fail("release", "edit", tag, "--draft=false")
    print(f"the version {version} is published as the release {tag}")


if __name__ == "__main__":
    commands = {"check": (check, 0), "publish": (publish, 2)}
    command, count = commands.get(sys.argv[1] if len(sys.argv) > 1 else "", (None, 0))
    if not command or len(sys.argv) != 2 + count:
        sys.exit(__doc__)
    command(*sys.argv[2:])
