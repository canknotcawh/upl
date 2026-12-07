#!/bin/sh
# CFG tests: DOT goldens, the break/continue guard, DOT syntax, and the
# validator harness. Needs the `upl` binary built from the repository root.
set -u

cd "$(dirname "$0")/../.." || exit 1

UPL=./upl
passed=0
failed=0
tmp=$(mktemp -d)

trap 'rm -rf "$tmp"' EXIT INT TERM

pass() {
    printf 'PASS %s\n' "$1"
    passed=$((passed + 1))
}

fail() {
    printf 'FAIL %s\n' "$1"
    failed=$((failed + 1))
}

for input in $(find tests/cfg -name '*.upl' | sort); do
    name=${input%.upl}
    case "$input" in
    */invalid/*)
        # UPL has no break or continue; the construct must be rejected, not
        # silently dropped.
        if "$UPL" --no-output "$input" >/dev/null 2>&1; then
            fail "$name: accepted an invalid program"
        else
            pass "$name"
        fi
        continue
        ;;
    esac
    if ! "$UPL" --dump-cfg "$input" >"$tmp/out.dot" 2>"$tmp/err"; then
        fail "$name: --dump-cfg failed: $(head -1 "$tmp/err")"
        continue
    fi
    if ! diff -u "$name.dot" "$tmp/out.dot" >"$tmp/diff"; then
        cat "$tmp/diff"
        fail "$name: DOT differs"
        continue
    fi
    if ! python3 tests/cfg/check_dot.py "$tmp/out.dot"; then
        fail "$name: DOT syntax"
        continue
    fi
    pass "$name"
done

if ! cc -D_POSIX_C_SOURCE=200809L -std=c11 -Wall -Wextra -pedantic \
    -Iparser -Idiag -Isemantic -Iinclude \
    tests/cfg/validate.c src/cfg.c src/ir.c src/tac.c semantic/type.c diag/diag.c \
    -o "$tmp/validate" 2>"$tmp/cc.err"; then
    cat "$tmp/cc.err"
    fail "validator harness: build"
elif "$tmp/validate"; then
    pass "validator harness"
else
    fail "validator harness"
fi

printf '%d passed, %d failed\n' "$passed" "$failed"
[ "$failed" -eq 0 ]
