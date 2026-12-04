#!/usr/bin/env python3
"""Write deterministic pseudo-random UPL programs for optimization testing.

The seed is fixed per program, so the same directory is produced on every run
and a failure can be reproduced. The programs stay inside the constructs the
compiler lowers to bytecode: no functions, no division by zero, and every
variable is initialized before it is read.
"""

import random
import sys
from pathlib import Path

PROGRAMS = 8


def program(seed):
    rng = random.Random(seed)
    a = rng.randint(-30, 30)
    b = rng.randint(-9, 9) or 3
    c = rng.randint(1, 9)
    big = rng.choice([46341, 100000, 2147483647])
    lines = [
        "begin",
        "    int a = %d;" % a,
        "    int b = %d;" % b,
        "    int c = %d;" % c,
        "    int sum = a + b * c;",
        "    print(sum);",
        "    bool less = a < b;",
        "    bool same = a == b;",
        "    print(less);",
        "    print(less || same);",
        "    print(less && same);",
        "    int big = %d;" % big,
        "    print(big * c);",
        "    int acc = 0;",
        "    if (a > b) then {",
        "        acc = a - b;",
        "    } else {",
        "        acc = b - a;",
        "    }",
        "    print(acc);",
        "    int i = 0;",
        "    do {",
        "        acc = acc + (a + i * b) % c;",
        "        i = i + 1;",
        "    } while (i < 4);",
        "    print(acc);",
        "    int k = 0;",
        "    for (int j = 0; j < 3; j = j + 1) {",
        "        k = k + j;",
        "        acc = acc + k;",
        "    }",
        "    print(k);",
        "    print(acc);",
        "    int copy1 = acc;",
        "    int copy2 = copy1;",
        "    int twice = copy2 + copy2;",
        "    print(twice);",
        "    int dup1 = a + b;",
        "    int dup2 = b + a;",
        "    print(dup1 - dup2);",
        "end",
    ]
    return "\n".join(lines) + "\n"


def main(argv):
    if len(argv) != 2:
        print("usage: generate.py DIR", file=sys.stderr)
        return 2
    directory = Path(argv[1])
    directory.mkdir(parents=True, exist_ok=True)
    for index in range(PROGRAMS):
        (directory / ("generated%d.upl" % index)).write_text(program(1000 + index), encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
