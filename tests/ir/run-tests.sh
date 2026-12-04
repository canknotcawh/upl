#!/bin/sh
# IR unit tests: the validator, the pass manager contracts and the dumps. The
# same runner compares `--dump-ir tac|cfg` with the existing `--tac` and
# `--dump-cfg` flags, and checks that `--dump-ir stack` is refused.
set -u

cd "$(dirname "$0")/../.." || exit 1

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

if ! cc -D_POSIX_C_SOURCE=200809L -std=c11 -Wall -Wextra -pedantic \
    -Iparser -Idiag -Isemantic -Iinclude \
    tests/ir/validate.c src/ir.c src/pass.c src/passes.c src/cfg.c src/tac.c src/opt.c \
    semantic/type.c diag/diag.c -o "$tmp/ir-tests" 2>"$tmp/cc.err"; then
    cat "$tmp/cc.err"
    fail "IR harness: build"
elif "$tmp/ir-tests"; then
    pass "IR harness"
else
    fail "IR harness"
fi

for input in tests/cfg/straight_line.upl tests/cfg/if_else.upl tests/cfg/loops.upl \
             tests/tac/expressions.upl; do
    [ -f "$input" ] || continue
    name=${input%.upl}
    if ! ./upl --dump-ir tac "$input" >"$tmp/tac.ir" 2>"$tmp/err"; then
        fail "$name: --dump-ir tac"
        continue
    fi
    if ! ./upl --tac "$input" >"$tmp/tac.flag" 2>>"$tmp/err"; then
        fail "$name: --tac"
        continue
    fi
    if ! diff -u "$tmp/tac.flag" "$tmp/tac.ir" >"$tmp/diff"; then
        cat "$tmp/diff"
        fail "$name: --dump-ir tac differs from --tac"
        continue
    fi
    if ! ./upl --dump-ir cfg "$input" >"$tmp/cfg.ir" 2>>"$tmp/err"; then
        fail "$name: --dump-ir cfg"
        continue
    fi
    if ! ./upl --dump-cfg "$input" >"$tmp/cfg.flag" 2>>"$tmp/err"; then
        fail "$name: --dump-cfg"
        continue
    fi
    if ! diff -u "$tmp/cfg.flag" "$tmp/cfg.ir" >"$tmp/diff"; then
        cat "$tmp/diff"
        fail "$name: --dump-ir cfg differs from --dump-cfg"
        continue
    fi
    pass "$name: IR dumps"
done

if ./upl --dump-ir stack tests/cfg/straight_line.upl >"$tmp/stack.out" 2>"$tmp/stack.err"; then
    fail "stack IR is refused"
elif ! grep -q "not implemented" "$tmp/stack.err"; then
    fail "stack IR message"
else
    pass "stack IR is refused"
fi

if ./upl --pass-stats -O tests/cfg/straight_line.upl >"$tmp/stats.out" 2>"$tmp/stats.err" &&
    grep -q "^pass fold-const: instructions=" "$tmp/stats.out"; then
    pass "--pass-stats"
else
    fail "--pass-stats"
fi

printf '%d passed, %d failed\n' "$passed" "$failed"
[ "$failed" -eq 0 ]
