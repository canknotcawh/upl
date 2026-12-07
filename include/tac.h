#ifndef UPL_TAC_H
#define UPL_TAC_H

#include <stdio.h>

#include "ast.h"
#include "type.h"

/* One operand of a quad. `OP_VAR` keeps the symbol name and its method-wide
   slot in `id`, so two variables that share a name in different scopes stay
   distinct. The `OP_` prefix keeps LABEL free for the quad op. */
typedef enum { OP_NONE, OP_VAR, OP_TEMP, OP_CONST, OP_LABEL } OperandKind;

typedef struct {
    OperandKind kind;
    Type type;
    int id;           /* VAR: slot, TEMP: temporary number, LABEL: label number */
    long value;       /* CONST */
    const char *name; /* VAR: symbol name, CALL: callee; owned by symbol.c */
    int uid;          /* VAR of a declared variable: its symbol id (vN), else 0 */
} Operand;

typedef enum {
    ASSIGN, ADD, MUL, GT, GE, EQ, LABEL, GOTO, IF_TRUE, IF_FALSE, PRINT,
    /* Rest of the UPL operator set, and calls, so every valid program has a
       representation. */
    SUB, DIV, MOD, LT, LE, NE, PARAM, CALL,
    /* The last instruction of a function body: its arg1 is the returned value.
       The program body ("main") has no return statement and ends without one. */
    RETURN
} TacOp;

typedef struct {
    TacOp op;
    Operand arg1;
    Operand arg2;
    Operand result;
    int line; /* 1-based source position of the construct this quad computes */
    int col;
} Quad;

typedef struct {
    Quad *quads;
    int count;
    int capacity;
    int temp_count;
    int label_count;
    Type *temp_types;
    int temp_capacity;
    const char *name; /* the function this program is; borrowed, "main" for the
                         program body */
    int param_count;  /* parameters occupy slots 0..param_count-1 (functions) */
    int is_entry;     /* 1 for the program body, whose slot 0 is String[] */
} TacProgram;

/* One TAC program per function body, plus the program body. `functions[0]` is
   always the entry body ("main"), and the rest keep source order, so the
   module is deterministic. */
typedef struct {
    TacProgram **functions;
    int count;
} TacModule;

/* Generate TAC for a semantically checked program: the program body first, then
   one program per function definition, each with a trailing RETURN. Function
   arguments stay PARAM quads before the CALL, as before. Returns NULL for a
   root that is not a program, or when memory runs out. */
TacModule *tac_generate_module(const Ast *root);
void tac_module_free(TacModule *module);

/* Print every program of the module, in order, separated by a `function NAME:`
   header. A module with one program prints exactly what `tac_print` prints. */
void tac_print_module(const TacModule *module, FILE *out);

void tac_print(const TacProgram *p, FILE *out);

/* Render one quad as `tac_print` writes it, without the trailing newline. Pass
   a NULL buffer to measure: returns the number of characters the text needs. */
size_t tac_format_quad(const Quad *quad, char *buffer, size_t size);
void tac_free(TacProgram *p);

#endif
