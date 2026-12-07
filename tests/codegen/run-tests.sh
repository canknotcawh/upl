#!/bin/sh
set -u

root=$(cd "$(dirname "$0")/../.." && pwd) || exit 1
cd "$root" || exit 1

passed=0
failed=0

for source in tests/codegen/*.upl; do
    name=$(basename "$source" .upl)
    class=$(printf '%s' "$name" | sed 's/[^A-Za-z0-9_]//g')
    [ -n "$class" ] || class=UplProgram
    first=$(printf '%s' "$class" | cut -c1 | tr '[:lower:]' '[:upper:]')
    rest=$(printf '%s' "$class" | cut -c2-)
    class="$first$rest"
    case "$class" in
    [0-9]*) class="Upl$class" ;;
    esac

    temp=$(mktemp -d) || exit 1
    output=""
    status=1
    if "$root/upl" -o "$temp" "$source" >/dev/null 2>&1; then
        output=$(java -cp "$temp/jasmin" "$class" 2>/dev/null)
        status=$?
    fi

    expected=$(cat "tests/codegen/$name.expected")
    if [ "$status" -eq 0 ] && [ "$output" = "$expected" ]; then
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
