# UPL compiler — current status and next steps

This document replaces the original implementation roadmap, which described a pre-semantic-analysis prototype. The live implementation is the authority for feature status; the submission audit is in [AUDIT_REPORT.md](AUDIT_REPORT.md).

## Implemented pipeline

1. Flex lexer with source locations and lexical diagnostics.
2. Bison parser and AST for declarations, expressions, control flow, functions and returns.
3. Scoped symbol construction, type checking, definite assignment and return-flow diagnostics.
4. TAC generation for main and user functions; CFG construction, validation and DOT output.
5. Constant folding, constant/copy propagation, common-subexpression elimination and dead-code elimination.
6. Stack IR lowering, JVM local-slot allocation, stack/local limit analysis and Jasmin emission.
7. Regression tests for front end, semantics, IR, optimizer and JVM output.

## Current priorities

| Priority | Work | State |
|---|---|---|
| P0 | Prevent dead stores from reusing a local slot that holds a live value | Fixed; regression in `tests/codegen/dead_store_slot.upl` |
| P1 | Verify clean-clone build without `.tools` and execution from another directory | In progress |
| P1 | Keep one submission audit aligned with implementation | `doc/AUDIT_REPORT.md` |
| P2 | Improve parser wording and keep generated artifacts out of new commits | In progress |
| P2 | Review performance and allocation failure handling in large programs | Not audited |

## Build and verification

```sh
make clean && make
make test
make check
```

JVM tests need a JDK and `tools/jasmin.jar`. Running `upl -o` from another directory should work when the jar is beside the executable, or when `UPL_JASMIN_JAR` names the jar explicitly.
