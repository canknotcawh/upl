#ifndef UPL_OPT_H
#define UPL_OPT_H

#include "tac.h"

/* Fold arithmetic and comparisons whose operands are constants, and replace
   single-definition temporaries that hold a constant with that constant.
   Mutates the program in place; quads that only defined such a temporary are
   removed. */
void tac_optimize(TacProgram *p);

#endif
