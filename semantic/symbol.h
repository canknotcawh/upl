#ifndef UPL_SYMBOL_H
#define UPL_SYMBOL_H

#include "ast.h"
#include "type.h"

#define SYM_BUCKETS 97

typedef enum { SYM_VAR, SYM_FUNC } SymKind;

typedef struct Param {
    Type type;
    char *name;
    struct Param *next;
} Param;

typedef struct Sym {
    char *name;
    SymKind kind;
    int uid;          /* 1-based id inside its kind (variables v1.., functions f1..) */
    Type type;        /* variable type, or function return type */
    Param *params;    /* NULL for variables */
    int slot;         /* JVM local slot, -1 when not assigned */
    int line, col;    /* declaration position */
    int initialized;
    int used;         /* 1 if the variable is read at least once */
    struct Sym *next; /* hash chain */
} Sym;

typedef struct Scope {
    Sym *bucket[SYM_BUCKETS];
    struct Scope *parent;
    struct Scope *first_child;
    struct Scope *last_child;
    struct Scope *next_sibling;
    int depth;
    int index; /* 0 for the global scope, then one number per scope created */
    int next_slot;
    char label[64];
} Scope;

Scope *symbol_global(void);
void symbol_reset(void);
Scope *scope_create(Scope *parent, const char *label);

/* Define a symbol in `scope`; returns it with slot -1. A duplicate name in the
   same scope is reported as E02 and still defined, so later uses resolve. */
Sym *scope_define(Scope *scope, const char *name, SymKind kind, Type type, int line, int col);
Sym *scope_lookup_local(const Scope *scope, const char *name);
Sym *scope_lookup(const Scope *scope, const char *name);

/* Build the tables for a parsed program, annotate declaration nodes and set the
   scope pointers on blocks, for statements and functions. */
void symbol_build(Ast *program);
void symbol_print(const Scope *scope, int depth);
void symbol_check_unused(const Scope *scope);

#endif