# UPL compiler — technical debt register

Every item below was found in Phase 0 and is backed by evidence in `doc/AUDIT_REPORT.md` (finding id) and `doc/BASELINE.md`. Severity is Critical (wrong result or a crash users hit), High (a semantic or architectural defect that blocks a documented feature), Medium (maintainability or a test gap), Low (documentation, hygiene, edge case).

| Id | Severity | One line |
|---|---|---|
| TD-01 | Critical | Function definitions are never lowered, so calls fail on the JVM |
| TD-02 | High | `-o` leaks the measurement pass |
| TD-03 | High | The assembler jar path depends on the working directory |
| TD-04 | High | `--tac` and `-O` silently omit function bodies |
| TD-05 | High | No CFG, data-flow, second IR or TAC interpreter |
| TD-06 | High | Contracts and roadmap describe a removed architecture |
| TD-07 | Medium | Uninitialized locals are silently 0, with no definite-assignment analysis |
| TD-08 | Medium | The warning channel is dead (`W01`–`W03` absent) |
| TD-09 | Medium | `E09` uses a last-statement heuristic |
| TD-10 | Medium | Tests do not verify TAC or JVM code generation |
| TD-11 | Medium | The PowerShell parser runner is stale and fails |
| TD-12 | Medium | Generated products and the assembler jar are committed |
| TD-13 | Medium | Exit statuses and the summary line conflate failures |
| TD-14 | Low | Parser stack exhaustion is reported as a generic syntax error |
| TD-15 | Low | Silent fallbacks in TAC generation |
| TD-16 | Low | Duplicated or dead minor items |
| TD-17 | Low | `-O` has no pass structure |

---

## TD-01 — Function definitions are never lowered

- **Issue.** `src/tac.c:299` skips every `AST_FUNC`, so a function body never becomes quads. `src/jasmin.c` emits a single `main` method, while a call already emits `invokestatic <Class>/<name>` with descriptor `(I...)I`. The class assembles, `upl` exits 0, and the JVM throws `NoSuchMethodError` at run time.
- **Severity.** Critical (F-01).
- **Affected modules.** `include/tac.h`, `src/tac.c`, `src/opt.c`, `include/jasmin.h`, `src/jasmin.c`, `tests/codegen`, `README.md`, `examples/functions.upl`.
- **Consequences.** Every documented program with a function, including the recursion example in the README, produces a class that cannot run. Compilation reports success, so the failure surfaces only when the user runs the class. No codegen test contains a function, so the suites stay green.
- **Recommended solution.** Give `TacProgram` a function array (`TacFunction { const char *name; Type return_type; Type *param_types; int param_count; Quad *quads; int count; int temp_count; Type *temp_types; int label_count; }`) and fill it from each `AST_FUNC` in `tac_generate`, with parameters as `OP_VAR` operands in slots `0..n-1`. In `jasmin_emit`, emit `.method public static <name>(I...)I` per function and `ireturn` for `RETURN`; keep `.limit locals` per method from its own slot map. Add codegen cases for a call, a forward call and recursion, and run them with `java`.

## TD-02 — `-o` leaks the measurement pass

- **Issue.** `jasmin_emit` measures stack depth in a first pass (`reset(&gen, p, name, NULL)`, line 434) and then runs a second pass (`reset(&gen, p, name, out)`, line 447). `reset` starts with `memset(gen, 0, sizeof(*gen))` (line 365), so the first pass's `var_slots`, `temp_slots`, `pending`, depth maps and their contents are lost; `release()` frees only the second pass's copies.
- **Severity.** High (F-03): the project requires no leak on the main path, and `-o` is that path.
- **Affected modules.** `src/jasmin.c`.
- **Consequences.** Every `-o` run leaks 64–416 bytes depending on the program, confirmed by LeakSanitizer over 292 runs (47 findings, all `-o`). Long-running test matrices accumulate it. The defect is invisible unless a sanitizer runs, because the process exits quickly.
- **Recommended solution.** Split the `Emit` reset into `reset_program(gen, ...)` (clears only the program, class name and output) and `release(gen)` (frees the maps). Call `release()` before the second `reset_program()`, or better, keep both passes on one `Emit`, resetting `depth`, `max_depth`, `comparison_count` and `pending_count` between them. Add a sanitizer or valgrind target so the property is checked.

## TD-03 — The assembler jar path depends on the working directory

- **Issue.** `main.c:58` passes the literal `"tools/jasmin.jar"` to `jasmin_assemble`, which builds `java -jar tools/jasmin.jar ...` and runs it through `system()`. Any working directory other than the repository root fails, and `upl` prints no diagnostic of its own; the only message is `java`'s `Unable to access jarfile tools/jasmin.jar`, and the exit status is 2, the same value used for CLI misuse.
- **Severity.** High (F-04).
- **Affected modules.** `main.c`, `src/jasmin.c`.
- **Consequences.** `upl` works only when invoked from the repository root, which blocks installing it, running it from a build directory, or calling it from an editor. Failures look like a CLI error, so users retry with different flags instead of changing directory.
- **Recommended solution.** Resolve the jar next to the executable (read `/proc/self/exe` on Linux, `GetModuleFileName` on Windows, or use `argv[0]` and a `realpath`), allow a `UPL_JASMIN` override, and check the file before assembling. Report `upl: cannot find the Jasmin assembler at <path>; see tools/README.md` and return a dedicated status (for example 3) that CLI misuse does not share.

## TD-04 — `--tac` and `-O` silently omit function bodies

- **Issue.** Because of TD-01, the TAC has no representation for a function body, so `--tac`, `-O --tac` and `-o` all describe only the main body. `./upl --tac examples/functions.upl` prints the three calls and nothing else, and `-O --tac` prints the same bytes.
- **Severity.** High (F-02).
- **Affected modules.** `src/tac.c`, `src/opt.c`, `tests/opt`, `doc/grammar.md`.
- **Consequences.** The TAC dump is not a faithful view of the program, so it cannot be used to debug the backend for any program with a function. The optimizer tests, which compare TAC before and after `-O`, can never cover functions. A reader cannot tell that part of the program is missing.
- **Recommended solution.** Follow TD-01, then print one header per function (`func <name>(<params>):`) in `tac_print` and run the optimizer over every function. Add `tests/opt` cases with a function and a call so the coverage is visible.

## TD-05 — No CFG, data-flow, second IR or TAC interpreter

- **Issue.** The repository has no basic blocks, no edge structure, no data-flow framework, no second intermediate representation, no `--dump-ir`, no `--run-tac`, no `--dump-ast` and no `--max-errors`; `./upl --help` lists only `--dump-sym`, `--tac`, `-O`, `-o DIR`, `--emit-j`, `--help`. `doc/ROADMAP.md` §4/§10 and the TAC/backend section of `doc/INTEGRATION_CONTRACT.md` describe all of them.
- **Severity.** High (F-05, and a documentation counterpart in TD-06).
- **Affected modules.** Whole pipeline; absent `ir/`, `backend/` directories; `main.c`.
- **Consequences.** Return and reachability analysis (TD-09), definite assignment (TD-07), dead-code elimination and any real optimization need a CFG that does not exist. Without an interpreter, a wrong `.class` cannot be compared against a reference execution, so backend bugs are localised slowly. The project cannot demonstrate the intermediate-form step the roadmap promises.
- **Recommended solution.** Add `include/linear.h` and `src/linear.c` for basic blocks (split at labels, after `goto`/`if`/`return`), predecessor/successor edges, and a stack-depth pass over the graph. Add a stack-IR dump behind `--dump-ir`, an interpreter behind `--run-tac` to cross-check the JVM on the same inputs, and `--dump-ast`/`--max-errors` as documented. Keep each new layer reading `TacProgram` only.

## TD-06 — Contracts and roadmap describe a removed architecture

- **Issue.** The TAC/backend section of `doc/INTEGRATION_CONTRACT.md` (lines 152–262) and `doc/ROADMAP.md` name `ir/tac.[ch]`, `TacFunc`, `--dump-tac`, `--run-tac`, `--emit-jasmin -o FILE`, `backend/jasmin.[ch]` and `ir/linear.c`. The code has `include/tac.h`, `src/tac.c`, a flat `TacProgram`, `--tac`, `-O` and `-o DIR`. `doc/ROADMAP.md` §1 also says `make` is broken and no semantic or TAC layer exists, and §12 records “34 ca”; the build succeeds and `make test` reports 64 cases.
- **Severity.** High (F-06): the document is the agreed interface for parallel work.
- **Affected modules.** `doc/INTEGRATION_CONTRACT.md`, `doc/ROADMAP.md`, `README.md`, `doc/grammar.md`.
- **Consequences.** A contributor following the contract implements types and flags that do not exist, or edits files that were renamed. Reviewers cannot tell which document is current. Status claims in the roadmap understate what exists and overstate what is missing at the same time.
- **Recommended solution.** Rewrite the TAC/backend section around `Operand`, `Quad`, `TacProgram`, `tac_generate`, `tac_print`, `tac_optimize`, `jasmin_emit`, `--tac`, `-O` and `-o DIR`, with the function-list change from TD-01 as the next agreed interface. Update the roadmap's status table and test count from `doc/BASELINE.md`. Keep the lexer/parser part, which already matches the code.

## TD-07 — Uninitialized locals are silently 0, with no definite-assignment analysis

- **Issue.** `gen_decl` emits `x = 0` when a declaration has no initializer, so `int x; print(x);` prints `0`. Neither `README.md` nor `doc/grammar.md` says so, and no check reports a read before assignment.
- **Severity.** Medium (F-07).
- **Affected modules.** `src/tac.c` (`gen_decl`), `semantic/sema.c`, `diag/diag.c`, `README.md`, `doc/grammar.md`.
- **Consequences.** A programmer who forgets to set a variable gets 0 instead of an error, and the behaviour differs from what a reader of the course material may expect. Because the rule is undocumented, a later change (rejecting such reads) would silently break programs that compiled before.
- **Recommended solution.** Decide the rule and write it in `doc/grammar.md`: either `int x;` is defined to be 0 (then keep `gen_decl`) or it is an error to read it before assignment (then add a `W02` with a scope-and-position check in `sema.c`). Either way, add a test for `int x; print(x);` so the rule is pinned.

## TD-08 — The warning channel is dead

- **Issue.** `diag_warning` is declared in `diag/diag.h:18` and defined in `diag/diag.c:105`, and nothing calls it. `W01` shadowing, `W02` unused variable and `W03` unreachable code are documented in `doc/ROADMAP.md` §8 and absent from the compiler. `diag_summary` has a branch for warnings that can never be reached.
- **Severity.** Medium (F-08).
- **Affected modules.** `diag/diag.c`, `semantic/sema.c`, `semantic/symbol.c`.
- **Consequences.** Shadowing, unused declarations and unreachable statements pass silently, and every diagnostic currently fails the build, so a user cannot get a warning they can ignore. The branch in `diag_summary` and the whole `DIAG_WARNING` count are untested.
- **Recommended solution.** Report `W01` from `scope_define` when the outer scope already has the name (with `diag_note` for the shadowed declaration), `W02` from the end of a function for a variable with no use, and `W03` for a quad that no path reaches (needs TD-05). Exit status must stay 0 with warnings only; add a test with `--dump-sym` for `W01` and a test for `W03` once reachability exists.

## TD-09 — `E09` uses a last-statement heuristic

- **Issue.** `ends_with_return` in `semantic/sema.c:140–160` accepts a `RETURN`, the last statement of a block, or an `if/else` whose both branches end with a return. `int ok() { return 1; print(2); }` is rejected with `E09` although it returns on every path, and `do { return 1; } while (true);` is rejected although it always returns.
- **Severity.** Medium (F-09): the code is valid and rejected.
- **Affected modules.** `semantic/sema.c`, `tests/semantic`.
- **Consequences.** Valid programs are refused, and the message (“does not end with a return statement”) points at the function rather than at the dead statement that caused it. A user has to restructure working code to satisfy the checker.
- **Recommended solution.** Once `include/linear.h`/`src/linear.c` exists, compute reachability and accept a function when every reachable exit is a `RETURN`; report `W03` for statements after a `return` and keep `E09` for a path that falls off the end. Until then, at least treat “the function body contains a return and every statement after the first return is unreachable by position” as accepted.

## TD-10 — Tests do not verify TAC or JVM code generation

- **Issue.** `make test` runs `tests/run_tests.py`, which checks `.expect`, `.out`, `.args` and the exit status only. It never runs `java` and never compares a `.tac`. The 22 codegen cases therefore pass on exit status alone (which is how TD-01 survived), and `tests/tac/expected/*.tac` (4 files) have no reader. The TAC goldens in `tests/opt/` are checked only by `tests/opt/run-tests.sh`.
- **Severity.** Medium (F-10).
- **Affected modules.** `Makefile`, `tests/run_tests.py`, `tests/codegen/*`, `tests/tac/*`, `tests/opt/*`.
- **Consequences.** A backend regression that still compiles passes `make test`, and the TAC-format goldens can drift unnoticed. A contributor must know to run three scripts; CI (if any) runs one.
- **Recommended solution.** Teach `tests/run_tests.py` two new sidecars: `<case>.tac` compared against `--tac` output and `<case>.run` for program output through `-o` and `java`; or make `make test` call `tests/codegen/run-tests.sh` and `tests/opt/run-tests.sh`. Add `tests/tac/*.tac` as a sidecar of the existing `tests/tac` cases, and a codegen case with a function once TD-01 is fixed.

## TD-11 — The PowerShell parser runner is stale and fails

- **Issue.** `tests/parser/run-tests.ps1:13` searches for `Binary \(\+\)\s+left:`, but `ast_print` now writes the node position first (`Binary (+) [2:22]` then `left:`). The run reports `FAIL valid/expressions.upl` and `1 parser case(s) failed`. Without `-Executable`, its default is `upl.exe`, which does not exist on Linux, so the command in `tests/parser/README.md` fails here as well.
- **Severity.** Medium (F-11): a documented runner fails on the platform where the project is developed.
- **Affected modules.** `tests/parser/run-tests.ps1`, `tests/parser/README.md`.
- **Consequences.** Windows users see a red suite for a correct compiler, and gain no signal from it. On Linux the script must be told the binary explicitly, which the README does not say.
- **Recommended solution.** Update the patterns for the `[line:col]` suffix (or assert on the parent label only), default `-Executable` to `upl` on non-Windows, and document the `-Executable` parameter. Better, delete the script and let `tests/run_tests.py` own the parser cases, since it already runs them.

## TD-12 — Generated products and the assembler jar are committed

- **Issue.** `git ls-files out samples` lists `out/Valid.class`, `out/Valid.j`, `samples/Loops.class`, `samples/Loops.j`, `samples/Valid.class`, `samples/Valid.j` and `samples/loops.tac`. `git ls-files tools` lists `tools/jasmin.jar`, while `tools/README.md` says the jar “is not committed to this repository”. `.gitignore` now covers `upl`, `upl.exe`, `.tools/`, the generated `scanner.c` and `parser/parser.tab.*`, `/out/`, `*.class` and the `--beside` outputs under `examples/`, but the `out/` files stay tracked until they are removed from the index.
- **Severity.** Medium (F-12).
- **Affected modules.** `.gitignore`, `out/`, `samples/`, `tools/`.
- **Consequences.** Binary products change on every rebuild, so the diff is noisy and reviewers cannot tell a source change from a regenerated class. The tracked jar contradicts the documented install step, so a fresh clone works while the instructions say it should not.
- **Recommended solution.** Untrack `out/` and `*.class`/`*.j` under `samples/`, and add them to `.gitignore`; keep `samples/*.upl` and `samples/*.tac` if they are documentation. Decide once whether `tools/jasmin.jar` is committed (then delete the claim from `tools/README.md`) or fetched (then untrack it and add a `make jasmin` target).

## TD-13 — Exit statuses and the summary line conflate failures

- **Issue.** `usage()` returns 2 for CLI misuse, and `emit_program_or_fail` also returns 2 for an assembler failure and for an internal backend error. `diag_summary` prints `Parse failed: ...` for a check that has finished parsing, and prints every diagnostic, because there is no `--max-errors`.
- **Severity.** Medium (F-13).
- **Affected modules.** `main.c`, `diag/diag.c`.
- **Consequences.** A build script cannot tell a bad command line from a missing jar from an internal error, so it cannot report the right cause. The heading misleads users into searching for a syntax error when the program failed type checking.
- **Recommended solution.** Use distinct statuses (0 success, 1 source errors, 2 CLI misuse, 3 toolchain or internal failure), print `Compilation failed:` with per-stage counts, and add `--max-errors=N` with a truncation notice.

## TD-14 — Parser stack exhaustion is reported as a generic syntax error

- **Issue.** About 1431 nested `if` blocks exhaust Bison's stack and produce `deep.upl:1431:1: error [S01]: memory exhausted`.
- **Severity.** Low (F-14): pathological input only.
- **Affected modules.** `parser/parser.y`, `lexer/lexer.l` (no depth guard), `diag/`.
- **Consequences.** A user with deeply generated code sees a generic syntax error at a position that looks unrelated, and may look for a missing token that is not there.
- **Recommended solution.** Count nesting in the parser (a depth counter updated in `YY_USER_ACTION` or an action on `block`), report a dedicated code such as `S06: nesting deeper than N` at the opening token, and document the limit.

## TD-15 — Silent fallbacks in TAC generation

- **Issue.** `binary_op()` returns `ADD` for an unknown operator text and `gen_expr()` returns `const_operand(0, TY_INT)` for an unknown node kind, so an unhandled case becomes silently wrong code.
- **Severity.** Low (F-15): defensive code that hides future mistakes.
- **Affected modules.** `src/tac.c`.
- **Consequences.** A new AST kind added to the parser produces `print 0` instead of a signal that the generator was not updated, and the defect is found only by reading the TAC.
- **Recommended solution.** Return a failure flag from `binary_op` and `gen_expr`, and report `upl: internal error [T..]: unhandled node` from `tac_generate`, which already has a `failed` field to propagate.

## TD-16 — Duplicated or dead minor items

- **Issue.** `%option yylineno` is declared while positions come from `scan_line`; the class-name rule lives twice (`jasmin_class_name` in `src/jasmin.c` and `class_name` in both shell test scripts); three runners implement the same checks; `system()` builds its command in a 2048-byte buffer.
- **Severity.** Low (F-16).
- **Affected modules.** `lexer/lexer.l`, `src/jasmin.c`, `tests/*`.
- **Consequences.** Two copies of the class-name rule can disagree (the test scripts drop characters differently from the C function), and a long path truncates the assembler command without a message.
- **Recommended solution.** Drop `yylineno` and the unused option comment. Let the test scripts ask `upl --class-name` (or read the name from the emitted file) instead of reimplementing the rule. Check the `snprintf` result and report a path that is too long.

## TD-17 — `-O` has no pass structure

- **Issue.** `tac_optimize()` is a single entry point running two loops; there is no pass list, no fixpoint, no per-pass statistics and no way to select a pass.
- **Severity.** Low (F-17), but it blocks adding a pass safely.
- **Affected modules.** `include/opt.h`, `src/opt.c`, `main.c`.
- **Consequences.** Every new optimization changes one large function, and a pass cannot be tested alone or skipped while debugging. There is no place to report what an optimization did.
- **Recommended solution.** Introduce a pass table (`{ const char *name; int (*run)(TacProgram *, ...); }`), run the table to a fixpoint with a per-pass "changed" flag, print the pass list under `--help`, and allow `-Opass=<name>` or a debug flag to run one pass.

---

## Suggested order of work

TD-01 (Critical) first, because it unblocks TD-04 and the codegen test from TD-10. Then TD-02 and TD-03, which are small and remove two ways the tool fails or leaks in normal use. TD-06 and TD-10 come next so the documentation and the suites describe the code that exists. TD-05 is the largest structural item; it unlocks TD-08 (`W03`), TD-09 and TD-17. TD-07, TD-11 to TD-13 are independent, and TD-14 to TD-17 are clean-up that can wait.
