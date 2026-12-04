# Pass manager

`include/pass.h` and `src/pass.c` run IR passes. This phase adds the interface and one pass, the existing constant folding; it does not add an optimization algorithm.

## 1. A pass

```c
typedef enum {
    IR_ANALYSIS_NONE = 0,
    IR_ANALYSIS_TAC = 1 << 0,    /* instruction list and operands */
    IR_ANALYSIS_USES = 1 << 1,   /* temporary definitions and uses */
    IR_ANALYSIS_LABELS = 1 << 2, /* label definitions and branch targets */
    IR_ANALYSIS_CFG = 1 << 3     /* basic blocks and edges */
} IrAnalysis;

typedef enum {
    IR_CHANGE_NONE = 0,
    IR_CHANGE_QUADS = 1 << 0,
    IR_CHANGE_TEMPS = 1 << 1,
    IR_CHANGE_LABELS = 1 << 2,
    IR_CHANGE_BLOCKS = 1 << 3
} IrChange;

typedef int (*IrPassRun)(TacProgram *program, PassStats *stats);

typedef struct {
    const char *name;   /* the name in `--pass-stats` */
    unsigned requires;  /* analyses the pass needs */
    unsigned changes;   /* parts of the IR it may change */
    int validate;       /* validate the TAC after the pass */
    IrPassRun run;      /* 0 on success */
} IrPass;
```

A pass names itself, declares what it reads (`requires`), what it may invalidate (`changes`), whether the result is validated, and its entry point. Nothing else in the compiler knows about a particular pass.

## 2. Contract

`ir_pass_run(pass, program, stats, message, size)` runs one pass and returns 0 on success or 1 with the reason in `message`:

1. **Arguments.** The pass, the program and the statistics must not be NULL, and the pass must have a name and a run function.
2. **Required analysis.** `requires` must be a subset of the analyses a provider computes (`TAC`, `USES`, `LABELS`, `CFG`). The CFG is computed on demand from the validated TAC and is not cached between passes, so a pass that asks for it always sees the current program.
3. **Input validated.** The TAC is validated before the pass. Analysis bits and validation are not two implementations: `ir_validate` checks exactly the facts `TAC`, `USES` and `LABELS` name.
4. **Statistics.** The manager records the instruction, temporary and label counts before the pass, then the count kept and removed after it.
5. **Changes declared.** A pass that reports `changed` must declare at least one `IrChange` bit, and a pass may not add instructions (`removed < 0` is refused).
6. **Output validated.** When `validate` is set, the TAC is validated again. A pass that produces invalid IR is refused after running, so the invalid IR never reaches a later pass, a dump or the backend.
7. **No silent failure.** A failure leaves the message for `main`, which prints `upl: internal error [C02]: ...` and exits 2.

## 3. Statistics

```c
typedef struct {
    int instructions; /* before */
    int temps;        /* distinct temporaries defined before */
    int labels;
    int blocks;       /* CFG blocks before */
    int kept;         /* after */
    int removed;
    int folded;       /* as the pass reports it */
    int changed;
    int temps_kept;
    int blocks_kept;
} PassStats;
```

`ir_pass_stats_print` writes one deterministic line:

```text
pass fold-const: instructions=3->2 removed=1 folded=1 temps=1->0 blocks=1->1 changed=1
```

`--pass-stats` prints it for each pass that ran, so `--pass-stats -O` shows what `-O` did. Without `-O` no pass runs and nothing is printed.

## 4. Pipeline

```c
const IrPass *const *ir_pass_pipeline(int *count);
```

The pipeline is a static array of passes per level (section 5 of `doc/OPTIMIZATION_DESIGN.md`). `-O1` and `-O2` run their array instead of calling an optimizer directly, so a later pass is added to an array, not to `main`:

```c
static const IrPass *const level1[] = {&fold_const_pass};
static const IrPass *const level2[] = {&fold_const_pass, &const_prop_pass, &copy_prop_pass,
                                       &cse_pass, &dce_pass};
```

The first pass wraps the existing algorithm:

```c
static int run_fold_constants(TacProgram *program, PassStats *stats) {
    stats->folded = tac_optimize(program);
    stats->changed = stats->folded != 0;
    return 0;
}
```

It declares `IR_ANALYSIS_TAC | IR_ANALYSIS_USES | IR_ANALYSIS_LABELS` (the folding reads definitions, uses and labels), changes `IR_CHANGE_QUADS | IR_CHANGE_TEMPS`, and validates its result. The algorithm itself is unchanged, so `-O` output is unchanged; `tac_optimize` only gained a return value.

## 5. Adding a pass

1. Write `int run_<pass>(TacProgram *program, PassStats *stats)` and declare in `stats` what it changed.
2. Add a `static const IrPass <pass>_pass = { "name", needs, changes, 1, run_<pass> };`.
3. Append `&<pass>_pass` to `pipeline`.
4. If the pass needs an analysis no provider computes, add a provider and its bit instead of computing it inside the pass.
5. Add a case to `tests/ir/validate.c` (contract and statistics) and a golden in `tests/opt/` if the output changes.

No other stage changes: `main` runs the pipeline, the IR modules do not know pass names, and the backend sees only the IR.

## 6. Order of operations in `main`

1. Parse, check semantics, generate TAC.
2. Validate the TAC (`C02` on failure).
3. If `-O`, run the pipeline; validate before and after each pass, print statistics when `--pass-stats`.
4. Dump the IR (`--dump-ir`, `--tac`, `--dump-cfg`) or print the AST.
5. Emit the class.

Invalid IR is detected before a dump or the backend, not inside the emitted bytecode.

## 7. Limitations

- No analysis cache: the CFG is rebuilt per pass that asks for it, and every pass validates its input and output.
- The pipeline is one fixed sequence per level; `--pass=NAME` overrides it with the passes named on the command line.
- Statistics are counts, not timings, so they compare runs, not speed.
- A pass cannot be disabled by name on the command line; the pipeline is fixed.
- `--pass-stats` without `-O` prints nothing because no pass runs.
