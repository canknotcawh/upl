# UPL intermediate representation

The IR is the TAC in `include/tac.h`, the CFG in `include/cfg.h`, and the shared layer `include/ir.h` that defines the control-flow meaning of a quad once. `src/tac.c` builds it, `src/cfg.c` and `src/ir.c` consume it, `src/jasmin.c` lowers it, and `src/pass.c` runs passes over it.

## 1. Operands

```c
typedef enum { OP_NONE, OP_VAR, OP_TEMP, OP_CONST, OP_LABEL } OperandKind;

typedef struct {
    OperandKind kind;
    Type type;
    int id;           /* VAR: slot, TEMP: temporary number, LABEL: label number */
    long value;       /* CONST */
    const char *name; /* VAR: symbol name, CALL: callee; borrowed */
} Operand;
```

| Kind | Fields | Rule |
|---|---|---|
| `OP_NONE` | — | an unused slot; the only kind allowed where an instruction has no operand |
| `OP_VAR` | `name`, `id` (JVM slot), `type` | the name is never NULL; the slot is `>= 0` except a call's callee, which is a name and has slot `-1` |
| `OP_TEMP` | `id`, `type` | `0 <= id < temp_count`; a temporary has a type but no name |
| `OP_CONST` | `value`, `type` | `int` is any 32-bit `long`; `bool` is `0` or `1` |
| `OP_LABEL` | `id` | `0 <= id < label_count`; a label has no name and no value |

Only `int` and `bool` types are valid; `TY_ERROR` never reaches the IR.

## 2. Instructions

| Op | Result | arg1 | arg2 | Text |
|---|---|---|---|---|
| `ASSIGN` | var or temp | value | none | `r = a` |
| `ADD`, `SUB`, `MUL`, `DIV`, `MOD` | var or temp | value | value | `r = a + b` |
| `LT`, `LE`, `GT`, `GE`, `EQ`, `NE` | var or temp | value | value | `r = a < b` |
| `LABEL` | label | none | none | `L0:` |
| `GOTO` | label | none | none | `goto L0` |
| `IF_TRUE`, `IF_FALSE` | label | value | none | `if a goto L0` |
| `PRINT` | none | value | none | `print a` |
| `PARAM` | none | value | none | `param a` |
| `CALL` | var or temp | callee (var, name) | argument count (const) | `r = call f, 2` |

A value is a constant, a temporary or a variable. A slot an instruction does not use holds `OP_NONE`, and no instruction has an operand outside this table. The IR validator rejects anything else.

## 3. Temporaries

- A temporary is a number `0..temp_count-1` with a type in `temp_types`, which `tac_generate` grows as it creates temporaries.
- The IR is **not SSA**. A temporary is usually defined once, but `&&` and `||` define their merge temporary twice, once per operand (`gen_logic`), and the use follows both.
- A temporary is used only after its first definition in the linear order. The generator emits the condition of a loop after the body that defines what it reads, so the linear rule holds without a data-flow analysis.
- A temporary may be defined and never used, and `-O` removes definitions whose uses it replaced with constants.
- A later pass may make the IR SSA; this one does not assume it.

## 4. Labels

- A label is a number `0..label_count-1`. `tac_generate` numbers them as it creates them.
- A label is defined by exactly one `LABEL` quad, and every jump names a label that is defined. A label may be unused.
- `label_count` is the number of labels created, not the number of `LABEL` quads, so an unused label is still in range.

## 5. Function boundaries

- A `TacProgram` is **one function body**, named by its `name` (`"main"` today). There is no instruction that crosses from one function to another, and `TAC` has no `RETURN`, because function bodies are not lowered (audit F-01).
- The boundary rule: a temporary or a label in a program belongs to that program only, so `cfg_build` can name its function from `p->name` and the CFG can never draw an edge across functions.
- `Cfg` already holds a list of functions, and `cfg_add_function` appends one. When function bodies reach the TAC, each becomes its own `TacProgram`, so the boundary does not change.
- The IR validator checks the boundary by checking that every operand's temporary or label is inside the program's own counts.

## 6. Source locations

- Every quad carries the 1-based `line` and `col` of the construct it computes. `gen_item` and `gen_expr` set a position and restore the caller's, so a parent's quads keep the parent's position and a child's quads keep the child's.
- The position is not printed by `--tac`; it is available to diagnostics and a debugger.
- The validator rejects a quad without a position (`line < 1` or `col < 1`). `tac_optimize` copies the whole quad when it folds one, so a folded instruction keeps its position.

## 7. Control-flow semantics

`ir.h` defines this once, and the CFG builder, the CFG validator and the DOT labels all use it:

```c
typedef enum { IR_FALLTHROUGH, IR_GOTO, IR_TRUE, IR_FALSE } IrFlow;
IrFlow ir_flow(const Quad *quad);
int ir_is_jump(TacOp op);
int ir_target(const Quad *quad);  /* label of a jump, -1 otherwise */
int ir_successors(const Quad *quad, int next, int target, int *blocks, int *taken);
```

- The last quad of a block decides how control leaves: `GOTO` goes to one block, `IF_TRUE`/`IF_FALSE` go to the target when the value is nonzero / zero and fall through otherwise, and any other quad falls through.
- `ir_successors` writes the jump target first (`taken` 1 for a conditional), then the following block (`taken` 0), and returns 0, 1 or 2. `-1` for a missing target or a missing next block means "no such successor"; the CFG validator rejects a jump whose target has no block.
- A block that falls off the end of the program has no successor. A conditional in the last block has only its target.

## 8. Invariants of valid TAC

A program is valid when all of these hold; `ir_validate` checks them and reports the first failure:

1. `count >= 0`, `capacity >= count`, and `quads` is not NULL when `count > 0`; `temp_count` and `label_count` are not negative; `name` is not NULL.
2. `temp_types` holds `temp_count` valid types.
3. Every quad has a source position and operands that match its instruction (section 2), with ids and slots in range (section 1).
4. Every temporary is defined at least once, and every use follows its first definition.
5. Every label is defined at most once, and every jump target is a defined label.
6. Labels and temporaries belong to the program's own function.

## 9. Serialization

`ir_dump(program, kind, out, message, size)` is the only serializer:

| Kind | Output | Status |
|---|---|---|
| `IR_TEXT_TAC` | the TAC as `--tac` prints it | deterministic, suitable for goldens |
| `IR_TEXT_CFG` | the DOT the CFG dumper writes | deterministic, one cluster per function |
| `IR_TEXT_STACK` | — | refused: the Stack IR does not exist in this phase |

The dumps are deterministic: instructions are printed in index order, blocks in id order, and functions in program order. `--dump-ir tac` and `--dump-ir cfg` print exactly what `--tac` and `--dump-cfg` print, and `tests/ir/run-tests.sh` diffs them. The Stack IR kind has a defined interface and a clear refusal, so a future phase adds the dump without changing the callers.

## 10. Compatibility

- `--tac`, `--dump-cfg` and `-o` output is unchanged; the existing goldens still pass.
- The only additions to the printed IR are none: `line`/`col` are not printed, and `name` does not appear in the TAC or DOT.
- `tac_optimize` now returns the number of folded constants; `-O` behaves exactly as before, and the pass manager wraps it rather than replacing it.
- `cfg_build` takes its function name from `p->name`, so a caller cannot name the same graph differently.
- Invalid IR now stops the compiler with `C02` before a dump, a pass or the backend, instead of producing a wrong class.
