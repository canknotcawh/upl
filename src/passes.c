#include "pass.h"

#include "cfg.h"
#include "ir.h"
#include "opt.h"

#include <stdlib.h>
#include <string.h>

/* -------------------------------------------------------------------------
 * Shared helpers
 * ---------------------------------------------------------------------- */

static int is_value(const Operand *operand) {
    return operand->kind == OP_CONST || operand->kind == OP_TEMP || operand->kind == OP_VAR;
}

static int is_target(const Operand *operand) {
    return operand->kind == OP_TEMP || operand->kind == OP_VAR;
}

static int is_binary(TacOp op) {
    switch (op) {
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
        return 1;
    default:
        return 0;
    }
}

/* The instruction defines its result: only these ops write to a target. */
static int defines(const Quad *quad) {
    if (quad->op == CALL) return is_target(&quad->result);
    if (quad->op == ASSIGN || is_binary(quad->op)) return is_target(&quad->result);
    return 0;
}

static int same_operand(const Operand *a, const Operand *b) {
    if (a->kind != b->kind) return 0;
    switch (a->kind) {
    case OP_NONE:
        return 1;
    case OP_CONST:
        return a->value == b->value;
    default:
        return a->id == b->id;
    }
}

/* Order operands so a commutative expression has one form: kind, then id or
   value. Only `ADD`, `MUL`, `EQ` and `NE` are reordered. */
static int operand_order(const Operand *a, const Operand *b) {
    if (a->kind != b->kind) return (int)a->kind - (int)b->kind;
    if (a->kind == OP_CONST) return a->value < b->value ? -1 : a->value > b->value ? 1 : 0;
    return a->id < b->id ? -1 : a->id > b->id ? 1 : 0;
}

static Operand constant_operand(long value, Type type) {
    Operand operand;

    memset(&operand, 0, sizeof(operand));
    operand.kind = OP_CONST;
    operand.type = type;
    operand.id = -1;
    operand.value = value;
    operand.name = NULL;
    return operand;
}

static Operand empty_operand(void) {
    Operand operand;

    memset(&operand, 0, sizeof(operand));
    operand.kind = OP_NONE;
    operand.type = TY_INT;
    operand.id = -1;
    operand.name = NULL;
    return operand;
}

/* Number of JVM local slots the program refers to, so a variable's state can be
   keyed by its slot: `symbol_build` gives each declaration its own slot. */
static int slot_count(const TacProgram *p) {
    int index;
    int count = 0;

    for (index = 0; index < p->count; ++index) {
        const Quad *quad = &p->quads[index];

        if (quad->result.kind == OP_VAR && quad->result.id + 1 > count) count = quad->result.id + 1;
        if (quad->arg1.kind == OP_VAR && quad->arg1.id + 1 > count) count = quad->arg1.id + 1;
        if (quad->arg2.kind == OP_VAR && quad->arg2.id + 1 > count) count = quad->arg2.id + 1;
    }
    return count;
}

/* -------------------------------------------------------------------------
 * Constant folding
 * ---------------------------------------------------------------------- */

static int run_fold_const(TacProgram *program, PassStats *stats) {
    stats->folded = tac_optimize(program);
    stats->changed = stats->folded != 0;
    return 0;
}

/* -------------------------------------------------------------------------
 * Constant propagation: a forward data-flow analysis over the CFG
 * ---------------------------------------------------------------------- */

typedef struct {
    unsigned char *t_known;
    long *t_value;
    unsigned char *v_known;
    long *v_value;
} State;

static int state_init(State *state, int temps, int vars) {
    memset(state, 0, sizeof(*state));
    state->t_known = (unsigned char *)calloc((size_t)(temps > 0 ? temps : 1), 1);
    state->t_value = (long *)calloc((size_t)(temps > 0 ? temps : 1), sizeof(long));
    state->v_known = (unsigned char *)calloc((size_t)(vars > 0 ? vars : 1), 1);
    state->v_value = (long *)calloc((size_t)(vars > 0 ? vars : 1), sizeof(long));
    return state->t_known != NULL && state->t_value != NULL && state->v_known != NULL &&
           state->v_value != NULL;
}

static void state_free(State *state) {
    free(state->t_known);
    free(state->t_value);
    free(state->v_known);
    free(state->v_value);
    memset(state, 0, sizeof(*state));
}

static void state_clone(State *to, const State *from, int temps, int vars) {
    memcpy(to->t_known, from->t_known, (size_t)temps);
    memcpy(to->t_value, from->t_value, sizeof(long) * (size_t)temps);
    memcpy(to->v_known, from->v_known, (size_t)vars);
    memcpy(to->v_value, from->v_value, sizeof(long) * (size_t)vars);
}

static int lookup(const State *state, const Operand *operand, long *value) {
    if (operand->kind == OP_CONST) {
        *value = operand->value;
        return 1;
    }
    if (operand->kind == OP_TEMP && operand->id >= 0 && state->t_known[operand->id]) {
        *value = state->t_value[operand->id];
        return 1;
    }
    if (operand->kind == OP_VAR && operand->id >= 0 && state->v_known[operand->id]) {
        *value = state->v_value[operand->id];
        return 1;
    }
    return 0;
}

static void set_state(State *state, const Operand *target, int known, long value) {
    if (target->kind == OP_TEMP) {
        state->t_known[target->id] = (unsigned char)known;
        state->t_value[target->id] = value;
    } else if (target->kind == OP_VAR) {
        state->v_known[target->id] = (unsigned char)known;
        state->v_value[target->id] = value;
    }
}

/* Apply one instruction to the state: its result becomes a constant when every
   operand is one, and non-constant otherwise. */
static void transfer(const Quad *quad, State *state) {
    long left;
    long right;
    long value;

    if (!defines(quad)) return;
    if (quad->op == ASSIGN) {
        if (quad->arg1.kind == OP_CONST) {
            set_state(state, &quad->result, 1, quad->arg1.value);
        } else if (!lookup(state, &quad->arg1, &value)) {
            set_state(state, &quad->result, 0, 0);
        } else {
            set_state(state, &quad->result, 1, value);
        }
        return;
    }
    if (is_binary(quad->op) && lookup(state, &quad->arg1, &left) &&
        lookup(state, &quad->arg2, &right) && tac_fold_binary(quad->op, left, right, &value)) {
        set_state(state, &quad->result, 1, value);
        return;
    }
    set_state(state, &quad->result, 0, 0);
}

/* Meet at a join: a constant survives only when every incoming path agrees.
   The first incoming edge copies the predecessor's state instead, because the
   initial state has no information and meeting it with `unknown` must not
   erase what the first path already proved. */
static int meet(State *destination, const State *source, int temps, int vars) {
    int index;
    int changed = 0;

    for (index = 0; index < temps; ++index) {
        if (!destination->t_known[index]) continue;
        if (!source->t_known[index] || destination->t_value[index] != source->t_value[index]) {
            destination->t_known[index] = 0;
            changed = 1;
        }
    }
    for (index = 0; index < vars; ++index) {
        if (!destination->v_known[index]) continue;
        if (!source->v_known[index] || destination->v_value[index] != source->v_value[index]) {
            destination->v_known[index] = 0;
            changed = 1;
        }
    }
    return changed;
}

static int run_const_prop(TacProgram *program, PassStats *stats) {
    Cfg *cfg = cfg_build(program);
    State *in;
    State *out;
    int temps = program->temp_count;
    int vars = slot_count(program);
    int blocks;
    int round;
    int index;
    int replacements = 0;

    if (cfg == NULL || cfg->function_count != 1) {
        cfg_free(cfg);
        return 0;
    }
    blocks = cfg->functions[0].block_count;
    in = (State *)calloc((size_t)(blocks > 0 ? blocks : 1), sizeof(State));
    out = (State *)calloc((size_t)(blocks > 0 ? blocks : 1), sizeof(State));
    if (blocks == 0 || in == NULL || out == NULL) {
        free(in);
        free(out);
        cfg_free(cfg);
        return 0;
    }
    for (index = 0; index < blocks; ++index) {
        if (!state_init(&in[index], temps, vars) || !state_init(&out[index], temps, vars)) {
            while (index >= 0) {
                state_free(&in[index]);
                state_free(&out[index]);
                --index;
            }
            free(in);
            free(out);
            cfg_free(cfg);
            return 0;
        }
    }

    {
        unsigned char *seen = (unsigned char *)calloc((size_t)blocks, 1);

        if (seen == NULL) {
            for (index = 0; index < blocks; ++index) {
                state_free(&in[index]);
                state_free(&out[index]);
            }
            free(in);
            free(out);
            cfg_free(cfg);
            return 0;
        }
        seen[0] = 1; /* the entry block starts with no information */
        for (round = 0; round < blocks * 4 + temps + vars + 8; ++round) {
            int changed = 0;
            int block;

            for (block = 0; block < blocks; ++block) {
                const CfgBlock *body = &cfg->functions[0].blocks[block];
                int edge;
                int quad_index;

                state_clone(&out[block], &in[block], temps, vars);
                for (quad_index = 0; quad_index < body->count; ++quad_index) {
                    transfer(&program->quads[body->first + quad_index], &out[block]);
                }
                for (edge = 0; edge < body->edge_count; ++edge) {
                    const int next = body->edges[edge].block;

                    if (!seen[next]) {
                        state_clone(&in[next], &out[block], temps, vars);
                        seen[next] = 1;
                        changed = 1;
                    } else if (meet(&in[next], &out[block], temps, vars)) {
                        changed = 1;
                    }
                }
            }
            if (!changed) break;
        }
        free(seen);
    }

    for (index = 0; index < blocks; ++index) {
        const CfgBlock *body = &cfg->functions[0].blocks[index];
        State work;
        int quad_index;

        if (!state_init(&work, temps, vars)) continue;
        state_clone(&work, &in[index], temps, vars);
        for (quad_index = 0; quad_index < body->count; ++quad_index) {
            Quad *quad = &program->quads[body->first + quad_index];
            long value;

            if (lookup(&work, &quad->arg1, &value) && quad->arg1.kind != OP_CONST) {
                quad->arg1 = constant_operand(value, quad->arg1.type);
                ++replacements;
            }
            if (lookup(&work, &quad->arg2, &value) && quad->arg2.kind != OP_CONST) {
                quad->arg2 = constant_operand(value, quad->arg2.type);
                ++replacements;
            }
            if (is_binary(quad->op) && quad->arg1.kind == OP_CONST &&
                quad->arg2.kind == OP_CONST &&
                tac_fold_binary(quad->op, quad->arg1.value, quad->arg2.value, &value)) {
                quad->op = ASSIGN;
                quad->arg1 = constant_operand(value, quad->result.type);
                quad->arg2 = empty_operand();
                ++replacements;
            }
            transfer(quad, &work);
        }
        state_free(&work);
    }

    stats->changed = replacements != 0;
    for (index = 0; index < blocks; ++index) {
        state_free(&in[index]);
        state_free(&out[index]);
    }
    free(in);
    free(out);
    cfg_free(cfg);
    return 0;
}

/* -------------------------------------------------------------------------
 * Copy propagation, within one basic block
 * ---------------------------------------------------------------------- */

static int run_copy_prop(TacProgram *program, PassStats *stats) {
    Cfg *cfg = cfg_build(program);
    int temps = program->temp_count;
    int vars = slot_count(program);
    int *temp_defs;
    int *var_defs;
    int replacements = 0;
    int block;

    if (cfg == NULL || cfg->function_count != 1) {
        cfg_free(cfg);
        return 0;
    }
    temp_defs = (int *)calloc((size_t)(temps > 0 ? temps : 1), sizeof(int));
    var_defs = (int *)calloc((size_t)(vars > 0 ? vars : 1), sizeof(int));
    if (temp_defs == NULL || var_defs == NULL) {
        free(temp_defs);
        free(var_defs);
        cfg_free(cfg);
        return 0;
    }
    for (block = 0; block < program->count; ++block) {
        const Quad *quad = &program->quads[block];

        if (!defines(quad)) continue;
        if (quad->result.kind == OP_TEMP) {
            ++temp_defs[quad->result.id];
        } else {
            ++var_defs[quad->result.id];
        }
    }

    for (block = 0; block < cfg->functions[0].block_count; ++block) {
        const CfgBlock *body = &cfg->functions[0].blocks[block];
        Operand *temp_copy = (Operand *)calloc((size_t)(temps > 0 ? temps : 1), sizeof(Operand));
        Operand *var_copy = (Operand *)calloc((size_t)(vars > 0 ? vars : 1), sizeof(Operand));
        unsigned char *temp_has = (unsigned char *)calloc((size_t)(temps > 0 ? temps : 1), 1);
        unsigned char *var_has = (unsigned char *)calloc((size_t)(vars > 0 ? vars : 1), 1);
        int quad_index;

        if (temp_copy == NULL || var_copy == NULL || temp_has == NULL || var_has == NULL) {
            free(temp_copy);
            free(var_copy);
            free(temp_has);
            free(var_has);
            continue;
        }
        for (quad_index = 0; quad_index < body->count; ++quad_index) {
            Quad *quad = &program->quads[body->first + quad_index];
            int index;

            /* Replace uses with the copy source. A call's callee is a name with
               slot -1, so a variable is only indexed when it has a slot. */
            if (quad->arg1.kind == OP_TEMP && temp_has[quad->arg1.id]) {
                quad->arg1 = temp_copy[quad->arg1.id];
                ++replacements;
            } else if (quad->arg1.kind == OP_VAR && quad->arg1.id >= 0 &&
                       var_has[quad->arg1.id]) {
                quad->arg1 = var_copy[quad->arg1.id];
                ++replacements;
            }
            if (quad->arg2.kind == OP_TEMP && temp_has[quad->arg2.id]) {
                quad->arg2 = temp_copy[quad->arg2.id];
                ++replacements;
            } else if (quad->arg2.kind == OP_VAR && quad->arg2.id >= 0 &&
                       var_has[quad->arg2.id]) {
                quad->arg2 = var_copy[quad->arg2.id];
                ++replacements;
            }

            /* A redefinition ends every copy of, or to, that operand. */
            if (defines(quad)) {
                for (index = 0; index < temps; ++index) {
                    if (!temp_has[index]) continue;
                    if (same_operand(&temp_copy[index], &quad->result)) temp_has[index] = 0;
                }
                for (index = 0; index < vars; ++index) {
                    if (!var_has[index]) continue;
                    if (same_operand(&var_copy[index], &quad->result)) var_has[index] = 0;
                }
                if (quad->result.kind == OP_TEMP) {
                    temp_has[quad->result.id] = 0;
                } else {
                    var_has[quad->result.id] = 0;
                }
            }

            /* Record a copy whose target has a single definition. */
            if (quad->op == ASSIGN && is_target(&quad->result) &&
                (quad->arg1.kind == OP_TEMP || quad->arg1.kind == OP_VAR)) {
                int single = quad->result.kind == OP_TEMP
                                 ? temp_defs[quad->result.id] == 1
                                 : var_defs[quad->result.id] == 1;

                if (single && quad->result.kind == OP_TEMP) {
                    temp_copy[quad->result.id] = quad->arg1;
                    temp_has[quad->result.id] = 1;
                } else if (single && quad->result.id >= 0) {
                    var_copy[quad->result.id] = quad->arg1;
                    var_has[quad->result.id] = 1;
                }
            }
        }
        free(temp_copy);
        free(var_copy);
        free(temp_has);
        free(var_has);
    }

    stats->changed = replacements != 0;
    free(temp_defs);
    free(var_defs);
    cfg_free(cfg);
    return 0;
}

/* -------------------------------------------------------------------------
 * Common subexpression elimination, within one basic block
 * ---------------------------------------------------------------------- */

typedef struct {
    TacOp op;
    Operand left;
    Operand right;
    Operand result;
} Expression;

/* Reuse is safe for a pure binary op: the duplicate is after the first on every
   path inside the block, so it computes the same value with the same wrap. A
   division is left out, because a trap is observable even though the first
   execution would trap first. */
static int is_cse_op(TacOp op) {
    return op == ADD || op == SUB || op == MUL || op == LT || op == LE || op == GT ||
           op == GE || op == EQ || op == NE;
}

static int is_commutative(TacOp op) {
    return op == ADD || op == MUL || op == EQ || op == NE;
}

static int run_cse(TacProgram *program, PassStats *stats) {
    Cfg *cfg = cfg_build(program);
    int replacements = 0;
    int block;

    if (cfg == NULL || cfg->function_count != 1) {
        cfg_free(cfg);
        return 0;
    }
    for (block = 0; block < cfg->functions[0].block_count; ++block) {
        const CfgBlock *body = &cfg->functions[0].blocks[block];
        Expression *entries = (Expression *)calloc((size_t)body->count, sizeof(Expression));
        int entry_count = 0;
        int quad_index;

        if (entries == NULL) continue;
        for (quad_index = 0; quad_index < body->count; ++quad_index) {
            Quad *quad = &program->quads[body->first + quad_index];
            int found = -1;
            int index;

            /* Any definition kills the expressions that read or compute it. */
            if (defines(quad)) {
                index = 0;
                while (index < entry_count) {
                    if (same_operand(&entries[index].result, &quad->result) ||
                        same_operand(&entries[index].left, &quad->result) ||
                        same_operand(&entries[index].right, &quad->result)) {
                        entries[index] = entries[entry_count - 1];
                        --entry_count;
                    } else {
                        ++index;
                    }
                }
            }
            if (!is_cse_op(quad->op) || !is_value(&quad->arg1) || !is_value(&quad->arg2) ||
                !is_target(&quad->result)) {
                continue;
            }
            if (is_commutative(quad->op) && operand_order(&quad->arg1, &quad->arg2) > 0) {
                Operand saved = quad->arg1;

                quad->arg1 = quad->arg2;
                quad->arg2 = saved;
            }
            for (index = 0; index < entry_count; ++index) {
                if (entries[index].op == quad->op &&
                    same_operand(&entries[index].left, &quad->arg1) &&
                    same_operand(&entries[index].right, &quad->arg2)) {
                    found = index;
                    break;
                }
            }
            if (found >= 0) {
                quad->op = ASSIGN;
                quad->arg1 = entries[found].result;
                quad->arg2 = empty_operand();
                ++replacements;
                continue;
            }
            entries[entry_count].op = quad->op;
            entries[entry_count].left = quad->arg1;
            entries[entry_count].right = quad->arg2;
            entries[entry_count].result = quad->result;
            ++entry_count;
        }
        free(entries);
    }

    stats->changed = replacements != 0;
    cfg_free(cfg);
    return 0;
}

/* -------------------------------------------------------------------------
 * Dead code elimination
 * ---------------------------------------------------------------------- */

static int run_dce(TacProgram *program, PassStats *stats) {
    Cfg *cfg = cfg_build(program);
    const int before = program->count;
    int removed = 0;
    int block;
    int kept;
    int again;

    if (cfg == NULL || cfg->function_count != 1) {
        cfg_free(cfg);
        return 0;
    }

    /* A block no path reaches never runs, so its instructions are removed. */
    kept = 0;
    for (block = 0; block < cfg->functions[0].block_count; ++block) {
        const CfgBlock *body = &cfg->functions[0].blocks[block];
        int index;

        if (!body->reachable) continue;
        for (index = 0; index < body->count; ++index) {
            program->quads[kept++] = program->quads[body->first + index];
        }
    }
    program->count = kept;
    cfg_free(cfg);

    do {
        int *uses;
        int *reads;
        int vars = slot_count(program);
        int index;

        again = 0;
        uses = (int *)calloc((size_t)(program->temp_count > 0 ? program->temp_count : 1),
                             sizeof(int));
        reads = (int *)calloc((size_t)(vars > 0 ? vars : 1), sizeof(int));
        if (uses == NULL || reads == NULL) {
            free(uses);
            free(reads);
            return 0;
        }
        for (index = 0; index < program->count; ++index) {
            const Quad *quad = &program->quads[index];

            if (quad->arg1.kind == OP_TEMP) ++uses[quad->arg1.id];
            if (quad->arg2.kind == OP_TEMP) ++uses[quad->arg2.id];
            /* A call's callee has slot -1 and is not a local. */
            if (quad->arg1.kind == OP_VAR && quad->arg1.id >= 0) ++reads[quad->arg1.id];
            if (quad->arg2.kind == OP_VAR && quad->arg2.id >= 0) ++reads[quad->arg2.id];
        }
        kept = 0;
        for (index = 0; index < program->count; ++index) {
            Quad quad = program->quads[index];
            int removable = 0;

            if ((quad.op == ASSIGN || is_binary(quad.op)) && is_target(&quad.result)) {
                if (quad.result.kind == OP_TEMP) {
                    removable = uses[quad.result.id] == 0;
                } else if (quad.result.id >= 0) {
                    removable = reads[quad.result.id] == 0;
                }
            }
            if (removable) {
                again = 1;
                ++removed;
                continue;
            }
            program->quads[kept++] = quad;
        }
        program->count = kept;
        free(uses);
        free(reads);
    } while (again);

    stats->changed = removed != 0 || program->count != before;
    return 0;
}

/* -------------------------------------------------------------------------
 * Registry
 * ---------------------------------------------------------------------- */

static const IrPass fold_const_pass = {
    "fold-const",
    IR_ANALYSIS_TAC | IR_ANALYSIS_USES | IR_ANALYSIS_LABELS,
    IR_CHANGE_QUADS | IR_CHANGE_TEMPS,
    1,
    run_fold_const
};

static const IrPass const_prop_pass = {
    "const-prop",
    IR_ANALYSIS_TAC | IR_ANALYSIS_USES | IR_ANALYSIS_LABELS | IR_ANALYSIS_CFG,
    IR_CHANGE_QUADS,
    1,
    run_const_prop
};

static const IrPass copy_prop_pass = {
    "copy-prop",
    IR_ANALYSIS_TAC | IR_ANALYSIS_USES | IR_ANALYSIS_LABELS | IR_ANALYSIS_CFG,
    IR_CHANGE_QUADS,
    1,
    run_copy_prop
};

static const IrPass cse_pass = {
    "cse",
    IR_ANALYSIS_TAC | IR_ANALYSIS_USES | IR_ANALYSIS_LABELS | IR_ANALYSIS_CFG,
    IR_CHANGE_QUADS,
    1,
    run_cse
};

static const IrPass dce_pass = {
    "dce",
    IR_ANALYSIS_TAC | IR_ANALYSIS_USES | IR_ANALYSIS_LABELS | IR_ANALYSIS_CFG,
    IR_CHANGE_QUADS | IR_CHANGE_TEMPS | IR_CHANGE_BLOCKS,
    1,
    run_dce
};

static const IrPass *const all_passes[] = {&fold_const_pass, &const_prop_pass, &copy_prop_pass,
                                           &cse_pass, &dce_pass};

static const IrPass *const level0[] = {NULL};
static const IrPass *const level1[] = {&fold_const_pass};
static const IrPass *const level2[] = {&fold_const_pass, &const_prop_pass, &copy_prop_pass,
                                      &cse_pass, &dce_pass};

const IrPass *ir_pass_find(const char *name) {
    int index;

    if (name == NULL) return NULL;
    for (index = 0; index < (int)(sizeof(all_passes) / sizeof(all_passes[0])); ++index) {
        if (strcmp(all_passes[index]->name, name) == 0) return all_passes[index];
    }
    return NULL;
}

const IrPass *const *ir_pass_pipeline(int level, int *count) {
    const IrPass *const *pipeline = NULL;

    switch (level) {
    case 0:
        pipeline = level0;
        if (count != NULL) *count = 0;
        break;
    case 1:
        pipeline = level1;
        if (count != NULL) *count = 1;
        break;
    case 2:
        pipeline = level2;
        if (count != NULL) *count = 5;
        break;
    default:
        if (count != NULL) *count = 0;
        break;
    }
    return pipeline;
}
