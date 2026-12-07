# UPL Flex/Bison demo (C)

A small compiler for the UPL language in BTL01-2026 & BTL02-2026. It contains a Flex lexer, a Bison parser, C AST helpers, a scoped symbol table, a type checker, a three-address code (TAC) generator, and a Jasmin backend. It parses source, checks declarations and types, prints an AST (`--no-output`), generates TAC, optimizes it (constant folding, constant and copy propagation, common subexpression elimination, dead code elimination, selected with `-O0`/`-O1`/`-O2` or one pass at a time), and emits JVM bytecode that runs on a plain JDK without `javac`.

## How to run

Everything runs from the repository root, and there is nothing to install once
the build tools are present:

```sh
make                       # build ./upl, regenerating scanner.c and parser.tab.c
./upl examples/valid.upl   # compile one file into out/tac, out/jasmin and out/log
java -cp out/jasmin valid  # run the generated class (prints 4 and true)

./upl --no-output examples/valid.upl  # print the AST instead, writing no file
./upl --tac examples/valid.upl        # print the three-address code

make test                  # front-end regression suite (tests/run_tests.py)
make check                 # every suite, front-end to codegen to the output log
make clean                 # remove ./upl, scanner.c and parser/parser.tab.*
```

A compile takes one source file, writes its output and exits on its own: status
0 when the program compiled, non-zero when it was rejected. The output goes into
`out/` by default, beside the source with `--beside`, or into `DIR` with
`-o DIR`; `./upl --help` lists every option, and the sections below describe each
layout, the log format and the test suites in full. On Windows use `upl.exe`
wherever `./upl` appears, and run the shell suites through `pwsh`.

## Language features in this demo

- `begin ... end` program boundaries
- `int` and `bool` declarations, optionally initialized
- identifiers beginning with a letter, followed only by letters and optional trailing digits
- `+`, `-`, `*`, `/`, `%`, `>`, `>=`, `<`, `<=`, `==`, `!=`, `!`, `&&`, `||`; `* / %` bind more tightly than `+ -`, comparisons sit below arithmetic, `&&` below comparisons, and `||` is lowest
- parenthesized expressions
- `int`/`bool` functions with parameters, calls such as `add(2, 3)`, and `return` statements
- `if (...) then { ... }` and `if (...) then { ... } else { ... }`
- `do { ... } while (...);`
- C-style `for (init; condition; update) { ... }`
- `print(expression);`
- `//` and `/* ... */` comments
- line-aware lexical, syntax and semantic diagnostics with stable codes (`L*`, `S*`, `E*`, `W*`); parser recovery at semicolons
- definite assignment (`E13`), return-path checking (`E09`), and warnings for a shadowing declaration (`W01`) and an unreachable statement (`W03`)
- a scoped symbol table with JVM slot assignment, and a type checker covering declarations, assignments, conditions, calls, returns and 32-bit literal ranges (`E01`-`E12`)
- three-address code with temporaries and labels (`--tac`), and a Jasmin backend that writes `.j` and assembles `.class` (`-o DIR`, `--emit-j`)
- five optimization passes over the TAC, each usable alone with `--pass=NAME`: constant folding, constant propagation (data flow over the CFG), copy propagation, common subexpression elimination, and dead code elimination; `-O1` runs folding, `-O2` runs all five, and `-O` stays an alias for `-O1`
- a shared token, source-location, and AST interface described in `INTEGRATION_CONTRACT.md`

Booleans are a type in the assignment, which does not spell boolean literals; this demo spells them `true` and `false`. Comparisons, `!`, `&&` and `||` produce `bool` values syntactically, but the parser does not check types.

An assessment of this state and the phased plan for symbol tables, type checking, semantic diagnostics, three-address code, a second intermediate form, Jasmin bytecode, and user-defined functions are in [`doc/ROADMAP.md`](doc/ROADMAP.md).

## Build

Requirements: GCC, Flex, Bison, GNU Make, and a JDK (Java 8 or newer; tested with OpenJDK 25). On Windows, use an MSYS2 MinGW64 or UCRT64 terminal with these tools installed. Then run:

```sh
make
```

The build creates `upl` (or `upl.exe` under MinGW).

The backend uses the tracked Jasmin 2.4 assembler at `tools/jasmin.jar`. It locates the jar beside the `upl` executable, so compilation works from another current directory. Set `UPL_JASMIN_JAR` to override its location.

## Compile a file from the command line (assignment 02)

With one source file and no other argument, the compiler compiles the file,
writes its output into `out/` in the current directory, split by kind, and exits;
no interactive input is needed:

```sh
./upl test01.upl        # writes out/tac/test01.tac, out/jasmin/test01.j,
                        #        out/jasmin/test01.class and out/log/test01.log
java -cp out/jasmin test01
```

| Output | Contents |
| --- | --- |
| `out/tac/test01.tac` | three-address code |
| `out/jasmin/test01.j` | Jasmin assembly |
| `out/jasmin/test01.class` | Java bytecode whose class name is `test01` |
| `out/log/test01.log` | compilation log, UTF-8 JSON |

The four names come from the input file by replacing the extension, so
`dir/test02.upl` also produces `test02.*` under `out/`, wherever the source lives.
`out/` and its subdirectories are created when needed and reused between runs. A
class name cannot start with a digit, so a source file such as `1a.upl` gets the
class name `Upl1a`. The exit status is 0 for a successful compilation and
non-zero for a failed one. Only the log is written when the compilation fails,
and a phase that did not produce a result writes `null` in it. The default mode
prints nothing on success; use `--no-output` to see the AST on the terminal.

Pass `--beside` when the four files have to sit next to the source, which is the
layout the assignment describes and the one that makes `java -cp .` work:

```sh
./upl --beside test01.upl   # writes test01.tac, test01.j, test01.class, test01.log
java -cp . test01
```

The `.log` file is JSON with five fields:

| Field | Contents |
| --- | --- |
| `source` | input file name |
| `status` | `success` or `failed` |
| `errors` | list of `{"code": ..., "line": ..., "message": ...}` |
| `symbols` | `{"id": "v1", "name": "x", "type": "int", "scope": "S0", "line": 2}`, or `null` when no table was built |
| `tac` | list of four-element quadruples `[op, arg1, arg2, result]`, or `null` |

Error codes are `LEX` (lexical), `SYN` (syntax), `AST` (AST construction), `SEM`
(semantic), `TAC` (intermediate code), `JVM` (bytecode generation), `OPT`
(optimization) and `OTH` (anything else). `line` is 1-based, or `null` when the
position is unknown. Semantic analysis collects multiple errors, so one log lists
them all, and a program rejected there still reports the symbol table it built:

```json
{
  "source": "test02.upl",
  "status": "failed",
  "errors": [
    {"code": "SEM", "line": 3, "message": "undeclared identifier 'y'"},
    {"code": "SEM", "line": 4, "message": "cannot assign 'bool' to int variable 'x'"}
  ],
  "symbols": [
    {"id": "v1", "name": "x", "type": "int", "scope": "S0", "line": 2}
  ],
  "tac": null
}
```

`--no-output` runs the same front-end checks and prints the AST without writing
any file. `-o DIR` writes the same four kinds under `DIR` instead of `out` and
additionally dumps `DIR/ast/<Name>.ast`; its class name keeps the older
capitalised form, so `examples/valid.upl` gives `DIR/jasmin/Valid.class`.
`--beside` is the fourth layout and only works in the batch mode: it cannot be
combined with `-o`, `--emit-j`, `--pass-stats`, `--no-output` or an IR dump option
(`--tac`, `--dump-cfg`, `--dump-ir`), and it writes the same four kinds without
subdirectories, beside the input.

## Run examples

```sh
./upl examples/valid.upl
./upl examples/invalid.upl
./upl examples/declarations_and_expressions.upl
./upl examples/conditionals.upl
./upl examples/loops.upl
./upl examples/comments_and_names.upl
./upl examples/functions.upl
./upl examples/arithmetic.upl
./upl examples/invalid_identifier.upl
```

The valid examples cover declarations, operator precedence and parentheses, comparisons, nested `if/then/else`, `do/while`, `for`, comments, identifier rules, function definitions with calls and recursion. With `--no-output` every AST node is printed with its source position as `[line:column]`. `invalid.upl` shows syntax errors; `invalid_identifier.upl` shows the lexer rejecting an identifier with digits before a later letter. By default the program compiles into `out/` and prints nothing; `--beside` writes the four files next to the source instead, `--no-output` checks the program and prints the AST, `--tac` prints the TAC instead, and `-o DIR` emits JVM bytecode into `DIR` and assembles it.

On Windows, use `upl.exe` in place of `./upl` if needed. The invalid example demonstrates line-numbered diagnostics.

## Generate compiler output

Build the compiler first:

```sh
make
```

Given a UPL source file, the compiler can show each intermediate form or write JVM output:

```sh
# Show three-address code (TAC) in the terminal
./upl --tac examples/arithmetic.upl

# Show the JVM-oriented Stack IR
./upl --dump-ir stack examples/arithmetic.upl

# Write Jasmin assembly only
./upl --emit-j -o out examples/arithmetic.upl
# Output: out/jasmin/Arithmetic.j

# Write Jasmin and assemble it into a JVM class
./upl -o out examples/arithmetic.upl
# Outputs: out/ast/Arithmetic.ast, out/tac/Arithmetic.tac,
#          out/jasmin/Arithmetic.j, out/jasmin/Arithmetic.class
#          and out/log/Arithmetic.log

# Run the generated class
java -cp out/jasmin Arithmetic
```

The output root has four subdirectories, one per kind: `ast/` for the AST dump, `tac/` for TAC, `jasmin/` for `.j` and `.class` files, and `log/` for the JSON compilation log `DIR/log/<Name>.log`. The class name is derived from the source filename (`arithmetic.upl` becomes `Arithmetic`). The Jasmin assembler must be available at `tools/jasmin.jar` beside `upl`, or set `UPL_JASMIN_JAR` to its path. The Java command runs the generated class; `javac` is not used.

To inspect how optimization changes TAC or generated output, pass an optimization level before the source file:

```sh
./upl -O0 --tac examples/arithmetic.upl  # no optimization
./upl -O1 --tac examples/arithmetic.upl  # constant folding
./upl -O2 --tac examples/arithmetic.upl  # all optimization passes
./upl -O2 -o out examples/arithmetic.upl
```

## Command line

```sh
./upl [--dump-sym] [--tac] [--dump-cfg] [--dump-ir KIND] [--pass-stats] [-O|-O0|-O1|-O2] [--pass=NAME] [-o DIR] [--emit-j] [--no-output] [--beside] [--help] [source.upl]
```

- `--dump-sym` prints the symbol table built by `semantic/`: each scope with its functions and variables, their types, JVM local slots, and declaration positions.
- `--tac` prints the three-address code instead of the AST.
- `--dump-ir KIND` prints a deterministic IR dump: `tac`, `cfg`, or `stack`. `--tac` and `--dump-cfg` are the same as `--dump-ir tac` and `--dump-ir cfg`, and `tests/ir/run-tests.sh` diffs them.
- `--pass-stats` prints one line per executed pass: `pass NAME: instructions=A->B removed=R folded=F temps=A->B blocks=A->B changed=C`. The counts are IR elements, not timings; `tests/optimization/run-tests.sh` checks that two `-O2` runs print the same lines.
- `--dump-cfg` prints the control-flow graph of the code as Graphviz DOT instead of the AST: one basic block per node, labelled with its quads and terminator, and an edge per successor labelled `true`, `false`, `goto` or `fallthrough`. A block no path reaches is drawn with `style=dashed`.
- `-O0` runs no pass, `-O1` folds constants in the TAC before it is printed or emitted, and `-O2` runs folding, constant propagation, copy propagation, CSE and DCE in that order. A folded constant temporary is replaced at its uses and the assignment that only defined it is removed; a temporary assigned inside `&&` or `||` is left alone because it is assigned twice. `-O` is kept as an alias for `-O1`, so the existing `tests/opt/` goldens are unchanged.
- `--pass=NAME` runs exactly the named passes in command-line order and overrides the level; it can be repeated up to eight times. The names are `fold-const`, `const-prop`, `copy-prop`, `cse` and `dce`; an unknown name is an error with exit status 2. Optimizations never remove `print`, a call or the division in `x / 0`, which must still throw, and `doc/OPTIMIZATION_DESIGN.md` gives the correctness argument for each pass.
- `-o DIR` writes `DIR/ast/<Name>.ast`, `DIR/tac/<Name>.tac`, `DIR/jasmin/<Name>.j`, assembles `DIR/jasmin/<Name>.class` and writes `DIR/log/<Name>.log`; the class name comes from the source file name, with the first character uppercased and every character outside `[A-Za-z0-9_]` dropped (`examples/valid.upl` gives `Valid`). The directories are created if needed.
- `--emit-j` stops after writing the `.j` file and does not assemble it.
- `--beside` writes `<name>.tac`, `<name>.j`, `<name>.class` and `<name>.log` in the directory of the input file, with no subdirectories, and prints nothing; with `./upl test01.upl` in place, `java -cp . test01` then runs the class. A source such as `1a.upl` still gets the class name `Upl1a`, and its files are named after that class. It only applies to the batch mode, and combining it with `-o`, `--emit-j`, `--pass-stats`, `--no-output` or an IR dump option is a usage error with exit status 2. `tests/output/run_tests.py` checks this layout and runs the class with `java -cp .`.
- `--no-output` keeps the default output files off disk, for a check that should not write `out/`; printing and exit status are unchanged.

```sh
./upl --tac examples/valid.upl
./upl --dump-cfg tests/cfg/if_else.upl | dot -Tsvg -o if_else.svg
./upl -o out examples/valid.upl
java -cp out/jasmin Valid
javap -c -v out/jasmin/Valid.class
```

The last two commands run the generated class and disassemble it; `javap` must show the `.limit stack`/`.limit locals` values that `upl` wrote, and no `javac` is involved. Diagnostics use stable codes (`L*` lexical, `S*` syntax, `E*` semantic) and quote the offending source line.

## Test

```sh
make test
```

`tests/run_tests.py` walks every `tests/**/*.upl` case. A case inside an `invalid/` directory must be rejected with exit status 1; every other case must be accepted. Optional sidecars next to a case: `<case>.expect` holds one assertion per line (`text` must appear, `!text` must not appear, `re:PATTERN` must match), `<case>.out` holds the exact expected stdout, and `<case>.args` passes extra arguments such as `--dump-sym`.

`tests/codegen/` holds programs with their expected program output in `<name>.expected`. Each pair is compiled into its own temporary directory, run with `java`, and diffed, printing one `PASS <name>` or `FAIL <name>` line per test and a final `<n> passed, <m> failed` line:

```sh
sh tests/codegen/run-tests.sh
```

On Windows with PowerShell (or with `pwsh` on Linux):

```powershell
pwsh -File tests/codegen/run-tests.ps1
```

Both scripts exit with status 1 when a test fails. They need `tools/jasmin.jar` and the `upl` binary, and run from the repository root.

`tests/semantic/` groups the checker cases by rule: `definite_assignment/`, `return_analysis/`, `scope/`, `functions/` and `integer/`. A case under an `invalid/` directory must be rejected.

`tests/runtime/integer/` compiles each case twice, plain and with `-O`, runs both classes with `java`, and compares the output with `<name>.expected`; a case with `<name>.throws` must instead fail in both modes with that exception text:

```sh
sh tests/runtime/run-tests.sh
```

`tests/cfg/` holds programs with the DOT the dumper writes in `<name>.dot`, and one case that must be rejected because UPL has no `break` or `continue`. The runner also checks the DOT syntax (this machine has no Graphviz, so `tests/cfg/check_dot.py` parses the subset the dumper writes) and runs a C harness that exercises every validator rule, including an unreachable block and a graph with two functions:

```sh
sh tests/cfg/run-tests.sh
```

`tests/ir/` holds the IR unit tests: the validator, the pass manager contracts, the pass statistics and the dumps, including the check that `--dump-ir tac|cfg` equals `--tac`/`--dump-cfg` and that `--dump-ir stack` is refused:

```sh
sh tests/ir/run-tests.sh
```

`tests/optimization/` is the equivalence suite. Every case is compiled plain, with `-O0`, `-O1`, `-O2` and with each pass alone, and each class is run: stdout and exit status must match `<name>.expected`, or `<name>.throws` must appear in the failure. It also diffs before/after TAC goldens in `tests/optimization/ir/`, checks that pass statistics are reproducible, and runs eight deterministic generated programs from `tests/optimization/generate.py` against their unoptimized output:

```sh
sh tests/optimization/run-tests.sh
```

`tests/output/` checks the assignment-02 command-line contract: each case is compiled with no option but the source path, the four output files must appear under `out/tac`, `out/jasmin` and `out/log` (and nowhere beside the source), the log is validated as JSON (status, error codes and lines, symbols, quadruples), the class must be named after the file, and successful cases are run with `java -cp out/jasmin`. One case is compiled again with `--beside`: the four files must land beside the source, `out/` must not be created, and `java -cp .` must run the class:

```sh
python3 tests/output/run_tests.py
```

`make check` runs the eight suites in order:

```sh
make check
```

`tests/opt/` holds constant-folding cases: `<name>.upl`, the program output in `<name>.expected`, the TAC before optimizing in `<name>.tac`, and the TAC after `-O` in `<name>.opt.tac`. Each case is compiled both ways, so the diff on `<name>.tac`/`<name>.opt.tac` also shows exactly what `-O` changed, and the program is run both ways to show its output does not change:

```sh
sh tests/opt/run-tests.sh
```

## Source files

- `lexer/lexer.l`: Flex token rules and comment handling
- `parser/parser.y`: Bison grammar and AST construction actions
- `parser/ast.h`, `parser/ast.c`: AST representation, printing, and cleanup
- `main.c`: command line, parse result reporting, TAC and backend wiring
- `diag/diag.c`: shared diagnostics with stable codes, counts, source line echo
- `semantic/symbol.c`: scoped symbol table, per-method slot assignment, AST annotation
- `semantic/flow.c`: definite assignment, return-path analysis and unreachable warnings
- `include/tac.h`, `src/tac.c`: three-address code (`Operand`, `Quad`, `TacProgram`) and `--tac`
- `include/opt.h`, `src/opt.c`: constant folding and constant-temporary replacement (`-O`)
- `include/cfg.h`, `src/cfg.c`: control-flow graph over the TAC, its validator, and the DOT exporter (`--dump-cfg`)
- `include/ir.h`, `src/ir.c`: the shared IR control-flow semantics, the TAC validator and the IR dumps (`--dump-ir`)
- `include/pass.h`, `src/pass.c`: the pass interface, its contract checks, statistics and the level pipelines (`--pass-stats`)
- `src/passes.c`: the five optimization passes, the pass registry and the level pipelines (`-O`, `--pass`)
- `include/jasmin.h`, `src/jasmin.c`: Jasmin emitter and assembler call (`-o DIR`, `--emit-j`), and the class naming rules
- `include/uplog.h`, `src/uplog.c`: the JSON compilation log (`<input>.log`), its error codes and symbol/TAC serialisation
- `examples/`: valid and invalid UPL programs
- `samples/`: `valid` and `loops` as `.upl`, `.tac`, `.j` and `.class`
- `doc/`: roadmap, integration contract, grammar notes, `RUN.md` (how to run and where the output files go), `report-tac-backend.md`, and the optimization design and results documents
- `tests/parser/`: accepted/rejected parser inputs and a PowerShell smoke-test script
- `tests/codegen/`: end-to-end programs with expected output and two runners
- `tests/opt/`: constant-folding cases with the TAC before and after `-O`
- `tests/cfg/`: DOT goldens, a `break`/`continue` guard, a DOT syntax checker and the validator harness
- `tests/ir/`: IR validator, pass manager, statistics and dump equivalence tests
- `tests/optimization/`: equivalence cases, before/after IR goldens and the deterministic generator
- `tests/output/`: assignment-02 cases for the default output files and the JSON log
- `tests/runtime/`: integer programs whose output is compared between plain and `-O` runs
- `tests/run_tests.py`: portable regression runner used by `make test`

The assignment sheet does not define a concrete `for` syntax; this demo adopts the common C-style form shown above. The grammar also follows the assignment's sample by requiring braces around `if`, loop, and `for` bodies.
