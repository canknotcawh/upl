#include "uplog.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "diag.h"
#include "symbol.h"
#include "tac.h"
#include "type.h"

typedef struct {
    char *code;
    int has_line;
    int line;
    char *message;
} LogError;

/* One row of the log's symbol list: a symbol and the scope that holds it. */
typedef struct {
    const Sym *sym;
    int scope_index;
} SymbolRow;

static LogError *errors = NULL;
static int error_count = 0;
static int error_capacity = 0;
static char *source_name = NULL;
static const Scope *symbol_scope = NULL;
static const TacModule *tac_module = NULL;

static char *duplicate(const char *text) {
    size_t length;
    char *copy;

    if (text == NULL) return NULL;
    length = strlen(text) + 1;
    copy = (char *)malloc(length);
    if (copy != NULL) memcpy(copy, text, length);
    return copy;
}

void uplog_reset(void) {
    int index;

    for (index = 0; index < error_count; ++index) {
        free(errors[index].code);
        free(errors[index].message);
    }
    free(errors);
    errors = NULL;
    error_count = 0;
    error_capacity = 0;
    free(source_name);
    source_name = NULL;
    symbol_scope = NULL;
    tac_module = NULL;
}

void uplog_set_source(const char *path) {
    const char *base = path;
    const char *cursor;

    free(source_name);
    source_name = NULL;
    if (path == NULL) return;
    for (cursor = path; *cursor != '\0'; ++cursor) {
        if (*cursor == '/' || *cursor == '\\') base = cursor + 1;
    }
    source_name = duplicate(base);
}

void uplog_add_error(const char *code, int line, const char *message) {
    LogError *grown;

    if (error_count == error_capacity) {
        int capacity = error_capacity ? error_capacity * 2 : 8;

        grown = (LogError *)realloc(errors, (size_t)capacity * sizeof(*grown));
        if (grown == NULL) return;
        errors = grown;
        error_capacity = capacity;
    }
    errors[error_count].code = duplicate(code != NULL ? code : "OTH");
    errors[error_count].message = duplicate(message != NULL ? message : "");
    errors[error_count].has_line = line > 0;
    errors[error_count].line = line;
    ++error_count;
}

void uplog_add_errorf(const char *code, int line, const char *format, ...) {
    va_list args;
    va_list copy;
    char *buffer = NULL;
    int needed;

    va_start(args, format);
    va_copy(copy, args);
    needed = vsnprintf(NULL, 0, format, copy);
    va_end(copy);
    if (needed >= 0) {
        buffer = (char *)malloc((size_t)needed + 1);
        if (buffer != NULL) vsnprintf(buffer, (size_t)needed + 1, format, args);
    }
    va_end(args);
    uplog_add_error(code, line, buffer != NULL ? buffer : "");
    free(buffer);
}

static const char *category(DiagKind kind) {
    switch (kind) {
    case DIAG_LEXICAL:
        return "LEX";
    case DIAG_SYNTAX:
        return "SYN";
    case DIAG_SEMANTIC:
        return "SEM";
    default:
        return "OTH";
    }
}

static void capture(DiagKind kind, const char *code, int line, const char *message) {
    (void)code;
    uplog_add_error(category(kind), line, message);
}

void uplog_capture_diagnostics(void) {
    diag_set_sink(capture);
}

void uplog_set_symbols(const Scope *global) {
    symbol_scope = global;
}

void uplog_set_tac(const TacModule *module) {
    tac_module = module;
}

int uplog_error_count(void) {
    return error_count;
}

static void write_string(FILE *out, const char *text) {
    const unsigned char *cursor = (const unsigned char *)(text != NULL ? text : "");

    fputc('"', out);
    for (; *cursor != '\0'; ++cursor) {
        unsigned char ch = *cursor;

        switch (ch) {
        case '"':
            fputs("\\\"", out);
            break;
        case '\\':
            fputs("\\\\", out);
            break;
        case '\b':
            fputs("\\b", out);
            break;
        case '\f':
            fputs("\\f", out);
            break;
        case '\n':
            fputs("\\n", out);
            break;
        case '\r':
            fputs("\\r", out);
            break;
        case '\t':
            fputs("\\t", out);
            break;
        default:
            if (ch < 0x20) {
                fprintf(out, "\\u%04x", (unsigned)ch);
            } else {
                fputc((int)ch, out);
            }
            break;
        }
    }
    fputc('"', out);
}

static const char *op_name(TacOp op) {
    switch (op) {
    case ASSIGN:
        return "ASSIGN";
    case ADD:
        return "ADD";
    case SUB:
        return "SUB";
    case MUL:
        return "MUL";
    case DIV:
        return "DIV";
    case MOD:
        return "MOD";
    case GT:
        return "GT";
    case GE:
        return "GE";
    case LT:
        return "LT";
    case LE:
        return "LE";
    case EQ:
        return "EQ";
    case NE:
        return "NE";
    case LABEL:
        return "LABEL";
    case GOTO:
        return "GOTO";
    case IF_TRUE:
        return "IF_TRUE";
    case IF_FALSE:
        return "IF_FALSE";
    case PRINT:
        return "PRINT";
    case PARAM:
        return "PARAM";
    case CALL:
        return "CALL";
    case RETURN:
        return "RETURN";
    }
    return "OTH";
}

/* Variables are written as the id the symbol table gives them (`v1`), so the
   TAC and the symbol list refer to the same names. A callee keeps its name. */
static void write_operand(FILE *out, Operand operand) {
    switch (operand.kind) {
    case OP_VAR:
        if (operand.uid > 0) {
            fprintf(out, "\"v%d\"", operand.uid);
        } else if (operand.name != NULL) {
            write_string(out, operand.name);
        } else {
            fputs("null", out);
        }
        break;
    case OP_TEMP:
        fprintf(out, "\"t%d\"", operand.id);
        break;
    case OP_CONST:
        fprintf(out, "%ld", operand.value);
        break;
    case OP_LABEL:
        fprintf(out, "\"L%d\"", operand.id);
        break;
    default:
        fputs("null", out);
        break;
    }
}

static void gather(const Scope *scope, SymbolRow **rows, int *count, int *capacity) {
    const Scope *child;
    int bucket;

    if (scope == NULL) return;
    for (bucket = 0; bucket < SYM_BUCKETS; ++bucket) {
        const Sym *sym;

        for (sym = scope->bucket[bucket]; sym != NULL; sym = sym->next) {
            if (*count == *capacity) {
                int grown = *capacity ? *capacity * 2 : 16;
                SymbolRow *resized =
                    (SymbolRow *)realloc(*rows, (size_t)grown * sizeof(*resized));

                if (resized == NULL) return;
                *rows = resized;
                *capacity = grown;
            }
            (*rows)[*count].sym = sym;
            (*rows)[*count].scope_index = scope->index;
            ++*count;
        }
    }
    for (child = scope->first_child; child != NULL; child = child->next_sibling) {
        gather(child, rows, count, capacity);
    }
}

/* Declaration order, so the log is stable between runs. */
static int compare_rows(const void *a, const void *b) {
    const SymbolRow *left = (const SymbolRow *)a;
    const SymbolRow *right = (const SymbolRow *)b;

    if (left->sym->line != right->sym->line) return left->sym->line - right->sym->line;
    if (left->sym->col != right->sym->col) return left->sym->col - right->sym->col;
    if (left->sym->kind != right->sym->kind) return (int)left->sym->kind - (int)right->sym->kind;
    return left->sym->uid - right->sym->uid;
}

static void write_symbols(FILE *out) {
    SymbolRow *rows = NULL;
    int count = 0;
    int capacity = 0;
    int index;

    if (symbol_scope == NULL) {
        fputs("null", out);
        return;
    }
    gather(symbol_scope, &rows, &count, &capacity);
    if (count > 1) qsort(rows, count, sizeof(*rows), compare_rows);

    fputc('[', out);
    if (count > 0) {
        fputc('\n', out);
        for (index = 0; index < count; ++index) {
            const Sym *sym = rows[index].sym;

            fputs("    {\"id\": \"", out);
            fputc(sym->kind == SYM_FUNC ? 'f' : 'v', out);
            fprintf(out, "%d\", \"name\": ", sym->uid);
            write_string(out, sym->name);
            fputs(", \"type\": ", out);
            write_string(out, type_name(sym->type));
            fprintf(out, ", \"scope\": \"S%d\", \"line\": ", rows[index].scope_index);
            if (sym->line > 0) {
                fprintf(out, "%d", sym->line);
            } else {
                fputs("null", out);
            }
            fputs(index + 1 < count ? "},\n" : "}\n", out);
        }
        fputs("  ", out);
    }
    fputc(']', out);
    free(rows);
}

static void write_tac(FILE *out, const TacModule *module) {
    int function;
    int first = 1;

    if (module == NULL) {
        fputs("null", out);
        return;
    }
    fputc('[', out);
    for (function = 0; function < module->count; ++function) {
        const TacProgram *program = module->functions[function];
        int index;

        if (program == NULL) continue;
        for (index = 0; index < program->count; ++index) {
            const Quad *quad = &program->quads[index];

            fputs(first ? "\n    [" : ",\n    [", out);
            first = 0;
            write_string(out, op_name(quad->op));
            fputs(", ", out);
            write_operand(out, quad->arg1);
            fputs(", ", out);
            write_operand(out, quad->arg2);
            fputs(", ", out);
            write_operand(out, quad->result);
            fputc(']', out);
        }
    }
    if (!first) fputs("\n  ", out);
    fputc(']', out);
}

static void write_errors(FILE *out) {
    int index;

    fputc('[', out);
    if (error_count > 0) {
        fputc('\n', out);
        for (index = 0; index < error_count; ++index) {
            fputs("    {\"code\": ", out);
            write_string(out, errors[index].code);
            fputs(", \"line\": ", out);
            if (errors[index].has_line) {
                fprintf(out, "%d", errors[index].line);
            } else {
                fputs("null", out);
            }
            fputs(", \"message\": ", out);
            write_string(out, errors[index].message);
            fputs(index + 1 < error_count ? "},\n" : "}\n", out);
        }
        fputs("  ", out);
    }
    fputc(']', out);
}

int uplog_write(const char *path, int success) {
    FILE *out;
    int failed;

    if (path == NULL) return 0;
    out = fopen(path, "w");
    if (out == NULL) return 0;

    fputs("{\n  \"source\": ", out);
    write_string(out, source_name);
    fputs(",\n  \"status\": ", out);
    write_string(out, success ? "success" : "failed");
    fputs(",\n  \"errors\": ", out);
    write_errors(out);
    fputs(",\n  \"symbols\": ", out);
    write_symbols(out);
    fputs(",\n  \"tac\": ", out);
    write_tac(out, success ? tac_module : NULL);
    fputs("\n}\n", out);

    failed = ferror(out);
    if (fclose(out) != 0) failed = 1;
    return failed ? 0 : 1;
}
