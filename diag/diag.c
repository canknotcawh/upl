#include "diag.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

static int counts[DIAG_KIND_COUNT];
static DiagSink sink = NULL;
static const char *source_path = NULL;
static char **source_lines = NULL;
static int source_line_count = 0;

static const char *kind_label(DiagKind kind) {
    return kind == DIAG_WARNING ? "warning" : "error";
}

static void free_source(void) {
    int i;
    for (i = 0; i < source_line_count; ++i) free(source_lines[i]);
    free(source_lines);
    source_lines = NULL;
    source_line_count = 0;
}

void diag_reset(void) {
    int i;
    for (i = 0; i < DIAG_KIND_COUNT; ++i) counts[i] = 0;
    free_source();
    source_path = NULL;
}

static void load_source(const char *path) {
    FILE *file = fopen(path, "r");
    char *line = NULL;
    size_t capacity = 0;
    ssize_t length;

    if (file == NULL) return;
    while ((length = getline(&line, &capacity, file)) != -1) {
        char **grown = (char **)realloc(source_lines, (size_t)(source_line_count + 1) * sizeof(*grown));
        char *copy;
        if (grown == NULL) break;
        source_lines = grown;
        copy = (char *)malloc((size_t)length + 1);
        if (copy == NULL) break;
        memcpy(copy, line, (size_t)length + 1);
        source_lines[source_line_count++] = copy;
    }
    free(line);
    fclose(file);
}

void diag_set_file(const char *path) {
    diag_reset();
    source_path = path;
    load_source(path);
}

static void echo_source_line(int line, int col) {
    const char *text;
    int i;

    if (line < 1 || line > source_line_count) return;
    text = source_lines[line - 1];

    fprintf(stderr, "%5d | ", line);
    for (i = 0; text[i] != '\0'; ++i) {
        int ch = text[i];
        if (ch == '\n') break;
        fputc(ch == '\t' ? ' ' : ch, stderr);
    }
    fputc('\n', stderr);

    fprintf(stderr, "      | ");
    for (i = 1; i < col; ++i) fputc(' ', stderr);
    fputs("^\n", stderr);
}

void diag_set_sink(DiagSink function) {
    sink = function;
}

/* Forward the message to the sink, salvaging none of the caller's va_list so
   the terminal copy below still works. */
static void forward(DiagKind kind, int line, const char *code, const char *fmt, va_list args) {
    va_list copy;
    char *buffer;
    int needed;

    if (sink == NULL || code == NULL || kind == DIAG_WARNING) return;
    va_copy(copy, args);
    needed = vsnprintf(NULL, 0, fmt, copy);
    va_end(copy);
    if (needed < 0) return;
    buffer = (char *)malloc((size_t)needed + 1);
    if (buffer == NULL) return;
    va_copy(copy, args);
    vsnprintf(buffer, (size_t)needed + 1, fmt, copy);
    va_end(copy);
    sink(kind, code, line, buffer);
    free(buffer);
}

static void report(DiagKind kind, int line, int col, const char *code, const char *fmt, va_list args) {
    if (kind != DIAG_WARNING && kind < DIAG_KIND_COUNT) ++counts[kind];
    forward(kind, line, code, fmt, args);

    if (line > 0) {
        fprintf(stderr, "%s:%d:%d: ", source_path ? source_path : "<input>", line, col);
    } else {
        fprintf(stderr, "%s: ", source_path ? source_path : "<input>");
    }
    if (code != NULL) {
        fprintf(stderr, "%s [%s]: ", kind_label(kind), code);
    } else {
        fprintf(stderr, "note: ");
    }
    vfprintf(stderr, fmt, args);
    fputc('\n', stderr);
    echo_source_line(line, col);
}

void diag_error(DiagKind kind, int line, int col, const char *code, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    report(kind, line, col, code, fmt, args);
    va_end(args);
}

void diag_warning(int line, int col, const char *code, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    report(DIAG_WARNING, line, col, code, fmt, args);
    va_end(args);
}

void diag_note(int line, int col, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    report(DIAG_WARNING, line, col, NULL, fmt, args);
    va_end(args);
}

int diag_count(DiagKind kind) {
    if (kind < 0 || kind >= DIAG_KIND_COUNT) return 0;
    return counts[kind];
}

int diag_has_errors(void) {
    return counts[DIAG_LEXICAL] + counts[DIAG_SYNTAX] + counts[DIAG_SEMANTIC] > 0;
}

int diag_summary(void) {
    int errors = counts[DIAG_LEXICAL] + counts[DIAG_SYNTAX] + counts[DIAG_SEMANTIC];

    if (errors == 0 && counts[DIAG_WARNING] == 0) return 0;
    if (errors > 0) {
        fprintf(stderr, "Parse failed: %d lexical error(s), %d syntax error(s), %d semantic error(s).\n",
                counts[DIAG_LEXICAL], counts[DIAG_SYNTAX], counts[DIAG_SEMANTIC]);
        return 1;
    }
    fprintf(stderr, "Compiled with %d warning(s).\n", counts[DIAG_WARNING]);
    return 0;
}
