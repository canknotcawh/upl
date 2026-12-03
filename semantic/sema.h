#ifndef UPL_SEMA_H
#define UPL_SEMA_H

#include "ast.h"

/* Build the symbol table, annotate the AST and report semantic diagnostics. */
void sema_check(Ast *program);

#endif
