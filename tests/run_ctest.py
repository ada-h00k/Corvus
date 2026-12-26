#!/usr/bin/env python3
"""Run every selected Qt test and fail on errors, crashes or sanitizer reports.

Usage: tests/run_ctest.py <build-dir> [extra ctest arguments...]
"""

import os
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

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
        if not os.path.isfile(junit):
            print(output)
            print("::error::ctest did not write a JUnit report")
            return 1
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
    print(f"tests: {expected}, failed: {len(failures)}")
    if failures:
        print("::error::failed tests: " + ", ".join(sorted(failures)))
    if crashed:
        print("::error::crash or sanitizer report: " + ", ".join(crashed))
    if len(cases) != expected:
        print(f"::error::junit report covers {len(cases)} of {expected} tests")
        return 1
    return 1 if (result.returncode or failures or crashed) else 0


if __name__ == "__main__":
    sys.exit(main())
