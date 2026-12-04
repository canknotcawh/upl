# Optimization framework design

Phase 4 adds five independent optimization passes over the TAC, two optimization
levels, per-pass statistics, and an equivalence test suite. This document
describes each pass, the argument for why it preserves observable behavior, and
the limits that keep it from doing anything the compiler cannot justify.

Related documents: [`PASS_MANAGER.md`](PASS_MANAGER.md) (pass interface and
contracts), [`CFG_DESIGN.md`](CFG_DESIGN.md) (basic blocks and edges),
[`TAC_DESIGN.md`](TAC_DESIGN.md) (the instruction set), and
[`OPTIMIZATION_RESULTS.md`](OPTIMIZATION_RESULTS.md) (measurements).

## 1. Scope

| Pass | File | Level | Kind |
| --- | --- | --- | --- |
| `fold-const` | `src/passes.c` + `src/opt.c` | `-O1`, `-O2` | local rewriting |
| `const-prop` | `src/passes.c` | `-O2` | forward data flow over the CFG |
| `copy-prop` | `src/passes.c` | `-O2` | local value numbering (copies) |
| `cse` | `src/passes.c` | `-O2` | local value numbering (expressions) |
| `dce` | `src/passes.c` | `-O2` | reachability + liveness of definitions |

Not implemented on purpose: branch folding and unreachable-branch pruning,
inlining, loop-invariant code motion, strength reduction, register allocation,
and any transformation across function boundaries. Each of those needs either a
representation the compiler does not have yet (Stack IR, function bodies in the
TAC) or a proof this phase does not establish.

Every pass is a pure TAC-to-TAC function registered in `src/passes.c`, so it can
run alone (`--pass=NAME`) or in a level pipeline. `src/pass.c` validates the
program before and after each pass and refuses to commit a pass output that does
not validate, so a mistaken rewrite turns into a pass failure rather than wrong
bytecode.

## 2. Vocabulary and invariants

The passes rely on these properties of the TAC that `ir_validate` enforces:

- every temporary is defined before it is used and has a small integer id;
- a variable operand names a JVM local slot, and `symbol_build` gives each
  declaration its own slot, so two nested declarations of `x` are two slots.
  A name is therefore a unique key for the whole method; shadowing cannot
  confuse a pass;
- a `call` names its callee as a variable operand with slot `-1`, which is not
  a local. Any pass that indexes arrays by slot must skip negative slots (a
  regression test covers this);
- control flow is expressed with `label`, `goto`, `ifFalse`, `print`, `param`,
  `call` and `return`. Only `print` and `call` have observable effects.

## 3. Constant folding (`fold-const`)

`tac_fold_binary` evaluates a binary operation when both operands are constants
and the operation cannot trap.

Integer semantics are Java's, since the backend runs on the JVM: `+ - *` wrap
modulo 2^32 and `/ %` truncate toward zero with the sign of the dividend.
`INT_MIN / -1` overflows in Java's `idiv` and is defined to yield `INT_MIN`;
`INT_MIN % -1` is `0`. C leaves both undefined, so the folder states the JVM
result explicitly instead of inheriting a compiler-specific one. The
corresponding tests are `tests/optimization/cases/int_min.upl` and `wrap.upl`.

Operations that are left alone:

- `/` and `%` with a zero divisor: folding would remove a division that must
  throw `ArithmeticException`. `tests/optimization/cases/div_zero.upl` requires
  the exception in every mode.
- comparisons on non-constant operands, and every expression with a variable.

Comparison folding produces a boolean constant. `&&` and `||` are not folded as
a pair: the TAC assigns their temporary twice (short-circuit), and folding would
have to reason about the second definition's reachability. `fold-const` also
performs the pre-existing constant-temporary replacement (a temporary that is
defined once, holds a constant, and whose definition can be removed). Source
positions are carried by the quads themselves: a folded assignment keeps the
line and column of the original quad, so a later diagnostic still points at the
source expression.

## 4. Constant propagation (`const-prop`)

A forward, must-analysis data-flow problem over the CFG blocks:

- **Domain.** For each temporary id and each variable slot, either "this name
  holds constant *c*" or "unknown". Lattice: unknown is top, a constant is
  below it; the meet of two different constants is unknown.
- **Entry state.** All unknown. A parameter is never assigned in the TAC, so
  nothing is known about it either.
- **Transfer.** `x = c` sets `x := c`. `x = a op b` sets `x := unknown` unless
  both operands are constant, in which case it sets `x` to the folded result
  (using the same trap rules as `fold-const`); it also replaces a constant
  operand with the constant, which is what makes later folding possible.
  `x = y` copies `y`'s value. `call`, `param` and unmodelled operations set
  their result unknown and leave variables untouched (a call may write globals
  in principle, and this phase does not model that, so the analysis only tracks
  locals that the IR itself assigns).
- **Control flow.** A block with one predecessor starts from that predecessor's
  output; a block with several starts from the meet of all predecessor outputs;
  the entry block with no predecessor starts from the entry state. Loops are
  handled by iterating to a fixpoint over the reverse-postorder block list, with
  the meet making a value that changes inside the loop unknown at the loop head.
  Because the analysis is a must-analysis over all paths, a value is only
  propagated where every path agrees; a conflict (one path assigns 3, another 4)
  meets to unknown and nothing is propagated.
- **What is rewritten.** Only uses of a temporary or variable whose state is a
  constant at that point, and only where the value cannot be observed elsewhere:
  the pass never rewrites a target, never removes an instruction, and leaves
  calls, prints and control flow alone. `&&`/`||` temporaries are assigned
  twice, so the second definition overwrites the state with unknown and uses
  after the join see unknown.

`tests/optimization/cases/loop_sum.upl` shows the limit: the loop reassigns
`sum` and `i`, so nothing is propagated across the loop head and the program's
instruction count does not change. `reassign.upl` and `short_circuit.upl` cover
redefinitions and the short-circuit temporaries.

## 5. Copy propagation (`copy-prop`)

Within one basic block only. The pass records, for each temporary and slot, the
operand it was copied from (`x = y`), and rewrites later uses of `x` in that
block with `y`. A copy is only recorded when the target has exactly one
definition in the whole program, which is the same restriction the constant
temporary replacement uses; a target assigned twice has no stable value.

The mapping is invalidated in the block as soon as either side is redefined:
assigning to `y` drops every entry whose source is `y`, assigning to `x` drops
`x`'s own entry. Because the window ends at the block boundary, a copy is never
propagated across a branch, a loop back edge, or a label, so two paths that
disagree cannot be confused. Scope boundaries are safe for the same reason and
because slots are unique per declaration: a variable in a nested scope is a
different slot, so it never aliases an outer variable of the same name.

`tests/optimization/cases/copy_chain.upl` and the IR golden
`tests/optimization/ir/copy_prop.*` show the transformation.

## 6. Common subexpression elimination (`cse`)

Within one basic block only, with a table keyed by operation and operand pair.
An expression is reused only when the table holds the same operation with the
same operands and no interfering definition happened in between:

- Any definition of an operand invalidates every entry that mentions it, and a
  definition of the entry's result invalidates that entry. This keeps
  reassignment from reusing a stale value.
- The table is cleared at every block boundary, so an expression is never reused
  across a branch, a loop back edge or a label.
- `DIV` and `MOD` are never candidates. Even though the second evaluation of an
  identical division would produce the same value, removing the second division
  would also remove its possible `ArithmeticException`, which is observable.
  The first evaluation happens on the same path, so a program that traps still
  traps, but the rule is stated conservatively: no trap is ever deleted.
- `ADD`, `MUL`, `EQ` and `NE` are compared with operands normalized, because
  integer addition and multiplication are commutative modulo 2^32 (wrapping does
  not depend on order) and equality is symmetric. `SUB`, `LT` and the other
  comparisons are order-sensitive and are only matched exactly.
- Overflow is not a correctness risk for CSE: an identical expression computed
  twice wraps identically, so substituting the first result for the second
  preserves the value. This is the one place where "overflow" and "reuse" are
  compatible, and the design states it rather than ignoring it.

## 7. Dead code elimination (`dce`)

Two independent steps, repeated to a fixpoint:

1. **Unreachable blocks.** Starting from the entry block, follow the CFG
   successors; every block not reached is never executed, so its instructions
   are removed. This is why `if (false)` bodies disappear once constant
   propagation has made the condition constant.
2. **Dead definitions.** Count uses of every temporary and reads of every
   variable over the whole program. An `ASSIGN` or binary operation whose result
   is a temporary with no uses, or a variable with no reads, is removed, and the
   counts are updated. An instruction is only removed when its only effect is
   defining a value nobody can observe.

Never removed: `PRINT`, `CALL`, `PARAM`, `RETURN`, `LABEL`, `GOTO`, `IF_FALSE`.
These either produce observable output, may throw or have effects the compiler
does not model, or are control flow. A variable is only treated as dead when it
is never read anywhere in the program, so a store that some path reads is kept.

`tests/optimization/cases/dead_stores.upl` and the IR golden
`tests/optimization/ir/dce.*` cover the pass.

## 8. Levels and independent passes

```text
-O0   no pass
-O1   fold-const                       (same as the pre-Phase-4 -O)
-O2   fold-const, const-prop, copy-prop, cse, dce
```

`-O` remains an alias for `-O1`, which is why the existing `tests/opt/` and
`tests/runtime/` goldens did not change. `--pass=NAME` (repeatable, at most 8)
selects exactly the named passes in command-line order and overrides the level,
so each optimization can be enabled alone; an unknown name is
`upl: error: no pass named 'NAME'` with exit status 2, the same status the other
command-line usage errors use.

Levels were enabled in this order: `fold-const` first (it existed and its tests
passed), then the four `-O2` passes, each after its equivalence tests, IR goldens
and the ASan/UBSan sweep passed. `-O2` is the only level that combines them.

Order inside `-O2` matters: folding first exposes constants, propagation then
substitutes them, copy propagation and CSE shrink duplicated values, and DCE
removes what became unread. Running CSE after copy propagation leaves the copies
CSE introduces (`t1 = t0`) in place; they are correct, just not maximally
compacted, and a second pipeline round would remove them. This is a deliberate
single-round design, not a fixpoint.

## 9. Statistics

`--pass-stats` prints one line per executed pass, computed from the program
before and after the pass:

```text
pass const-prop: instructions=28->28 removed=0 folded=0 temps=9->9 blocks=5->5 changed=1
```

`instructions`, `temps` (distinct temporaries defined) and `blocks` are counted
before `->` and after; `removed` and `folded` are the pass's own report;
`changed` says whether any quad was rewritten. The output is deterministic for
a given input and pass order, and `tests/optimization/run-tests.sh` runs `-O2`
twice and diffs the two outputs.

These are counts of IR elements, not timings. The compiler does not measure
execution time, and no document in this phase claims a speedup.

## 10. Testing strategy

- **Equivalence.** For every program in `tests/optimization/cases/`, the runner
  compiles it plain, with `-O0`, `-O1`, `-O2` and with each pass alone, runs the
  resulting classes, and requires identical stdout and exit status. A case with
  a `.throws` sidecar must throw the same exception in every configuration.
- **Regression goldens.** `.expected` files hold the reference output, so a
  change in the compiler that alters plain output also fails the suite.
- **IR goldens.** `tests/optimization/ir/` holds `NAME.upl`, the pass name in
  `NAME.pass`, and the TAC before and after that pass, diffed exactly.
- **Generated programs.** `tests/optimization/generate.py` writes eight
  deterministic pseudo-random programs from fixed seeds (arithmetic, boolean
  operators, `if/else`, `do/while`, `for`, copies and duplicate expressions,
  and integer values chosen to overflow). The plain class is the reference and
  every optimized configuration must match it.
- **Memory safety.** The whole suite plus every `tests/**/*.upl` and
  `examples/*.upl` program was run under AddressSanitizer and
  UndefinedBehaviorSanitizer in every mode (848 runs). This found one real bug:
  a call callee has slot `-1`, and copy propagation and DCE used it as an array
  index. The passes now skip negative slots and `tests/ir/validate.c` runs all
  five passes on a program with a call.

## 11. Known limitations

- No branch folding or unreachable-branch pruning; `if (constant)` stays in the
  TAC, and DCE only removes blocks that are unreachable in the CFG.
- Constant propagation and copy propagation only track locals that the TAC
  assigns; a call's effect on a variable it might modify is not modelled, so
  values are not propagated across calls.
- Copy propagation and CSE are block-local by design. Extending them across
  blocks needs available-expression data flow and a representation of function
  effects, which this phase does not add.
- Temporary numbering is not compacted after DCE, so `temps` counts definitions
  removed, not slots freed. The Jasmin backend already allocates a slot per
  temporary; renumbering is a later phase.
- The pipeline runs each pass once; a second round would compact the copies CSE
  introduces.
