#ifndef UPL_PASS_H
#define UPL_PASS_H

#include <stddef.h>
#include <stdio.h>

#include "tac.h"

/* IR facts a pass may require. A provider computes each bit; the pass manager
   refuses a pass whose required analysis no provider computes, instead of running
   it on facts it did not get. */
typedef enum {
    IR_ANALYSIS_NONE = 0,
    IR_ANALYSIS_TAC = 1 << 0,    /* instruction list and operands */
    IR_ANALYSIS_USES = 1 << 1,   /* temporary definitions and uses */
    IR_ANALYSIS_LABELS = 1 << 2, /* label definitions and branch targets */
    IR_ANALYSIS_CFG = 1 << 3     /* basic blocks and edges */
} IrAnalysis;

/* Which parts of the IR a pass may change. A pass that reports a change must
   declare at least one bit, so a consumer knows what it can reuse. */
typedef enum {
    IR_CHANGE_NONE = 0,
    IR_CHANGE_QUADS = 1 << 0,
    IR_CHANGE_TEMPS = 1 << 1,
    IR_CHANGE_LABELS = 1 << 2,
    IR_CHANGE_BLOCKS = 1 << 3
} IrChange;

typedef struct {
    int instructions; /* instruction count before the pass */
    int temps;        /* distinct temporaries defined before */
    int labels;
    int blocks;       /* CFG blocks before, 0 when it cannot be built */
    int kept;         /* instruction count after the pass */
    int removed;      /* instructions the pass removed */
    int folded;       /* constants the pass folded, as it reports them */
    int changed;      /* 1 when the pass changed the IR */
    int temps_kept;   /* distinct temporaries defined after */
    int blocks_kept;  /* CFG blocks after */
} PassStats;

typedef int (*IrPassRun)(TacProgram *program, PassStats *stats);

typedef struct {
    const char *name;
    unsigned requires; /* IrAnalysis bits the pass needs */
    unsigned changes;  /* IrChange bits the pass may invalidate */
    int validate;      /* validate the TAC after the pass */
    IrPassRun run;     /* returns 0 on success */
} IrPass;

/* Run one pass on valid TAC. The manager validates the IR before the pass,
   checks the pass's analysis requirements, fills the statistics, verifies the
   declared changes and validates again when `validate` is set. Returns 0 on
   success and 1 on a contract violation, with the reason in `message`. */
int ir_pass_run(const IrPass *pass, TacProgram *program, PassStats *stats, char *message,
                 size_t size);

/* The passes of a level, in order: 0 = `-O0`, 1 = `-O1` (and `-O`), 2 =
   `-O2`. `count` receives their number; a level outside 0..2 has no passes. */
const IrPass *const *ir_pass_pipeline(int level, int *count);

/* Find a pass by the name `--pass=NAME` uses, or NULL. */
const IrPass *ir_pass_find(const char *name);

/* One deterministic line per pass: name, instruction and temporary counts
   before and after, basic blocks before and after, removed and folded
   instructions, and whether the pass changed the IR. */
void ir_pass_stats_print(const IrPass *pass, const PassStats *stats, FILE *out);

#endif
