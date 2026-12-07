#ifndef UPL_DIAG_H
#define UPL_DIAG_H

typedef enum {
    DIAG_LEXICAL,
    DIAG_SYNTAX,
    DIAG_SEMANTIC,
    DIAG_WARNING,
    DIAG_KIND_COUNT
} DiagKind;

/* Every error is also handed to this sink, in the order it is reported, so a
   compilation log can record the same messages the terminal shows. Warnings
   and notes are not forwarded. */
typedef void (*DiagSink)(DiagKind kind, const char *code, int line, const char *message);
void diag_set_sink(DiagSink sink);

/* Remember the source file so diagnostics can quote the offending line. */
void diag_set_file(const char *path);
void diag_reset(void);

/* Report a diagnostic. `code` is a stable identifier such as "L02" or "S01". */
void diag_error(DiagKind kind, int line, int col, const char *code, const char *fmt, ...);
void diag_warning(int line, int col, const char *code, const char *fmt, ...);
void diag_note(int line, int col, const char *fmt, ...);

int diag_count(DiagKind kind);
int diag_has_errors(void);

/* Print the closing summary line; returns 1 when there were errors. */
int diag_summary(void);

#endif
