"""Tests tools/release.py with a GitHub that this file plays.

usage: python test/test_release.py <folder of make_firmware.py>
"""
import contextlib
import io
import json
import os
import pathlib
import sys
import tempfile
import types

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import release  # noqa: E402

COMMIT = "c" * 40


class GitHub:
    """What gh does with the one release of the version."""

    def __init__(self):
        self.release, self.files, self.broken = None, {}, None

    def __call__(self, _, command, tag, *more):
        def answer(code=0, out="", error=""):
            return types.SimpleNamespace(returncode=code, stdout=out, stderr=error)

        assert tag == "v1.1.0"
        if self.broken == command:
            return answer(1, error="HTTP 502")
        if command == "create":
            assert self.release is None and "--draft" in more
            self.files = {pathlib.Path(f).name: pathlib.Path(f).read_bytes() for f in more if f.endswith((".bin", ".elf"))}
            self.release = {"isDraft": True, "targetCommitish": more[more.index("--target") + 1]}
            return answer()
        if self.release is None:
            return answer(1, error="release not found")
        if command == "view":
            return answer(out=json.dumps(self.release))
        if command == "delete":
            self.release = None
        elif command == "edit":
            assert more == ("--draft=false",)
            self.release["isDraft"] = False
        else:
            raise AssertionError(command)
        return answer()


def run(function, *arguments):
    """The output, with FAILED in it after a failure."""
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        try:
            function(*map(str, arguments))
        except SystemExit as end:
            print(end.code)
    return out.getvalue()


def has(text, *wanted):
    assert all(w in text for w in wanted), f"{wanted} is not in: {text}"


def main(firmware):
    release.read_version()  # the real file
    firmware, github = pathlib.Path(firmware), GitHub()
    release.subprocess = types.SimpleNamespace(run=lambda command, **_: github(*command[1:]))
    os.environ["GITHUB_SHA"] = COMMIT
    with tempfile.TemporaryDirectory() as name:
        release.ROOT = folder = pathlib.Path(name)
        (folder / "VERSION").write_text("1.1.0\n")
        image, elf = firmware / "1.1.0.bin", folder / "first.elf"
        elf.write_bytes(b"elf")

        has(run(release.check), "is new")
        for broken in ("view", "create", "edit"):  # a second run after a break
            github.broken = broken
            has(run(release.publish, image, elf), "FAILED", "HTTP 502")
            assert not github.release or github.release["isDraft"]
        github.broken = None
        has(run(release.check), "is new")
        has(run(release.publish, image, elf), "is published as the release v1.1.0")
        assert not github.release["isDraft"]
        assert github.files == {"rmx_mower_autopilot-1.1.0.bin": image.read_bytes(), "rmx_mower_autopilot-1.1.0.elf": b"elf"}
        has(run(release.check), "FAILED", "published already")
        has(run(release.publish, image, elf), "already from this commit")
        os.environ["GITHUB_SHA"] = "d" * 40
        has(run(release.publish, image, elf), "FAILED", "Put a new one")

        github.release = None
        has(run(release.publish, firmware / "1.2.0.bin", elf), "FAILED", "the image has the version 1.2.0")
        has(run(release.publish, firmware / "gateway.bin", elf), "FAILED", "not a firmware of")
        assert github.release is None
        for wrong in ("1.0", "v1.0.0", "1.0.0-dev", ""):
            (folder / "VERSION").write_text(wrong)
            has(run(release.check), "FAILED", "three numbers")
    print("release: all passed")


if __name__ == "__main__":
    main(sys.argv[1])
