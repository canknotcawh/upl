#!/usr/bin/env python3
"""Assignment 02: command-line compilation and the JSON compilation log.

Each case under ``tests/output/cases`` is copied into a temporary directory and
compiled with ``upl <case>.upl`` and no other option, so the compiler must write
its output under ``out/`` in the current directory: ``out/tac``, ``out/jasmin``
and ``out/log``. The log is parsed as JSON and checked field by field, and a
successful case is assembled and run with ``java -cp out/jasmin <name>``.

One case is also compiled with ``--beside``, which must put the four files next
to the source so that ``java -cp . <name>`` runs the class.

Usage:
    python3 tests/output/run_tests.py
"""

import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
BINARY = ROOT / ("upl.exe" if sys.platform.startswith("win") else "upl")
CASES = Path(__file__).resolve().parent / "cases"


def compile_case(directory, name, options=()):
    return subprocess.run(
        [str(BINARY), *options, str(directory / (name + ".upl"))],
        cwd=str(directory),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )


def outputs(directory, name):
    out = directory / "out"
    return {
        "tac": out / "tac" / (name + ".tac"),
        "j": out / "jasmin" / (name + ".j"),
        "class": out / "jasmin" / (name + ".class"),
        "log": out / "log" / (name + ".log"),
    }


def read_log(directory, name):
    path = outputs(directory, name)["log"]
    if not path.is_file():
        raise AssertionError(f"out/log/{name}.log was not written")
    return json.loads(path.read_text(encoding="utf-8"))


def java_output(directory, name, class_path):
    """Run the generated class; None when this machine has no java."""
    java = shutil.which("java")
    if java is None:
        return None
    result = subprocess.run(
        [java, "-cp", class_path, name],
        cwd=str(directory),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    if result.returncode != 0:
        return ("<failed>", result.stderr.strip())
    return (result.stdout.strip(), "")


def expect(problems, condition, message):
    if not condition:
        problems.append(message)


def check_success_files(problems, directory, name):
    for kind, path in outputs(directory, name).items():
        if not path.is_file():
            problems.append(f"missing out/{path.parent.name}/{path.name}")
    for suffix in (".tac", ".j", ".class", ".log"):
        stray = directory / (name + suffix)
        if stray.is_file():
            problems.append(f"{stray.name} was written beside the source instead of under out/")


def check_test01(directory, name):
    problems = []
    result = compile_case(directory, name)
    expect(problems, result.returncode == 0,
           f"compiling {name}.upl exited {result.returncode}, expected 0")
    check_success_files(problems, directory, name)

    log = read_log(directory, name)
    expect(problems, log.get("source") == name + ".upl", f"source is {log.get('source')!r}")
    expect(problems, log.get("status") == "success", f"status is {log.get('status')!r}")
    expect(problems, log.get("errors") == [], f"errors is {log.get('errors')!r}")

    symbols = log.get("symbols") or []
    names = [entry.get("name") for entry in symbols]
    expect(problems, names == ["x", "y"], f"symbol names {names!r}, expected ['x', 'y']")
    expect(problems, [entry.get("id") for entry in symbols] == ["v1", "v2"],
           f"symbol ids {[entry.get('id') for entry in symbols]!r}, expected ['v1', 'v2']")
    if symbols:
        first = symbols[0]
        shape = (first.get("type"), first.get("scope"), first.get("line"))
        expect(problems, shape == ("int", "S0", 2), f"first symbol {shape!r}, expected int/S0/2")

    tac = log.get("tac") or []
    expected = [["ASSIGN", 2, None, "v1"], ["ASSIGN", 3, None, "v2"]]
    expect(problems, tac[:2] == expected, f"first quads {tac[:2]!r}, expected {expected!r}")
    expect(problems, [quad[0] for quad in tac] == ["ASSIGN", "ASSIGN", "ADD", "PRINT"],
           f"quad ops {[quad[0] for quad in tac]!r}")
    if len(tac) == 4:
        expect(problems, tac[2][1:3] == ["v1", "v2"], f"ADD operands {tac[2][1:3]!r}")
        expect(problems, tac[3][1] == tac[2][3], "PRINT must print the ADD result")

    text = outputs(directory, name)["tac"].read_text(encoding="utf-8")
    expect(problems, "print" in text and "=" in text, f"{name}.tac has no TAC: {text!r}")
    assembly = outputs(directory, name)["j"].read_text(encoding="utf-8")
    expect(problems, f".class public {name}" in assembly,
           f"{name}.j does not declare the class {name}")

    output = java_output(directory, name, str(directory / "out" / "jasmin"))
    if output is not None:
        expect(problems, output == ("5", ""), f"running {name} gave {output!r}, expected '5'")
    return problems


def check_beside(directory, name):
    """`--beside` writes the four files next to the source, as the assignment asks."""
    problems = []
    result = compile_case(directory, name, ["--beside"])
    expect(problems, result.returncode == 0,
           f"--beside exited {result.returncode}, expected 0")

    for suffix in (".tac", ".j", ".class", ".log"):
        path = directory / (name + suffix)
        if not path.is_file():
            problems.append(f"--beside did not write {path.name} beside the source")
    expect(problems, not (directory / "out").exists(), "--beside must not create out/")

    log_path = directory / (name + ".log")
    if log_path.is_file():
        log = json.loads(log_path.read_text(encoding="utf-8"))
        expect(problems, log.get("status") == "success",
               f"--beside log status is {log.get('status')!r}")

    output = java_output(directory, name, ".")
    if output is not None:
        expect(problems, output == ("5", ""),
               f"`java -cp . {name}` gave {output!r}, expected '5'")
    return problems


def check_functions(directory, name):
    problems = []
    result = compile_case(directory, name)
    expect(problems, result.returncode == 0,
           f"compiling {name}.upl exited {result.returncode}, expected 0")
    check_success_files(problems, directory, name)

    log = read_log(directory, name)
    expect(problems, log.get("status") == "success", f"status is {log.get('status')!r}")

    symbols = log.get("symbols") or []
    by_name = {entry.get("name"): entry for entry in symbols}
    expect(problems, "twice" in by_name, f"symbols {[entry.get('name') for entry in symbols]!r}")
    if "twice" in by_name:
        function = by_name["twice"]
        expect(problems, function.get("id", "").startswith("f"),
               f"function id {function.get('id')!r} should start with 'f'")
    if "n" in by_name:
        parameter = by_name["n"]
        expect(problems, parameter.get("scope") != "S0",
               f"parameter scope {parameter.get('scope')!r} should not be the global S0")

    tac = log.get("tac") or []
    calls = [quad for quad in tac if quad[0] == "CALL"]
    expect(problems, bool(calls) and calls[0][1] == "twice", f"CALL quads {calls!r}")
    expect(problems, all(len(quad) == 4 for quad in tac), "every quad must have four elements")

    output = java_output(directory, name, str(directory / "out" / "jasmin"))
    if output is not None:
        expect(problems, output == ("42", ""), f"running {name} gave {output!r}, expected '42'")
    return problems


def check_failure(directory, name, code):
    problems = []
    result = compile_case(directory, name)
    expect(problems, result.returncode != 0,
           f"{name}.upl was accepted, expected a failed compilation")

    log = read_log(directory, name)
    expect(problems, log.get("source") == name + ".upl", f"source is {log.get('source')!r}")
    expect(problems, log.get("status") == "failed", f"status is {log.get('status')!r}")
    expect(problems, log.get("tac") is None, f"tac is {log.get('tac')!r}, expected null")

    errors = log.get("errors") or []
    expect(problems, bool(errors), "errors must not be empty")
    codes = sorted({error.get("code") for error in errors})
    expect(problems, codes == [code], f"error codes {codes!r}, expected [{code!r}]")
    for error in errors:
        expect(problems, set(error) == {"code", "line", "message"},
               f"error {error!r} must have exactly code, line and message")

    files = outputs(directory, name)
    for kind in ("tac", "j", "class"):
        expect(problems, not files[kind].is_file(),
               f"out/{files[kind].parent.name}/{files[kind].name} must not exist after a failed compilation")
    return problems, log


def check_semantic(directory, name):
    problems, log = check_failure(directory, name, "SEM")
    errors = log.get("errors") or []
    if errors:
        expect(problems, errors[0].get("line") == 3,
               f"first error line {errors[0].get('line')!r}, expected 3")
    expect(problems, len(errors) >= 2, f"{len(errors)} semantic error(s) reported, expected 2")
    symbols = log.get("symbols") or []
    expect(problems, any(entry.get("name") == "x" for entry in symbols),
           "the symbol table must keep the declared variable x")
    return problems


def check_syntax(directory, name):
    problems, log = check_failure(directory, name, "SYN")
    expect(problems, log.get("symbols") is None,
           "no symbol table exists before semantic analysis, so symbols must be null")
    return problems


def check_lexical(directory, name):
    problems, log = check_failure(directory, name, "LEX")
    expect(problems, log.get("symbols") is None, "symbols must be null after a lexical error")
    errors = log.get("errors") or []
    if errors:
        expect(problems, errors[0].get("line") == 3,
               f"first error line {errors[0].get('line')!r}, expected 3")
    return problems


def main():
    if not BINARY.is_file():
        print(f"error: {BINARY.name} not found; run `make` first", file=sys.stderr)
        return 2

    # (label, case under cases/, check)
    checks = [
        ("test01", "test01", check_test01),
        ("test01 --beside", "test01", check_beside),
        ("functions", "functions", check_functions),
        ("invalid/test02", "invalid/test02", check_semantic),
        ("invalid/syntax", "invalid/syntax", check_syntax),
        ("invalid/lexical", "invalid/lexical", check_lexical),
    ]

    failures = 0
    temp = Path(tempfile.mkdtemp(prefix="upl-output-"))
    try:
        for label, case, check in checks:
            directory = temp / label.replace("/", "-").replace(" ", "-")
            directory.mkdir(parents=True, exist_ok=True)
            source = CASES / (case + ".upl")
            shutil.copyfile(source, directory / source.name)
            try:
                problems = check(directory, source.stem)
            except (AssertionError, json.JSONDecodeError) as error:
                problems = [str(error)]
            if problems:
                failures += 1
                print(f"FAIL {label}")
                for problem in problems:
                    print(f"     {problem}")
            else:
                print(f"ok   {label}")
    finally:
        shutil.rmtree(temp, ignore_errors=True)

    passed = len(checks) - failures
    print(f"\n{passed} passed, {failures} failed, {len(checks)} total")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
