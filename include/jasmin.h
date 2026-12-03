#ifndef UPL_JASMIN_H
#define UPL_JASMIN_H

#include <stddef.h>
#include <stdio.h>

#include "tac.h"

/* Write Jasmin assembly for `p` to `out` as `class_name`. Returns 0 on success
   and 1 on failure, after printing `upl: internal error [J..]` to stderr. */
int jasmin_emit(const TacProgram *p, const char *class_name, FILE *out);

/* Run `java -jar <jar_path> -d <out_dir> <j_path>`. Returns 0 on success and 1
   when the command fails or cannot be started. */
int jasmin_assemble(const char *j_path, const char *out_dir, const char *jar_path);

/* Class name derived from a source path; the rule is documented above the
   definition in src/jasmin.c. */
void jasmin_class_name(const char *source_path, char *buffer, size_t size);

#endif
