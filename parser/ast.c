#include "ast.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char *ast_strdup(const char *s) {
    size_t n;
    char *copy;
    if (s == NULL) return NULL;
    n = strlen(s) + 1;
    copy = (char *)malloc(n);
    if (copy != NULL) memcpy(copy, s, n);
    return copy;
}

Ast *ast_make(AstKind kind, const char *text, int line, int col,
              Ast *left, Ast *middle, Ast *right) {
    Ast *node = (Ast *)calloc(1, sizeof(*node));
    if (node == NULL) return NULL;
    node->kind = kind;
    node->text = ast_strdup(text);
    node->line = line;
    node->col = col;
    node->left = left;
    node->middle = middle;
    node->right = right;
    return node;
}

Ast *ast_integer(long value, int line, int col) {
    Ast *node = ast_make(AST_INTEGER, NULL, line, col, NULL, NULL, NULL);
    if (node != NULL) node->integer = value;
    return node;
}

Ast *ast_bool(int value, int line, int col) {
    Ast *node = ast_make(AST_BOOL_LITERAL, value ? "true" : "false", line, col, NULL, NULL, NULL);
    if (node != NULL) node->integer = value ? 1 : 0;
    return node;
}

Ast *ast_append(Ast *list, Ast *item) {
    Ast *tail;
    if (item == NULL) return list;
    if (list == NULL) return item;
    tail = list;
    while (tail->next != NULL) tail = tail->next;
    tail->next = item;
    return list;
}

const char *ast_kind_name(AstKind kind) {
    static const char *names[] = {
        "Program", "Block", "Declaration", "Assignment", "If", "DoWhile",
        "For", "ForTail", "Print", "Binary", "Identifier", "Integer",
        "Unary", "BoolLiteral", "Function", "Param", "Call", "Return"
    };
    if ((unsigned)kind >= sizeof(names) / sizeof(names[0])) return "Unknown";
    return names[kind];
}

static void print_indent(FILE *out, int depth) {
    int i;
    for (i = 0; i < depth; ++i) fputs("  ", out);
}

void ast_fprint(FILE *out, const Ast *node, int depth) {
    while (node != NULL) {
        print_indent(out, depth);
        fprintf(out, "%s", ast_kind_name(node->kind));
        if (node->text != NULL) fprintf(out, " (%s)", node->text);
        if (node->kind == AST_INTEGER) fprintf(out, " (%ld)", node->integer);
        if (node->line > 0) fprintf(out, " [%d:%d]", node->line, node->col);
        fputc('\n', out);
        if (node->left != NULL) {
            print_indent(out, depth + 1); fputs("left:\n", out);
            ast_fprint(out, node->left, depth + 2);
        }
        if (node->middle != NULL) {
            print_indent(out, depth + 1); fputs("middle:\n", out);
            ast_fprint(out, node->middle, depth + 2);
        }
        if (node->right != NULL) {
            print_indent(out, depth + 1); fputs("right:\n", out);
            ast_fprint(out, node->right, depth + 2);
        }
        node = node->next;
    }
}

void ast_print(const Ast *node, int depth) { ast_fprint(stdout, node, depth); }

void ast_free(Ast *node) {
    while (node != NULL) {
        Ast *next = node->next;
        ast_free(node->left);
        ast_free(node->middle);
        ast_free(node->right);
        free(node->text);
        free(node);
        node = next;
    }
}
