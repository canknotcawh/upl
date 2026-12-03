# UPL Flex/Bison demo (C)

A small compiler for the UPL language in BTL01-2026. It contains a Flex lexer, a Bison parser, C AST helpers, a scoped symbol table, a type checker, a three-address code (TAC) generator, and a Jasmin backend. It parses source, checks declarations and types, prints an AST, generates TAC, folds constants in it, and emits JVM bytecode that runs on a plain JDK without `javac`.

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
- constant folding over the TAC (`-O`): folds constant arithmetic and comparisons, and replaces a temporary that is defined once and always holds a constant with that constant
- a shared token, source-location, and AST interface described in `INTEGRATION_CONTRACT.md`

Booleans are a type in the assignment, which does not spell boolean literals; this demo spells them `true` and `false`. Comparisons, `!`, `&&` and `||` produce `bool` values syntactically, but the parser does not check types.

An assessment of this state and the phased plan for symbol tables, type checking, semantic diagnostics, three-address code, a second intermediate form, Jasmin bytecode, and user-defined functions are in [`doc/ROADMAP.md`](doc/ROADMAP.md).

## Build

Requirements: GCC, Flex, Bison, GNU Make, and a JDK (Java 8 or newer; tested with OpenJDK 25). On Windows, use an MSYS2 MinGW64 or UCRT64 terminal with these tools installed. Then run:

```sh
make
```

The build creates `upl` (or `upl.exe` under MinGW).

The backend also needs the Jasmin 2.4 assembler at `tools/jasmin.jar`; it is not committed. `tools/README.md` gives the download command and the SHA-256 of `jasmin-2.4.zip`, and `make` does not fetch it.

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

The valid examples cover declarations, operator precedence and parentheses, comparisons, nested `if/then/else`, `do/while`, `for`, comments, identifier rules, function definitions with calls and recursion. Every AST node is printed with its source position as `[line:column]`. `invalid.upl` shows syntax errors; `invalid_identifier.upl` shows the lexer rejecting an identifier with digits before a later letter. By default the program prints the AST; `--tac` prints the TAC instead, and `-o DIR` emits JVM bytecode and assembles it.

On Windows, use `upl.exe` in place of `./upl` if needed. The invalid example demonstrates line-numbered diagnostics.

## Command line

```sh
./upl [--dump-sym] [--tac] [--dump-cfg] [-O] [-o DIR] [--emit-j] [--help] [source.upl]
```

- `--dump-sym` prints the symbol table built by `semantic/`: each scope with its functions and variables, their types, JVM local slots, and declaration positions.
- `--tac` prints the three-address code instead of the AST.
- `--dump-cfg` prints the control-flow graph of that code as Graphviz DOT instead of the AST: one basic block per node, labelled with its quads and terminator, and an edge per successor labelled `true`, `false`, `goto` or `fallthrough`. Combine it with `--tac` to print both. A block no path reaches is drawn with `style=dashed`. Function bodies are not in the TAC yet (see `doc/CFG_DESIGN.md`), so the graph holds the program's main code.
- `-O` folds constants in the TAC before it is printed or emitted. A folded constant temporary is replaced at its uses and the assignment that only defined it is removed; a temporary assigned inside `&&` or `||` is left alone because it is assigned twice.
- `-o DIR` writes `DIR/<Name>.j` and assembles `DIR/<Name>.class`; the class name comes from the source file name, with the first character uppercased and every character outside `[A-Za-z0-9_]` dropped (`examples/valid.upl` gives `Valid`). The directory is created if it does not exist.
- `--emit-j` stops after writing the `.j` file and does not assemble it.

```sh
./upl --tac examples/valid.upl
./upl --dump-cfg tests/cfg/if_else.upl | dot -Tsvg -o if_else.svg
./upl -o out examples/valid.upl
java -cp out Valid
javap -c -v out/Valid.class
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

`make check` runs the five suites in order:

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
- `include/jasmin.h`, `src/jasmin.c`: Jasmin emitter and assembler call (`-o DIR`, `--emit-j`)
- `examples/`: valid and invalid UPL programs
- `samples/`: `valid` and `loops` as `.upl`, `.tac`, `.j` and `.class`
- `doc/`: roadmap, integration contract, grammar notes, and `report-tac-backend.md`
- `tests/parser/`: accepted/rejected parser inputs and a PowerShell smoke-test script
- `tests/codegen/`: end-to-end programs with expected output and two runners
- `tests/opt/`: constant-folding cases with the TAC before and after `-O`
- `tests/cfg/`: DOT goldens, a `break`/`continue` guard, a DOT syntax checker and the validator harness
- `tests/runtime/`: integer programs whose output is compared between plain and `-O` runs
- `tests/run_tests.py`: portable regression runner used by `make test`

The assignment sheet does not define a concrete `for` syntax; this demo adopts the common C-style form shown above. The grammar also follows the assignment's sample by requiring braces around `if`, loop, and `for` bodies.
