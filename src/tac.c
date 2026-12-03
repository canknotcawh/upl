#include "tac.h"

#include "symbol.h"

#include <stdarg.h>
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
        /* `-2147483648` is folded here so the backend emits `ldc -2147483648`
           instead of a constant one past INT_MAX. */
        if (expr->text != NULL && strcmp(expr->text, "-") == 0 && expr->left != NULL &&
            expr->left->kind == AST_INTEGER && expr->left->integer == 2147483648L) {
            return const_operand(-2147483647L - 1L, TY_INT);
        }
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

/* A declaration without an initializer stores nothing: reading the variable
   before an assignment is reported by the definite-assignment check. */
static void gen_decl(Gen *gen, const Ast *item) {
    Operand target;
    Operand value;

    if (item->middle == NULL) return;
    target = var_operand((item->left != NULL) ? item->left->sym : NULL);
    value = gen_expr(gen, item->middle);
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



/* Where formatted quad text goes: a file, or a buffer that is also measured
   when it is NULL. One switch writes both `tac_print` and `tac_format_quad`. */
typedef struct {
    FILE *out;
    char *buffer;
    size_t size;
    size_t used;
} Text;

static void put(Text *text, const char *format, ...) {
    va_list args;
    int written;

    va_start(args, format);
    if (text->out != NULL) {
        vfprintf(text->out, format, args);
    } else if (text->buffer != NULL && text->used < text->size) {
        written = vsnprintf(text->buffer + text->used, text->size - text->used, format, args);
        if (written > 0) text->used += (size_t)written;
    } else {
        written = vsnprintf(NULL, 0, format, args);
        if (written > 0) text->used += (size_t)written;
    }
    va_end(args);
}

static void put_operand(Text *text, Operand operand) {
    switch (operand.kind) {
    case OP_VAR:
        put(text, "%s@%d", operand.name != NULL ? operand.name : "?", operand.id);
        break;
    case OP_TEMP:
        put(text, "t%d", operand.id);
        break;
    case OP_CONST:
        put(text, "%ld", operand.value);
        break;
    case OP_LABEL:
        put(text, "L%d", operand.id);
        break;
    default:
        put(text, "_");
        break;
    }
}

/* Written without a trailing newline, so a caller decides how lines end. */
static void write_quad(Text *text, const Quad *quad) {
    switch (quad->op) {
    case ASSIGN:
        put(text, "    ");
        put_operand(text, quad->result);
        put(text, " = ");
        put_operand(text, quad->arg1);
        break;
    case LABEL:
        put_operand(text, quad->result);
        put(text, ":");
        break;
    case GOTO:
        put(text, "    goto ");
        put_operand(text, quad->result);
        break;
    case IF_TRUE:
        put(text, "    if ");
        put_operand(text, quad->arg1);
        put(text, " goto ");
        put_operand(text, quad->result);
        break;
    case IF_FALSE:
        put(text, "    ifFalse ");
        put_operand(text, quad->arg1);
        put(text, " goto ");
        put_operand(text, quad->result);
        break;
    case PRINT:
        put(text, "    print ");
        put_operand(text, quad->arg1);
        break;
    case PARAM:
        put(text, "    param ");
        put_operand(text, quad->arg1);
        break;
    case CALL:
        put(text, "    ");
        put_operand(text, quad->result);
        put(text, " = call ");
        put(text, "%s", quad->arg1.name != NULL ? quad->arg1.name : "?");
        put(text, ", %ld", quad->arg2.value);
        break;
    default:
        put(text, "    ");
        put_operand(text, quad->result);
        put(text, " = ");
        put_operand(text, quad->arg1);
        put(text, " ");
        put(text, "%s", op_text(quad->op));
        put(text, " ");
        put_operand(text, quad->arg2);
        break;
    }
}

size_t tac_format_quad(const Quad *quad, char *buffer, size_t size) {
    Text text;

    if (quad == NULL) {
        if (buffer != NULL && size > 0) buffer[0] = '\0';
        return 0;
    }
    text.out = NULL;
    text.buffer = buffer;
    text.size = size;
    text.used = 0;
    write_quad(&text, quad);
    if (buffer != NULL && size > 0) buffer[text.used < size ? text.used : size - 1] = '\0';
    return text.used;
}

static void print_quad(FILE *out, const Quad *quad) {
    Text text;

    text.out = out;
    text.buffer = NULL;
    text.size = 0;
    text.used = 0;
    write_quad(&text, quad);
    fputc('\n', out);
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
