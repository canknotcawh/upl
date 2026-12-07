#include "stackir.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#define SIR_MAX_SLOTS 65535

static int fail(char *message, size_t size, const char *format, ...) {
    if (message != NULL && size > 0) {
        va_list args;

        va_start(args, format);
        vsnprintf(message, size, format, args);
        va_end(args);
    }
    return 0;
}

void stackir_effect(StackOp op, int *pop, int *push) {
    int in = 0;
    int out = 0;

    switch (op) {
    case SIR_PUSH_CONST:
    case SIR_LOAD:
        out = 1;
        break;
    case SIR_STORE:
        in = 1;
        break;
    case SIR_ADD:
    case SIR_SUB:
    case SIR_MUL:
    case SIR_DIV:
    case SIR_REM:
        in = 2;
        out = 1;
        break;
    case SIR_COMPARE:
        in = 2;
        break;
    case SIR_IF_TRUE:
    case SIR_IF_FALSE:
        in = 1;
        break;
    case SIR_GOTO:
    case SIR_LABEL:
        break;
    case SIR_PUSH_OUT:
        out = 1;
        break;
    case SIR_PRINT:
        /* The stream and the value. */
        in = 2;
        break;
    case SIR_INVOKE:
        /* argc arguments are popped; see the header. */
        out = 1;
        break;
    case SIR_RETURN:
        in = 1;
        break;
    case SIR_RETURN_VOID:
        break;
    }
    if (pop != NULL) *pop = in;
    if (push != NULL) *push = out;
}

int stackir_peak_extra(StackOp op) {
    (void)op;
    return 0;
}

const char *stackir_op_name(StackOp op) {
    switch (op) {
    case SIR_PUSH_CONST:
        return "push";
    case SIR_LOAD:
        return "load";
    case SIR_STORE:
        return "store";
    case SIR_ADD:
        return "add";
    case SIR_SUB:
        return "sub";
    case SIR_MUL:
        return "mul";
    case SIR_DIV:
        return "div";
    case SIR_REM:
        return "rem";
    case SIR_COMPARE:
        return "compare";
    case SIR_IF_TRUE:
        return "iftrue";
    case SIR_IF_FALSE:
        return "iffalse";
    case SIR_GOTO:
        return "goto";
    case SIR_LABEL:
        return "label";
    case SIR_PUSH_OUT:
        return "getstatic";
    case SIR_PRINT:
        return "print";
    case SIR_INVOKE:
        return "invoke";
    case SIR_RETURN:
        return "return";
    case SIR_RETURN_VOID:
        return "return-void";
    }
    return "?";
}

const char *stackir_cmp_name(StackCmp cmp) {
    switch (cmp) {
    case SIR_LT:
        return "lt";
    case SIR_LE:
        return "le";
    case SIR_GT:
        return "gt";
    case SIR_GE:
        return "ge";
    case SIR_EQ:
        return "eq";
    case SIR_NE:
        return "ne";
    }
    return "?";
}

int stackir_descriptor(const StackMethod *method, char *buffer, size_t size) {
    size_t used = 0;
    int index;

    if (method == NULL || buffer == NULL || size == 0) return 0;
    buffer[used++] = '(';
    if (method->is_entry) {
        static const char args[] = "[Ljava/lang/String;";

        if (used + sizeof(args) + 2 > size) return 0;
        memcpy(buffer + used, args, sizeof(args) - 1);
        used += sizeof(args) - 1;
    } else {
        for (index = 0; index < method->param_count; ++index) {
            if (used + 2 >= size) return 0;
            buffer[used++] = 'I';
        }
    }
    if (used + 3 >= size) return 0;
    buffer[used++] = ')';
    buffer[used++] = method->is_entry ? 'V' : 'I';
    buffer[used] = '\0';
    return 1;
}

/* ---------------------------------------------------------------- lowering */

typedef struct {
    const TacModule *tac;
    StackModule *module;
    StackMethod *method;
    int *var_local;
    int var_capacity;
    int *temp_local;
    int temp_capacity;
    int next_label;
    Operand *pending;
    int pending_count;
    int pending_capacity;
    int failed;
    char message[256];
} Lower;

static void lower_error(Lower *low, const char *format, ...) {
    va_list args;

    if (low->failed) return;
    va_start(args, format);
    vsnprintf(low->message, sizeof(low->message), format, args);
    va_end(args);
    low->failed = 1;
}

static StackInstr *append(Lower *low, StackOp op, int line, int col) {
    StackMethod *method = low->method;
    StackInstr *instr;

    if (method->count == method->instrs_capacity) {
        int capacity = method->instrs_capacity ? method->instrs_capacity * 2 : 32;
        StackInstr *grown = (StackInstr *)realloc(method->instrs, (size_t)capacity * sizeof(*grown));

        if (grown == NULL) {
            lower_error(low, "out of memory while building the Stack IR");
            return NULL;
        }
        method->instrs = grown;
        method->instrs_capacity = capacity;
    }
    instr = &method->instrs[method->count++];
    memset(instr, 0, sizeof(*instr));
    instr->op = op;
    instr->cmp = SIR_LT;
    instr->local = -1;
    instr->label = -1;
    instr->callee = -1;
    instr->line = line > 0 ? line : 1;
    instr->col = col > 0 ? col : 1;
    return instr;
}

/* One local per TAC variable slot or temporary number, interned on demand. */
static int local_index(Lower *low, int from_temp, int tac_id) {
    int **map = from_temp ? &low->temp_local : &low->var_local;
    int *capacity = from_temp ? &low->temp_capacity : &low->var_capacity;
    StackMethod *method = low->method;
    int *grown;
    int index;

    if (tac_id < 0) {
        lower_error(low, "a %s has no %s", from_temp ? "temporary" : "variable",
                    from_temp ? "number" : "slot");
        return -1;
    }
    if (tac_id >= *capacity) {
        int size = *capacity ? *capacity * 2 : 8;

        while (size <= tac_id) size *= 2;
        grown = (int *)realloc(*map, (size_t)size * sizeof(*grown));
        if (grown == NULL) {
            lower_error(low, "out of memory while numbering locals");
            return -1;
        }
        for (index = *capacity; index < size; ++index) grown[index] = -1;
        *map = grown;
        *capacity = size;
    }
    if ((*map)[tac_id] < 0) {
        StackLocal *locals;

        if (method->local_count == method->locals_capacity) {
            int size = method->locals_capacity ? method->locals_capacity * 2 : 16;

            locals = (StackLocal *)realloc(method->locals, (size_t)size * sizeof(*locals));
            if (locals == NULL) {
                lower_error(low, "out of memory while growing the local list");
                return -1;
            }
            method->locals = locals;
            method->locals_capacity = size;
        }
        method->locals[method->local_count].from_temp = from_temp;
        method->locals[method->local_count].tac_id = tac_id;
        (*map)[tac_id] = method->local_count++;
    }
    return (*map)[tac_id];
}

static void lower_value(Lower *low, Operand operand, int line, int col) {
    StackInstr *instr;

    switch (operand.kind) {
    case OP_CONST:
        instr = append(low, SIR_PUSH_CONST, line, col);
        if (instr != NULL) instr->value = (int)operand.value;
        break;
    case OP_VAR:
        instr = append(low, SIR_LOAD, line, col);
        if (instr != NULL) instr->local = local_index(low, 0, operand.id);
        break;
    case OP_TEMP:
        instr = append(low, SIR_LOAD, line, col);
        if (instr != NULL) instr->local = local_index(low, 1, operand.id);
        break;
    default:
        lower_error(low, "instruction needs a value operand");
        break;
    }
}

static void lower_target(Lower *low, Operand operand, StackInstr *instr) {
    if (instr == NULL) return;
    if (operand.kind != OP_LABEL) {
        lower_error(low, "instruction needs a label target");
        return;
    }
    instr->label = operand.id;
}

static void lower_store(Lower *low, Operand operand, int line, int col) {
    StackInstr *instr = append(low, SIR_STORE, line, col);

    if (instr == NULL) return;
    if (operand.kind == OP_VAR) {
        instr->local = local_index(low, 0, operand.id);
    } else if (operand.kind == OP_TEMP) {
        instr->local = local_index(low, 1, operand.id);
    } else {
        lower_error(low, "instruction result is not a variable or a temporary");
    }
}

static StackCmp compare_of(TacOp op) {
    switch (op) {
    case LT:
        return SIR_LT;
    case LE:
        return SIR_LE;
    case GT:
        return SIR_GT;
    case GE:
        return SIR_GE;
    case EQ:
        return SIR_EQ;
    default:
        return SIR_NE;
    }
}

/* A comparison is modeled like the JVM: pop two values and branch, then
   materialize the boolean as 0/1 and store it. */
static void lower_compare(Lower *low, const Quad *quad) {
    const int true_label = low->next_label++;
    const int end_label = low->next_label++;
    StackInstr *compare;

    lower_value(low, quad->arg1, quad->line, quad->col);
    lower_value(low, quad->arg2, quad->line, quad->col);
    compare = append(low, SIR_COMPARE, quad->line, quad->col);
    if (compare != NULL) {
        compare->cmp = compare_of(quad->op);
        compare->label = true_label;
    }
    {
        StackInstr *zero = append(low, SIR_PUSH_CONST, quad->line, quad->col);

        if (zero != NULL) zero->value = 0;
    }
    {
        StackInstr *jump = append(low, SIR_GOTO, quad->line, quad->col);

        if (jump != NULL) jump->label = end_label;
    }
    {
        StackInstr *target = append(low, SIR_LABEL, quad->line, quad->col);

        if (target != NULL) target->label = true_label;
    }
    {
        StackInstr *one = append(low, SIR_PUSH_CONST, quad->line, quad->col);

        if (one != NULL) one->value = 1;
    }
    {
        StackInstr *end = append(low, SIR_LABEL, quad->line, quad->col);

        if (end != NULL) end->label = end_label;
    }
    lower_store(low, quad->result, quad->line, quad->col);
}

static int find_method(const StackModule *module, const char *name) {
    int index;

    if (name == NULL) return -1;
    for (index = 0; index < module->count; ++index) {
        if (module->methods[index].name != NULL && strcmp(module->methods[index].name, name) == 0) {
            return index;
        }
    }
    return -1;
}

static void lower_call(Lower *low, const Quad *quad) {
    const long argc = quad->arg2.value;
    const int callee = find_method(low->module, quad->arg1.name);
    StackInstr *instr;
    int index;

    if (callee < 0) {
        lower_error(low, "call to unknown function '%s'",
                    quad->arg1.name != NULL ? quad->arg1.name : "?");
        return;
    }
    if (argc < 0 || argc != low->pending_count) {
        lower_error(low, "call to '%s' passes %ld argument(s) but %d param(s) are pending",
                    quad->arg1.name != NULL ? quad->arg1.name : "?", argc, low->pending_count);
        return;
    }
    for (index = 0; index < low->pending_count; ++index) {
        lower_value(low, low->pending[index], quad->line, quad->col);
    }
    instr = append(low, SIR_INVOKE, quad->line, quad->col);
    if (instr != NULL) {
        instr->callee = callee;
        instr->argc = (int)argc;
    }
    low->pending_count = 0;
    lower_store(low, quad->result, quad->line, quad->col);
}

static void lower_param(Lower *low, Operand operand) {
    Operand *grown;

    if (low->pending_count == low->pending_capacity) {
        int capacity = low->pending_capacity ? low->pending_capacity * 2 : 8;

        grown = (Operand *)realloc(low->pending, (size_t)capacity * sizeof(*grown));
        if (grown == NULL) {
            lower_error(low, "out of memory while collecting call arguments");
            return;
        }
        low->pending = grown;
        low->pending_capacity = capacity;
    }
    low->pending[low->pending_count++] = operand;
}

static void lower_quad(Lower *low, const Quad *quad) {
    StackInstr *instr;

    switch (quad->op) {
    case ASSIGN:
        lower_value(low, quad->arg1, quad->line, quad->col);
        lower_store(low, quad->result, quad->line, quad->col);
        break;
    case ADD:
    case SUB:
    case MUL:
    case DIV:
    case MOD:
        lower_value(low, quad->arg1, quad->line, quad->col);
        lower_value(low, quad->arg2, quad->line, quad->col);
        append(low,
               quad->op == ADD   ? SIR_ADD
               : quad->op == SUB ? SIR_SUB
               : quad->op == MUL ? SIR_MUL
               : quad->op == DIV ? SIR_DIV
                                 : SIR_REM,
               quad->line, quad->col);
        lower_store(low, quad->result, quad->line, quad->col);
        break;
    case LT:
    case LE:
    case GT:
    case GE:
    case EQ:
    case NE:
        lower_compare(low, quad);
        break;
    case LABEL:
        instr = append(low, SIR_LABEL, quad->line, quad->col);
        lower_target(low, quad->result, instr);
        break;
    case GOTO:
        instr = append(low, SIR_GOTO, quad->line, quad->col);
        lower_target(low, quad->result, instr);
        break;
    case IF_TRUE:
    case IF_FALSE:
        lower_value(low, quad->arg1, quad->line, quad->col);
        instr = append(low, quad->op == IF_TRUE ? SIR_IF_TRUE : SIR_IF_FALSE, quad->line,
                       quad->col);
        lower_target(low, quad->result, instr);
        break;
    case PRINT:
        /* The stream is pushed before the value: the class files this backend
           writes are version 45, and their verifier rejects the other order. */
        append(low, SIR_PUSH_OUT, quad->line, quad->col);
        lower_value(low, quad->arg1, quad->line, quad->col);
        instr = append(low, SIR_PRINT, quad->line, quad->col);
        if (instr != NULL) instr->value = quad->arg1.type == TY_BOOL ? 1 : 0;
        break;
    case PARAM:
        lower_param(low, quad->arg1);
        break;
    case CALL:
        lower_call(low, quad);
        break;
    case RETURN:
        lower_value(low, quad->arg1, quad->line, quad->col);
        append(low, SIR_RETURN, quad->line, quad->col);
        break;
    default:
        lower_error(low, "unknown TAC op %d", (int)quad->op);
        break;
    }
}

static int last_returns(const StackMethod *method) {
    if (method->count == 0) return 0;
    return method->instrs[method->count - 1].op == SIR_RETURN ||
           method->instrs[method->count - 1].op == SIR_RETURN_VOID;
}

static int lower_program(const TacModule *tac, int program_index, StackModule *module,
                         char *message, size_t size) {
    const TacProgram *program = tac->functions[program_index];
    StackMethod *method = &module->methods[program_index];
    Lower low;
    int index;

    memset(&low, 0, sizeof(low));
    low.tac = tac;
    low.module = module;
    low.method = method;
    method->name = program->name;
    method->is_entry = program->is_entry;
    method->param_count = program->param_count;
    method->returns_value = !program->is_entry;
    method->label_count = program->label_count;
    low.next_label = program->label_count;

    for (index = 0; index < program->count && !low.failed; ++index) {
        lower_quad(&low, &program->quads[index]);
    }
    if (low.pending_count != 0 && !low.failed) {
        lower_error(&low, "call arguments are not followed by a call");
    }
    if (!low.failed && !last_returns(method)) {
        if (program->is_entry) {
            append(&low, SIR_RETURN_VOID, 1, 1);
        } else {
            StackInstr *value = append(&low, SIR_PUSH_CONST, 1, 1);

            if (value != NULL) value->value = 0;
            append(&low, SIR_RETURN, 1, 1);
        }
    }

    free(low.var_local);
    free(low.temp_local);
    free(low.pending);
    if (low.failed) {
        fail(message, size, "%s", low.message);
        return 0;
    }
    /* Comparisons introduce labels past the TAC's own, and the analysis must
       accept them as targets. */
    if (low.next_label > method->label_count) method->label_count = low.next_label;
    return 1;
}

/* ---------------------------------------------------------------- analysis */

static int *label_table(const StackMethod *method) {
    const int count = method->label_count > 0 ? method->label_count : 1;
    int *table = (int *)malloc((size_t)count * sizeof(*table));
    int index;

    if (table == NULL) return NULL;
    for (index = 0; index < method->label_count; ++index) table[index] = -1;
    for (index = 0; index < method->count; ++index) {
        if (method->instrs[index].op == SIR_LABEL) {
            const int label = method->instrs[index].label;

            if (label >= 0 && label < method->label_count) table[label] = index;
        }
    }
    return table;
}

/* Successors of instruction `i`: the branch target first, then the following
   instruction. A branch to a missing label reports -1. */
static int successors(const StackMethod *method, const int *label_at, int i, int *blocks) {
    const StackInstr *instr = &method->instrs[i];
    const int next = i + 1 < method->count ? i + 1 : -1;
    int count = 0;

    switch (instr->op) {
    case SIR_RETURN:
    case SIR_RETURN_VOID:
        return 0;
    case SIR_GOTO:
        blocks[count++] = instr->label >= 0 && instr->label < method->label_count
                              ? label_at[instr->label]
                              : -1;
        return count;
    case SIR_COMPARE:
    case SIR_IF_TRUE:
    case SIR_IF_FALSE:
        blocks[count++] = instr->label >= 0 && instr->label < method->label_count
                              ? label_at[instr->label]
                              : -1;
        if (next >= 0) blocks[count++] = next;
        return count;
    default:
        if (next >= 0) blocks[count++] = next;
        return count;
    }
}

int stackir_analyze(const StackMethod *method, StackAnalysis *analysis, char *message,
                    size_t size) {
    StackAnalysis result;
    int *label_at = NULL;
    int *queue = NULL;
    unsigned char *leader = NULL;
    int head = 0;
    int tail = 0;
    int index;
    int max_depth = 0;

    if (analysis == NULL) return fail(message, size, "no analysis to fill");
    memset(analysis, 0, sizeof(*analysis));
    if (method == NULL || method->instrs == NULL || method->count <= 0) {
        return fail(message, size, "method '%s' has no instructions",
                    method != NULL && method->name != NULL ? method->name : "?");
    }
    memset(&result, 0, sizeof(result));
    label_at = label_table(method);
    result.depth = (int *)malloc((size_t)method->count * sizeof(int));
    queue = (int *)malloc((size_t)method->count * sizeof(int));
    if (label_at == NULL || result.depth == NULL || queue == NULL) {
        free(label_at);
        free(result.depth);
        free(queue);
        return fail(message, size, "out of memory while analyzing '%s'", method->name);
    }
    for (index = 0; index < method->count; ++index) result.depth[index] = -1;
    result.depth[0] = 0;
    queue[tail++] = 0;

    while (head < tail) {
        const int at = queue[head++];
        const StackInstr *instr = &method->instrs[at];
        int pop;
        int push;
        int after;
        int blocks[2];
        int count;
        int edge;

        stackir_effect(instr->op, &pop, &push);
        if (instr->op == SIR_INVOKE) pop = instr->argc;
        if (result.depth[at] < pop) {
            free(label_at);
            free(queue);
            stackir_analysis_free(&result);
            return fail(message, size,
                        "%s: instruction %d (line %d): operand stack underflow, %d value(s) "
                        "needed but %d present",
                        method->name, at, instr->line, pop, result.depth[at]);
        }
        after = result.depth[at] - pop + push;
        if ((instr->op == SIR_RETURN || instr->op == SIR_RETURN_VOID) && after != 0) {
            free(label_at);
            free(queue);
            stackir_analysis_free(&result);
            return fail(message, size,
                        "%s: instruction %d (line %d): return leaves %d value(s) on the stack",
                        method->name, at, instr->line, after);
        }
        if (result.depth[at] + stackir_peak_extra(instr->op) > max_depth) {
            max_depth = result.depth[at] + stackir_peak_extra(instr->op);
        }
        if (after > max_depth) max_depth = after;

        count = successors(method, label_at, at, blocks);
        if (count == 0 && instr->op != SIR_RETURN && instr->op != SIR_RETURN_VOID &&
            after != 0) {
            free(label_at);
            free(queue);
            stackir_analysis_free(&result);
            return fail(message, size,
                        "%s: instruction %d (line %d): method ends with %d value(s) on the stack",
                        method->name, at, instr->line, after);
        }
        for (edge = 0; edge < count; ++edge) {
            const int target = blocks[edge];

            if (target < 0) {
                free(label_at);
                free(queue);
                stackir_analysis_free(&result);
                return fail(message, size,
                            "%s: instruction %d (line %d): branch to an undefined label",
                            method->name, at, instr->line);
            }
            if (result.depth[target] < 0) {
                result.depth[target] = after;
                queue[tail++] = target;
            } else if (result.depth[target] != after) {
                free(label_at);
                free(queue);
                stackir_analysis_free(&result);
                return fail(message, size,
                            "%s: instruction %d (line %d): stack depth %d on one path but %d "
                            "at instruction %d",
                            method->name, at, instr->line, after, result.depth[target], target);
            }
        }
    }
    free(label_at);
    free(queue);
    result.max_depth = max_depth;

    leader = (unsigned char *)calloc((size_t)method->count, 1);
    if (leader == NULL) {
        stackir_analysis_free(&result);
        return fail(message, size, "out of memory while finding blocks");
    }
    leader[0] = 1;
    for (index = 0; index < method->count; ++index) {
        const StackInstr *instr = &method->instrs[index];

        if (instr->op == SIR_LABEL) leader[index] = 1;
        if (index + 1 < method->count &&
            (instr->op == SIR_GOTO || instr->op == SIR_COMPARE || instr->op == SIR_IF_TRUE ||
             instr->op == SIR_IF_FALSE || instr->op == SIR_RETURN ||
             instr->op == SIR_RETURN_VOID)) {
            leader[index + 1] = 1;
        }
    }
    result.block_count = 0;
    for (index = 0; index < method->count; ++index) {
        if (leader[index]) ++result.block_count;
    }
    result.block = (int *)malloc((size_t)method->count * sizeof(int));
    result.block_start = (int *)calloc((size_t)result.block_count, sizeof(int));
    result.block_end = (int *)calloc((size_t)result.block_count, sizeof(int));
    result.block_in = (int *)malloc((size_t)result.block_count * sizeof(int));
    result.block_out = (int *)calloc((size_t)result.block_count, sizeof(int));
    result.block_max = (int *)calloc((size_t)result.block_count, sizeof(int));
    if (result.block == NULL || result.block_start == NULL || result.block_end == NULL ||
        result.block_in == NULL || result.block_out == NULL || result.block_max == NULL) {
        free(leader);
        stackir_analysis_free(&result);
        return fail(message, size, "out of memory while recording blocks");
    }
    {
        int block = 0;
        int previous = -1;

        for (index = 0; index < method->count; ++index) {
            if (!leader[index]) continue;
            if (previous >= 0) result.block_end[block - 1] = index - 1;
            result.block[previous >= 0 ? previous : 0] = block; /* filler, fixed below */
            result.block_start[block] = index;
            previous = index;
            ++block;
        }
        result.block_end[block - 1] = method->count - 1;
        for (index = 0; index < method->count; ++index) {
            int at;

            result.block[index] = 0;
            for (at = 0; at < result.block_count; ++at) {
                if (index >= result.block_start[at] && index <= result.block_end[at]) {
                    result.block[index] = at;
                    break;
                }
            }
        }
    }
    free(leader);

    for (index = 0; index < result.block_count; ++index) {
        const int start = result.block_start[index];
        const int end = result.block_end[index];
        int best = 0;
        int at;

        result.block_in[index] = result.depth[start];
        if (result.depth[start] < 0) {
            result.block_out[index] = -1;
            continue;
        }
        for (at = start; at <= end; ++at) {
            const StackInstr *instr = &method->instrs[at];
            int pop;
            int push;
            int after;

            stackir_effect(instr->op, &pop, &push);
            if (instr->op == SIR_INVOKE) pop = instr->argc;
            after = result.depth[at] - pop + push;
            if (result.depth[at] + stackir_peak_extra(instr->op) > best) {
                best = result.depth[at] + stackir_peak_extra(instr->op);
            }
            if (after > best) best = after;
            result.block_out[index] = after;
        }
        result.block_max[index] = best;
        if (best > result.max_depth) result.max_depth = best;
    }
    *analysis = result;
    return 1;
}

void stackir_analysis_free(StackAnalysis *analysis) {
    if (analysis == NULL) return;
    free(analysis->depth);
    free(analysis->block);
    free(analysis->block_start);
    free(analysis->block_end);
    free(analysis->block_in);
    free(analysis->block_out);
    free(analysis->block_max);
    memset(analysis, 0, sizeof(*analysis));
}

/* ---------------------------------------------------------------- locals */

typedef struct {
    int words;
    unsigned long *bits;
} BitSet;

static int bit_test(BitSet set, int index) {
    return (set.bits[index / 64] & (1UL << (index % 64))) != 0;
}

static void bit_set(BitSet set, int index) {
    set.bits[index / 64] |= 1UL << (index % 64);
}

/* Backward liveness of locals over the instruction CFG, to a fixpoint. */
static int live_sets(const StackMethod *method, BitSet *live_in, BitSet *live_out) {
    int *label_at = label_table(method);
    const int words = (method->local_count + 63) / 64;
    unsigned long *uses = (unsigned long *)calloc((size_t)words, sizeof(*uses));
    unsigned long *defs = (unsigned long *)calloc((size_t)words, sizeof(*defs));
    int changed;
    int index;

    if (label_at == NULL || uses == NULL || defs == NULL) {
        free(label_at);
        free(uses);
        free(defs);
        return 0;
    }
    do {
        changed = 0;
        for (index = method->count - 1; index >= 0; --index) {
            int blocks[2];
            const int count = successors(method, label_at, index, blocks);
            const StackInstr *instr = &method->instrs[index];
            int edge;
            int word;

            for (word = 0; word < words; ++word) {
                live_out[index].bits[word] = 0;
                uses[word] = 0;
                defs[word] = 0;
            }
            if (instr->local >= 0 && instr->local < method->local_count) {
                if (instr->op == SIR_LOAD) bit_set((BitSet){words, uses}, instr->local);
                if (instr->op == SIR_STORE) bit_set((BitSet){words, defs}, instr->local);
            }
            for (edge = 0; edge < count; ++edge) {
                if (blocks[edge] < 0) continue;
                for (word = 0; word < words; ++word) {
                    live_out[index].bits[word] |= live_in[blocks[edge]].bits[word];
                }
            }
            for (word = 0; word < words; ++word) {
                const unsigned long next = uses[word] | (live_out[index].bits[word] & ~defs[word]);

                if (live_in[index].bits[word] != next) {
                    live_in[index].bits[word] = next;
                    changed = 1;
                }
            }
        }
    } while (changed);
    free(label_at);
    free(uses);
    free(defs);
    return 1;
}

static int first_use(const StackMethod *method, int local) {
    int index;

    for (index = 0; index < method->count; ++index) {
        if (method->instrs[index].local == local &&
            (method->instrs[index].op == SIR_LOAD || method->instrs[index].op == SIR_STORE)) {
            return index;
        }
    }
    return method->count;
}

int stackir_allocate(StackMethod *method, char *message, size_t size) {
    const int count = method->local_count;
    const int base = method->is_entry ? 1 : method->param_count;
    int *order = NULL;
    unsigned char *conflict = NULL;
    int *label_at = NULL;
    const int words = (count + 63) / 64;
    int index;
    int max_slot = base - 1;

    free(method->slots);
    method->slots = (int *)malloc((size_t)(count > 0 ? count : 1) * sizeof(int));
    if (method->slots == NULL) return fail(message, size, "out of memory while assigning slots");
    for (index = 0; index < count; ++index) method->slots[index] = -1;
    if (count == 0) {
        method->max_locals = base > 0 ? base : 1;
        return 1;
    }
    if (count > SIR_MAX_SLOTS) return fail(message, size, "%s: too many locals", method->name);

    {
        BitSet *live_in = (BitSet *)calloc((size_t)method->count, sizeof(*live_in));
        BitSet *live_out = (BitSet *)calloc((size_t)method->count, sizeof(*live_out));
        unsigned long *in_bits = (unsigned long *)calloc((size_t)method->count * (size_t)words,
                                                         sizeof(unsigned long));
        unsigned long *out_bits = (unsigned long *)calloc((size_t)method->count * (size_t)words,
                                                          sizeof(unsigned long));

        if (live_in == NULL || live_out == NULL || in_bits == NULL || out_bits == NULL) {
            free(live_in);
            free(live_out);
            free(in_bits);
            free(out_bits);
            return fail(message, size, "out of memory while computing live ranges");
        }
        for (index = 0; index < method->count; ++index) {
            live_in[index].words = words;
            live_in[index].bits = in_bits + (size_t)index * (size_t)words;
            live_out[index].words = words;
            live_out[index].bits = out_bits + (size_t)index * (size_t)words;
        }
        if (!live_sets(method, live_in, live_out)) {
            free(live_in);
            free(live_out);
            free(in_bits);
            free(out_bits);
            return fail(message, size, "out of memory while computing live ranges");
        }
        conflict = (unsigned char *)calloc((size_t)count * (size_t)count, 1);
        if (conflict == NULL) {
            free(live_in);
            free(live_out);
            free(in_bits);
            free(out_bits);
            return fail(message, size, "out of memory while finding conflicts");
        }
        for (index = 0; index < method->count; ++index) {
            int left;

            for (left = 0; left < count; ++left) {
                int right;

                /* A store writes the JVM slot even when its destination dies
                   immediately. Keep it from sharing with every value live
                   after the store, or the write can clobber that value. */
                if (!bit_test(live_in[index], left) && !bit_test(live_out[index], left) &&
                    !(method->instrs[index].op == SIR_STORE &&
                      method->instrs[index].local == left)) continue;
                for (right = left + 1; right < count; ++right) {
                    if (!bit_test(live_in[index], right) && !bit_test(live_out[index], right) &&
                        !(method->instrs[index].op == SIR_STORE &&
                          method->instrs[index].local == right)) {
                        continue;
                    }
                    conflict[(size_t)left * (size_t)count + (size_t)right] = 1;
                    conflict[(size_t)right * (size_t)count + (size_t)left] = 1;
                }
            }
        }
        free(live_in);
        free(live_out);
        free(in_bits);
        free(out_bits);
    }
    (void)label_at;

    /* Parameters keep their slots because the JVM passes them there. Other
       locals start above them and never share a slot with a local that is live
       at the same instruction, so slots of locals with disjoint live ranges
       are reused. */
    for (index = 0; index < count; ++index) {
        const StackLocal *local = &method->locals[index];

        if (!local->from_temp && local->tac_id < method->param_count) {
            method->slots[index] = local->tac_id;
            if (local->tac_id > max_slot) max_slot = local->tac_id;
        }
    }
    order = (int *)malloc((size_t)count * sizeof(*order));
    if (order == NULL) {
        free(conflict);
        return fail(message, size, "out of memory while assigning slots");
    }
    for (index = 0; index < count; ++index) order[index] = index;
    /* Place a local as late as its first use allows; ties keep the local order,
       so the assignment is deterministic. */
    for (index = 0; index < count; ++index) {
        int best = index;
        int at;

        for (at = index + 1; at < count; ++at) {
            if (first_use(method, order[at]) < first_use(method, order[best])) best = at;
        }
        if (best != index) {
            const int swap = order[index];

            order[index] = order[best];
            order[best] = swap;
        }
    }
    for (index = 0; index < count; ++index) {
        const int local = order[index];
        int slot;

        if (method->slots[local] >= 0) continue;
        for (slot = base; slot < SIR_MAX_SLOTS; ++slot) {
            int other;
            int busy = 0;

            for (other = 0; other < count; ++other) {
                if (method->slots[other] == slot && other != local &&
                    conflict[(size_t)local * (size_t)count + (size_t)other]) {
                    busy = 1;
                    break;
                }
            }
            if (!busy) break;
        }
        if (slot >= SIR_MAX_SLOTS) {
            free(conflict);
            free(order);
            return fail(message, size, "%s: no JVM slot left for its locals", method->name);
        }
        method->slots[local] = slot;
        if (slot > max_slot) max_slot = slot;
    }
    free(conflict);
    free(order);
    method->max_locals = max_slot + 1;
    if (method->max_locals < 1) method->max_locals = 1;
    return 1;
}

/* ---------------------------------------------------------------- build */

static int jvm_reserved(const char *name) {
    static const char *const words[] = {
        "abstract", "boolean", "break",      "byte",     "case",        "catch",
        "char",     "class",   "const",      "continue", "default",     "do",
        "double",   "else",    "enum",       "extends",  "final",       "finally",
        "float",    "for",     "goto",       "if",       "implements",  "import",
        "instanceof", "int",   "interface",  "long",     "native",      "new",
        "package",  "private", "protected",  "public",   "return",      "short",
        "static",   "strictfp", "super",     "switch",   "synchronized", "this",
        "throw",    "throws",  "transient",  "try",      "void",        "volatile",
        "while",    "true",    "false",      "null"};
    size_t index;

    for (index = 0; index < sizeof(words) / sizeof(words[0]); ++index) {
        if (strcmp(name, words[index]) == 0) return 1;
    }
    return 0;
}

static int valid_method_name(const char *name) {
    size_t index;
    size_t length;

    if (name == NULL || name[0] == '\0' || jvm_reserved(name)) return 0;
    length = strlen(name);
    for (index = 0; index < length; ++index) {
        const char c = name[index];

        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c == '$' ||
              (index > 0 && c >= '0' && c <= '9'))) {
            return 0;
        }
    }
    return 1;
}

int stackir_build(const TacModule *tac, StackModule *out, char *message, size_t size) {
    char descriptor[64];
    int index;

    if (out == NULL) return fail(message, size, "no module to fill");
    memset(out, 0, sizeof(*out));
    if (tac == NULL || tac->count <= 0 || tac->functions == NULL) {
        return fail(message, size, "no TAC program to lower");
    }
    out->methods = (StackMethod *)calloc((size_t)tac->count, sizeof(*out->methods));
    if (out->methods == NULL) return fail(message, size, "out of memory while lowering");
    out->count = tac->count;

    /* Name every method before lowering any, because a call resolves its callee
       by name in the whole module. */
    for (index = 0; index < tac->count; ++index) {
        StackMethod *method = &out->methods[index];

        if (tac->functions[index] == NULL) {
            stackir_module_free(out);
            return fail(message, size, "TAC program %d is missing", index);
        }
        if (!tac->functions[index]->is_entry &&
            !valid_method_name(tac->functions[index]->name)) {
            stackir_module_free(out);
            return fail(message, size, "function name '%s' is not a valid JVM method name",
                        tac->functions[index]->name != NULL ? tac->functions[index]->name
                                                           : "?");
        }
        method->name = tac->functions[index]->name;
        method->is_entry = tac->functions[index]->is_entry;
        method->param_count = tac->functions[index]->param_count;
        method->returns_value = !tac->functions[index]->is_entry;
        method->label_count = tac->functions[index]->label_count;
    }

    for (index = 0; index < tac->count; ++index) {
        StackMethod *method = &out->methods[index];
        StackAnalysis analysis;

        if (!lower_program(tac, index, out, message, size)) {
            stackir_module_free(out);
            return 0;
        }
        if (!stackir_analyze(method, &analysis, message, size)) {
            stackir_module_free(out);
            return 0;
        }
        method->max_stack = analysis.max_depth > 0 ? analysis.max_depth : 1;
        stackir_analysis_free(&analysis);
        if (!stackir_allocate(method, message, size)) {
            stackir_module_free(out);
            return 0;
        }
        if (!stackir_descriptor(method, descriptor, sizeof(descriptor))) {
            stackir_module_free(out);
            return fail(message, size, "cannot build a descriptor for '%s'", method->name);
        }
    }
    return 1;
}

void stackir_module_free(StackModule *module) {
    int index;

    if (module == NULL) return;
    for (index = 0; index < module->count; ++index) {
        free(module->methods[index].locals);
        free(module->methods[index].slots);
        free(module->methods[index].instrs);
    }
    free(module->methods);
    memset(module, 0, sizeof(*module));
}

/* ---------------------------------------------------------------- dump */

static void dump_local(FILE *out, const StackMethod *method, int local) {
    if (local < 0 || local >= method->local_count) {
        fputs("?", out);
        return;
    }
    if (method->locals[local].from_temp) {
        fprintf(out, "t%d", method->locals[local].tac_id);
    } else {
        fprintf(out, "v%d", method->locals[local].tac_id);
    }
}

int stackir_dump(const StackModule *module, FILE *out) {
    int m;

    if (module == NULL || out == NULL || module->methods == NULL) return 1;
    for (m = 0; m < module->count; ++m) {
        const StackMethod *method = &module->methods[m];
        char descriptor[64];
        int index;

        if (!stackir_descriptor(method, descriptor, sizeof(descriptor))) return 1;
        fprintf(out, ".method %s%s\n", method->name, descriptor);
        fprintf(out, "    .limit stack %d\n", method->max_stack);
        fprintf(out, "    .limit locals %d\n", method->max_locals);
        fputs("    .locals", out);
        for (index = 0; index < method->local_count; ++index) {
            fputs(" ", out);
            dump_local(out, method, index);
            fprintf(out, "=%d", method->slots != NULL ? method->slots[index] : -1);
        }
        fputc('\n', out);
        for (index = 0; index < method->count; ++index) {
            const StackInstr *instr = &method->instrs[index];

            fputs("    ", out);
            switch (instr->op) {
            case SIR_PUSH_CONST:
                fprintf(out, "push %d\n", instr->value);
                break;
            case SIR_LOAD:
                fputs("load ", out);
                dump_local(out, method, instr->local);
                fputc('\n', out);
                break;
            case SIR_STORE:
                fputs("store ", out);
                dump_local(out, method, instr->local);
                fputc('\n', out);
                break;
            case SIR_COMPARE:
                fprintf(out, "compare %s L%d\n", stackir_cmp_name(instr->cmp), instr->label);
                break;
            case SIR_IF_TRUE:
                fprintf(out, "iftrue L%d\n", instr->label);
                break;
            case SIR_IF_FALSE:
                fprintf(out, "iffalse L%d\n", instr->label);
                break;
            case SIR_GOTO:
                fprintf(out, "goto L%d\n", instr->label);
                break;
            case SIR_LABEL:
                fprintf(out, "L%d:\n", instr->label);
                break;
            case SIR_PUSH_OUT:
                fputs("getstatic java/lang/System/out\n", out);
                break;
            case SIR_PRINT:
                fprintf(out, "print %s\n", instr->value ? "bool" : "int");
                break;
            case SIR_INVOKE:
                fprintf(out, "invoke %s %d\n",
                        instr->callee >= 0 && instr->callee < module->count
                            ? module->methods[instr->callee].name
                            : "?",
                        instr->argc);
                break;
            default:
                fprintf(out, "%s\n", stackir_op_name(instr->op));
                break;
            }
        }
        fputs(".end method\n", out);
    }
    return ferror(out) ? 1 : 0;
}
