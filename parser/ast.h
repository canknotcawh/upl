#ifndef UPL_AST_H
#define UPL_AST_H

#include <stdio.h>

typedef enum {
    AST_PROGRAM, AST_BLOCK, AST_DECL, AST_ASSIGN, AST_IF, AST_DO_WHILE,
    AST_FOR, AST_FOR_TAIL, AST_PRINT, AST_BINARY, AST_IDENTIFIER, AST_INTEGER,
    AST_UNARY, AST_BOOL_LITERAL,
    AST_FUNC, AST_PARAM, AST_CALL, AST_RETURN
} AstKind;

struct Sym;
struct Scope;

typedef struct Ast Ast;
struct Ast {
    AstKind kind;
    char *text;
    long integer;
    int line;   /* 1-based source position of the first token of the node; 0 if unset */
    int col;
    struct Sym *sym;     /* declaration/function symbol, filled by semantic analysis */
    struct Scope *scope; /* block/for/function scope, filled by symbol_build */
    Ast *left;
    Ast *middle;
    Ast *right;
    Ast *next;
};

char *ast_strdup(const char *s);
Ast *ast_make(AstKind kind, const char *text, int line, int col,
              Ast *left, Ast *middle, Ast *right);
Ast *ast_integer(long value, int line, int col);
Ast *ast_bool(int value, int line, int col);
Ast *ast_append(Ast *list, Ast *item);
void ast_print(const Ast *node, int depth);
void ast_fprint(FILE *out, const Ast *node, int depth);
void ast_free(Ast *node);
const char *ast_kind_name(AstKind kind);

#endif
