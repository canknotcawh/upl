#!/usr/bin/env python3
"""Regression runner for the UPL front-end.

Every ``.upl`` file below ``tests/`` is a case. A case whose parent directory is
named ``invalid`` must be rejected (exit status 1); any other case must be
accepted (exit status 0).

Optional sidecar files next to a case:

    <case>.expect   one assertion per line, matched against stdout+stderr
                    ``text``      the text must appear
                    ``!text``     the text must NOT appear
                    ``re:PATTERN``  the regular expression must match
    <case>.out      the exact expected stdout
    <case>.args     extra command-line arguments, e.g. ``--dump-sym``

Usage:
    python3 tests/run_tests.py [substring-filter]
"""

import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BINARY = ROOT / ("upl.exe" if sys.platform.startswith("win") else "upl")
TESTS = ROOT / "tests"


def discover(hint):
    cases = sorted(TESTS.rglob("*.upl"))
    if hint:
        cases = [case for case in cases if hint in case.as_posix()]
    return cases


def read_assertions(path):
    return [line.rstrip("\r") for line in path.read_text(encoding="utf-8").splitlines() if line.strip()]


def must_fail(case):
    return "invalid" in case.parent.parts


def extra_args(case):
    sidecar = case.with_suffix(".args")
    if not sidecar.is_file():
        return []
    return sidecar.read_text(encoding="utf-8").split()


def check_output(case, stdout, combined):
    problems = []

    sidecar = case.with_suffix(".expect")
    if sidecar.is_file():
        for line in read_assertions(sidecar):
            if line.startswith("re:"):
                pattern = line[3:]
                if not re.search(pattern, combined):
                    problems.append(f"missing pattern /{pattern}/")
            elif line.startswith("!"):
                text = line[1:]
                if text in combined:
                    problems.append(f"unexpected text: {text!r}")
            elif line not in combined:
                problems.append(f"missing text: {line!r}")

    golden = case.with_suffix(".out")
    if golden.is_file():
        expected = golden.read_text(encoding="utf-8")
        if stdout != expected:
            problems.append("stdout does not match " + golden.relative_to(ROOT).as_posix())

    return problems


def run_case(case):
    result = subprocess.run(
        # --no-output keeps the default-mode files out of the test tree; the
        # front-end checks and the stdout goldens are unchanged.
        [str(BINARY), "--no-output", *extra_args(case), str(case)],
        cwd=str(ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    combined = result.stdout + result.stderr
    problems = []

    failure_expected = must_fail(case)
    if failure_expected and result.returncode == 0:
        problems.append("expected the compiler to reject this file, but it exited 0")
    if not failure_expected and result.returncode != 0:
        problems.append(f"expected exit status 0, got {result.returncode}")

    problems.extend(check_output(case, result.stdout, combined))
    return problems


def main(argv):
    if not BINARY.is_file():
        print(f"error: {BINARY.name} not found; run `make` first", file=sys.stderr)
        return 2

    hint = argv[1] if len(argv) > 1 else None
    cases = discover(hint)
    if not cases:
        print("error: no test cases matched", file=sys.stderr)
        return 2

    failed = 0
    for case in cases:
        problems = run_case(case)
        name = case.relative_to(TESTS).as_posix()
        if problems:
            failed += 1
            print(f"FAIL {name}")
            for problem in problems:
                print(f"     {problem}")
        else:
            print(f"ok   {name}")

    passed = len(cases) - failed
    print(f"\n{passed} passed, {failed} failed, {len(cases)} total")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
