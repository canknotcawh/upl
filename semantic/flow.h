#ifndef UPL_FLOW_H
#define UPL_FLOW_H

#include "ast.h"

/* Report E13 for a read that may happen before the variable is assigned, and W03
   for a statement after one that always returns. `list` is the item list of a
   function body or of the main body; `params` is the function parameter list, or
   NULL for the main body, because parameters are assigned on entry. */
void flow_check_body(const Ast *list, const Ast *params);

/* 1 when every path through `node` ends in a return. A following statement is
   then unreachable, so a function body that satisfies this cannot fall off its
   end. */
int flow_always_returns(const Ast *node);

#endif
