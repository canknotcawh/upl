# UPL compiler — current submission audit

**Scope:** repository source and shipped tests as present on 2026-12-07. This report reflects the current compiler architecture, including function-level TAC, CFG, Stack IR, optimization passes and Jasmin emission.

## Summary

The compiler is a C11 Flex/Bison implementation for UPL. It supports scoped variables, `int`/`bool`, functions and recursion, semantic diagnostics, TAC and CFG dumps, five optimization passes, Stack IR, slot allocation, Jasmin emission and JVM execution. The regression suite includes front-end, semantic, IR, optimization and generated-code checks.

Recent strict review found a backend correctness bug: a dead destination store could share a JVM local slot with a value live after the store. The store then clobbered the live value in unoptimized code. The allocator now marks the destination as conflicting with every value live across that store, and `tests/codegen/dead_store_slot.upl` preserves the case.

## Verified checks

| Check | Result |
|---|---:|
| `tests/run_tests.py` | 134 passed |
| JVM code generation before slot fix | 23 passed after regression was added |
| Optimization equivalence after slot fix | 26 passed |
| CFG validation | 11 passed |
| `-O` and `-O2` output equivalence on the checked optimization cases | Passed |
| Divide by zero under optimization | Exception is preserved |

These results are local checks; they do not establish portability to every compiler/JDK combination.

## Remaining issues to address

1. **Clean-clone build:** test with `.tools` absent. Makefile now chooses system `m4` when the bundled tool is absent and declares `.DELETE_ON_ERROR`.
2. **Jasmin discovery:** use `UPL_JASMIN_JAR` or the jar adjacent to the executable; verify from an unrelated working directory.
3. **Repository hygiene:** `.class` products are now ignored for future builds. Previously tracked `.class`/`.j` artifacts still need index cleanup.
4. **Documentation drift:** this is the submission report; the roadmap and IR/CFG descriptions now reflect the implemented pipeline.
5. **Diagnostics:** token names should be rendered with user-facing descriptions; check malformed input after the parser generator change.

## Reproduction

```sh
make clean && make
make test
sh tests/codegen/run-tests.sh
sh tests/runtime/run-tests.sh
sh tests/opt/run-tests.sh
sh tests/cfg/run-tests.sh
sh tests/ir/run-tests.sh
sh tests/optimization/run-tests.sh
```

For generated JVM classes, the JDK and `tools/jasmin.jar` are required.
