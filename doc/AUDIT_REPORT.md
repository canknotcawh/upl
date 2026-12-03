# UPL compiler — Phase 0 audit report

- Repository: `https://github.com/canknotcawh/upl` (`origin`), branch `main`
- Audited commit: `c749fd1c9103ec153801713353732d2f111a6c44`
- Working tree at audit time: clean (`git status --short` printed nothing)
- Method: read every source module, then build and run the compiler. A claim marked *(verified)* names the command whose output is quoted; a claim marked *(inspection)* comes from reading the code only.
- No implementation file was modified. The only outputs are `doc/AUDIT_REPORT.md`, `doc/BASELINE.md`, `doc/TECHNICAL_DEBT.md`.

Hand-written code is about 2.7k lines across `main.c`, `parser/`, `lexer/`, `diag/`, `semantic/`, `include/`, `src/`; `wc -l` over those files plus the generated `parser/parser.tab.c` totals 5372 lines.

---

## 1. Current architecture

```
 source.upl
    │
    ▼  lexer/lexer.l (Flex 2.6.4)
 tokens, yylloc, lexical diagnostics L01–L04
    │
    ▼  parser/parser.y (Bison 3.8.2)
 Ast (kind, text, integer, line, col, sym, scope, left/middle/right/next)
 syntax diagnostics S01–S05, recovery at ';'
    │
    ├─► ast_print (default output)
    │
    ▼  semantic/symbol.c  (symbol_build: two passes, scope tree, JVM slots)
        semantic/type.c   (type algebra, TY_ERROR poison)
        semantic/sema.c   (sema_check: E01–E12)
    │
    ▼  src/tac.c  (tac_generate: flat TacProgram, main body only)
        src/opt.c  (tac_optimize: -O, folding + constant temps, main body only)
    │
    ▼  src/jasmin.c  (jasmin_emit: two passes, main method only)
        tools/jasmin.jar  (external, through system())
    │
    ▼  <Name>.class
```

| Stage | Files | Interface | Notes |
|---|---|---|---|
| Lexer | `lexer/lexer.l` | `parser.tab.h`, `yylloc`, `diag.h` | `YY_USER_ACTION` counts `scan_line`/`scan_column`; `yylineno` is unused |
| Parser, AST | `parser/parser.y`, `parser/ast.[ch]` | `Ast`, `ast_root` | `%destructor` frees `<text>` and `<node>`; `ast_make` copies `text` |
| Diagnostics | `diag/diag.[ch]` | `diag_error`, `diag_warning`, `diag_note`, `diag_summary` | file-static counters and cached source lines |
| Symbols | `semantic/symbol.[ch]` | `Scope`, `Sym`, `Param`, `scope_*`, `symbol_build` | scope tree, per-method `next_slot`, 97 hash buckets |
| Types | `semantic/type.[ch]` | `Type`, `type_of_binary`, `type_of_unary` | `TY_ERROR` stops cascades |
| Semantics | `semantic/sema.c` | `sema_check` | two passes; `current_return`/`in_function` are file-static |
| TAC | `include/tac.h`, `src/tac.c` | `TacProgram`, `Quad`, `Operand`, `tac_generate/tac_print/tac_free` | one flat program; function definitions are skipped |
| Optimizer | `include/opt.h`, `src/opt.c` | `tac_optimize` | one entry point, two internal loops, in place |
| Backend | `include/jasmin.h`, `src/jasmin.c` | `jasmin_emit`, `jasmin_assemble`, `jasmin_class_name` | emits `main` only; assembles through `system()` |

Dependencies point one way: `src/jasmin.c` reads `TacProgram` and no AST or symbol structure, and `src/opt.c` reads `TacProgram` only *(inspection: `include/jasmin.h` includes only `tac.h`; `src/jasmin.c` calls no `ast_*` or `scope_*` function)*.

The documented target architecture is different: `doc/ROADMAP.md` §4/§10 and the TAC/backend section of `doc/INTEGRATION_CONTRACT.md` (lines 152–262) describe `ir/tac.[ch]` with `TacFunc`, `--dump-tac`, `--dump-ir`, `--run-tac`, `ir/linear.c`, `backend/jasmin.c` and `--emit-jasmin -o FILE`. None of those paths, flags or types exist (F-06).

---

## 2. Verified implemented features

| Feature | Evidence |
|---|---|
| Tokens for the whole operator set, `true`/`false`, `return` | `tests/lexical/valid/operators.upl` passes in `make test` (64/64) |
| Identifier rule (`a1b` rejected, `begin2` accepted) | `int a1b = 0;` gives exactly one `L02` and no `S*` *(verified)* |
| Source positions on tokens and AST nodes | `Identifier (precedence) [2:9]`, `Binary (+) [2:22]` *(verified)* |
| Lexical diagnostics are not duplicated | `int a = 1 @ 2;` gives one `L01` and `0 syntax error(s)` *(verified)* |
| Unterminated comment reported at its opening | `L04` at `2:1` for `/* oops` *(verified)* |
| Literal range at the lexer (`L03`) and the checker (`E12`) | `9223372036854775808` gives `L03`; `2147483648` gives `E12` *(verified)* |
| Syntax recovery, several diagnostics per file | `tests/parser/invalid/multiple_errors.upl` passes; rule `items: items error ';'` *(inspection)* |
| Functions, parameters, calls, recursion, `return` | `tests/parser/valid/functions.upl` accepted; `E06`, `E07`, `E08`, `E11` cases pass |
| Precedence and short-circuit shape in TAC | `tests/codegen/logic*.upl`, `tests/opt/logic.*` |
| Scope tree, JVM slots, `--dump-sym` | prints `scope program (depth 0)`, `var a : int slot 0 [2:9]`, nested `scope block (depth 1)` *(verified)* |
| Type checking `E01`–`E12` without cascades | 14 `tests/semantic/invalid/*` cases; `print(unknown + 1 * 2)` gives one `E01` |
| TAC for the main body, golden compared | `samples/valid.tac` and `samples/loops.tac` match `./upl --tac` *(verified by `diff -q`)* |
| Constant folding and constant-temp replacement (`-O`) | `tests/opt/` 4/4; `print(2147483647 + 1)` becomes `print -2147483648` |
| Java 32-bit wrap in folding | `2147483647 + 1` prints `-2147483648` with and without `-O` *(verified)* |
| Division by zero and `INT_MIN / -1` are not folded | `1 / 0` stays `t0 = 1 / 0` with `-O`; `INT_MIN / -1` stays `t3 = m@0 / -1` *(verified)* |
| `-O` preserves program output | all 22 codegen cases compared plain against `-O`: 0 mismatches *(verified)* |
| Jasmin emission, class naming, measured limits | `.limit stack 2`, `.limit locals 15` for `examples/valid.upl`; `javap -c -p` disassembles the class *(verified)* |
| Backend asserts an empty operand stack | `generate()` reports `J08` otherwise *(inspection)* |
| End-to-end JVM execution | `tests/codegen/run-tests.sh` 22/22 and `run-tests.ps1` 22/22 *(verified)* |
| Clean build | `make clean && make` exits 0 with no warning line *(verified)* |

---

## 3. Partially implemented features

| Feature | Works | Does not work |
|---|---|---|
| Return analysis (`E09`) | rejects a function whose last statement is not `return` | rejects `return 1; print(2);` too, and never reports `W03` for the dead statement (F-09) |
| TAC generation | every statement of the main body | function bodies produce no quads (F-02) |
| Optimizer | folding and constant-temp replacement in the main body | no function bodies, no other pass, no pass structure (F-02, F-17) |
| Jasmin backend | `main` with arithmetic, comparisons, branches, calls, print | no method per function, so every call is a dangling `invokestatic` (F-01) |
| Diagnostics | lexical, syntax and semantic codes with positions | `diag_warning` is declared, defined and never called, so `W01`–`W03` do not exist (F-08) |
| Contracts | lexer/parser part matches the code | TAC/backend part describes a removed design (F-06) |
| Test infrastructure | 64 cases through `make test` | `make test` never runs the JVM and never compares a `.tac`; `tests/tac/expected/*.tac` has no reader (F-10) |

---

## 4. Missing features

Confirmed by inspecting the tree and by `./upl --help`:

- Function-level TAC and method emission (`TacProgram` has no function list; `jasmin_emit` writes one method).
- Basic blocks and a control-flow graph (no `linear.*`, no block or edge type).
- Data-flow analysis: definite assignment, liveness, reachability.
- A second intermediate representation (stack IR) and `--dump-ir`.
- A TAC interpreter (`--run-tac`) to cross-check the JVM.
- `--dump-ast` (the AST prints by default; the flag is a usage error) and `--max-errors`.
- Warnings `W01` shadowing, `W02` unused variable, `W03` unreachable code, promised by `doc/ROADMAP.md` §8.
- Any method for the `invokestatic` the backend already emits (F-01).

Investigated and found present, contrary to what a first reading of the roadmap suggests:

- Symbol table, scope management and slot assignment: `semantic/symbol.c`.
- Type checking with a poison type: `semantic/type.c`, `semantic/sema.c`.
- Function parsing, calls and recursion: the grammar plus the two-pass `sema_check`, which makes forward calls legal.
- TAC representation, one optimization pass, error handling and source locations: present, with the limits above.
- Backend stack/local accounting: a simulated stack in the first emission pass plus `generate()`'s depth assertion.

---

## 5. File-level findings

| File:line | Finding | Severity |
|---|---|---|
| `src/tac.c:299` | `if (item->kind == AST_FUNC) continue;` — function bodies never reach TAC | Critical (F-01) |
| `src/jasmin.c:434,447` | `reset()` runs twice on one `Emit`; the first pass's maps are wiped by `memset` at line 365 and never freed | High (F-03) |
| `main.c:58` | `jasmin_assemble(j_path, out_dir, "tools/jasmin.jar")` — jar path is relative to the working directory | High (F-04) |
| `src/opt.c` | two loops over one flat program; no notion of a function or of a pass | High (F-02, F-17) |
| `semantic/sema.c:140–160` | `ends_with_return` inspects the last statement only; `W03` is absent | Medium (F-09) |
| `semantic/sema.c:10–11` | `current_return` and `in_function` are file-static, so the checker is not reentrant | Low |
| `semantic/symbol.c` | `scope_define` reports `E02` and still inserts the duplicate; a failed `dup_name` can leave `sym->name == NULL`, which a later `strcmp` dereferences | Low (allocation failure only) |
| `semantic/symbol.c` | `scope_create` appends a child by walking siblings and `ast_append` walks to the tail: both O(n²) | Low |
| `diag/diag.c:105` | `diag_warning` has no caller, so no warning is reachable | Medium (F-08) |
| `diag/diag.c` (`diag_summary`) | prints `Parse failed:` for semantic-only failures; no `--max-errors` cap | Medium (F-13) |
| `parser/parser.y:245` | `syntax_code()` matches Bison's English message text; the `yychar == INVALID` suppression works | Low |
| `lexer/lexer.l` | `%option yylineno` is declared while positions come from `scan_line` | Low |
| `parser/ast.c` | `ast_append` is O(n²); `ast_print` and `symbol_print` write to `stdout` only | Low |
| `Makefile` | `test` runs `tests/run_tests.py` only; nothing runs `tests/codegen` or `tests/opt`; no `-Werror` | Medium (F-10) |
| `tests/parser/run-tests.ps1:13` | AST regex predates the `[line:col]` suffix, so `valid/expressions.upl` fails | Medium (F-11) |
| `tests/run_tests.py` | accepts `.expect`, `.out`, `.args`; never compares `.tac` and never runs `java` | Medium (F-10) |
| `doc/INTEGRATION_CONTRACT.md:152–262` | describes `ir/tac.[ch]`, `TacFunc`, `--dump-tac`, `--run-tac`, `--emit-jasmin -o FILE`; none exist | High (F-06) |
| `doc/ROADMAP.md` | §1 says `make` is broken and no semantic/TAC layer exists; §4/§10/§12 list a different target tree and “34 ca” | High (F-06) |
| `tools/README.md` | says `tools/jasmin.jar` “is not committed”, but `git ls-files tools` lists it | Medium (F-12) |
| `out/`, `samples/` | `.class` and `.j` products are tracked (`git ls-files out samples`) | Medium (F-12) |
| `tests/tac/expected/*.tac` | four golden files that no script reads | Medium (F-10) |

---

## 6. Findings by severity, with evidence

### Critical

**F-01 — Function definitions are never lowered, so any call fails on the JVM while `upl` reports success.**

*(inspection)* `src/tac.c:299` skips every `AST_FUNC`, so a function body never becomes quads, and `src/jasmin.c` emits exactly one method, `main`. *(verified)* For a program with `int add(int a, int b) { return a + b; }` and `print(add(2, 3));`:

```text
$ ./upl -o /tmp/upl-audit2/f1 /tmp/upl-audit2/funcs.upl
Generated: /tmp/upl-audit2/f1/Funcs.class        # printed by jasmin, not by upl
compile exit=0
$ grep -c "^.method" /tmp/upl-audit2/f1/Funcs.j
1
$ grep invokestatic /tmp/upl-audit2/f1/Funcs.j
    invokestatic Funcs/add(II)I
$ java -cp /tmp/upl-audit2/f1 Funcs
Exception in thread "main" java.lang.NoSuchMethodError: 'int Funcs.add(int, int)'
	at Funcs.main(Funcs.j)
```

`examples/functions.upl`, which the README lists as a supported example, fails the same way: `NoSuchMethodError: 'int Functions.fib(int)'` *(verified)*. No codegen test contains a function definition, so the suites stay green.

### High

**F-02 — `--tac` and `-O` silently describe a partial program.** *(verified)* `./upl --tac examples/functions.upl` prints only the call sites:

```text
    param 10
    t0 = call fib, 1
    print t0
```

No `fib`, `add` or `isSmall` body appears, and `-O --tac` prints exactly the same bytes, because the optimizer only sees the main body. Nothing in the output marks that functions were dropped.

**F-03 — `-o` leaks the measurement pass on every run.** *(verified)* An ASan + UBSan build with `detect_leaks=1`, over 292 runs (73 inputs × 4 modes), produced 47 findings, all in `-o` mode and none in the default, `--tac` or `-O --tac` modes. The stack names the module:

```text
Direct leak of 32 byte(s) in 1 object(s) allocated from:
    #1 grow_map src/jasmin.c:76
    #2 map_slot src/jasmin.c:93
    #3 var_slot src/jasmin.c:115
    #4 store_operand src/jasmin.c:156
    #5 gen_quad src/jasmin.c:290
    #6 generate src/jasmin.c:356
    #7 jasmin_emit src/jasmin.c:435
    #8 emit_program main.c:54
```

`jasmin_emit` calls `reset(&gen, p, name, NULL)` for the measurement pass (line 434) and then `reset(&gen, p, name, out)` (line 447), whose `memset(gen, 0, sizeof(*gen))` (line 365) discards the first pass's maps; `release()` at line 451 frees only the second pass's maps. The leak grows with the program: `64 byte(s) in 2 allocation(s)` for `tests/opt/constants.upl`, `416 byte(s) in 6 allocation(s)` for `tests/semantic/valid/types.upl`.

**F-04 — `-o` works only when the working directory is the repository root.** *(verified)* From `/tmp`:

```text
$ cd /tmp && /home/cank/Desktop/upl/upl -o /tmp/upl-audit6/nx /tmp/upl-audit6/l01.upl
Error: Unable to access jarfile tools/jasmin.jar
exit=2
```

The only message comes from the child `java`; `upl` prints nothing, and exit status 2 is also what CLI misuse returns, so a caller cannot tell the two apart. `emit_program` returns 2 on this path (`main.c:58`).

**F-05 — No control-flow graph, no data-flow analysis, no second IR, no TAC interpreter.** *(inspection)* The tree has no `linear.*`, no block or edge type, no `--dump-ir` and no `--run-tac`; `./upl --help` lists only `--dump-sym`, `--tac`, `-O`, `-o`, `--emit-j`, `--help` *(verified)*. The items the phase brief asks about — basic blocks, CFG, data-flow, IR abstraction, optimization pass architecture — do not exist: the optimizer is one function with two loops over one array. `--dump-ast` is missing too, although `doc/ROADMAP.md` §4 lists it (`./upl --dump-ast examples/valid.upl` prints the usage line and exits 2, *(verified)*).

**F-06 — Contracts and roadmap describe an architecture that was replaced.** *(verified)* `grep -n "dump-tac|run-tac|emit-jasmin|TacFunc|ir/linear"` matches `doc/INTEGRATION_CONTRACT.md` lines 152–262 and many lines of `doc/ROADMAP.md`, for example `ir/tac.[ch]`, `TacFunc`, `--dump-tac`, `--run-tac`, `--emit-jasmin -o FILE`, `backend/jasmin.[ch]`, `ir/linear.c`. The code has `include/tac.h` and `src/tac.c` with a flat `TacProgram`, plus `--tac`, `-O`, `-o DIR`. `doc/ROADMAP.md` §1 still says `make` is broken and that no semantic or TAC layer exists, while `make` succeeds and 64 tests pass. Two people following the contract would code against interfaces that do not exist.

### Medium

**F-07 — A read of an uninitialized local silently yields 0, and no definite-assignment analysis exists.** *(verified)*

```text
$ ./upl -o /tmp/upl-audit2/f3 uninit.upl     # begin int x; print(x); end
compile exit=0
$ java -cp /tmp/upl-audit2/f3 Uninit
0
```

`gen_decl` emits `x = 0` for a declaration without initializer (`src/tac.c`). The behaviour is defined but undocumented in `README.md` and `doc/grammar.md`, and no `W02` exists to flag a variable the programmer forgot to set.

**F-08 — The warning channel is dead; `W01`–`W03` do not exist.** *(verified)* `grep -rn diag_warning` finds only `diag/diag.h:18` and `diag/diag.c:105`; there is no caller. A block-local variable that shadows an outer one is accepted silently (`--dump-sym` shows both, exit 0), and a statement after `return` is accepted without a diagnostic.

**F-09 — `E09` relies on a last-statement heuristic, so it rejects some valid functions.** *(verified)*

```text
$ ./upl unreach.upl
unreach.upl:3:9: error [E09]: function 'ok' does not end with a return statement
Parse failed: 0 lexical error(s), 0 syntax error(s), 1 semantic error(s).
```

for `int ok() { return 1; print(2); }`, which returns on every path and leaves only dead code after the `return`. `doc/ROADMAP.md` §7 documents the heuristic, but the compiler has no reachability analysis to soften it and no `W03` to point at the dead statement, so the user sees only a misleading error.

**F-10 — Test infrastructure does not verify the code generation it ships.** *(verified)* `make test` runs `tests/run_tests.py` only, and that script reads `.expect`, `.out` and `.args` and checks the exit status; it never runs `java` and never compares a `.tac`. So:

- `tests/tac/expected/*.tac` (4 files) have no reader (`grep -rn "tests/tac" --include=*.py --include=*.sh --include=*.ps1 --include=Makefile` matches nothing).
- `make test` cannot detect F-01: all 22 codegen cases pass on exit status alone, and the only test that runs the JVM lives in `tests/codegen/run-tests.sh`, outside `make test`.
- The TAC goldens in `tests/opt/` are checked only by `tests/opt/run-tests.sh`, which `make test` does not call.

**F-11 — The PowerShell parser runner is stale and fails.** *(verified)* With `-Executable ./upl`, `tests/parser/run-tests.ps1` prints `FAIL valid/expressions.upl (exit 0)` and `1 parser case(s) failed.` Its pattern expects `Binary (+) left:` while the printer writes `Binary (+) [2:22]` before `left:`, because positions were added to every node and the regex was not updated. Without `-Executable` the same script stops with `Parser executable not found: .../upl.exe` on Linux, so the command documented in `tests/parser/README.md` does not work here either.

**F-12 — Generated products and the assembler jar are committed, contradicting the documentation.** *(verified)* `git ls-files out samples` lists `out/Valid.class`, `out/Valid.j`, `samples/Loops.class`, `samples/Loops.j`, `samples/Valid.class`, `samples/Valid.j`, `samples/loops.tac`. `git ls-files tools` lists `tools/jasmin.jar`, while `tools/README.md` says the jar “is not committed to this repository”. `.gitignore` covers only `upl`, `upl.exe`, `.tools/`, `parser.tab.c`, `parser.tab.h`, `scanner.c`.

**F-13 — Exit status 2 means three different things, and the summary line is misleading.** *(verified)* `usage()` returns 2 for CLI misuse (`./upl --emit-j`, `./upl valid.upl -o`, `./upl --dump-ast` all exit 2), `emit_program` returns 2 for an assembler failure (F-04) and for an internal backend error, and the status does not distinguish them. Separately, a semantic-only failure prints `Parse failed: 0 lexical error(s), 0 syntax error(s), 1 semantic error(s).` — the heading says “Parse” for a check that finished parsing. There is no `--max-errors` cap, so a file with many errors prints all of them.

### Low

**F-14 — The parser aborts with a generic code on deeply nested input.** *(verified)* 1431 nested `if` blocks produce `deep.upl:1431:1: error [S01]: memory exhausted`. Bison's stack limit causes it, but the message names neither nesting nor depth, the code is the generic syntax code, and the position is where the stack ran out.

**F-15 — Silent fallbacks in TAC generation.** *(inspection)* `binary_op()` returns `ADD` for an unknown operator text and `gen_expr()` returns `const_operand(0, TY_INT)` for an unknown node kind, so a future AST kind that is not handled becomes silently wrong code instead of an internal error.

**F-16 — Dead or duplicated minor items.** *(verified/inspection)* `%option yylineno` is declared although positions come from `scan_line`; the class-name rule exists twice (`jasmin_class_name` in `src/jasmin.c` and a `class_name` shell function in both test scripts); three runners implement the same checks three times; `system()` gets a command built into a 2048-byte buffer, so a long path truncates silently.

**F-17 — `-O` has no pass structure.** *(inspection)* `tac_optimize()` is one entry point with two internal loops; there is no pass list, no fixpoint loop, no per-pass reporting, and no way to run or skip one pass.

---

## 7. What the audit confirmed as correct

- Folding matches Java 32-bit wrap: `2147483647 + 1` prints `-2147483648` with and without `-O` *(verified)*; `1 / 0` and `INT_MIN / -1` stay unfolded *(verified)*.
- `-O` does not change program output: all 22 codegen cases agree *(verified)*.
- Lexical errors are reported once: `int a1b = 0;` gives one `L02`, `int a = 1 @ 2;` gives one `L01` *(verified)*.
- Positions survive multi-line comments and tabs (`tests/lexical/*` and `tests/parser/valid/locations` pass).
- `.limit stack` is measured, not guessed: `examples/valid.upl` emits `.limit stack 2` and `.limit locals 15`, and the class verifies and runs *(verified)*.
- Slot numbering is per method, and 40 locals produce `.limit locals 42` (slot 0 for `args`, 40 variables, 2 temporaries) *(verified)*.
- Memory is clean on parse, semantic, TAC and optimization paths; the only leak found is the `-o` measurement pass (F-03) *(verified by ASan/UBSan over 292 runs)*.

---

## 8. Limits of this audit

- No leak check on Windows, and the `.ps1` codegen runner was exercised only through its own 22 cases.
- `valgrind` is not installed here; ASan + UBSan was used instead.
- Inputs outside the documented grammar (arrays, strings, `void`) were not tested because the language does not define them.
- No performance work was evaluated, and no speedup is claimed.
- The JVM verifier was exercised only through the cases above; the observations in `spike/NOTES.md` were read but not re-measured.

---

## 9. Prioritized Phase 1 task list

1. **T1 (Critical, F-01)** — add a function list to the TAC (`TacFunction`: name, return type, parameter types, quads), lower every `AST_FUNC`, and emit one `.method public static <name>` with `ireturn` per function; add codegen tests with a call, a forward call and recursion, run with `java`.
2. **T2 (High, F-03)** — free the measurement pass in `jasmin_emit` (call `release()` before the second `reset()`, or keep one `Emit` and rewind only output fields); add a leak target using ASan or valgrind.
3. **T3 (High, F-04)** — resolve `tools/jasmin.jar` from the executable location (or a `UPL_JASMIN` variable), print an actionable message when it is missing, and give assembly failure its own exit status.
4. **T4 (High, F-02)** — make `--tac` and `-O` cover function bodies (follows T1) and add golden `.tac`/`.opt.tac` cases with functions.
5. **T5 (Medium, F-10)** — make `make test` run the codegen and optimization suites, or fold all three runners into `tests/run_tests.py` groups, and give `tests/tac/expected/*.tac` a reader.
6. **T6 (Medium, F-08, F-09)** — implement `W01`, `W02` and `W03` through `diag_warning`, and use reachability so `E09` accepts a `return` followed only by dead code.
7. **T7 (Medium, F-06)** — rewrite the TAC/backend section of `doc/INTEGRATION_CONTRACT.md` and `doc/ROADMAP.md` to match `include/tac.h`, `src/tac.c`, `src/opt.c`, `src/jasmin.c`, `--tac`, `-O`, `-o DIR`, and record the real test count.
8. **T8 (Medium, F-07)** — decide and document whether `int x;` is zero-initialized, then add a use-before-assignment check reporting the new `W02` (or an `E*` if the course requires it).
9. **T9 (Medium, F-11)** — update the `tests/parser/run-tests.ps1` patterns for the `[line:col]` suffix and pass `-Executable` in its documented invocation, or delete it and keep one portable runner.
10. **T10 (Medium, F-12)** — untrack `out/` and the `.class`/`.j` products, decide whether `tools/jasmin.jar` is committed or fetched, and align `.gitignore` with `tools/README.md`.
11. **T11 (Low, F-14)** — report parser stack exhaustion with a dedicated code and a message naming the nesting depth.
12. **T12 (Low, F-15, F-17)** — turn the silent TAC fallbacks into `upl: internal error`, and introduce a pass list so `-O` becomes a pipeline of named passes.

Phase 0 ends here. No Phase 1 task is started until the phase is approved.
