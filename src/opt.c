#include "opt.h"

#include <limits.h>
#include <stdlib.h>

/* Arithmetic on UPL ints must wrap like Java's 32-bit int, not like `long`,
   so every result goes through an unsigned 32-bit operation first. */
static long wrap(unsigned int value) {
    return (long)(int)value;
}

int tac_fold_binary(TacOp op, long left, long right, long *out) {
    int a = (int)left;
    int b = (int)right;
    unsigned int ua = (unsigned int)a;
    unsigned int ub = (unsigned int)b;

    switch (op) {
    case ADD:
        *out = wrap(ua + ub);
        return 1;
    case SUB:
        *out = wrap(ua - ub);
        return 1;
    case MUL:
        *out = wrap(ua * ub);
        return 1;
    case DIV:
        if (b == 0) return 0;
        /* Java wraps `INT_MIN / -1` to `INT_MIN`; C would leave it undefined. */
        if (a == INT_MIN && b == -1) {
            *out = wrap((unsigned int)a);
            return 1;
        }
        *out = a / b;
        return 1;
    case MOD:
        if (b == 0) return 0;
        if (a == INT_MIN && b == -1) {
            *out = 0;
            return 1;
        }
        *out = a % b;
        return 1;
    case LT:
        *out = a < b;
        return 1;
    case LE:
        *out = a <= b;
        return 1;
    case GT:
        *out = a > b;
        return 1;
    case GE:
        *out = a >= b;
        return 1;
    case EQ:
        *out = a == b;
        return 1;
    case NE:
        *out = a != b;
        return 1;
    default:
        return 0;
    }
}

static int defines_temp(const Quad *quad) {
    switch (quad->op) {
    case ASSIGN:
    case ADD:
    case SUB:
    case MUL:
    case DIV:
    case MOD:
    case LT:
    case LE:
    case GT:
    case GE:
    case EQ:
    case NE:
    case CALL:
        return quad->result.kind == OP_TEMP;
    default:
        return 0;
    }
}

static int uses_temp(const Quad *quad, int id) {
    return (quad->arg1.kind == OP_TEMP && quad->arg1.id == id) ||
           (quad->arg2.kind == OP_TEMP && quad->arg2.id == id);
}

/* A constant for an operand: a literal, or a temporary the fold pass already
   proved constant. */
static int operand_constant(const Operand *operand, const unsigned char *known,
                            const long *values, long *value) {
    if (operand->kind == OP_CONST) {
        *value = operand->value;
        return 1;
    }
    if (operand->kind != OP_TEMP || !known[operand->id]) return 0;
    *value = values[operand->id];
    return 1;
}

static void replace_temp(Operand *operand, const TacProgram *program, int id, long value) {
    operand->kind = OP_CONST;
    operand->type = program->temp_types[id];
    operand->id = -1;
    operand->value = value;
    operand->name = NULL;
}

/* A temporary may be replaced by its constant only when it is defined once,
   every use comes after that definition in the linear order, and no jump can
   land between the definition and a use (which would skip the assignment). */
static void mark_propagated(const TacProgram *program, const int *def_at, const int *label_at,
                            int label_count, unsigned char *propagate) {
    int id;

    for (id = 0; id < program->temp_count; ++id) {
        int def = def_at[id];
        int use;

        if (!propagate[id]) continue;
        for (use = 0; use < program->count && propagate[id]; ++use) {
            int jump;

            if (use == def || !uses_temp(&program->quads[use], id)) continue;
            if (use < def) {
                propagate[id] = 0;
                break;
            }
            for (jump = 0; jump < def; ++jump) {
                const Quad *branch = &program->quads[jump];
                int target;

                if (branch->op != GOTO && branch->op != IF_TRUE && branch->op != IF_FALSE) continue;
                if (branch->result.kind != OP_LABEL) continue;
                target = branch->result.id;
                if (target < 0 || target >= label_count) continue;
                if (label_at[target] > def && label_at[target] <= use) {
                    propagate[id] = 0;
                    break;
                }
            }
        }
    }
}

int tac_optimize(TacProgram *p) {
    int *defs;
    int *def_at;
    int *label_at;
    unsigned char *known;
    unsigned char *propagate;
    long *values;
    Quad *quads;
    int count;
    int index;
    int kept;
    int folded = 0;

    if (p == NULL || p->count == 0) return 0;

    count = p->count;
    quads = p->quads;
    defs = (int *)calloc((size_t)p->temp_count, sizeof(*defs));
    def_at = (int *)calloc((size_t)p->temp_count, sizeof(*def_at));
    known = (unsigned char *)calloc((size_t)p->temp_count, sizeof(*known));
    propagate = (unsigned char *)calloc((size_t)p->temp_count, sizeof(*propagate));
    values = (long *)calloc((size_t)p->temp_count, sizeof(*values));
    label_at = (int *)malloc((size_t)p->label_count * sizeof(*label_at));

    if (defs == NULL || def_at == NULL || known == NULL || propagate == NULL || values == NULL ||
        (p->label_count > 0 && label_at == NULL)) {
        free(defs);
        free(def_at);
        free(known);
        free(propagate);
        free(values);
        free(label_at);
        return 0;
    }

    for (index = 0; index < p->label_count; ++index) label_at[index] = -1;
    for (index = 0; index < p->temp_count; ++index) def_at[index] = -1;

    for (index = 0; index < count; ++index) {
        const Quad *quad = &quads[index];

        if (quad->op == LABEL && quad->result.kind == OP_LABEL) {
            int label = quad->result.id;
            if (label >= 0 && label < p->label_count) label_at[label] = index;
        }
        if (defines_temp(quad)) {
            int id = quad->result.id;
            ++defs[id];
            if (def_at[id] < 0) def_at[id] = index;
        }
    }

    /* Single definition only: the assignment inside `&&`/`||` writes its
       temporary twice, and must keep its runtime choice. */
    for (index = 0; index < count; ++index) {
        Quad *quad = &quads[index];
        long left;
        long right;
        long value;

        /* Every op tac_fold_binary accepts is in its switch; anything else
          returns 0 there without touching the quad. */
        if (operand_constant(&quad->arg1, known, values, &left) &&
            operand_constant(&quad->arg2, known, values, &right) &&
            tac_fold_binary(quad->op, left, right, &value)) {
            quad->op = ASSIGN;
            quad->arg1.kind = OP_CONST;
            quad->arg1.id = -1;
            quad->arg1.value = value;
            quad->arg1.name = NULL;
            quad->arg2.kind = OP_NONE;
            quad->arg2.id = -1;
            quad->arg2.value = 0;
            quad->arg2.name = NULL;
            ++folded;
        }
        if (quad->op == ASSIGN && quad->result.kind == OP_TEMP && quad->arg1.kind == OP_CONST) {
            int id = quad->result.id;
            if (defs[id] == 1) {
                known[id] = 1;
                values[id] = quad->arg1.value;
            }
        }
    }

    for (index = 0; index < p->temp_count; ++index) propagate[index] = known[index];
    mark_propagated(p, def_at, label_at, p->label_count, propagate);

    kept = 0;
    for (index = 0; index < count; ++index) {
        Quad quad = quads[index];

        if (quad.arg1.kind == OP_TEMP && propagate[quad.arg1.id]) {
            replace_temp(&quad.arg1, p, quad.arg1.id, values[quad.arg1.id]);
        }
        if (quad.arg2.kind == OP_TEMP && propagate[quad.arg2.id]) {
            replace_temp(&quad.arg2, p, quad.arg2.id, values[quad.arg2.id]);
        }
        if (quad.op == ASSIGN && quad.result.kind == OP_TEMP && propagate[quad.result.id] &&
            def_at[quad.result.id] == index) {
            continue;
        }
        quads[kept++] = quad;
    }
    p->count = kept;

    free(defs);
    free(def_at);
    free(label_at);
    free(known);
    free(propagate);
    free(values);
    return folded;
}
