#!/bin/sh
set -u

root=$(cd "$(dirname "$0")/../.." && pwd) || exit 1
cd "$root" || exit 1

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

passed=0
failed=0

for source in tests/opt/*.upl; do
    name=$(basename "$source" .upl)
    class=$(class_name "$name")
    temp=$(mktemp -d) || exit 1
    ok=1

    "$root/upl" --tac "$source" >"$temp/before.tac" 2>/dev/null || ok=0
    "$root/upl" -O --tac "$source" >"$temp/after.tac" 2>/dev/null || ok=0
    cmp -s "$temp/before.tac" "tests/opt/$name.tac" || ok=0
    cmp -s "$temp/after.tac" "tests/opt/$name.opt.tac" || ok=0

    plain=""
    plain_status=1
    opt=""
    opt_status=1
    if "$root/upl" -o "$temp/plain" "$source" >/dev/null 2>&1; then
        plain=$(java -cp "$temp/plain/jasmin" "$class" 2>/dev/null)
        plain_status=$?
    fi
    if "$root/upl" -O -o "$temp/opt" "$source" >/dev/null 2>&1; then
        opt=$(java -cp "$temp/opt/jasmin" "$class" 2>/dev/null)
        opt_status=$?
    fi

    expected=$(cat "tests/opt/$name.expected")
    if [ "$plain_status" -ne 0 ] || [ "$opt_status" -ne 0 ] ||
        [ "$plain" != "$expected" ] || [ "$opt" != "$expected" ]; then
        ok=0
    fi

    if [ "$ok" -eq 1 ]; then
        echo "PASS $name"
        passed=$((passed + 1))
    else
        echo "FAIL $name"
        failed=$((failed + 1))
    fi
    rm -rf "$temp"
done

echo "$passed passed, $failed failed"
[ "$failed" -eq 0 ]
