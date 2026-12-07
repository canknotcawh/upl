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

for source in tests/runtime/integer/*.upl; do
    name=$(basename "$source" .upl)
    class=$(class_name "$name")
    temp=$(mktemp -d) || exit 1
    ok=1

    plain=""
    plain_status=1
    opt=""
    opt_status=1
    if "$root/upl" -o "$temp/plain" "$source" >/dev/null 2>&1; then
        plain=$(java -cp "$temp/plain/jasmin" "$class" 2>"$temp/plain.err")
        plain_status=$?
    fi
    if "$root/upl" -O -o "$temp/opt" "$source" >/dev/null 2>&1; then
        opt=$(java -cp "$temp/opt/jasmin" "$class" 2>"$temp/opt.err")
        opt_status=$?
    fi

    throws="tests/runtime/integer/$name.throws"
    if [ -f "$throws" ]; then
        pattern=$(cat "$throws")
        if [ "$plain_status" -eq 0 ] || [ "$opt_status" -eq 0 ] ||
            ! grep -q "$pattern" "$temp/plain.err" ||
            ! grep -q "$pattern" "$temp/opt.err"; then
            ok=0
        fi
    else
        expected=$(cat "tests/runtime/integer/$name.expected")
        if [ "$plain_status" -ne 0 ] || [ "$opt_status" -ne 0 ] ||
            [ "$plain" != "$expected" ] || [ "$opt" != "$expected" ]; then
            ok=0
        fi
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
