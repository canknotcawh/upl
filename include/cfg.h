#ifndef UPL_CFG_H
#define UPL_CFG_H

#include <stddef.h>
#include <stdio.h>

#include "ir.h"
#include "tac.h"

/* A basic block is a maximal run of quads with one entry and one terminator.
   The block keeps the index range of its instructions in the function's TAC
   program instead of copying them, so an instruction cannot belong to two
   blocks: the ranges partition the program. A block's terminator is the IR flow
   kind of its last quad; `ir.h` defines the kinds, so the CFG keeps no second
   copy of that mapping. */

typedef struct {
    int block; /* successor number inside the same function */
    int taken; /* 1 for the jump edge of a conditional, 0 for the fall-through */
} CfgEdge;

typedef struct {
    int id;
    int first; /* index of the first quad in the function's TAC program */
    int count; /* number of quads; a block is never empty */
    int label; /* TAC label defined at the first quad, -1 otherwise */
    IrFlow terminator;
    CfgEdge edges[2]; /* at most the branch target and the fall-through */
    int edge_count;
    int *predecessors;
    int predecessor_count;
    int predecessor_capacity;
    int reachable;
} CfgBlock;

typedef struct {
    const TacProgram *tac;
    const char *name; /* "main"; borrowed, not copied */
    CfgBlock *blocks;
    int block_count;
    int block_capacity;
    /* label number -> block number, -1 when the label is not in this function */
    int *label_block;
    int label_count;
} CfgFunction;

typedef struct {
    CfgFunction *functions;
    int function_count;
    int function_capacity;
} Cfg;

/* Build a CFG for one validated TAC program, named by `p->name`. Returns NULL
   for NULL input or when memory runs out. A program with no quads gives a
   function with no blocks. */
Cfg *cfg_build(const TacProgram *p);

/* Append another function to a CFG. Function boundaries are block lists of
   their own, and no edge may cross them. Returns 0 on success. */
int cfg_add_function(Cfg *cfg, const TacProgram *p);

void cfg_free(Cfg *cfg);

/* Recompute every block split, edge, predecessor list and reachability flag,
   and compare them with the graph. Writes the first difference into `message`
   (which may be NULL) and returns 0. */
int cfg_validate(const Cfg *cfg, char *message, size_t size);

/* Write Graphviz DOT for the whole graph, one cluster per function. Returns 0
   on success. */
int cfg_dump_dot(const Cfg *cfg, FILE *out);

#endif
