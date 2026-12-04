#include "ir.h"

#include "cfg.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

static int invalid(char *message, size_t size, const char *format, ...) {
    if (message != NULL && size > 0) {
        va_list args;

        va_start(args, format);
        vsnprintf(message, size, format, args);
        va_end(args);
    }
    return 0;
}

int ir_is_jump(TacOp op) {
    return op == GOTO || op == IF_TRUE || op == IF_FALSE;
}

IrFlow ir_flow(const Quad *quad) {
    if (quad == NULL) return IR_FALLTHROUGH;
    switch (quad->op) {
    case GOTO:
        return IR_GOTO;
    case IF_TRUE:
        return IR_TRUE;
    case IF_FALSE:
        return IR_FALSE;
    case RETURN:
        return IR_RETURN;
    default:
        return IR_FALLTHROUGH;
    }
}

int ir_target(const Quad *quad) {
    if (quad == NULL || !ir_is_jump(quad->op)) return -1;
    if (quad->result.kind != OP_LABEL) return -1;
    return quad->result.id;
}

int ir_successors(const Quad *quad, int next, int target, int *blocks, int *taken) {
    int count = 0;

    if (quad == NULL || blocks == NULL || taken == NULL) return 0;
    switch (ir_flow(quad)) {
    case IR_RETURN:
        return 0;
    case IR_GOTO:
        if (target >= 0) {
            blocks[count] = target;
            taken[count] = 1;
            ++count;
        }
        return count;
    case IR_TRUE:
    case IR_FALSE:
        if (target >= 0) {
            blocks[count] = target;
            taken[count] = 1;
            ++count;
        }
        if (next >= 0) {
            blocks[count] = next;
            taken[count] = 0;
            ++count;
        }
        return count;
    default:
        if (next >= 0) {
            blocks[count] = next;
            taken[count] = 0;
            ++count;
        }
        return count;
    }
}

static int valid_type(Type type) {
    return type == TY_INT || type == TY_BOOL;
}

static int is_value(const Operand *operand) {
    return operand->kind == OP_CONST || operand->kind == OP_TEMP || operand->kind == OP_VAR;
}

/* A value may be assigned: its kind is a variable or a temporary, and it is not
   a label or the empty operand. */
static int is_assignable(const Operand *operand) {
    return operand->kind == OP_VAR || operand->kind == OP_TEMP;
}

static int check_operand(const TacProgram *program, int index, const char *slot,
                         const Operand *operand, int allow_no_slot, char *message,
                         size_t size) {
    switch (operand->kind) {
    case OP_NONE:
        return 1;
    case OP_VAR:
        if (operand->name == NULL) {
            return invalid(message, size, "instruction %d: %s is a variable with no name", index,
                           slot);
        }
        /* A call names its callee; that operand has no JVM slot, so -1 is
           allowed there and nowhere else. */
        if (operand->id < -1 || (operand->id < 0 && !allow_no_slot)) {
            return invalid(message, size, "instruction %d: %s has slot %d", index, slot,
                           operand->id);
        }
        break;
    case OP_TEMP:
        if (operand->id < 0 || operand->id >= program->temp_count) {
            return invalid(message, size, "instruction %d: %s is temporary %d of %d", index, slot,
                           operand->id, program->temp_count);
        }
        break;
    case OP_CONST:
        if (operand->type == TY_BOOL && operand->value != 0 && operand->value != 1) {
            return invalid(message, size, "instruction %d: %s is bool constant %ld", index, slot,
                           operand->value);
        }
        break;
    case OP_LABEL:
        if (operand->id < 0 || operand->id >= program->label_count) {
            return invalid(message, size, "instruction %d: %s is label %d of %d", index, slot,
                           operand->id, program->label_count);
        }
        break;
    default:
        return invalid(message, size, "instruction %d: %s has operand kind %d", index, slot,
                       (int)operand->kind);
    }
    if (!valid_type(operand->type)) {
        return invalid(message, size, "instruction %d: %s has type %d", index, slot,
                       (int)operand->type);
    }
    return 1;
}

static int check_operands(const TacProgram *program, int index, char *message, size_t size) {
    const Quad *quad = &program->quads[index];
    const int callee = quad->op == CALL;

    if (!check_operand(program, index, "result", &quad->result, 0, message, size)) return 0;
    if (!check_operand(program, index, "arg1", &quad->arg1, callee, message, size)) return 0;
    if (!check_operand(program, index, "arg2", &quad->arg2, 0, message, size)) return 0;
    return 1;
}

/* Instruction operands: each op fills a fixed set of slots with fixed operand
   kinds. A slot the op does not use must be the empty operand. */
static int check_instruction(const TacProgram *program, int index, char *message,
                             size_t size) {
    const Quad *quad = &program->quads[index];

    switch (quad->op) {
    case ASSIGN:
        if (!is_assignable(&quad->result) || !is_value(&quad->arg1) ||
            quad->arg2.kind != OP_NONE) {
            return invalid(message, size, "instruction %d: '=' needs (variable|temp) = value",
                           index);
        }
        break;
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
        if (!is_assignable(&quad->result) || !is_value(&quad->arg1) ||
            !is_value(&quad->arg2)) {
            return invalid(message, size, "instruction %d: a binary op needs a target and two values",
                           index);
        }
        break;
    case LABEL:
    case GOTO:
        if (quad->result.kind != OP_LABEL || quad->arg1.kind != OP_NONE ||
            quad->arg2.kind != OP_NONE) {
            return invalid(message, size, "instruction %d: a label or jump needs a label target",
                           index);
        }
        break;
    case IF_TRUE:
    case IF_FALSE:
        if (quad->result.kind != OP_LABEL || !is_value(&quad->arg1) ||
            quad->arg2.kind != OP_NONE) {
            return invalid(message, size, "instruction %d: a conditional needs a value and a label",
                           index);
        }
        break;
    case PRINT:
    case PARAM:
        if (!is_value(&quad->arg1) || quad->result.kind != OP_NONE ||
            quad->arg2.kind != OP_NONE) {
            return invalid(message, size, "instruction %d: 'print' and 'param' need one value",
                           index);
        }
        break;
    case CALL:
        if (!is_assignable(&quad->result) || quad->arg1.kind != OP_VAR ||
            quad->arg1.name == NULL || quad->arg2.kind != OP_CONST || quad->arg2.value < 0) {
            return invalid(message, size,
                           "instruction %d: a call needs an (variable|temp) result, a callee name "
                           "and a non-negative argument count",
                           index);
        }
        break;
    case RETURN:
        if (!is_value(&quad->arg1) || quad->result.kind != OP_NONE ||
            quad->arg2.kind != OP_NONE) {
            return invalid(message, size, "instruction %d: 'return' needs one value and no target",
                           index);
        }
        break;
    default:
        return invalid(message, size, "instruction %d: unknown op %d", index, (int)quad->op);
    }
    return 1;
}

static int defines_temp(const Quad *quad, int *id) {
    if (!is_assignable(&quad->result) || quad->result.kind != OP_TEMP) return 0;
    *id = quad->result.id;
    return 1;
}

/* A temporary is defined at least once and used only after its first definition
   in the linear order. It is not SSA: `&&` and `||` define their merge
   temporary twice, once per operand, and the use follows both. */
static int check_definitions(const TacProgram *program, char *message, size_t size) {
    int *defs = (int *)calloc((size_t)program->temp_count, sizeof(*defs));
    int *def_at = (int *)malloc((size_t)program->temp_count * sizeof(*def_at));
    int index;

    if (program->temp_count > 0 && (defs == NULL || def_at == NULL)) {
        free(defs);
        free(def_at);
        return invalid(message, size, "out of memory while validating temporaries");
    }
    for (index = 0; index < program->temp_count; ++index) def_at[index] = -1;
    for (index = 0; index < program->count; ++index) {
        int id;

        if (!defines_temp(&program->quads[index], &id)) continue;
        ++defs[id];
        if (def_at[id] < 0) def_at[id] = index;
    }
    for (index = 0; index < program->count; ++index) {
        const Quad *quad = &program->quads[index];

        if (quad->arg1.kind == OP_TEMP) {
            int id = quad->arg1.id;

            if (defs[id] == 0) {
                free(defs);
                free(def_at);
                return invalid(message, size, "instruction %d: temporary t%d is never defined",
                               index, id);
            }
            if (def_at[id] >= index) {
                free(defs);
                free(def_at);
                return invalid(message, size,
                               "instruction %d: temporary t%d is used before its first definition",
                               index, id);
            }
        }
        if (quad->arg2.kind == OP_TEMP) {
            int id = quad->arg2.id;

            if (defs[id] == 0) {
                free(defs);
                free(def_at);
                return invalid(message, size, "instruction %d: temporary t%d is never defined",
                               index, id);
            }
            if (def_at[id] >= index) {
                free(defs);
                free(def_at);
                return invalid(message, size,
                               "instruction %d: temporary t%d is used before its first definition",
                               index, id);
            }
        }
    }
    free(defs);
    free(def_at);
    return 1;
}

/* Every label is defined once, and every jump names a defined label. */
static int check_labels(const TacProgram *program, char *message, size_t size) {
    int *defs = (int *)calloc((size_t)(program->label_count > 0 ? program->label_count : 1),
                              sizeof(*defs));
    int index;

    if (defs == NULL) return invalid(message, size, "out of memory while validating labels");
    for (index = 0; index < program->count; ++index) {
        const Quad *quad = &program->quads[index];

        if (quad->op == LABEL && quad->result.kind == OP_LABEL) ++defs[quad->result.id];
    }
    for (index = 0; index < program->label_count; ++index) {
        if (defs[index] > 1) {
            const int count = defs[index];

            free(defs);
            return invalid(message, size, "label L%d is defined %d times", index, count);
        }
    }
    for (index = 0; index < program->count; ++index) {
        const Quad *quad = &program->quads[index];
        int target;

        if (!ir_is_jump(quad->op)) continue;
        target = ir_target(quad);
        if (target < 0) {
            free(defs);
            return invalid(message, size, "instruction %d: a jump needs a label operand", index);
        }
        if (defs[target] != 1) {
            const int count = defs[target];

            free(defs);
            return invalid(message, size, "instruction %d: jumps to label L%d, which is defined %d times",
                           index, target, count);
        }
    }
    free(defs);
    return 1;
}

int ir_validate(const TacProgram *program, char *message, size_t size) {
    int index;

    if (message != NULL && size > 0) message[0] = '\0';
    if (program == NULL) return invalid(message, size, "no TAC program");
    if (program->name == NULL) return invalid(message, size, "the TAC program has no name");
    if (program->count < 0 || program->count > program->capacity) {
        return invalid(message, size, "instruction count %d exceeds capacity %d", program->count,
                       program->capacity);
    }
    if (program->count > 0 && program->quads == NULL) {
        return invalid(message, size, "the TAC program has no instructions");
    }
    if (program->temp_count < 0 || program->label_count < 0) {
        return invalid(message, size, "temporary count %d or label count %d is negative",
                       program->temp_count, program->label_count);
    }
    if (program->temp_count > 0 && (program->temp_types == NULL ||
                                    program->temp_count > program->temp_capacity)) {
        return invalid(message, size, "the TAC program has %d temporaries but no type table",
                       program->temp_count);
    }
    for (index = 0; index < program->temp_count; ++index) {
        if (!valid_type(program->temp_types[index])) {
            return invalid(message, size, "temporary t%d has type %d", index,
                           (int)program->temp_types[index]);
        }
    }
    for (index = 0; index < program->count; ++index) {
        if (program->quads[index].line < 1 || program->quads[index].col < 1) {
            return invalid(message, size, "instruction %d has no source position", index);
        }
        if (!check_operands(program, index, message, size)) return 0;
        if (!check_instruction(program, index, message, size)) return 0;
    }
    if (!check_definitions(program, message, size)) return 0;
    if (!check_labels(program, message, size)) return 0;
    return 1;
}

const char *ir_text_kind_name(IrTextKind kind) {
    switch (kind) {
    case IR_TEXT_TAC:
        return "tac";
    case IR_TEXT_CFG:
        return "cfg";
    case IR_TEXT_STACK:
        return "stack";
    default:
        return "?";
    }
}

/* A dump failure returns 2 so a caller can tell it from a valid dump. */
static int refuse(char *message, size_t size, const char *format, ...) {
    if (message != NULL && size > 0) {
        va_list args;

        va_start(args, format);
        vsnprintf(message, size, format, args);
        va_end(args);
    }
    return 2;
}

int ir_dump(const TacProgram *program, IrTextKind kind, FILE *out, char *message,
            size_t size) {
    if (program == NULL || out == NULL) {
        return refuse(message, size, "no TAC program or output");
    }
    switch (kind) {
    case IR_TEXT_TAC:
        tac_print(program, out);
        return 0;
    case IR_TEXT_CFG: {
        Cfg *cfg = cfg_build(program);
        char detail[256];

        if (cfg == NULL) return refuse(message, size, "cannot build the control-flow graph");
        if (!cfg_validate(cfg, detail, sizeof(detail))) {
            cfg_free(cfg);
            return refuse(message, size, "%s", detail);
        }
        if (cfg_dump_dot(cfg, out) != 0) {
            cfg_free(cfg);
            return refuse(message, size, "cannot write the control-flow graph");
        }
        cfg_free(cfg);
        return 0;
    }
    case IR_TEXT_STACK:
        return refuse(message, size, "the Stack IR is not implemented in this phase");
    default:
        return refuse(message, size, "unknown IR dump kind %d", (int)kind);
    }
}
