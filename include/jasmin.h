#ifndef UPL_JASMIN_H
#define UPL_JASMIN_H

#include <stddef.h>
#include <stdio.h>

#include "stackir.h"

/* Write Jasmin assembly for a validated Stack IR module to `out`. Methods are
   written in module order, with the `.limit stack` and `.limit locals` the
   stack analysis and the slot allocator computed. Returns 0 on success and 1 on
   failure, after printing `upl: internal error [J..]` to stderr. */
int jasmin_emit_module(const StackModule *code, const char *class_name, FILE *out);

/* Run `java -jar <jar_path> -d <out_dir> <j_path>`. Returns 0 on success and 1
   when the command fails or cannot be started. */
int jasmin_assemble(const char *j_path, const char *out_dir, const char *jar_path);
int jasmin_default_jar_path(const char *argv0, char *buffer, size_t size);

/* Class name derived from a source path; the rule is documented above the
   definition in src/jasmin.c. */
void jasmin_class_name(const char *source_path, char *buffer, size_t size);

/* Like `jasmin_class_name`, but the name keeps the case of the file name, so
   `test01.upl` yields `test01`. The default command-line mode uses this so the
   generated class can be run with `java -cp . test01`. */
void jasmin_program_class_name(const char *source_path, char *buffer, size_t size);

#endif
