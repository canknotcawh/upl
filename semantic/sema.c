#include "sema.h"

#include "diag.h"
#include "flow.h"
#include "symbol.h"
#include "type.h"

#include <limits.h>
#include <string.h>

static Type current_return = TY_ERROR;
static int in_function = 0;

static Type check_expr(Ast *expr, Scope *scope);
static Type check_call(Ast *expr, Scope *scope);
static void check_item(Ast *item, Scope *scope);

static void check_items(Ast *list, Scope *scope) {
    Ast *item;
    for (item = list; item != NULL; item = item->next) check_item(item, scope);
}

static Type check_condition(Ast *expr, Scope *scope, const char *what) {
    Type type;
    if (expr == NULL) return TY_ERROR;
    type = check_expr(expr, scope);
    if (type == TY_ERROR) return TY_ERROR;
    if (type != TY_BOOL) {
        diag_error(DIAG_SEMANTIC, expr->line, expr->col, "E04",
                   "%s must be bool, got %s", what, type_name(type));
        return TY_ERROR;
    }
    return TY_BOOL;
}

static Type check_call(Ast *expr, Scope *scope) {
    Sym *sym = scope_lookup(scope, expr->text);
    const Param *param;
    Ast *arg;
    int arity = 0;
    int given = 0;
    int index = 0;

    if (sym == NULL || sym->kind != SYM_FUNC) {
        if (sym == NULL) {
            diag_error(DIAG_SEMANTIC, expr->line, expr->col, "E05",
                       "undeclared function '%s'", expr->text);
        } else {
            diag_error(DIAG_SEMANTIC, expr->line, expr->col, "E05",
                       "'%s' is a variable, not a function", expr->text);
        }
        for (arg = expr->left; arg != NULL; arg = arg->next) (void)check_expr(arg, scope);
        return TY_ERROR;
    }

    expr->sym = sym;
    for (param = sym->params; param != NULL; param = param->next) ++arity;
    for (arg = expr->left; arg != NULL; arg = arg->next) ++given;

    param = sym->params;
    for (arg = expr->left; arg != NULL; arg = arg->next) {
        Type type = check_expr(arg, scope);
        if (param != NULL) {
            /* A different arity is already E06; reporting a type mismatch for
               each shifted argument would only repeat it. */
            if (given == arity && type != TY_ERROR && type != param->type) {
                diag_error(DIAG_SEMANTIC, arg->line, arg->col, "E07",
                           "argument %d of '%s' expects %s, got %s",
                           index + 1, sym->name, type_name(param->type), type_name(type));
            }
            param = param->next;
        }
        ++index;
    }
    if (given != arity) {
        diag_error(DIAG_SEMANTIC, expr->line, expr->col, "E06",
                   "function '%s' expects %d argument(s), got %d", sym->name, arity, given);
    }
    return sym->type;
}

static Type check_expr(Ast *expr, Scope *scope) {
    if (expr == NULL) return TY_ERROR;

    switch (expr->kind) {
    case AST_INTEGER:
        if (expr->integer > (long)INT_MAX) {
            diag_error(DIAG_SEMANTIC, expr->line, expr->col, "E12",
                       "integer literal %ld does not fit in a 32-bit int", expr->integer);
        }
        return TY_INT;

    case AST_BOOL_LITERAL:
        return TY_BOOL;

    case AST_IDENTIFIER: {
        Sym *sym;
        if (expr->text == NULL) return TY_ERROR;
        sym = scope_lookup(scope, expr->text);
        if (sym == NULL) {
            diag_error(DIAG_SEMANTIC, expr->line, expr->col, "E01",
                       "undeclared identifier '%s'", expr->text);
            return TY_ERROR;
        }
        if (sym->kind == SYM_FUNC) {
            diag_error(DIAG_SEMANTIC, expr->line, expr->col, "E01",
                       "'%s' is a function, not a variable", expr->text);
            return TY_ERROR;
        }
        expr->sym = sym;
        sym->used = 1;
        return sym->type;
    }

    case AST_UNARY: {
        /* INT_MIN has no literal of its own: `-2147483648` is unary minus on a
           literal one past INT_MAX, so only this pair is allowed past E12. */
        if (expr->text != NULL && strcmp(expr->text, "-") == 0 && expr->left != NULL &&
            expr->left->kind == AST_INTEGER && expr->left->integer == 2147483648L) {
            return TY_INT;
        }
        Type operand = check_expr(expr->left, scope);
        Type result;
        if (operand == TY_ERROR) return TY_ERROR;
        result = type_of_unary(expr->text, operand);
        if (result == TY_ERROR) {
            diag_error(DIAG_SEMANTIC, expr->line, expr->col, "E03",
                       "operator '%s' cannot be applied to '%s'", expr->text, type_name(operand));
        }
        return result;
    }

    case AST_BINARY: {
        Type left = check_expr(expr->left, scope);
        Type right = check_expr(expr->middle, scope);
        Type result;
        if (left == TY_ERROR || right == TY_ERROR) return TY_ERROR;
        result = type_of_binary(expr->text, left, right);
        if (result == TY_ERROR) {
            diag_error(DIAG_SEMANTIC, expr->line, expr->col, "E03",
                       "operator '%s' cannot be applied to '%s' and '%s'",
                       expr->text, type_name(left), type_name(right));
        }
        return result;
    }

    case AST_CALL:
        return check_call(expr, scope);

    default:
        return TY_ERROR;
    }
}

static void check_function(Ast *func) {
    Ast *body = func->right;
    Type saved_return = current_return;
    int saved_in_function = in_function;
    Scope *scope = func->scope ? func->scope : symbol_global();
    const char *name = (func->left != NULL && func->left->text != NULL) ? func->left->text : "?";
    int line = (func->left != NULL) ? func->left->line : func->line;
    int col = (func->left != NULL) ? func->left->col : func->col;

    current_return = (func->left != NULL && func->left->sym != NULL)
                         ? func->left->sym->type
                         : type_from_text(func->text);
    in_function = 1;

    if (body != NULL && body->kind == AST_BLOCK) {
        check_items(body->left, scope);
        /* E09 follows the control flow: a function returns when every reachable
           path ends in a return, so dead code after a return is accepted. */
        if (!flow_always_returns(body)) {
            diag_error(DIAG_SEMANTIC, line, col, "E09",
                       "function '%s' does not end with a return statement", name);
        }
    }

    in_function = saved_in_function;
    current_return = saved_return;
}

static void check_item(Ast *item, Scope *scope) {
    if (item == NULL) return;

    switch (item->kind) {
    case AST_DECL: {
        Type declared;
        Type init;
        if (item->middle == NULL) break;
        declared = (item->left != NULL && item->left->sym != NULL)
                       ? item->left->sym->type
                       : type_from_text(item->text);
        init = check_expr(item->middle, scope);
        if (init != TY_ERROR && init != declared) {
            diag_error(DIAG_SEMANTIC, item->middle->line, item->middle->col, "E03",
                       "cannot initialize '%s' with '%s'", type_name(declared), type_name(init));
        }
        break;
    }

    case AST_ASSIGN: {
        Sym *sym;
        Type value;
        if (item->text == NULL) break;
        sym = scope_lookup(scope, item->text);
        value = check_expr(item->left, scope);
        if (sym == NULL) {
            diag_error(DIAG_SEMANTIC, item->line, item->col, "E01",
                       "undeclared identifier '%s'", item->text);
            break;
        }
        item->sym = sym;
        if (sym->kind != SYM_VAR) {
            diag_error(DIAG_SEMANTIC, item->line, item->col, "E10",
                       "cannot assign to function '%s'", item->text);
            break;
        }
        if (value != TY_ERROR && value != sym->type) {
            diag_error(DIAG_SEMANTIC, item->line, item->col, "E10",
                       "cannot assign '%s' to %s variable '%s'",
                       type_name(value), type_name(sym->type), item->text);
        }
        break;
    }

    case AST_PRINT:
        (void)check_expr(item->left, scope);
        break;

    case AST_RETURN: {
        Type value;
        if (!in_function) {
            diag_error(DIAG_SEMANTIC, item->line, item->col, "E11", "return outside a function");
            (void)check_expr(item->left, scope);
            break;
        }
        value = check_expr(item->left, scope);
        if (value != TY_ERROR && value != current_return) {
            int line = (item->left != NULL) ? item->left->line : item->line;
            int col = (item->left != NULL) ? item->left->col : item->col;
            diag_error(DIAG_SEMANTIC, line, col, "E08",
                       "function returns %s, but this return gives %s",
                       type_name(current_return), type_name(value));
        }
        break;
    }

    case AST_IF:
        (void)check_condition(item->left, scope, "if condition");
        check_item(item->middle, scope);
        check_item(item->right, scope);
        break;

    case AST_DO_WHILE:
        check_item(item->left, scope);
        (void)check_condition(item->middle, scope, "do-while condition");
        break;

    case AST_FOR: {
        Scope *inner = item->scope ? item->scope : scope;
        check_item(item->left, inner);
        if (item->middle != NULL) (void)check_condition(item->middle, inner, "for condition");
        if (item->right != NULL && item->right->kind == AST_FOR_TAIL) {
            check_item(item->right->left, inner);
            check_item(item->right->middle, inner);
        }
        break;
    }

    case AST_BLOCK:
        check_items(item->left, item->scope ? item->scope : scope);
        break;

    default:
        break;
    }
}

void sema_check(Ast *program) {
    Ast *item;

    symbol_build(program);
    if (program == NULL || program->kind != AST_PROGRAM) return;

    for (item = program->left; item != NULL; item = item->next) {
        if (item->kind == AST_FUNC) check_function(item);
        else check_item(item, symbol_global());
    }

    /* Definite assignment and unreachable-code warnings run last, on programs
       that type-check, so a broken program does not collect cascades. */
    if (diag_has_errors()) return;
    for (item = program->left; item != NULL; item = item->next) {
        if (item->kind == AST_FUNC && item->right != NULL &&
            item->right->kind == AST_BLOCK) {
            flow_check_body(item->right->left, item->middle);
        }
    }
    flow_check_body(program->left, NULL);
    if (!diag_has_errors()) {
        symbol_check_unused(symbol_global());
    }
}