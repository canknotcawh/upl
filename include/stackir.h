#ifndef UPL_STACKIR_H
#define UPL_STACKIR_H

#include <stddef.h>
#include <stdio.h>

#include "tac.h"

/* A backend-level instruction set with one explicit operand-stack effect per
   instruction. Every instruction mirrors one JVM instruction (PRINT expands to
   `getstatic` + `invokevirtual`, and INVOKE is one `invokestatic`), so the
   stack analysis below and the emitter agree on what the JVM does. */
typedef enum {
    SIR_PUSH_CONST, /* push an int constant                      +1 */
    SIR_LOAD,       /* load a local                              +1 */
    SIR_STORE,      /* store into a local                        -1 */
    SIR_ADD,        /* pop two ints, push their sum              -1 */
    SIR_SUB,        /* pop two ints, push the difference         -1 */
    SIR_MUL,        /* pop two ints, push the product            -1 */
    SIR_DIV,        /* pop two ints, push the quotient           -1 */
    SIR_REM,        /* pop two ints, push the remainder          -1 */
    SIR_COMPARE,    /* pop two ints, branch when the test holds  -2 */
    SIR_IF_TRUE,    /* pop one int, branch when it is nonzero    -1 */
    SIR_IF_FALSE,   /* pop one int, branch when it is zero       -1 */
    SIR_GOTO,       /* branch                                    0 */
    SIR_LABEL,      /* branch target                             0 */
    SIR_PUSH_OUT,   /* push System.out                            +1 */
    SIR_PRINT,      /* pop the stream and one value, print it     -2 */
    SIR_INVOKE,     /* pop `argc` args, push the result (all UPL
                       functions return an int or a bool)       1-argc */
    SIR_RETURN,     /* pop the result and leave the method       -1, no successor */
    SIR_RETURN_VOID /* leave the method                          0, no successor */
} StackOp;

typedef enum { SIR_LT, SIR_LE, SIR_GT, SIR_GE, SIR_EQ, SIR_NE } StackCmp;

typedef struct {
    StackOp op;
    StackCmp cmp; /* SIR_COMPARE */
    int local;    /* SIR_LOAD, SIR_STORE: index into the method's locals */
    int value;    /* SIR_PUSH_CONST; SIR_PRINT: 1 when the value is a bool */
    int label;    /* SIR_LABEL, SIR_GOTO, SIR_COMPARE, SIR_IF_TRUE, SIR_IF_FALSE */
    int callee;   /* SIR_INVOKE: index in StackModule.methods */
    int argc;     /* SIR_INVOKE */
    int line;     /* source position of the TAC instruction it came from */
    int col;
} StackInstr;

/* A symbolic local: a TAC variable slot or a temporary. Slots are assigned
   after the live ranges are known, so `slots[i]` is the JVM slot of locals[i]. */
typedef struct {
    int from_temp;
    int tac_id;
} StackLocal;

typedef struct {
    const char *name;  /* function name; borrowed from the TAC program */
    int is_entry;      /* 1 for main, whose descriptor is ([Ljava/lang/String;)V */
    int param_count;   /* parameters occupy JVM slots 0..param_count-1 */
    int returns_value; /* 0 only for the entry method */
    StackLocal *locals;
    int local_count;
    int locals_capacity; /* size of the locals array */
    int *slots;       /* local index -> JVM slot, filled by stackir_allocate */
    StackInstr *instrs;
    int count;
    int instrs_capacity; /* size of the instrs array */
    int label_count;
    int max_stack;    /* from stackir_analyze */
    int max_locals;   /* from stackir_allocate */
} StackMethod;

typedef struct {
    StackMethod *methods;
    int count; /* methods[0] is the entry method */
} StackModule;

/* Lower every TAC program to a method, analyze its operand stack and assign
   local slots. Returns 1 on success; on failure writes the first problem into
   `message` and leaves nothing allocated. */
int stackir_build(const TacModule *tac, StackModule *out, char *message, size_t size);
void stackir_module_free(StackModule *module);

/* Deterministic textual dump used by `--dump-ir stack`. */
int stackir_dump(const StackModule *module, FILE *out);

/* Stack effect of one instruction: values popped from and pushed onto the
   operand stack. SIR_INVOKE is the only op whose pop count depends on the
   instruction (`argc`), and `stackir_effect` reports it as 0. */
void stackir_effect(StackOp op, int *pop, int *push);

/* Extra stack slot an instruction needs while it runs, on top of its depth
   before execution. Every instruction of this set is a single JVM instruction
   whose effect is fully described by `stackir_effect`, so this is always 0 and
   exists for the analysis to stay explicit. */
int stackir_peak_extra(StackOp op);

const char *stackir_op_name(StackOp op);
const char *stackir_cmp_name(StackCmp cmp);

/* "(I...I)V" for the entry method, "(I...I)I" otherwise. */
int stackir_descriptor(const StackMethod *method, char *buffer, size_t size);

/* Control-flow-aware operand stack analysis. For every reachable instruction
   `depth[i]` is the stack depth before it runs; blocks record their entry,
   exit and peak depths. Rejects underflow, a merge with two different depths,
   a return that leaves values behind, and a method that falls off its end with
   a nonempty stack. Returns 1 on success and 0 with `message` set otherwise. */
typedef struct {
    int *depth; /* per instruction, -1 when unreachable */
    int *block; /* per instruction */
    int block_count;
    int *block_start;
    int *block_end; /* last instruction index */
    int *block_in;
    int *block_out;
    int *block_max;
    int max_depth;
} StackAnalysis;

int stackir_analyze(const StackMethod *method, StackAnalysis *analysis, char *message,
                    size_t size);
void stackir_analysis_free(StackAnalysis *analysis);

/* Assign JVM slots from live ranges: parameters keep 0..param_count-1, the
   entry method keeps slot 0 for String[], and a slot is reused only by locals
   that are never live at the same instruction. */
int stackir_allocate(StackMethod *method, char *message, size_t size);

#endif
