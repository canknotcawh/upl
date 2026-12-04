# Optimization results

This document records what Phase 4 actually measured on this machine: test
outcomes, IR instruction counts, per-pass transformation counts, and sanitizer
results. It reports no execution-speed measurements, because none were made.

All numbers come from the repository at this revision, built with `make`
(GCC, `-Wall -Wextra -pedantic`, no warnings) and run on this computer.

## 1. Test suites

`make check` runs every suite and ends green:

```text
python3 tests/run_tests.py      133 passed, 0 failed, 133 total
tests/codegen/run-tests.sh       22 passed, 0 failed
tests/runtime/run-tests.sh        8 passed, 0 failed
tests/opt/run-tests.sh            4 passed, 0 failed
tests/cfg/run-tests.sh           11 passed, 0 failed
tests/ir/run-tests.sh             6 passed, 0 failed
tests/optimization/run-tests.sh  26 passed, 0 failed
```

The optimization suite's 26 checks are:

- 12 equivalence cases (`bool_ops`, `constants`, `copy_chain`, `cse_pairs`,
  `dead_stores`, `div_zero`, `int_min`, `loop_sum`, `reassign`, `shadowing`,
  `short_circuit`, `wrap`), each compiled and run in nine configurations:
  plain, `-O0`, `-O1`, `-O2`, and each of `fold-const`, `const-prop`,
  `copy-prop`, `cse`, `dce` alone. Output and exit status must match the
  `.expected` reference; `div_zero` must throw the same exception everywhere.
- 5 before/after IR goldens (`tests/optimization/ir/`).
- 1 reproducibility check: two `-O2 --pass-stats` runs diff equal and name all
  five passes.
- 8 generated programs, each compared against its own unoptimized class in every
  configuration.

`tests/ir/` also gained a check that all five passes accept a call whose callee
has slot `-1`, and per-pass unit checks (DCE removes an unused temporary,
constant propagation folds through a variable, copy propagation rewrites a use,
CSE replaces a commutative duplicate).

## 2. IR size, plain versus `-O2`

Instruction counts are TAC lines printed by `--tac`, i.e. quad count including
labels. They are IR element counts, not execution times.

| Case | plain | `-O2` |
| --- | ---: | ---: |
| `bool_ops` | 29 | 16 |
| `constants` | 30 | 16 |
| `copy_chain` | 10 | 3 |
| `cse_pairs` | 24 | 5 |
| `dead_stores` | 8 | 1 |
| `div_zero` | 3 | 2 |
| `int_min` | 12 | 5 |
| `loop_sum` | 22 | 22 |
| `reassign` | 28 | 27 |
| `shadowing` | 11 | 4 |
| `short_circuit` | 33 | 18 |
| `wrap` | 12 | 4 |
| **total** | **222** | **123** |

That is 44.6% fewer TAC lines across the hand-written cases. The eight generated
programs total 598 lines plain and 392 with `-O2` (34.4% fewer). These are
examples chosen to exercise the passes, not a representative workload.

Two cases do not shrink, and that is the expected result rather than a failure:
`loop_sum` reassigns its variables inside a loop, so constant propagation meets
to unknown at the loop head and nothing is propagated; `reassign` is built
around values that change on every statement, so only folding applies.

## 3. Per-pass transformation counts

Statistics for `-O2` on `constants.upl`:

```text
pass fold-const: instructions=30->28 removed=2 folded=2 temps=11->9 blocks=5->5 changed=1
pass const-prop: instructions=28->28 removed=0 folded=0 temps=9->9 blocks=5->5 changed=1
pass copy-prop: instructions=28->28 removed=0 folded=0 temps=9->9 blocks=5->5 changed=0
pass cse: instructions=28->28 removed=0 folded=0 temps=9->9 blocks=5->5 changed=0
pass dce: instructions=28->16 removed=12 folded=0 temps=9->2 blocks=5->5 changed=1
```

Statistics for `-O2` on `dead_stores.upl`:

```text
pass fold-const: instructions=8->8 removed=0 folded=0 temps=2->2 blocks=1->1 changed=0
pass const-prop: instructions=8->8 removed=0 folded=0 temps=2->2 blocks=1->1 changed=1
pass copy-prop: instructions=8->8 removed=0 folded=0 temps=2->2 blocks=1->1 changed=0
pass cse: instructions=8->8 removed=0 folded=0 temps=2->2 blocks=1->1 changed=0
pass dce: instructions=8->1 removed=7 folded=0 temps=2->0 blocks=1->1 changed=1
```

Running one pass alone on `cse_pairs.upl` shows that `cse` rewrites the second
duplicate into a copy, and DCE alone cannot remove it because its result is used:

```text
pass cse: instructions=24->24 removed=0 folded=0 temps=9->9 blocks=1->1 changed=1
pass dce: instructions=24->24 removed=0 folded=0 temps=9->9 blocks=1->1 changed=0
```

`-O1` on the same program runs only the folding pass:

```text
pass fold-const: instructions=22->22 removed=0 folded=0 temps=6->6 blocks=6->6 changed=0
```

for `loop_sum.upl`, which again shows that a pass reporting `changed=0` is a
correct no-op rather than an error.

## 4. Behavior preservation

- Every combination above ran the compiled class and compared stdout and exit
  status against the unoptimized run and the `.expected` file.
- `div_zero.upl` throws `java.lang.ArithmeticException: / by zero` in all nine
  configurations; folding never removes the division.
- `int_min.upl` prints `-2147483648` for `min`, then `-2147483648`, `-2`,
  `-1073741824`, `-2` for `INT_MIN / -1`, `INT_MIN % -1`, `INT_MIN / 2` and
  `INT_MIN % 7`, and the folded forms match the unfurled run.
- `wrap.upl` keeps modular overflow results identical between plain and `-O2`.

## 5. Sanitizers

An AddressSanitizer + UndefinedBehaviorSanitizer build of the compiler
(`-fsanitize=address,undefined -fno-omit-frame-pointer -g`) was run over every
`tests/**/*.upl` and `examples/*.upl` program that the compiler accepts, plus the
eight generated programs, in eight modes: `--tac`, `-O2 --tac`,
`-O2 --pass-stats --tac`, and each of the five passes alone with `--tac`. That
is 848 compiler runs with leak detection enabled.

The first sweep found one real defect: `run_copy_prop` and `run_dce` indexed
their per-variable arrays with the callee slot of a `call`, which is `-1`. It
reproduced on programs with function calls (`examples/functions.upl`,
`tests/semantic/return_analysis/valid/*.upl`). The passes now skip negative
slots, `tests/ir/validate.c` runs all five passes on a program containing a call,
and the re-run reported 0 findings in 848 runs. No sanitizer finding remains
open.

## 6. What is not measured

- No runtime performance was measured, so this phase reports no speedup. The
  instruction counts above say how much TAC a pass removed, not how much faster
  the JVM runs the class.
- The generated programs come from fixed seeds and cover the constructs the
  compiler lowers today; they are not a fuzzer and do not cover functions, which
  are not lowered to TAC yet.
- The suite compares observable output and exit behavior, not bytecode identity:
  `-O2` is expected to produce different bytecode.
