#!/bin/sh
# Optimization tests. Every case is compiled without optimization, with each
# pass on its own, and with -O0/-O1/-O2; each class is run and its output and
# exit status are compared. Also: before/after IR goldens, reproducible pass
# statistics, and deterministic generated programs.
set -u

root=$(cd "$(dirname "$0")/../.." && pwd) || exit 1
cd "$root" || exit 1

tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT INT TERM

passed=0
failed=0

pass() {
    printf 'PASS %s\n' "$1"
    passed=$((passed + 1))
}

fail() {
    printf 'FAIL %s\n' "$1"
    failed=$((failed + 1))
}

class_name() {
    class=$(printf '%s' "$1" | sed 's/[^A-Za-z0-9_]//g')
    [ -n "$class" ] || class=UplProgram
    first=$(printf '%s' "$class" | cut -c1 | tr '[:lower:]' '[:upper:]')
    rest=$(printf '%s' "$class" | cut -c2-)
    class="$first$rest"
    case "$class" in
    [0-9]*) class="Upl$class" ;;
    esac
    printf '%s' "$class"
}

# configs: label:arguments. -O is -O1, so it is covered by the O1 entry.
CONFIGS="O0:-O0 O1:-O1 O2:-O2 fold:--pass=fold-const const:--pass=const-prop copy:--pass=copy-prop cse:--pass=cse dce:--pass=dce"

# compile_and_run SOURCE LABEL ARGS... ; sets OUT and STATUS, writes stderr to $tmp/java.err
compile_and_run() {
    source=$1
    label=$2
    shift 2
    dir="$tmp/build-$label"
    rm -rf "$dir"
    if ! ./upl "$@" -o "$dir" "$source" >/dev/null 2>"$tmp/compile.err"; then
        OUT=""
        STATUS=99
        return 1
    fi
    OUT=$(java -cp "$dir/jasmin" "$class" 2>"$tmp/java.err")
    STATUS=$?
    return 0
}

for source in tests/optimization/cases/*.upl; do
    name=$(basename "$source" .upl)
    class=$(class_name "$name")
    throws="tests/optimization/cases/$name.throws"
    expected=""
    [ -f "tests/optimization/cases/$name.expected" ] && expected=$(cat "tests/optimization/cases/$name.expected")
    case_ok=1
    detail=""

    for config in $CONFIGS; do
        label=${config%%:*}
        args=${config#*:}
        # shellcheck disable=SC2086
        if ! compile_and_run "$source" "$label" $args; then
            case_ok=0
            detail="$label: compile failed: $(head -1 "$tmp/compile.err")"
            break
        fi
        if [ -f "$throws" ]; then
            pattern=$(cat "$throws")
            if [ "$STATUS" -eq 0 ] || ! grep -q "$pattern" "$tmp/java.err"; then
                case_ok=0
                detail="$label: expected $pattern, status $STATUS"
                break
            fi
        elif [ "$STATUS" -ne 0 ] || [ "$OUT" != "$expected" ]; then
            case_ok=0
            detail="$label: status $STATUS, output [$OUT], expected [$expected]"
            break
        fi
    done

    if [ "$case_ok" -eq 1 ]; then
        pass "$name"
    else
        fail "$name: $detail"
    fi
done

# Before/after IR goldens: <name>.upl, <name>.pass, <name>.before, <name>.after.
for source in tests/optimization/ir/*.upl; do
    name=${source%.upl}
    ir_pass=$(cat "$name.pass")
    ./upl --tac "$source" >"$tmp/before" 2>"$tmp/err"
    ./upl --pass="$ir_pass" --tac "$source" >"$tmp/after" 2>>"$tmp/err"
    if diff -u "$name.before" "$tmp/before" >"$tmp/diff" &&
        diff -u "$name.after" "$tmp/after" >"$tmp/diff"; then
        pass "ir/$(basename "$name")"
    else
        cat "$tmp/diff"
        fail "ir/$(basename "$name")"
    fi
done

# Statistics must be reproducible and name every pass of -O2.
./upl -O2 --pass-stats --tac tests/optimization/cases/loop_sum.upl >"$tmp/stats1" 2>"$tmp/err"
./upl -O2 --pass-stats --tac tests/optimization/cases/loop_sum.upl >"$tmp/stats2" 2>>"$tmp/err"
if diff -u "$tmp/stats1" "$tmp/stats2" >"$tmp/diff" && [ "$(grep -c '^pass ' "$tmp/stats1")" -eq 5 ]; then
    pass "statistics are reproducible"
else
    cat "$tmp/diff"
    fail "statistics are reproducible"
fi

# Generated programs: the plain class is the reference for every configuration.
if ! python3 tests/optimization/generate.py "$tmp/generated" 2>"$tmp/err"; then
    fail "generated programs: generator"
else
    for source in "$tmp/generated"/*.upl; do
        name=$(basename "$source" .upl)
        class=$(class_name "$name")
        reference=""
        reference_status=1
        if ! compile_and_run "$source" "ref-$name"; then
            fail "$name: compile failed"
            continue
        fi
        reference=$OUT
        reference_status=$STATUS
        gen_ok=1
        for config in $CONFIGS; do
            label=${config%%:*}
            args=${config#*:}
            # shellcheck disable=SC2086
            if ! compile_and_run "$source" "$label-$name" $args; then
                gen_ok=0
                break
            fi
            if [ "$STATUS" -ne "$reference_status" ] || [ "$OUT" != "$reference" ]; then
                gen_ok=0
                break
            fi
        done
        if [ "$gen_ok" -eq 1 ]; then
            pass "generated/$name"
        else
            fail "generated/$name ($label)"
        fi
    done
fi

printf '%d passed, %d failed\n' "$passed" "$failed"
[ "$failed" -eq 0 ]
