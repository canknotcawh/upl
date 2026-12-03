#ifndef UPL_TYPE_H
#define UPL_TYPE_H

/* TY_ERROR is the poison value: it stops cascading diagnostics. */
typedef enum { TY_INT, TY_BOOL, TY_ERROR } Type;

const char *type_name(Type type);
Type type_from_text(const char *text);
int type_is_error(Type type);
int type_equal(Type left, Type right);

/* Result type of a binary/unary operator, or TY_ERROR when the operands are
   not allowed for that operator. */
Type type_of_binary(const char *op, Type left, Type right);
Type type_of_unary(const char *op, Type operand);

#endif
