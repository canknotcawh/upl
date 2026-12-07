#include "symbol.h"

#include "diag.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Scope *g_global = NULL;
static int next_var_uid = 0;
static int next_func_uid = 0;
static int next_scope_index = 0;

static char *dup_name(const char *text) {
    size_t length;
    char *copy;
    if (text == NULL) return NULL;
    length = strlen(text) + 1;
    copy = (char *)malloc(length);
    if (copy != NULL) memcpy(copy, text, length);
    return copy;
}

static unsigned hash_name(const char *name) {
    unsigned hash = 5381u;
    while (*name != '\0') hash = hash * 33u + (unsigned char)*name++;
    return hash % SYM_BUCKETS;
}

Scope *symbol_global(void) {
    return g_global;
}

Scope *scope_create(Scope *parent, const char *label) {
    Scope *scope = (Scope *)calloc(1, sizeof(*scope));
    if (scope == NULL) return NULL;
    scope->parent = parent;
    scope->index = next_scope_index++;
    scope->depth = parent ? parent->depth + 1 : 0;
    scope->next_slot = parent ? parent->next_slot : 0;
    snprintf(scope->label, sizeof(scope->label), "%s", label ? label : "scope");
    if (parent != NULL) {
        if (parent->first_child == NULL) {
            parent->first_child = scope;
            parent->last_child = scope;
        } else {
            parent->last_child->next_sibling = scope;
            parent->last_child = scope;
        }
    }
    return scope;
}

Sym *scope_define(Scope *scope, const char *name, SymKind kind, Type type, int line, int col) {
    Sym *sym;
    Sym *first;
    unsigned slot;

    if (scope == NULL || name == NULL) return NULL;

    first = scope_lookup_local(scope, name);
    if (first != NULL) {
        diag_error(DIAG_SEMANTIC, line, col, "E02", "redeclaration of '%s'", name);
        diag_note(first->line, first->col, "previous declaration of '%s' is here", name);
    } else if (scope->parent != NULL) {
        Sym *outer = scope_lookup(scope->parent, name);
        if (outer != NULL) {
            diag_warning(line, col, "W01", "'%s' shadows the declaration at %d:%d",
                          name, outer->line, outer->col);
        }
    }

    sym = (Sym *)calloc(1, sizeof(*sym));
    if (sym == NULL) return NULL;
    sym->name = dup_name(name);
    if (sym->name == NULL) {
        free(sym);
        return NULL;
    }
    sym->kind = kind;
    sym->uid = kind == SYM_FUNC ? ++next_func_uid : ++next_var_uid;
    sym->type = type;
    sym->slot = -1;
    sym->line = line;
    sym->col = col;
    slot = hash_name(name);
    sym->next = scope->bucket[slot];
    scope->bucket[slot] = sym;
    return sym;
}

Sym *scope_lookup_local(const Scope *scope, const char *name) {
    Sym *sym;
    if (scope == NULL || name == NULL) return NULL;
    for (sym = scope->bucket[hash_name(name)]; sym != NULL; sym = sym->next) {
        if (strcmp(sym->name, name) == 0) return sym;
    }
    return NULL;
}

Sym *scope_lookup(const Scope *scope, const char *name) {
    const Scope *current;
    for (current = scope; current != NULL; current = current->parent) {
        Sym *found = scope_lookup_local(current, name);
        if (found != NULL) return found;
    }
    return NULL;
}

static void free_scope(Scope *scope) {
    Scope *child;
    int bucket;

    if (scope == NULL) return;
    for (child = scope->first_child; child != NULL;) {
        Scope *next_child = child->next_sibling;
        free_scope(child);
        child = next_child;
    }
    for (bucket = 0; bucket < SYM_BUCKETS; ++bucket) {
        Sym *sym = scope->bucket[bucket];
        while (sym != NULL) {
            Sym *next_sym = sym->next;
            Param *param = sym->params;
            while (param != NULL) {
                Param *next_param = param->next;
                free(param->name);
                free(param);
                param = next_param;
            }
            free(sym->name);
            free(sym);
            sym = next_sym;
        }
    }
    free(scope);
}

void symbol_reset(void) {
    free_scope(g_global);
    g_global = NULL;
}

static void define_signature(Ast *func) {
    Ast *param;
    Ast *name_node = func->left;
    Sym *sym;
    Param **tail;

    sym = scope_define(g_global, name_node ? name_node->text : "?",
                       SYM_FUNC, type_from_text(func->text),
                       name_node ? name_node->line : func->line,
                       name_node ? name_node->col : func->col);
    if (sym == NULL) return;
    tail = &sym->params;
    for (param = func->middle; param != NULL; param = param->next) {
        Param *entry = (Param *)calloc(1, sizeof(*entry));
        if (entry == NULL) break;
        entry->type = type_from_text(param->text);
        entry->name = (param->left != NULL) ? dup_name(param->left->text) : NULL;
        *tail = entry;
        tail = &entry->next;
    }
    if (name_node != NULL) name_node->sym = sym;
}

static void walk_item(Ast *item, Scope *scope);

static void walk_items(Ast *list, Scope *scope) {
    Ast *item;
    for (item = list; item != NULL; item = item->next) walk_item(item, scope);
}

static void walk_function(Ast *func) {
    char label[64];
    Scope *scope;
    Ast *param;

    snprintf(label, sizeof(label), "function %s",
             (func->left != NULL && func->left->text != NULL) ? func->left->text : "?");
    scope = scope_create(g_global, label);
    if (scope == NULL) return;
    scope->next_slot = 0; /* parameters and locals are numbered per method */
    func->scope = scope;

    for (param = func->middle; param != NULL; param = param->next) {
        Sym *sym;
        if (param->left == NULL) continue;
        sym = scope_define(scope, param->left->text, SYM_VAR, type_from_text(param->text),
                           param->left->line, param->left->col);
        if (sym == NULL) continue;
        sym->slot = scope->next_slot++;
        sym->initialized = 1;
        param->left->sym = sym;
    }
    if (func->right != NULL && func->right->kind == AST_BLOCK) {
        walk_items(func->right->left, scope);
    }
}

static void walk_item(Ast *item, Scope *scope) {
    if (item == NULL) return;

    switch (item->kind) {
    case AST_DECL: {
        Sym *sym;
        if (item->left == NULL) return;
        sym = scope_define(scope, item->left->text, SYM_VAR, type_from_text(item->text),
                           item->left->line, item->left->col);
        if (sym == NULL) return;
        sym->slot = scope->next_slot++;
        sym->initialized = item->middle != NULL;
        item->left->sym = sym;
        break;
    }
    case AST_BLOCK: {
        Scope *inner = scope_create(scope, "block");
        if (inner == NULL) return;
        item->scope = inner;
        walk_items(item->left, inner);
        if (inner->next_slot > scope->next_slot) scope->next_slot = inner->next_slot;
        break;
    }
    case AST_IF:
        walk_item(item->middle, scope);
        walk_item(item->right, scope);
        break;
    case AST_DO_WHILE:
        walk_item(item->left, scope);
        break;
    case AST_FOR: {
        Scope *inner = scope_create(scope, "for");
        if (inner == NULL) return;
        item->scope = inner;
        walk_item(item->left, inner);
        if (item->right != NULL && item->right->kind == AST_FOR_TAIL) {
            walk_item(item->right->middle, inner);
        }
        if (inner->next_slot > scope->next_slot) scope->next_slot = inner->next_slot;
        break;
    }
    default:
        break;
    }
}

void symbol_build(Ast *program) {
    Ast *item;

    symbol_reset();
    next_var_uid = 0;
    next_func_uid = 0;
    next_scope_index = 0;
    g_global = scope_create(NULL, "program");
    if (program == NULL || program->kind != AST_PROGRAM) return;

    for (item = program->left; item != NULL; item = item->next) {
        if (item->kind == AST_FUNC) define_signature(item);
    }
    for (item = program->left; item != NULL; item = item->next) {
        if (item->kind == AST_FUNC) walk_function(item);
        else walk_item(item, g_global);
    }
}

static int compare_symbols(const void *a, const void *b) {
    const Sym *left = *(const Sym *const *)a;
    const Sym *right = *(const Sym *const *)b;
    return strcmp(left->name, right->name);
}

static int compare_by_pos(const void *a, const void *b) {
    const Sym *left = *(const Sym *const *)a;
    const Sym *right = *(const Sym *const *)b;
    if (left->line != right->line) return left->line - right->line;
    return left->col - right->col;
}

static void print_indent(int depth) {
    int i;
    for (i = 0; i < depth; ++i) fputs("  ", stdout);
}

void symbol_print(const Scope *scope, int depth) {
    const Scope *child;
    Sym **list = NULL;
    size_t count = 0;
    size_t capacity = 0;
    size_t index;
    int bucket;

    if (scope == NULL) return;

    print_indent(depth);
    printf("scope %s (depth %d)\n", scope->label, scope->depth);

    for (bucket = 0; bucket < SYM_BUCKETS; ++bucket) {
        Sym *sym;
        for (sym = scope->bucket[bucket]; sym != NULL; sym = sym->next) {
            if (count == capacity) {
                size_t grown = capacity ? capacity * 2 : 16;
                Sym **resized = (Sym **)realloc(list, grown * sizeof(*resized));
                if (resized == NULL) {
                    free(list);
                    return;
                }
                list = resized;
                capacity = grown;
            }
            list[count++] = sym;
        }
    }
    if (count > 1) qsort(list, count, sizeof(*list), compare_symbols);

    for (index = 0; index < count; ++index) {
        const Sym *sym = list[index];
        print_indent(depth + 1);
        if (sym->kind == SYM_FUNC) {
            const Param *param;
            printf("func %s : %s(", sym->name, type_name(sym->type));
            for (param = sym->params; param != NULL; param = param->next) {
                if (param != sym->params) fputs(", ", stdout);
                fputs(type_name(param->type), stdout);
                if (param->name != NULL) printf(" %s", param->name);
            }
            printf(") [%d:%d]\n", sym->line, sym->col);
        } else {
            printf("var %s : %s slot %d [%d:%d]\n",
                   sym->name, type_name(sym->type), sym->slot, sym->line, sym->col);
        }
    }
    free(list);

    for (child = scope->first_child; child != NULL; child = child->next_sibling) {
        symbol_print(child, depth + 1);
    }
}

void symbol_check_unused(const Scope *scope) {
    const Scope *child;
    Sym **list = NULL;
    size_t count = 0;
    size_t capacity = 0;
    size_t index;
    int bucket;

    if (scope == NULL) return;

    for (bucket = 0; bucket < SYM_BUCKETS; ++bucket) {
        Sym *sym;
        for (sym = scope->bucket[bucket]; sym != NULL; sym = sym->next) {
            if (sym->kind != SYM_VAR || sym->used) continue;
            if (count == capacity) {
                size_t grown = capacity ? capacity * 2 : 16;
                Sym **resized = (Sym **)realloc(list, grown * sizeof(*resized));
                if (resized == NULL) {
                    free(list);
                    return;
                }
                list = resized;
                capacity = grown;
            }
            list[count++] = sym;
        }
    }
    if (count > 1) qsort(list, count, sizeof(*list), compare_by_pos);

    for (index = 0; index < count; ++index) {
        const Sym *sym = list[index];
        diag_warning(sym->line, sym->col, "W02", "unused variable '%s'", sym->name);
    }
    free(list);

    for (child = scope->first_child; child != NULL; child = child->next_sibling) {
        symbol_check_unused(child);
    }
}