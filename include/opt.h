#ifndef UPL_OPT_H
#define UPL_OPT_H

#include "tac.h"

/* Fold one binary op on constants. Returns 0 when the result is not defined
   here: division by zero would trap, and `INT_MIN / -1` and `INT_MIN % -1` are
   folded explicitly because C would leave them undefined while the JVM wraps.
   Arithmetic wraps like a Java `int`, so the optimizer and the runtime agree. */
int tac_fold_binary(TacOp op, long left, long right, long *out);

/* Fold arithmetic and comparisons whose operands are constants, and replace
   single-definition temporaries that hold a constant with that constant.
   Mutates the program in place; quads that only defined such a temporary are
   removed. Returns the number of constants it folded. */
int tac_optimize(TacProgram *p);

#endif
