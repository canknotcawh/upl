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
} Operand;

typedef enum {
    ASSIGN, ADD, MUL, GT, GE, EQ, LABEL, GOTO, IF_TRUE, IF_FALSE, PRINT,
    /* Rest of the UPL operator set, and calls, so every valid program has a
       representation. */
    SUB, DIV, MOD, LT, LE, NE, PARAM, CALL
} TacOp;

typedef struct {
    TacOp op;
    Operand arg1;
    Operand arg2;
    Operand result;
} Quad;

typedef struct {
    Quad *quads;
    int count;
    int capacity;
    int temp_count;
    int label_count;
    Type *temp_types;
    int temp_capacity;
} TacProgram;

/* Generate TAC for a semantically checked program. Function definitions are not
   part of the flat program; a call keeps its arguments as PARAM quads and takes
   its result type from the callee symbol. Returns NULL for a root that is not a
   program, or when memory runs out. */
TacProgram *tac_generate(const Ast *root);
void tac_print(const TacProgram *p, FILE *out);

/* Render one quad as `tac_print` writes it, without the trailing newline. Pass
   a NULL buffer to measure: returns the number of characters the text needs. */
size_t tac_format_quad(const Quad *quad, char *buffer, size_t size);
void tac_free(TacProgram *p);

#endif
