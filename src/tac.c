#include "tac.h"

#include "symbol.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    TacProgram *program;
    int failed;
} Gen;

static Operand make_operand(OperandKind kind, Type type, int id, long value, const char *name) {
    Operand operand;

    operand.kind = kind;
    operand.type = type;
    operand.id = id;
    operand.value = value;
    operand.name = name;
    return operand;
}

static Operand none_operand(void) {
    return make_operand(OP_NONE, TY_INT, -1, 0, NULL);
}

static Operand const_operand(long value, Type type) {
    return make_operand(OP_CONST, type, -1, value, NULL);
}

static Operand var_operand(const Sym *sym) {
    if (sym == NULL) return none_operand();
    return make_operand(OP_VAR, sym->type, sym->slot, 0, sym->name);
}

static Operand new_label(Gen *gen) {
    return make_operand(OP_LABEL, TY_INT, gen->program->label_count++, 0, NULL);
}

static Operand new_temp(Gen *gen, Type type) {
    TacProgram *program = gen->program;
    Operand operand;

    if (program->temp_count == program->temp_capacity) {
        int capacity = program->temp_capacity ? program->temp_capacity * 2 : 16;
        Type *types = (Type *)realloc(program->temp_types, (size_t)capacity * sizeof(*types));
        if (types == NULL) {
            gen->failed = 1;
            return none_operand();
        }
        program->temp_types = types;
        program->temp_capacity = capacity;
    }
    operand = make_operand(OP_TEMP, type, program->temp_count, 0, NULL);
    program->temp_types[program->temp_count++] = type;
    return operand;
}

static void emit(Gen *gen, TacOp op, Operand arg1, Operand arg2, Operand result) {
    TacProgram *program = gen->program;
    Quad *quad;

    if (gen->failed) return;
    if (program->count == program->capacity) {
        int capacity = program->capacity ? program->capacity * 2 : 32;
        Quad *quads = (Quad *)realloc(program->quads, (size_t)capacity * sizeof(*quads));
        if (quads == NULL) {
            gen->failed = 1;
            return;
        }
        program->quads = quads;
        program->capacity = capacity;
    }
    quad = &program->quads[program->count++];
    quad->op = op;
    quad->arg1 = arg1;
    quad->arg2 = arg2;
    quad->result = result;
}

static TacOp binary_op(const char *text) {
    if (text == NULL) return ADD;
    if (strcmp(text, "+") == 0) return ADD;
    if (strcmp(text, "-") == 0) return SUB;
    if (strcmp(text, "*") == 0) return MUL;
    if (strcmp(text, "/") == 0) return DIV;
    if (strcmp(text, "%") == 0) return MOD;
    if (strcmp(text, "<") == 0) return LT;
    if (strcmp(text, "<=") == 0) return LE;
    if (strcmp(text, ">") == 0) return GT;
    if (strcmp(text, ">=") == 0) return GE;
    if (strcmp(text, "==") == 0) return EQ;
    if (strcmp(text, "!=") == 0) return NE;
    return ADD;
}

static Operand gen_expr(Gen *gen, const Ast *expr);

/* `&&` keeps a false left operand, `||` keeps a true one; otherwise the right
   operand is evaluated, and `&&`/`||` shorten the same way at runtime. */
static Operand gen_logic(Gen *gen, const Ast *expr) {
    int is_and = strcmp(expr->text, "&&") == 0;
    Operand result = new_temp(gen, TY_BOOL);
    Operand left = gen_expr(gen, expr->left);
    Operand end = new_label(gen);
    Operand right;

    emit(gen, ASSIGN, left, none_operand(), result);
    emit(gen, is_and ? IF_FALSE : IF_TRUE, left, none_operand(), end);
    right = gen_expr(gen, expr->middle);
    emit(gen, ASSIGN, right, none_operand(), result);
    emit(gen, LABEL, none_operand(), none_operand(), end);
    return result;
}

static Operand gen_call(Gen *gen, const Ast *expr) {
    Type type = (expr->sym != NULL) ? expr->sym->type : TY_INT;
    Operand callee;
    Operand result;
    const Ast *arg;
    long argc = 0;

    for (arg = expr->left; arg != NULL; arg = arg->next) {
        emit(gen, PARAM, gen_expr(gen, arg), none_operand(), none_operand());
        ++argc;
    }
    callee = make_operand(OP_VAR, type, -1, 0, expr->text);
    result = new_temp(gen, type);
    emit(gen, CALL, callee, const_operand(argc, TY_INT), result);
    return result;
}

static Operand gen_expr(Gen *gen, const Ast *expr) {
    if (expr == NULL) return const_operand(0, TY_INT);

    switch (expr->kind) {
    case AST_INTEGER:
        return const_operand(expr->integer, TY_INT);

    case AST_BOOL_LITERAL:
        return const_operand(expr->integer ? 1 : 0, TY_BOOL);

    case AST_IDENTIFIER:
        return var_operand(expr->sym);

    case AST_UNARY: {
        Operand value = gen_expr(gen, expr->left);
        Type type = type_of_unary(expr->text, value.type);
        Operand result = new_temp(gen, type == TY_ERROR ? TY_INT : type);

        if (expr->text != NULL && strcmp(expr->text, "-") == 0) {
            emit(gen, SUB, const_operand(0, TY_INT), value, result);
        } else {
            emit(gen, EQ, value, const_operand(0, TY_INT), result);
        }
        return result;
    }

    case AST_BINARY: {
        Operand left;
        Operand right;
        Operand result;
        Type type;

        if (expr->text != NULL &&
            (strcmp(expr->text, "&&") == 0 || strcmp(expr->text, "||") == 0)) {
            return gen_logic(gen, expr);
        }
        left = gen_expr(gen, expr->left);
        right = gen_expr(gen, expr->middle);
        type = type_of_binary(expr->text, left.type, right.type);
        result = new_temp(gen, type == TY_ERROR ? TY_INT : type);
        emit(gen, binary_op(expr->text), left, right, result);
        return result;
    }

    case AST_CALL:
        return gen_call(gen, expr);

    default:
        return const_operand(0, TY_INT);
    }
}

static void gen_item(Gen *gen, const Ast *item);

static void gen_items(Gen *gen, const Ast *list) {
    const Ast *item;

    for (item = list; item != NULL; item = item->next) gen_item(gen, item);
}

static void gen_decl(Gen *gen, const Ast *item) {
    Operand target = var_operand((item->left != NULL) ? item->left->sym : NULL);
    Operand value;

    if (item->middle != NULL) {
        value = gen_expr(gen, item->middle);
    } else {
        value = const_operand(0, target.type);
    }
    emit(gen, ASSIGN, value, none_operand(), target);
}

static void gen_if(Gen *gen, const Ast *item) {
    Operand condition = gen_expr(gen, item->left);
    Operand end;
    Operand otherwise;

    if (item->right == NULL) {
        end = new_label(gen);
        emit(gen, IF_FALSE, condition, none_operand(), end);
        gen_item(gen, item->middle);
        emit(gen, LABEL, none_operand(), none_operand(), end);
        return;
    }
    otherwise = new_label(gen);
    end = new_label(gen);
    emit(gen, IF_FALSE, condition, none_operand(), otherwise);
    gen_item(gen, item->middle);
    emit(gen, GOTO, none_operand(), none_operand(), end);
    emit(gen, LABEL, none_operand(), none_operand(), otherwise);
    gen_item(gen, item->right);
    emit(gen, LABEL, none_operand(), none_operand(), end);
}

static void gen_do_while(Gen *gen, const Ast *item) {
    Operand body = new_label(gen);
    Operand condition;

    emit(gen, LABEL, none_operand(), none_operand(), body);
    gen_item(gen, item->left);
    condition = gen_expr(gen, item->middle);
    emit(gen, IF_TRUE, condition, none_operand(), body);
}

static void gen_for(Gen *gen, const Ast *item) {
    Operand top = new_label(gen);
    Operand end = new_label(gen);
    const Ast *tail = item->right;

    if (item->left != NULL) gen_item(gen, item->left);
    emit(gen, LABEL, none_operand(), none_operand(), top);
    if (item->middle != NULL) {
        Operand condition = gen_expr(gen, item->middle);
        emit(gen, IF_FALSE, condition, none_operand(), end);
    }
    if (tail != NULL && tail->kind == AST_FOR_TAIL) {
        gen_item(gen, tail->middle);
        if (tail->left != NULL) gen_item(gen, tail->left);
    }
    emit(gen, GOTO, none_operand(), none_operand(), top);
    emit(gen, LABEL, none_operand(), none_operand(), end);
}

static void gen_item(Gen *gen, const Ast *item) {
    if (item == NULL) return;

    switch (item->kind) {
    case AST_DECL:
        gen_decl(gen, item);
        break;
    case AST_ASSIGN: {
        Operand value = gen_expr(gen, item->left);
        emit(gen, ASSIGN, value, none_operand(), var_operand(item->sym));
        break;
    }
    case AST_IF:
        gen_if(gen, item);
        break;
    case AST_DO_WHILE:
        gen_do_while(gen, item);
        break;
    case AST_FOR:
        gen_for(gen, item);
        break;
    case AST_PRINT:
        emit(gen, PRINT, gen_expr(gen, item->left), none_operand(), none_operand());
        break;
    case AST_BLOCK:
        gen_items(gen, item->left);
        break;
    default:
        break;
    }
}

TacProgram *tac_generate(const Ast *root) {
    Gen gen;
    const Ast *item;

    if (root == NULL || root->kind != AST_PROGRAM) return NULL;
    memset(&gen, 0, sizeof(gen));
    gen.program = (TacProgram *)calloc(1, sizeof(*gen.program));
    if (gen.program == NULL) return NULL;

    for (item = root->left; item != NULL; item = item->next) {
        if (item->kind == AST_FUNC) continue;
        gen_item(&gen, item);
    }
    if (gen.failed) {
        tac_free(gen.program);
        return NULL;
    }
    return gen.program;
}

static const char *op_text(TacOp op) {
    switch (op) {
    case ADD:
        return "+";
    case SUB:
        return "-";
    case MUL:
        return "*";
    case DIV:
        return "/";
    case MOD:
        return "%";
    case LT:
        return "<";
    case LE:
        return "<=";
    case GT:
        return ">";
    case GE:
        return ">=";
    case EQ:
        return "==";
    case NE:
        return "!=";
    default:
        return "?";
    }
}

static void print_operand(FILE *out, Operand operand) {
    switch (operand.kind) {
    case OP_VAR:
        fprintf(out, "%s@%d", operand.name != NULL ? operand.name : "?", operand.id);
        break;
    case OP_TEMP:
        fprintf(out, "t%d", operand.id);
        break;
    case OP_CONST:
        fprintf(out, "%ld", operand.value);
        break;
    case OP_LABEL:
        fprintf(out, "L%d", operand.id);
        break;
    default:
        fputs("_", out);
        break;
    }
}

static void print_quad(FILE *out, const Quad *quad) {
    switch (quad->op) {
    case ASSIGN:
        fputs("    ", out);
        print_operand(out, quad->result);
        fputs(" = ", out);
        print_operand(out, quad->arg1);
        fputs("\n", out);
        break;
    case LABEL:
        print_operand(out, quad->result);
        fputs(":\n", out);
        break;
    case GOTO:
        fputs("    goto ", out);
        print_operand(out, quad->result);
        fputs("\n", out);
        break;
    case IF_TRUE:
        fputs("    if ", out);
        print_operand(out, quad->arg1);
        fputs(" goto ", out);
        print_operand(out, quad->result);
        fputs("\n", out);
        break;
    case IF_FALSE:
        fputs("    ifFalse ", out);
        print_operand(out, quad->arg1);
        fputs(" goto ", out);
        print_operand(out, quad->result);
        fputs("\n", out);
        break;
    case PRINT:
        fputs("    print ", out);
        print_operand(out, quad->arg1);
        fputs("\n", out);
        break;
    case PARAM:
        fputs("    param ", out);
        print_operand(out, quad->arg1);
        fputs("\n", out);
        break;
    case CALL:
        fputs("    ", out);
        print_operand(out, quad->result);
        fputs(" = call ", out);
        fputs(quad->arg1.name != NULL ? quad->arg1.name : "?", out);
        fprintf(out, ", %ld\n", quad->arg2.value);
        break;
    default:
        fputs("    ", out);
        print_operand(out, quad->result);
        fputs(" = ", out);
        print_operand(out, quad->arg1);
        fputc(' ', out);
        fputs(op_text(quad->op), out);
        fputc(' ', out);
        print_operand(out, quad->arg2);
        fputc('\n', out);
        break;
    }
}

void tac_print(const TacProgram *p, FILE *out) {
    int index;

    if (p == NULL || out == NULL) return;
    for (index = 0; index < p->count; ++index) print_quad(out, &p->quads[index]);
}

void tac_free(TacProgram *p) {
    if (p == NULL) return;
    free(p->quads);
    free(p->temp_types);
    free(p);
}
