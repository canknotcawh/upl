# Phase 1 correctness report

Started from the Phase 0 audit (`doc/AUDIT_REPORT.md`, `doc/BASELINE.md`, `doc/TECHNICAL_DEBT.md`). Every result below was produced on this machine at commit `c749fd1` plus the Phase 1 changes; nothing is estimated.

## 1. Bugs found

| Id | Bug | Severity | Root cause |
|---|---|---|---|
| B1 | Reading a variable before assigning it silently printed `0`; no check existed | High (TD-07) | `src/tac.c` emitted `x = 0` for a declaration without an initializer, so an uninitialized read had a defined value that no document mentioned |
| B2 | A function that returns on every path was rejected when dead code followed the `return` | High (TD-09) | `semantic/sema.c` inspected the *last* statement of the body instead of asking whether every path returns |
| B3 | A `for` loop whose body always returns was accepted although the condition can fail first | High (TD-09) | The same last-statement heuristic never looked at the loop condition |
| B4 | Unreachable statements were accepted silently | Medium (TD-08) | `W03` was documented in `doc/ROADMAP.md` but no code produced it |
| B5 | A block-local that shadowed an outer variable was accepted silently | Medium (TD-08) | `W01` had no producer |
| B6 | Calling a variable reported `undeclared function 'x'` | Medium | `check_call` treated every non-function callee as missing |
| B7 | An arity mismatch also reported a type error per shifted argument | Medium | `check_call` compared each argument to a parameter position even when the counts differed |
| B8 | `-2147483648` was rejected as an out-of-range literal | Medium | `E12` compared every literal with `INT_MAX`, and the language has no way to spell `INT_MIN` |
| B9 | `upl -o` leaked one set of maps per run | High (TD-02) | `jasmin_emit` called `reset()`, whose `memset` discarded the measuring pass's maps before `release()` saw them |
| B10 | A declaration without an initializer emitted a store of `0` into the TAC | Medium (follows B1) | `gen_decl` fabricated a value instead of emitting nothing |

No new memory-safety bug was found: the ASan/UBSan sweep over the new analysis reported nothing (section 6).

## 2. Root causes in the architecture

- **Semantic state lived in the backend.** The zero value of `int x;` was decided by the TAC generator, not by a documented language rule, so the checker had nothing to say about it. The fix moves the rule into `semantic/flow.c` and removes the fabricated store.
- **The return rule was syntactic.** `ends_with_return` matched three AST shapes, so it could not see loops, dead code or nested paths. Replacing it with `flow_always_returns` gives one recursive definition that the tests exercise directly.
- **The measurement and emission passes shared one struct.** `Emit` is reset with `memset`, which is correct for a new program but wrong between two passes over the same one. A dedicated `restart()` frees the maps and keeps `program`, `class_name` and `out`.

## 3. Fixes

| File | Change |
|---|---|
| `semantic/flow.h` (new) | `flow_check_body(list, params)` and `flow_always_returns(node)` |
| `semantic/flow.c` (new) | Definite-assignment sets, branch intersection, loop handling, `W03`, and the recursive "always returns" rule |
| `semantic/sema.c` | `E09` uses `flow_always_returns`; `check_call` distinguishes an undeclared function from a variable and suppresses `E07` on an arity mismatch; `-2147483648` is accepted; flow checks run after a clean type check |
| `semantic/symbol.c` | `W01` when a declaration in a nested scope reuses an outer name |
| `src/tac.c` | No store for a declaration without an initializer; `-2147483648` becomes the constant `INT_MIN` |
| `src/jasmin.c` | `release()` clears every map and counter; `restart()` begins the emitting pass without leaking the measuring pass |
| `Makefile` | Builds `semantic/flow.c`; adds `make check`, which runs all four suites |
| `tests/codegen/declaration_order.upl`, `tests/codegen/bool_values.upl` | Initialize the variables they read (same expected output) |

The change to `E09` keeps the old wording of the diagnostic (`does not end with a return statement`) so existing expectations still match; the rule behind it is now the control-flow one.

## 4. Tests added

All new cases are discovered by `make test`, and a case under an `invalid/` directory must be rejected.

| Suite | Cases |
|---|---|
| `tests/semantic/definite_assignment/valid/` | `initialized`, `assign_before_read`, `both_branches`, `do_while_body`, `nested_block`, `shadowed`, `loop_counter`, `parameter` |
| `tests/semantic/definite_assignment/invalid/` | `read_before_assign` (E13 at `:3:11`), `one_branch`, `loop_body_only`, `shadowed_outer` (E13 at `:7:11`), `self_initializer`, `nested_read` |
| `tests/semantic/return_analysis/valid/` | `direct`, `if_else`, `nested_conditionals`, `do_while_body`, `dead_after_return` (W03, no E09) |
| `tests/semantic/return_analysis/invalid/` | `falls_off`, `one_branch`, `loop_may_not_run`, `nested_if` |
| `tests/semantic/scope/valid/` | `shadowing` (W01) |
| `tests/semantic/scope/invalid/` | `duplicate_parameter` (E02 with the previous-declaration note) |
| `tests/semantic/functions/valid/` | `recursion`, `forward_call`, `bool_return` |
| `tests/semantic/functions/invalid/` | `arity` (E06, `!E07`), `argument_type` (E07, `!E06`), `return_type` (E08), `call_variable` (E05, `is a variable, not a function`) |
| `tests/semantic/integer/valid/` | `literal_int_min` |
| `tests/semantic/integer/invalid/` | `literal_too_large` (E12) |
| `tests/runtime/integer/` | `add_overflow`, `sub_overflow`, `mul_overflow`, `div_zero` (`.throws`), `int_min_div_minus_one`, `mod_signs`, `literal_int_min`, `conditional_branch` |

`tests/runtime/run-tests.sh` compiles each runtime case twice, plain and with `-O`, runs both classes with `java`, and compares the output with `<name>.expected`; a case with `<name>.throws` must instead fail in both modes with that exception text. This is the cross-check the audit found missing (TD-10).

## 5. Verification results

```text
$ make clean && make
build exit=0                      # no warning under -Wall -Wextra -pedantic

$ make check
106 passed, 0 failed, 106 total     # tests/run_tests.py (64 before Phase 1, 42 added)
22 passed, 0 failed                # tests/codegen/run-tests.sh
8 passed, 0 failed                 # tests/runtime/run-tests.sh
4 passed, 0 failed                 # tests/opt/run-tests.sh
check exit=0
```

Additional checks:

- `-O` versus plain output over all 22 codegen cases and all 8 runtime cases: **0 mismatches**.
- `samples/valid.tac` and `samples/loops.tac` still match `./upl --tac`; the `tests/opt/` goldens still match.
- ASan + UBSan build (`-fsanitize=address,undefined`, `detect_leaks=1`) over every `tests/**/*.upl` and `examples/*.upl` in four modes (default, `--tac`, `-O --tac`, `-o`): **460 runs, 0 findings**. The leak from B9 is gone, and the new `semantic/flow.c` allocations are freed.
- `./upl -o` on `examples/valid.upl` still produces a class that `javap -c -p` disassembles and that runs.

## 6. Acceptance criteria

| Criterion | Status | Evidence |
|---|---|---|
| Existing valid programs remain valid | Yes, with one documented exception | 64 original cases minus the two that read an uninitialized variable, both updated with the same expected output; `make test` 106/106 |
| Invalid programs are rejected with meaningful diagnostics | Yes | Each `invalid/` case asserts its code, and two assert the exact source position |
| No silent semantic changes | Yes | The only change (`int x;` no longer means `0`) is documented in `doc/SEMANTIC_ANALYSIS.md` §1 and enforced by `E13`; the artificial store is removed from the TAC |
| Optimized and unoptimized executions agree | Yes | 0 mismatches over 22 codegen and 8 runtime cases; `tests/opt/` 4/4 |
| Sanitizer findings are investigated | Yes | B9 explained by `reset()` between passes, fixed in `src/jasmin.c`; 460-run sweep clean |
| All required regression tests pass | Yes | `make check` exits 0 |

## 7. Remaining limitations

- `W02` (unused variable) is not implemented, although the analysis already knows which variables are read.
- `E09`'s message still says "does not end with a return statement" although the rule is now flow-based, because existing expectations quote it. A later change can reword it with the tests.
- The `for` rule treats a constant-`true` condition as non-terminating; a condition the checker cannot prove false is treated as possibly false, which is sound but rejects no valid program.
- `E13` keys on symbols, so two variables declared in different scopes with the same slot are independent, as intended; but a variable declared and assigned only inside a loop body remains undefined after the loop, even if the loop is statically an infinite loop.
- Function bodies still never reach the TAC or the backend (audit F-01). Function *semantics* and *return analysis* are checked, but `upl -o` on a program with a function still raises `NoSuchMethodError`. This phase did not change the backend's single-method design; it is the first item of the Phase 1 task list in `doc/AUDIT_REPORT.md` and remains open.
- No basic-block CFG, second IR or TAC interpreter, so an independent execution cannot be compared with the generated class.
- `tests/runtime/run-tests.sh` needs `java` and `tools/jasmin.jar` and is not part of `make test`; `make check` runs it.
