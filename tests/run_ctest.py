#!/usr/bin/env python3
"""Run the headless Qt test suite and decide whether this build regressed.

ctest's own exit status cannot be the gate: a handful of tests already fail on
main before the Rust migration, because the runner has no audio device, no
session portal and few fonts. This script keeps those apart from anything new,
and fails on a sanitizer report or a crash no matter which test produced it.

Usage: tests/run_ctest.py <build-dir> [extra ctest arguments...]
"""

import os
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

# Failing on main as well (verified against a checkout of the C++ code with
# these very test files), so they cannot gate a merge yet. They still run, and
# a crash or sanitizer report in them fails the build.
KNOWN_FAILURES = {
    "gui_integration",
    "chatview",
    "safety_change",
    "group_window",
    "alerts",
    "media_gallery",
    "attachment_safety",
    "receipt_typing",
    "message_styles",
}

# Anything a sanitizer or the kernel prints when the process dies. The build
# under test is compiled with AddressSanitizer in the second CI job.
CRASH_MARKERS = (
    "AddressSanitizer",
    "LeakSanitizer",
    "UndefinedBehaviorSanitizer",
    "runtime error:",
    "Exception: SegFault",
    "Exception: SubprocessAborted",
    "Exception: Illegal",
)


def count_tests(build_dir, extra):
    out = subprocess.run(
        ["ctest", "--test-dir", build_dir, "-N", *extra],
        capture_output=True,
        text=True,
    ).stdout
    for line in out.splitlines():
        if line.startswith("Total Tests:"):
            return int(line.split(":", 1)[1].strip())
    return -1


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    build_dir = sys.argv[1]
    extra = sys.argv[2:]
    expected = count_tests(build_dir, extra)
    if expected <= 0:
        print("::error::ctest found no tests to run")
        return 1

    with tempfile.TemporaryDirectory() as tmp:
        junit = os.path.join(tmp, "ctest.xml")
        result = subprocess.run(
            [
                "ctest",
                "--test-dir",
                build_dir,
                "--output-on-failure",
                "-j1",
                "--output-junit",
                junit,
                *extra,
            ],
            capture_output=True,
            text=True,
        )
        output = result.stdout + result.stderr
        with open(junit, "rb") as handle:
            report = ET.parse(handle).getroot()

    print(output)

    cases = list(report.iter("testcase"))
    failures = [
        case.get("name")
        for case in cases
        if any(child.tag in ("failure", "error") for child in case)
    ]

    crashed = [marker for marker in CRASH_MARKERS if marker in output]
    unexpected = sorted(set(failures) - KNOWN_FAILURES)
    known = sorted(set(failures) & KNOWN_FAILURES)

    print("--- test summary ---------------------------------------------")
    print(f"tests: {expected}, failed: {len(failures)}, "
          f"known failures: {len(known)}, new failures: {len(unexpected)}")
    if known:
        print("known failures (also fail on main): " + ", ".join(known))
    if unexpected:
        print("::error::tests that must not fail: " + ", ".join(unexpected))
    if crashed:
        print("::error::crash or sanitizer report: " + ", ".join(crashed))
    if len(cases) != expected:
        print(f"::error::junit report covers {len(cases)} of {expected} tests")
        return 1
    return 1 if (unexpected or crashed) else 0


if __name__ == "__main__":
    sys.exit(main())
