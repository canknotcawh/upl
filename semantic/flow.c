#include "flow.h"

#include "diag.h"
#include "symbol.h"

#include <stdlib.h>
#include <string.h>

/* Variables that are assigned on every path to the current point. A symbol keeps
   its identity across scopes, so a shadowing declaration is a different entry and
   its state is tracked apart from the variable it shadows. */
typedef struct {
    const Sym **items;
    int count;
    int capacity;
    int out_of_memory;
} Definite;

typedef struct {
    Definite assigned;
    const Sym **reported;
    int reported_count;
    int reported_capacity;
} Check;

static int flow_list_returns(const Ast *list);

static int holds(const Definite *set, const Sym *sym) {
    int index;

    if (sym == NULL) return 1;
    for (index = 0; index < set->count; ++index) {
        if (set->items[index] == sym) return 1;
    }
    return 0;
}

static void add(Definite *set, const Sym *sym) {
    const Sym **grown;
    int capacity;

    if (sym == NULL || set->out_of_memory || holds(set, sym)) return;
    if (set->count == set->capacity) {
        capacity = set->capacity ? set->capacity * 2 : 8;
        grown = (const Sym **)realloc(set->items, (size_t)capacity * sizeof(*grown));
        if (grown == NULL) {
            set->out_of_memory = 1;
            return;
        }
        set->items = grown;
        set->capacity = capacity;
    }
    set->items[set->count++] = sym;
}

static int copy(Definite *destination, const Definite *source) {
    memset(destination, 0, sizeof(*destination));
    if (source->out_of_memory) {
        destination->out_of_memory = 1;
        return 0;
    }
    if (source->count == 0) return 1;
    destination->items = (const Sym **)malloc((size_t)source->count * sizeof(*destination->items));
    if (destination->items == NULL) {
        destination->out_of_memory = 1;
        return 0;
    }
    memcpy(destination->items, source->items, (size_t)source->count * sizeof(*destination->items));
    destination->count = source->count;
    destination->capacity = source->count;
    return 1;
}

static void drop(Definite *set) {
    free(set->items);
    memset(set, 0, sizeof(*set));
}

/* Keep only what both branches assign: neither branch may have run. */
static void keep_common(Definite *left, const Definite *right) {
    int write = 0;
    int index;

    if (left->out_of_memory || right->out_of_memory) {
        left->out_of_memory = 1;
        left->count = 0;
        return;
    }
    for (index = 0; index < left->count; ++index) {
        if (holds(right, left->items[index])) left->items[write++] = left->items[index];
    }
    left->count = write;
}

static int already_reported(const Check *check, const Sym *sym) {
    int index;

    for (index = 0; index < check->reported_count; ++index) {
        if (check->reported[index] == sym) return 1;
    }
    return 0;
}

static void remember(Check *check, const Sym *sym) {
    const Sym **grown;
    int capacity;

    if (check->reported_count == check->reported_capacity) {
        capacity = check->reported_capacity ? check->reported_capacity * 2 : 8;
        grown = (const Sym **)realloc(check->reported, (size_t)capacity * sizeof(*grown));
        if (grown == NULL) return;
        check->reported = grown;
        check->reported_capacity = capacity;
    }
    check->reported[check->reported_count++] = sym;
}

/* One diagnostic per variable, at its first possibly-uninitialized read. */
static void read_variable(Check *check, const Definite *set, const Ast *expr) {
    const Sym *sym = expr->sym;

    if (sym == NULL || sym->kind != SYM_VAR || set->out_of_memory) return;
    if (holds(set, sym) || already_reported(check, sym)) return;
    remember(check, sym);
    diag_error(DIAG_SEMANTIC, expr->line, expr->col, "E13",
               "variable '%s' may be used before it is initialized", sym->name);
}

static void walk_expr(Check *check, const Definite *set, const Ast *expr) {
    const Ast *arg;

    if (expr == NULL) return;
    switch (expr->kind) {
    case AST_IDENTIFIER:
        read_variable(check, set, expr);
        return;
    case AST_UNARY:
        walk_expr(check, set, expr->left);
        return;
    case AST_BINARY:
        walk_expr(check, set, expr->left);
        walk_expr(check, set, expr->middle);
        return;
    case AST_CALL:
        for (arg = expr->left; arg != NULL; arg = arg->next) walk_expr(check, set, arg);
        return;
    default:
        return;
    }
}

static void walk_item(Check *check, Definite *set, const Ast *item);
static void walk_list(Check *check, Definite *set, const Ast *list);

static void walk_item(Check *check, Definite *set, const Ast *item) {
    const Ast *tail;

    if (item == NULL) return;
    switch (item->kind) {
    case AST_DECL:
        /* Declaring a variable does not assign it: only an initializer does. */
        if (item->middle != NULL) {
            walk_expr(check, set, item->middle);
            if (item->left != NULL) add(set, item->left->sym);
        }
        return;

    case AST_ASSIGN:
        walk_expr(check, set, item->left);
        add(set, item->sym);
        return;

    case AST_PRINT:
    case AST_RETURN:
        walk_expr(check, set, item->left);
        return;

    case AST_BLOCK:
        walk_list(check, set, item->left);
        return;

    case AST_IF: {
        Definite then_set;
        Definite else_set;

        walk_expr(check, set, item->left);
        if (!copy(&then_set, set)) return;
        walk_item(check, &then_set, item->middle);
        if (item->right == NULL) {
            /* Without `else` the branch may not run, so nothing it assigns is
               definite afterwards. */
            drop(&then_set);
            return;
        }
        if (!copy(&else_set, set)) {
            drop(&then_set);
            return;
        }
        walk_item(check, &else_set, item->right);
        keep_common(&then_set, &else_set);
        drop(&else_set);
        drop(set);
        *set = then_set;
        return;
    }

    case AST_DO_WHILE:
        /* The body runs at least once, then the loop repeats with what the body
           assigned. */
        walk_item(check, set, item->left);
        walk_expr(check, set, item->middle);
        walk_item(check, set, item->left);
        return;

    case AST_FOR: {
        Definite body_set;

        tail = item->right;
        if (item->left != NULL) walk_item(check, set, item->left);
        if (item->middle != NULL) walk_expr(check, set, item->middle);
        if (tail == NULL || tail->kind != AST_FOR_TAIL) return;
        if (!copy(&body_set, set)) return;
        if (tail->middle != NULL) walk_item(check, &body_set, tail->middle);
        if (tail->left != NULL) walk_item(check, &body_set, tail->left);
        /* Second iteration: the condition now sees what the body assigned, so a
           first-iteration read was already reported and is not repeated. */
        if (item->middle != NULL) walk_expr(check, &body_set, item->middle);
        drop(&body_set);
        return;
    }

    default:
        return;
    }
}

static void walk_list(Check *check, Definite *set, const Ast *list) {
    const Ast *item;
    int returned = 0;
    int reported = 0;

    for (item = list; item != NULL; item = item->next) {
        if (returned && !reported) {
            diag_warning(item->line, item->col, "W03", "unreachable statement");
            reported = 1;
        }
        walk_item(check, set, item);
        if (flow_always_returns(item)) returned = 1;
    }
}

int flow_always_returns(const Ast *node) {
    const Ast *tail;

    if (node == NULL) return 0;
    switch (node->kind) {
    case AST_RETURN:
        return 1;
    case AST_BLOCK:
        return flow_list_returns(node->left);
    case AST_IF:
        /* Both branches must return, so an `if` without `else` never does. */
        return node->right != NULL && flow_always_returns(node->middle) &&
               flow_always_returns(node->right);
    case AST_DO_WHILE:
        /* The body runs before the condition, so a returning body always
           returns. */
        return flow_always_returns(node->left);
    case AST_FOR:
        tail = node->right;
        if (tail == NULL || tail->kind != AST_FOR_TAIL) return 0;
        if (!flow_always_returns(tail->middle)) return 0;
        /* A loop whose condition can fail may be left without returning; only a
           missing or constant-true condition cannot. */
        return node->middle == NULL ||
               (node->middle->kind == AST_BOOL_LITERAL && node->middle->integer != 0);
    default:
        return 0;
    }
}

static int flow_list_returns(const Ast *list) {
    const Ast *item;

    for (item = list; item != NULL; item = item->next) {
        if (flow_always_returns(item)) return 1;
    }
    return 0;
}

void flow_check_body(const Ast *list, const Ast *params) {
    Check check;
    const Ast *param;

    memset(&check, 0, sizeof(check));
    for (param = params; param != NULL; param = param->next) {
        if (param->left != NULL) add(&check.assigned, param->left->sym);
    }
    walk_list(&check, &check.assigned, list);
    drop(&check.assigned);
    free(check.reported);
}
