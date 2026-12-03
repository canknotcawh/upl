# UPL semantic analysis

This document states the rules the checker enforces after Phase 1, with the implementation file for each rule. The lexer and parser rules are unchanged and stay in `docs/INTEGRATION_CONTRACT.md`; this file covers the checks that run on the AST after parsing.

## 1. Does UPL require initialization before use?

The grammar makes an initializer optional (`declaration ::= type identifier ["=" expression]`), so the question the language has to answer is what `int x;` means. Before Phase 1 the compiler answered implicitly: the TAC generator emitted `x = 0` for every declaration without an initializer, so `int x; print(x);` compiled and printed `0` while nothing in `README.md` or `doc/grammar.md` said so. That is a semantic rule hidden in the backend, and it also hides a programmer error.

Phase 1 makes the rule explicit: **a variable must be assigned on every path before it is read**. A declaration makes a name visible; it does not assign it. Reading a variable that may not have been assigned is `E13`. Because the rule now holds, `src/tac.c` no longer emits the artificial `x = 0` store, so a declaration without an initializer produces no TAC at all.

This is a deliberate change of a previously undocumented behaviour. Two existing codegen cases read a variable declared without an initializer (`tests/codegen/declaration_order.upl`, `tests/codegen/bool_values.upl`); they now initialize the variable explicitly and keep the same expected output (`0`, `false`, `7`). Every other existing case compiles unchanged.

## 2. Definite assignment

Implementation: `semantic/flow.h`, `semantic/flow.c`, called from `sema_check` in `semantic/sema.c`.

The analysis walks one function body, or the main body, with a set of symbols that are assigned on every path to the current point. A symbol is a `Sym *`, so a shadowing declaration is a different entry from the variable it shadows and the two are never confused. The starting set holds the function's parameters (empty for `main`).

| Node | Transfer |
|---|---|
| `AST_DECL` with initializer | check the initializer, then add the symbol |
| `AST_DECL` without initializer | nothing: the name is visible but not assigned |
| `AST_ASSIGN` | check the right side, then add the target symbol |
| `AST_PRINT`, `AST_RETURN` | check the expression only |
| `AST_BLOCK` | walk the items in order; an assignment to an outer variable persists |
| `AST_IF` with `else` | check the condition; walk each branch from a copy; afterwards keep only symbols in both copies |
| `AST_IF` without `else` | check the condition; walk the branch on a copy and discard it, since the branch may not run |
| `AST_DO_WHILE` | walk the body, then the condition, then the body again: the body runs at least once, and the second iteration sees what the first assigned |
| `AST_FOR` | walk the init; the condition may fail, so walk it with the pre-body set; walk the body and update on a copy and discard it, so their assignments do not escape the loop |
| `AST_CALL` | check each argument expression |
| `AST_IDENTIFIER` | `E13` if the symbol is not in the set |

Two details matter:

- **One diagnostic per variable.** A variable read twice before assignment reports `E13` once, at its first such read, so `print(x + x);` is one error, not two.
- **Declaration is not initialization.** Adding the symbol to the set happens only on `= expression` and on assignment, never on the declaration alone. The `int x = x + 1;` case reports `E13` on the initializer.

The check runs only when the program has no lexical, syntax or semantic errors, so a broken program does not also collect `E13` cascades.

## 3. Return paths

Implementation: `flow_always_returns` in `semantic/flow.c`, used for `E09` in `check_function` and for `W03` in `walk_list`.

A non-void function must not be able to reach its end without returning a value. Instead of inspecting the last statement, the checker asks whether every path through the body ends in a return:

| Node | "Always returns" when |
|---|---|
| `AST_RETURN` | always |
| `AST_BLOCK` | any statement in the block always returns; the statements after it are unreachable |
| `AST_IF` | it has an `else` and both branches always return |
| `AST_DO_WHILE` | the body always returns, because the body runs before the condition |
| `AST_FOR` | the body always returns and the condition is missing or the literal `true`, so the loop cannot be left normally |

Consequences, all covered by tests:

- `int ok() { return 1; print(2); }` is accepted and `print(2)` is reported as `W03` unreachable.
- `int half(int v) { if (v > 0) then { return 1; } }` is `E09`: the `if` has no `else`, so the path where the condition is false falls off.
- `int counted() { for (int i = 0; i < 2; i = i + 1) { return 1; } }` is `E09`: the condition can fail before the body runs.
- `int loop() { do { return 1; } while (false); }` is accepted, and `int spin() { for (; true; ) { return 1; } }` too.
- Nested conditionals are handled by the same rule; there is no list of AST patterns to keep in sync.

`W03` is reported once per statement list, at the first statement after one that always returns, and does not change the exit status (`Parse successful` with a warning count).

## 4. Declarations and scopes

Implementation: `semantic/symbol.c`, unchanged apart from the warning.

- A name declared twice in one scope is `E02`, with a note pointing at the first declaration. The duplicate is still entered, so later uses resolve instead of producing a second `E01`.
- A declaration in a nested scope that reuses an outer name is valid and warns `W01` with the position of the shadowed declaration. Shadowing in a sibling scope is not a warning, and neither is a redeclaration (`E02` wins).
- Function names live in the global scope, so a global variable and a function with one name collide (`E02`).
- JVM slots are still assigned per method by `symbol_build`; sibling blocks may reuse a slot because their lifetimes do not overlap. `E13` keys on the symbol, not the slot, so slot reuse cannot hide or invent a definite-assignment state.

## 5. Functions

Implementation: `semantic/sema.c`.

- Signatures are collected before bodies, so a call may appear before its definition and recursion is legal.
- `E05` is reported when the callee is undeclared (`undeclared function 'f'`) and now, separately, when the callee is a variable (`'x' is a variable, not a function`).
- `E06` is reported when the argument count differs. In that case the per-argument `E07` comparison is skipped, because each argument would be matched against the wrong parameter and add noise; every argument is still type-checked for its own errors.
- `E07` reports the first argument whose type differs from its parameter.
- `E08` reports a returned value whose type differs from the function's return type; `E11` reports `return` outside a function.

## 6. Integer semantics

The language has one integer type, 32-bit two's complement, represented as JVM `int`. The rules are:

| Case | Rule | Where |
|---|---|---|
| literal range | `0 .. 2147483647`; anything larger is `E12` (and `L03` above `LONG_MAX`) | `lexer/lexer.l`, `semantic/sema.c` |
| `INT_MIN` | `-2147483648` is unary `-` on the literal `2147483648`; this pair is accepted and means `INT_MIN` | `semantic/sema.c`, `src/tac.c` |
| `+`, `-`, `*` overflow | wraps modulo 2^32, as Java `int` does | `src/tac.c`, `src/jasmin.c` |
| `/`, `%` by zero | not folded; the JVM raises `ArithmeticException` at run time | `src/opt.c`, `src/jasmin.c` |
| `INT_MIN / -1`, `INT_MIN % -1` | not folded; the JVM wraps to `INT_MIN` / `0` | `src/opt.c` |
| `%` sign | truncated toward zero, so the result takes the sign of the dividend | `src/opt.c`, `src/jasmin.c` |
| folding | uses `unsigned int` arithmetic and converts back, so the optimizer never relies on signed overflow in C | `src/opt.c` |

The optimizer and the runtime agree on every case in `tests/runtime/integer/`, which compiles each program twice, plain and with `-O`, and compares both outputs. A folded constant `-2147483648` is emitted as `ldc -2147483648`, which Jasmin 2.4 accepts.

## 7. Diagnostics added or changed in Phase 1

| Code | Kind | Meaning |
|---|---|---|
| `E13` | error | variable may be used before it is initialized |
| `E09` | error | the function can reach its end without returning a value (now flow-based) |
| `E05` | error | undeclared function, or a variable used as a function (message changed) |
| `E06` | error | wrong argument count (no longer followed by `E07`) |
| `W01` | warning | declaration shadows an outer declaration |
| `W03` | warning | unreachable statement |

Warnings never change the exit status; a program with only warnings exits 0 and prints `Compiled with N warning(s).`

## 8. Not implemented

- `W02` (unused variable): the analysis tracks reads, so it could report a declaration that is never read, but Phase 1 does not add it.
- A standalone basic-block and data-flow framework: the definite-assignment and return rules are flow-sensitive over the AST, which is what these two checks need. A general CFG with block-level fixpoints would be the next step if more analyses are added (see `doc/TECHNICAL_DEBT.md`, TD-05).
- A second intermediate representation and a TAC interpreter: still absent, so `.class` output can only be checked against expected program output, not against an independent execution.
