# UPL compiler — reproducible baseline

Recorded during Phase 0 (audit). Nothing in this file is estimated; every output below was produced on this machine on 2026-12-03. Audit commit `c749fd1c9103ec153801713353732d2f111a6c44`, branch `main`, working tree clean at the time of the run.

## 1. Build environment

| Tool | Version (actual output) |
|---|---|
| GCC | `gcc (Ubuntu 15.2.0-16ubuntu1) 15.2.0` |
| Flex | `2.6.4` (also a vendored copy under `.tools/usr/bin/flex`) |
| Bison | `3.8.2` (also a vendored copy under `.tools/usr/bin/bison`) |
| GNU Make | `4.4.1` |
| JDK | `openjdk version "25.0.5.1" 2026-11-17` |
| Python | `3.14.4` |
| PowerShell | `/snap/bin/pwsh` |
| Jasmin | `tools/jasmin.jar`, 2.4, present in the working copy and tracked by git |

`Makefile` prefers `.tools/usr/bin/{bison,flex}` when present, so the build used the vendored generators (the log lines show their absolute paths).

## 2. Commands executed

Run from the repository root unless a step says otherwise. Every command below was executed exactly as written.

```sh
make clean
make
make test
sh tests/codegen/run-tests.sh
sh tests/opt/run-tests.sh
pwsh -NoProfile -File tests/codegen/run-tests.ps1
pwsh -NoProfile -File tests/parser/run-tests.ps1 -Executable ./upl
```

Additional probes used for the audit (no source changed):

```sh
./upl -o /tmp/<dir> /tmp/<dir>/funcs.upl && java -cp /tmp/<dir>/jasmin Funcs
./upl --tac examples/functions.upl
./upl -O --tac examples/functions.upl
./upl --tac samples/valid.upl | diff -u samples/valid.tac -
./upl --tac samples/loops.upl | diff -u samples/loops.tac -
gcc ... -fsanitize=address,undefined -o /tmp/upl-asan/upl <sources>
ASAN_OPTIONS=detect_leaks=1 /tmp/upl-asan/upl <mode> <input>
```

## 3. Clean build

```text
$ make clean && make
PATH="/home/cank/Desktop/upl/.tools/usr/bin:$PATH" /home/cank/Desktop/upl/.tools/usr/bin/bison -Wall -d -o parser/parser.tab.c parser/parser.y
PATH="/home/cank/Desktop/upl/.tools/usr/bin:$PATH" M4="/home/cank/Desktop/upl/.tools/usr/bin/m4" /home/cank/Desktop/upl/.tools/usr/bin/flex -o scanner.c lexer/lexer.l
gcc -D_POSIX_C_SOURCE=200809L -std=c11 -Wall -Wextra -pedantic -Iparser -Idiag -Isemantic -Iinclude -o upl main.c parser/ast.c parser/parser.tab.c scanner.c diag/diag.c semantic/type.c semantic/symbol.c semantic/sema.c src/tac.c src/opt.c src/jasmin.c
build exit=0
```

No warning line was printed: the build is clean under `-Wall -Wextra -pedantic` with the vendored Bison and Flex.

## 4. Actual test results

| Suite | Command | Result | Exit status |
|---|---|---|---|
| All front-end and TAC cases | `make test` | `64 passed, 0 failed, 64 total` | 0 |
| JVM code generation, POSIX shell | `sh tests/codegen/run-tests.sh` | `22 passed, 0 failed` | 0 |
| JVM code generation, PowerShell | `pwsh -File tests/codegen/run-tests.ps1` | `22 passed, 0 failed` | 0 |
| Constant folding | `sh tests/opt/run-tests.sh` | `4 passed, 0 failed` | 0 |
| Parser smoke test, PowerShell | `pwsh -File tests/parser/run-tests.ps1 -Executable ./upl` | `FAIL valid/expressions.upl (exit 0)`, `1 parser case(s) failed.` | 1 |

Cases counted with `find tests/<suite> -name '*.upl' | wc -l`:

| Suite | Cases |
|---|---|
| `tests/lexical` | 6 |
| `tests/parser` | 13 |
| `tests/semantic` | 14 |
| `tests/symbol` | 1 |
| `tests/tac` | 4 |
| `tests/codegen` | 22 |
| `tests/opt` | 4 |
| **total** | **64** |

`make test` sees exactly these 64 files and requires exit status 1 only for cases under an `invalid/` directory, so it does not run `java` and does not compare any `.tac` file.

## 5. Known failing test

`tests/parser/run-tests.ps1` with `-Executable ./upl`:

```text
FAIL valid/expressions.upl (exit 0)
1 parser case(s) failed.
```

Cause: the pattern `Binary \(\+\)\s+left:` no longer matches, because `ast_print` now prints the node position before the children: `Binary (+) [2:22]`. The compiler output is correct; the assertion is stale. Without `-Executable`, the same script stops with `Parser executable not found: /home/cank/Desktop/upl/upl.exe`, which is its default on Windows only.

Everything else passes. No other failing test is known at this commit.

## 6. Additional baselines measured during the audit

- `-O` versus plain output over all 22 codegen tests: `0` mismatches.
- `samples/valid.tac` and `samples/loops.tac` still match `./upl --tac`: both `diff -q` calls silent.
- ASan + UBSan build (`-fsanitize=address,undefined`, `detect_leaks=1`), 73 inputs × 4 modes = 292 runs: 47 findings, every one in `-o` mode; the default, `--tac` and `-O --tac` modes produced no finding.
- Leak size for `tests/opt/constants.upl` with `-o`: `64 byte(s) leaked in 2 allocation(s)`; for `tests/semantic/valid/types.upl`: `416 byte(s) leaked in 6 allocation(s)`.
- `javap -c -p` on `out/jasmin/Valid.class` (generated from `examples/valid.upl` with `-o out`) disassembles the class and shows the bytecode produced without `javac`.

## 7. Reproduction instructions

```sh
git clone https://github.com/canknotcawh/upl
cd upl
git checkout c749fd1c9103ec153801713353732d2f111a6c44

# create tools/jasmin.jar unless the clone already has it (see tools/README.md)
# curl -L -o /tmp/jasmin-2.4.zip https://downloads.sourceforge.net/project/jasmin/jasmin/jasmin-2.4/jasmin-2.4.zip
# unzip -j /tmp/jasmin-2.4.zip jasmin-2.4/jasmin.jar -d tools/

make clean && make
make test
sh tests/codegen/run-tests.sh
sh tests/opt/run-tests.sh
```

For the `-o` probes, always run `upl` from the repository root, because `main.c` passes the relative path `tools/jasmin.jar` to `java`.

Optional leak baseline:

```sh
gcc -D_POSIX_C_SOURCE=200809L -std=c11 -Wall -Wextra -pedantic \
    -fsanitize=address,undefined -fno-omit-frame-pointer -g \
    -Iparser -Idiag -Isemantic -Iinclude \
    -o /tmp/upl-asan/upl main.c parser/ast.c parser/parser.tab.c scanner.c \
    diag/diag.c semantic/type.c semantic/symbol.c semantic/sema.c \
    src/tac.c src/opt.c src/jasmin.c
ASAN_OPTIONS=detect_leaks=1 /tmp/upl-asan/upl -o /tmp/o tests/opt/constants.upl
```

`valgrind` was not available on this machine, so no valgrind baseline exists.

## 8. What this baseline does not cover

- Windows-native behaviour (MSYS2) and `.exe` naming.
- Inputs outside the documented grammar (arrays, strings, `void`); they are not part of the language.
- Performance measurements; none are claimed.
- The JVM verifier beyond the classes produced by the 22 codegen cases and `examples/valid.upl`.
