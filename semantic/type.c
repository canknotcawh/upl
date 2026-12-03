#include "type.h"

#include <string.h>

const char *type_name(Type type) {
    switch (type) {
    case TY_INT: return "int";
    case TY_BOOL: return "bool";
    default: return "<error>";
    }
}

Type type_from_text(const char *text) {
    if (text == NULL) return TY_ERROR;
    if (strcmp(text, "int") == 0) return TY_INT;
    if (strcmp(text, "bool") == 0) return TY_BOOL;
    return TY_ERROR;
}

int type_is_error(Type type) {
    return type == TY_ERROR;
}

int type_equal(Type left, Type right) {
    return left == right && left != TY_ERROR;
}

Type type_of_binary(const char *op, Type left, Type right) {
    if (op == NULL) return TY_ERROR;

    if (strcmp(op, "+") == 0 || strcmp(op, "-") == 0 || strcmp(op, "*") == 0 ||
        strcmp(op, "/") == 0 || strcmp(op, "%") == 0) {
        return (left == TY_INT && right == TY_INT) ? TY_INT : TY_ERROR;
    }
    if (strcmp(op, "<") == 0 || strcmp(op, "<=") == 0 ||
        strcmp(op, ">") == 0 || strcmp(op, ">=") == 0) {
        return (left == TY_INT && right == TY_INT) ? TY_BOOL : TY_ERROR;
    }
    if (strcmp(op, "==") == 0 || strcmp(op, "!=") == 0) {
        return type_equal(left, right) ? TY_BOOL : TY_ERROR;
    }
    if (strcmp(op, "&&") == 0 || strcmp(op, "||") == 0) {
        return (left == TY_BOOL && right == TY_BOOL) ? TY_BOOL : TY_ERROR;
    }
    return TY_ERROR;
}

Type type_of_unary(const char *op, Type operand) {
    if (op == NULL) return TY_ERROR;
    if (strcmp(op, "-") == 0) return operand == TY_INT ? TY_INT : TY_ERROR;
    if (strcmp(op, "!") == 0) return operand == TY_BOOL ? TY_BOOL : TY_ERROR;
    return TY_ERROR;
}
