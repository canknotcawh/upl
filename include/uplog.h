#ifndef UPL_UPLOG_H
#define UPL_UPLOG_H

#include "symbol.h"
#include "tac.h"

/* The compilation log, written as UTF-8 JSON even though its name ends in
   `.log`. It has five fields:

     source   input file name
     status   "success" or "failed"
     errors   [{"code": LEX|SYN|AST|SEM|TAC|JVM|OPT|OTH, "line": n|null,
                "message": "..."}]
     symbols  [{"id": "v1", "name": "x", "type": "int", "scope": "S0",
                "line": 2}] or null when no table was built
     tac      [[op, arg1, arg2, result], ...] or null when it was not generated

   Lexical, syntax and semantic diagnostics reported through diag/ are captured
   here in report order, and map to LEX, SYN and SEM. Later phases add their own
   errors with uplog_add_error()/uplog_add_errorf(). */

/* Start a new log. */
void uplog_reset(void);

/* Remember the source file; the log records its base name. */
void uplog_set_source(const char *path);

/* Record one error. A line of 0 or less is written as null. */
void uplog_add_error(const char *code, int line, const char *message);
void uplog_add_errorf(const char *code, int line, const char *format, ...);

/* Forward diagnostics from diag/ into this log. */
void uplog_capture_diagnostics(void);

/* Point the log at an already built symbol table and TAC module; both are
   borrowed and must outlive uplog_write(). NULL means "not generated". */
void uplog_set_symbols(const Scope *global);
void uplog_set_tac(const TacModule *module);

int uplog_error_count(void);

/* Write the log to `path`. `success` selects the status, and a failed run
   writes `tac` as null. Returns 1 on success, 0 when the file cannot be
   written. */
int uplog_write(const char *path, int success);

#endif
