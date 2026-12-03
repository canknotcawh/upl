# UPL control-flow graph

`include/cfg.h` and `src/cfg.c` turn the flat TAC that `src/tac.c` builds into basic blocks. The graph layer does not print TAC and does not optimize; it reads `TacProgram` and answers where control can go after each quad.

## 1. Representation

```c
typedef enum { CFG_FALLTHROUGH, CFG_GOTO, CFG_TRUE, CFG_FALSE } CfgTerminator;

typedef struct { int block; int taken; } CfgEdge;

typedef struct {
    int id;
    int first;  /* index of the first quad in the function's program */
    int count;  /* quads in this block; a block is never empty */
    int label;  /* TAC label defined at `first`, -1 otherwise */
    CfgTerminator terminator;
    CfgEdge edges[2];
    int edge_count;
    int *predecessors;
    int predecessor_count;
    int predecessor_capacity;
    int reachable;
} CfgBlock;

typedef struct {
    const TacProgram *tac;
    const char *name;
    CfgBlock *blocks;
    int block_count;
    int block_capacity;
    int *label_block; /* label number -> block number, -1 when absent */
    int label_count;
} CfgFunction;

typedef struct {
    CfgFunction *functions;
    int function_count;
    int function_capacity;
} Cfg;
```

- **Instruction list.** A block stores `first` and `count` into the function's quad array instead of copying the quads. The blocks partition `0..tac->count`, so an instruction cannot appear in two blocks and the validator can check that by comparing ranges.
- **Single entry.** Blocks are created only at the first quad, at every jump target, and at every quad after a jump. Each block therefore has one entry, at `first`.
- **Terminator.** The last quad decides `terminator`: `GOTO` gives `CFG_GOTO`, `if ... goto` gives `CFG_TRUE` or `CFG_FALSE`, and anything else gives `CFG_FALLTHROUGH`. Edges are `{block, taken}`, where `taken` marks the jump edge of a conditional, so DOT can label it `true`/`false`.
- **Successors.** At most two, in a fixed order: the jump target first (when one resolves), then the fall-through block (the next block, when it exists). A block that falls off the end of the program has no successor.
- **Predecessors.** A separate array per block, filled after all edges exist, in ascending block order. Reachability is a breadth-first walk from block 0, stored as a flag per block.

`Cfg` holds a list of functions. `cfg_build` creates the first function (named `main`), and `cfg_add_function` appends another. That keeps the representation ready for function TAC, which does not exist yet (section 7).

## 2. Construction from TAC

`cfg_build(tac, name)` builds one function:

1. A label is an `LABEL` quad whose result is `OP_LABEL`; a first pass maps each label to its quad index.
2. Leaders are the first quad, every jump target, and every quad after a `GOTO`, `IF_TRUE` or `IF_FALSE`.
3. The program is walked once, cutting a block at every leader.
4. `label`/`label_block` are filled from the `LABEL` quads at the start of blocks.
5. Each block's last quad decides the terminator, and its jump target (a label's block) or the next block gives its edges.
6. Predecessor lists are built from the edges, and a breadth-first walk from block 0 sets `reachable`.

A program with no quads (`begin end`) gives a function with no blocks; the validator allows that only for an empty program.

## 3. Validation

`cfg_validate(cfg, message, size)` recomputes everything it checks from the quads and the block split instead of trusting the builder:

| Check | Rejected when |
|---|---|
| block partition | blocks do not start at 0, are empty, overlap, leave a gap or stop before the last quad |
| block ids | `id` differs from the block's index |
| block labels | `label` differs from the `LABEL` quad at `first` |
| label table | `label_block[label]` is not the block that starts with that label |
| terminators | the stored terminator differs from the last quad's op |
| jump target | a `goto` or conditional names a label with no block |
| edges | its count or its `{block, taken}` values differ from the ones the quads imply |
| successor range | an edge target is outside `0..block_count-1` |
| predecessors | a block lists a block with no edge to it, misses one, or lists it a different number of times |
| reachability | a `reachable` flag differs from a breadth-first walk from block 0 |

The validator writes the first difference into the caller's buffer; `--dump-cfg` prints it as `upl: internal error [C01]: ...` and exits 2 rather than drawing a wrong graph. Function boundaries are block lists of their own, so an edge cannot leave its function: block ids are local to a function and an out-of-range target is rejected as a successor range error.

## 4. DOT output

`./upl --dump-cfg program.upl` prints:

```dot
digraph upl {
    node [shape=box, fontname="monospace", fontsize=10];
    subgraph cluster_0 {
        label="main";
        f0b0 [label="B0:\l    a@0 = 1\l    t0 = a@0 > 0\l    ifFalse t0 goto L0\l"];
        f0b1 [label="B1:\l    print 1\l    goto L1\l"];
        f0b2 [label="B2:\lL0:\l    print 2\l"];
        f0b3 [label="B3:\lL1:\l    print 3\l"];
        f0b0 -> f0b2 [label="false"];
        f0b0 -> f0b1 [label="true"];
        f0b1 -> f0b3 [label="goto"];
        f0b2 -> f0b3 [label="fallthrough"];
    }
}
```

- Node names are `f<function>b<block>`, so every node is unique across clusters.
- The label text is the block header and its quads as `tac_print` writes them, separated by `\l` for left alignment. It comes from `tac_format_quad`, so the graph and `--tac` describe the same instructions.
- Edge labels are `true`/`false` for a conditional (from `taken`), `goto` for a jump, and `fallthrough` otherwise.
- An unreachable block is drawn with `style=dashed`.
- `--dump-cfg --tac` prints the TAC, then the graph.

## 5. Examples

`tests/cfg/` compares the output with goldens:

| Case | Shape |
|---|---|
| `straight_line.upl` | one block, no edges |
| `if_else.upl` | 4 blocks: condition, then, else, join |
| `nested_branches.upl` | 8 blocks including a loop inside an `else` |
| `do_while.upl` | 2 blocks with a self edge on the loop body |
| `for_loop.upl` | 4 blocks: init, condition, body, exit |
| `nested_loops.upl` | 5 blocks with a `for` inside a `do/while` |
| `loop_conditional.upl` | 5 blocks with an `if/else` inside a loop |
| `empty.upl` | no blocks |
| `functions_main_only.upl` | one cluster holding the main code only |
| `break_rejected.upl` | rejected: UPL has no `break` |

`tests/cfg/validate.c` builds graphs from synthetic TAC and checks each validator rule, the dashed unreachable block, and two clusters from two functions.

## 6. Invariants

- The blocks partition the TAC: concatenating their instruction ranges in order reproduces `--tac` exactly, which the partition check enforces.
- Every edge is the one the terminator implies, so a graph cannot have a missing or invented edge.
- A conditional block's edges are (jump target, `taken` 1) and (next block, `taken` 0), and a jump block has exactly one target. A fall-through block has an edge only when a next block exists.
- Reachability is derived, not stored by the builder: the validator recomputes it.

## 7. Limitations

- **Function bodies are not in the TAC** (audit F-01), so `--dump-cfg` draws the main code and `cfg_add_function` exists for a later phase. The `functions_main_only` case shows the current behaviour, and the harness proves that a graph with two functions is representable and drawn as two clusters.
- **Unreachable blocks cannot come from UPL today.** With the current generator no quad is skipped by a jump, so every block is reachable; the harness builds one from synthetic TAC and checks that the validator accepts it and the DOT dashes it.
- **No pre-test `while`.** UPL spells a loop with a condition as `do { ... } while (...);`, and that post-test loop is the while-style case (`do_while.upl`). A leading `while (cond) do { ... }` is a syntax error, so there is no pre-test loop to graph.
- **No `break`/`continue`.** The language has neither, so there is no CFG test for them; the suite checks that `break` is rejected instead of being silently dropped.
- **Graphviz is not installed on this machine**, so the suite validates the DOT syntax with `tests/cfg/check_dot.py` rather than rendering it. The output follows the DOT grammar in section 4.
- **No optimization.** `-O` runs before the graph is built, so the graph shows the optimized TAC when `-O` is given; this phase adds no passes.
- The graph is rebuilt for the dump and freed afterwards; nothing else uses it yet.
