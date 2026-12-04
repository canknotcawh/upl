#ifndef UPL_IR_H
#define UPL_IR_H

#include <stddef.h>
#include <stdio.h>

#include "tac.h"

/* How control leaves an instruction. `Quad` has one terminator kind, and the
   CFG, its validator and the DOT labels all use this type, so the mapping from
   quad to flow has one implementation. */
typedef enum { IR_FALLTHROUGH, IR_GOTO, IR_TRUE, IR_FALSE, IR_RETURN } IrFlow;

int ir_is_jump(TacOp op);
IrFlow ir_flow(const Quad *quad);

/* Label of a jump, or -1 when the quad is not a jump or its target is not a
   label operand. */
int ir_target(const Quad *quad);

/* Count and describe the successors of a block whose last quad is `quad`: `next`
   is the following block (-1 when there is none) and `target` the block of the
   jump label (-1 when the label has no block). Writes the blocks and their
   `taken` flags in the order the CFG stores them, the jump target first, and
   returns the count (0, 1 or 2). */
int ir_successors(const Quad *quad, int next, int target, int *blocks, int *taken);

/* Check the TAC: operand kinds and ranges, instruction operands, source
   positions, definitions and uses of temporaries, label definitions and branch
   targets, and the single-function boundary. A RETURN ends its program and has
   no successor. Writes the first problem into `message` and returns 0; returns
   1 for a valid program. */
int ir_validate(const TacProgram *program, char *message, size_t size);

typedef enum { IR_TEXT_TAC, IR_TEXT_CFG, IR_TEXT_STACK } IrTextKind;

const char *ir_text_kind_name(IrTextKind kind);

/* Write a deterministic textual dump of valid IR: the TAC as `--tac` prints it,
   the CFG as DOT, or the Stack IR. Returns 0 on success, 2 when the dump
   cannot be produced and `message` then says why. */
int ir_dump(const TacProgram *program, IrTextKind kind, FILE *out, char *message, size_t size);

#endif
