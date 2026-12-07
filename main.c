#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif

#include "ast.h"
#include "cfg.h"
#include "diag.h"
#include "ir.h"
#include "jasmin.h"
#include "opt.h"
#include "pass.h"
#include "sema.h"
#include "stackir.h"
#include "symbol.h"
#include "tac.h"
#include "uplog.h"

int yyparse(void);
extern FILE *yyin;
extern int yylineno;
extern Ast *ast_root;

static void usage(const char *program) {
    fprintf(stderr,
            "Usage: %s <input.upl>\n"
            "       writes <input>.tac, <input>.j, <input>.log and <input>.class\n"
            "       beside the source file, then exits\n"
            "       %s [--dump-sym] [--tac] [--dump-cfg] [--dump-ir KIND] [--pass-stats]\n"
            "          [--pass=NAME] [-O|-O0|-O1|-O2] [-o DIR] [--emit-j] [--no-output]\n"
            "          [--help] [input.upl]\n",
            program, program);
}

static void make_output_dir(const char *path) {
#ifdef _WIN32
    _mkdir(path);
#else
    mkdir(path, 0777);
#endif
}

static int write_ast_dump(const Ast *root, const char *path) {
    FILE *out = fopen(path, "w");
    if (out == NULL) return 0;
    ast_fprint(out, root, 0);
    return fclose(out) == 0;
}

static int write_tac_dump(const TacModule *module, const char *path) {
    FILE *out = fopen(path, "w");
    if (out == NULL) return 0;
    tac_print_module(module, out);
    return fclose(out) == 0;
}

/* Last path component of `path`, without a directory. */
static const char *path_base(const char *path) {
    const char *base = path;
    const char *cursor;

    for (cursor = path; *cursor != '\0'; ++cursor) {
        if (*cursor == '/' || *cursor == '\\') base = cursor + 1;
    }
    return base;
}

/* Base name without its last extension, e.g. "dir/test01.upl" -> "test01". */
static void path_stem(const char *path, char *buffer, size_t size) {
    const char *base = path_base(path);
    const char *dot = strrchr(base, '.');
    size_t length = (dot != NULL && dot != base) ? (size_t)(dot - base) : strlen(base);

    if (length >= size) length = size - 1;
    memcpy(buffer, base, length);
    buffer[length] = '\0';
}

/* Directory part of `path` including the trailing separator; empty when the
   path has no directory. */
static void path_directory(const char *path, char *buffer, size_t size) {
    const char *base = path_base(path);
    size_t length;

    buffer[0] = '\0';
    if (base == path) return;
    length = (size_t)(base - path);
    if (length >= size) length = size - 1;
    memcpy(buffer, path, length);
    buffer[length] = '\0';
}

/* `<directory>/<stem><extension>`: the default output name for `path`. */
static void path_sibling(const char *path, const char *extension, char *buffer, size_t size) {
    char directory[1024];
    char stem[512];

    path_directory(path, directory, sizeof(directory));
    path_stem(path, stem, sizeof(stem));
    snprintf(buffer, size, "%s%s%s", directory, stem, extension);
}

/* The Jasmin jar: UPL_JASMIN_JAR when set, else tools/jasmin.jar beside the
   executable. Returns NULL when that path cannot be determined. */
static const char *resolve_jar(const char *argv0, char *buffer, size_t size) {
    const char *jar = getenv("UPL_JASMIN_JAR");

    if (jar != NULL && jar[0] != '\0') return jar;
    if (!jasmin_default_jar_path(argv0, buffer, size)) return NULL;
    return buffer;
}

typedef enum { EMIT_OK, EMIT_WRITE, EMIT_EMIT, EMIT_ASSEMBLE } EmitStatus;

/* Write the Jasmin text to `j_path` and assemble it into `class_dir`, where the
   class file takes the name of the class. */
static EmitStatus emit_flat_program(const StackModule *code, const char *class_name,
                                    const char *j_path, const char *class_dir,
                                    const char *jar_path) {
    FILE *out = fopen(j_path, "w");
    int status;

    if (out == NULL) return EMIT_WRITE;
    status = jasmin_emit_module(code, class_name, out);
    if (fclose(out) != 0) return EMIT_WRITE;
    if (status != 0) return EMIT_EMIT;
    if (jasmin_assemble(j_path, class_dir, jar_path) != 0) return EMIT_ASSEMBLE;
    return EMIT_OK;
}

/* Emit Jasmin and class files into the jasmin output directory. */
static int emit_program(const StackModule *code, const char *source, const char *out_dir,
                        int only_j, const char *jar_path) {
    char class_name[128];
    char j_path[1024];
    FILE *out;
    int status;

    make_output_dir(out_dir);
    jasmin_class_name(source, class_name, sizeof(class_name));
    snprintf(j_path, sizeof(j_path), "%s/%s.j", out_dir, class_name);
    out = fopen(j_path, "w");
    if (out == NULL) {
        perror(j_path);
        return 2;
    }
    status = jasmin_emit_module(code, class_name, out);
    if (fclose(out) != 0 && status == 0) status = 2;
    if (status != 0) return 2;
    if (only_j) return 0;
    if (jasmin_assemble(j_path, out_dir, jar_path) != 0) return 2;
    return 0;
}

int main(int argc, char **argv) {
    const char *path = NULL;
    const char *out_dir = NULL;
    const char *output_root = "out";
    int dump_sym = 0;
    int dump_kind = -1;
    int pass_stats = 0;
    int level = -1;
    int only_j = 0;
    int no_output = 0;
    int default_mode = 0;
    int want_log = 0;
    char log_path[1200];
    const char *pass_names[8];
    int pass_name_count = 0;
    TacModule *tac = NULL;
    StackModule code;
    int code_ready = 0;
    int result;
    int i;
    char default_jar[1024];

    memset(&code, 0, sizeof(code));
    log_path[0] = '\0';

    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--dump-sym") == 0) {
            dump_sym = 1;
        } else if (strcmp(argv[i], "--tac") == 0) {
            dump_kind = IR_TEXT_TAC;
        } else if (strcmp(argv[i], "--dump-cfg") == 0) {
            dump_kind = IR_TEXT_CFG;
        } else if (strcmp(argv[i], "--dump-ir") == 0) {
            if (i + 1 >= argc) {
                usage(argv[0]);
                return 2;
            }
            ++i;
            if (strcmp(argv[i], "tac") == 0) {
                dump_kind = IR_TEXT_TAC;
            } else if (strcmp(argv[i], "cfg") == 0) {
                dump_kind = IR_TEXT_CFG;
            } else if (strcmp(argv[i], "stack") == 0) {
                dump_kind = IR_TEXT_STACK;
            } else {
                usage(argv[0]);
                return 2;
            }
        } else if (strcmp(argv[i], "--pass-stats") == 0) {
            pass_stats = 1;
        } else if (strncmp(argv[i], "--pass=", 7) == 0) {
            if (pass_name_count == (int)(sizeof(pass_names) / sizeof(pass_names[0]))) {
                usage(argv[0]);
                return 2;
            }
            pass_names[pass_name_count++] = argv[i] + 7;
        } else if (strcmp(argv[i], "-O") == 0) {
            level = 1;
        } else if (strcmp(argv[i], "-O0") == 0) {
            level = 0;
        } else if (strcmp(argv[i], "-O1") == 0) {
            level = 1;
        } else if (strcmp(argv[i], "-O2") == 0) {
            level = 2;
        } else if (strcmp(argv[i], "-o") == 0) {
            if (i + 1 >= argc) {
                usage(argv[0]);
                return 2;
            }
            output_root = argv[++i];
            out_dir = output_root;
        } else if (strcmp(argv[i], "--emit-j") == 0) {
            only_j = 1;
        } else if (strcmp(argv[i], "--no-output") == 0) {
            no_output = 1;
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            usage(argv[0]);
            return 0;
        } else if (argv[i][0] == '-') {
            usage(argv[0]);
            return 2;
        } else if (path == NULL) {
            path = argv[i];
        } else {
            usage(argv[0]);
            return 2;
        }
    }

    if ((out_dir != NULL && path == NULL) || (only_j && out_dir == NULL)) {
        usage(argv[0]);
        return 2;
    }

    /* `<compiler> <input.upl>` alone is the assignment-02 batch mode: the four
       output files are written beside the source. Any option that selects an
       output form keeps the old behaviour, and --no-output disables the files
       while still checking the program. */
    default_mode = path != NULL && out_dir == NULL && dump_kind < 0 && !only_j && !pass_stats &&
                   !no_output;
    want_log = path != NULL && (default_mode || out_dir != NULL);

    uplog_reset();
    if (path != NULL) {
        uplog_set_source(path);
        uplog_capture_diagnostics();
        if (default_mode) {
            path_sibling(path, ".log", log_path, sizeof(log_path));
        } else if (out_dir != NULL) {
            char class_name[256];

            jasmin_class_name(path, class_name, sizeof(class_name));
            snprintf(log_path, sizeof(log_path), "%s/%s.log", output_root, class_name);
        }
    }

    if (path != NULL) {
        yyin = fopen(path, "r");
        if (yyin == NULL) {
            perror(path);
            uplog_add_errorf("OTH", 0, "cannot open '%s'", path);
            if (want_log) uplog_write(log_path, 0);
            return 2;
        }
        diag_set_file(path);
    }

    yylineno = 1;
    result = yyparse();

    if (result != 0 && !diag_has_errors()) {
        diag_error(DIAG_SYNTAX, 0, 0, "S01", "parser aborted before finishing the program");
    }
    if (!diag_has_errors()) {
        sema_check(ast_root);
    }
    /* Semantic analysis is where the table is built, so it is available to the
       log even when the program is rejected there. */
    uplog_set_symbols(symbol_global());
    if (diag_has_errors()) {
        diag_summary();
        uplog_set_symbols(symbol_global());
        if (want_log) uplog_write(log_path, 0);
        ast_free(ast_root);
        symbol_reset();
        if (path != NULL) fclose(yyin);
        return 1;
    }

    tac = tac_generate_module(ast_root);

    /* Invalid IR is rejected before a pass, a dump or the backend sees it. */
    result = 0;
    if (tac == NULL) {
        if (dump_kind >= 0 || out_dir != NULL || want_log) {
            fprintf(stderr, "upl: internal error [C02]: cannot generate the TAC\n");
            uplog_add_error("TAC", 0, "cannot generate the three-address code");
            result = 2;
        }
    } else {
        char message[256];
        int index;

        for (index = 0; index < tac->count && result == 0; ++index) {
            if (!ir_validate(tac->functions[index], message, sizeof(message))) {
                fprintf(stderr, "upl: internal error [C02]: %s\n", message);
                uplog_add_error("TAC", 0, message);
                result = 2;
            }
        }
    }

    if (result == 0 && tac != NULL && (level > 0 || pass_name_count > 0)) {
        const IrPass *chosen[8];
        const IrPass *const *pipeline;
        char message[256];
        int count = 0;
        int index;

        if (pass_name_count > 0) {
            /* `--pass` selects exactly the passes it names, in that order. */
            for (index = 0; index < pass_name_count; ++index) {
                const IrPass *pass = ir_pass_find(pass_names[index]);

                if (pass == NULL) {
                    fprintf(stderr, "upl: error: no pass named '%s'\n", pass_names[index]);
                    uplog_add_errorf("OTH", 0, "no optimization pass named '%s'",
                                     pass_names[index]);
                    result = 2;
                    break;
                }
                chosen[count++] = pass;
            }
            pipeline = chosen;
        } else {
            pipeline = ir_pass_pipeline(level, &count);
        }
        for (index = 0; index < tac->count && result == 0; ++index) {
            int pass_index;

            for (pass_index = 0; pass_index < count && result == 0; ++pass_index) {
                PassStats stats;

                if (ir_pass_run(pipeline[pass_index], tac->functions[index], &stats, message,
                                 sizeof(message)) != 0) {
                    fprintf(stderr, "upl: internal error [C02]: %s\n", message);
                    uplog_add_errorf("OPT", 0, "%s", message);
                    result = 2;
                    break;
                }
                if (pass_stats) {
                    if (tac->count > 1) {
                        printf("function %s:\n", tac->functions[index]->name);
                    }
                    ir_pass_stats_print(pipeline[pass_index], &stats, stdout);
                }
            }
        }
    }

    if (result != 0) {
        if (want_log) {
            if (uplog_error_count() == 0) {
                uplog_add_error("OTH", 0, "compilation failed");
            }
            uplog_write(log_path, 0);
        }
        tac_module_free(tac);
        ast_free(ast_root);
        symbol_reset();
        if (path != NULL) fclose(yyin);
        return result;
    }

    if (dump_kind < 0 && out_dir == NULL) {
        puts("Parse successful. AST:");
        ast_print(ast_root, 0);
    }
    if (dump_sym) symbol_print(symbol_global(), 0);

    if (dump_kind == IR_TEXT_TAC && tac != NULL) {
        tac_print_module(tac, stdout);
    } else if (dump_kind == IR_TEXT_CFG && tac != NULL) {
        Cfg *cfg = cfg_build(tac->functions[0]);
        char message[256];
        int index;

        for (index = 1; cfg != NULL && index < tac->count; ++index) {
            if (cfg_add_function(cfg, tac->functions[index]) != 0) {
                cfg_free(cfg);
                cfg = NULL;
            }
        }
        if (cfg == NULL || !cfg_validate(cfg, message, sizeof(message))) {
            fprintf(stderr, "upl: internal error [C02]: %s\n",
                    cfg == NULL ? "cannot build the CFG" : message);
            uplog_add_errorf("TAC", 0, "%s", cfg == NULL ? "cannot build the CFG" : message);
            cfg_free(cfg);
            result = 2;
        } else {
            cfg_dump_dot(cfg, stdout);
            cfg_free(cfg);
        }
    } else if (dump_kind == IR_TEXT_STACK && tac != NULL) {
        char message[256];

        if (!stackir_build(tac, &code, message, sizeof(message))) {
            fprintf(stderr, "upl: internal error [C02]: %s\n", message);
            uplog_add_errorf("TAC", 0, "%s", message);
            result = 2;
        } else {
            code_ready = 1;
            stackir_dump(&code, stdout);
        }
    }

    if (result == 0 && out_dir != NULL) {
        char message[256];
        char ast_dir[1024];
        char tac_dir[1024];
        char jasmin_dir[1024];
        char ast_path[1200];
        char tac_path[1200];
        char class_name[128];

        snprintf(ast_dir, sizeof(ast_dir), "%s/ast", output_root);
        snprintf(tac_dir, sizeof(tac_dir), "%s/tac", output_root);
        snprintf(jasmin_dir, sizeof(jasmin_dir), "%s/jasmin", output_root);
        jasmin_class_name(path, class_name, sizeof(class_name));
        snprintf(ast_path, sizeof(ast_path), "%s/%s.ast", ast_dir, class_name);
        snprintf(tac_path, sizeof(tac_path), "%s/%s.tac", tac_dir, class_name);
        make_output_dir(output_root);
        make_output_dir(ast_dir);
        make_output_dir(tac_dir);
        make_output_dir(jasmin_dir);
        if (!write_ast_dump(ast_root, ast_path) || !write_tac_dump(tac, tac_path)) {
            fprintf(stderr, "upl: error: cannot write AST/TAC output under '%s'\n", output_root);
            uplog_add_errorf("OTH", 0, "cannot write AST/TAC output under '%s'", output_root);
            result = 2;
        }

        if (result == 0 && !code_ready) {
            if (!stackir_build(tac, &code, message, sizeof(message))) {
                fprintf(stderr, "upl: internal error [C02]: %s\n", message);
                uplog_add_errorf("TAC", 0, "%s", message);
                result = 2;
            } else {
                code_ready = 1;
            }
        }
        if (result == 0) {
            const char *jar = resolve_jar(argv[0], default_jar, sizeof(default_jar));
            if (jar == NULL) {
                fprintf(stderr,
                        "upl: error: cannot determine executable directory; set UPL_JASMIN_JAR\n");
                uplog_add_error("JVM", 0,
                                "cannot locate tools/jasmin.jar; set UPL_JASMIN_JAR");
                result = 2;
            } else {
                result = emit_program(&code, path, jasmin_dir, only_j, jar);
                if (result != 0) {
                    uplog_add_errorf("JVM", 0, "cannot emit or assemble '%s'", jasmin_dir);
                }
            }
        }
    }

    /* Assignment 02 default mode: <input>.tac, <input>.j and <input>.class in
       the source directory, with the class named after the source file. */
    if (result == 0 && default_mode) {
        char tac_path[1200];
        char j_path[1200];
        char class_dir[1024];
        char class_name[256];
        char message[256];
        const char *jar;

        path_sibling(path, ".tac", tac_path, sizeof(tac_path));
        path_sibling(path, ".j", j_path, sizeof(j_path));
        path_directory(path, class_dir, sizeof(class_dir));
        if (class_dir[0] == '\0') snprintf(class_dir, sizeof(class_dir), ".");
        jasmin_program_class_name(path, class_name, sizeof(class_name));

        if (!write_tac_dump(tac, tac_path)) {
            fprintf(stderr, "upl: error: cannot write '%s'\n", tac_path);
            uplog_add_errorf("OTH", 0, "cannot write '%s'", tac_path);
            result = 2;
        }

        if (result == 0 && !code_ready) {
            if (!stackir_build(tac, &code, message, sizeof(message))) {
                fprintf(stderr, "upl: internal error [C02]: %s\n", message);
                uplog_add_errorf("TAC", 0, "%s", message);
                result = 2;
            } else {
                code_ready = 1;
            }
        }

        if (result == 0) {
            jar = resolve_jar(argv[0], default_jar, sizeof(default_jar));
            if (jar == NULL) {
                fprintf(stderr,
                        "upl: error: cannot determine executable directory; set UPL_JASMIN_JAR\n");
                uplog_add_error("JVM", 0,
                                "cannot locate tools/jasmin.jar; set UPL_JASMIN_JAR");
                result = 2;
            } else {
                switch (emit_flat_program(&code, class_name, j_path, class_dir, jar)) {
                case EMIT_OK:
                    break;
                case EMIT_WRITE:
                    fprintf(stderr, "upl: error: cannot write '%s'\n", j_path);
                    uplog_add_errorf("OTH", 0, "cannot write '%s'", j_path);
                    result = 2;
                    break;
                case EMIT_EMIT:
                    fprintf(stderr, "upl: error: cannot emit Jasmin for '%s'\n", path);
                    uplog_add_errorf("JVM", 0, "cannot emit Jasmin assembly for '%s'", path);
                    result = 2;
                    break;
                case EMIT_ASSEMBLE:
                    fprintf(stderr, "upl: error: the Jasmin assembler failed for '%s'\n", j_path);
                    uplog_add_errorf("JVM", 0, "the Jasmin assembler failed for '%s'", j_path);
                    result = 2;
                    break;
                }
            }
        }
    }

    if (result == 0 && want_log) {
        uplog_set_tac(tac);
        if (!uplog_write(log_path, 1)) {
            fprintf(stderr, "upl: error: cannot write '%s'\n", log_path);
            result = 2;
        }
    } else if (result != 0 && want_log) {
        if (uplog_error_count() == 0) {
            uplog_add_error("OTH", 0, "compilation failed");
        }
        uplog_write(log_path, 0);
    }

    if (code_ready) stackir_module_free(&code);
    tac_module_free(tac);
    ast_free(ast_root);
    symbol_reset();
    if (path != NULL) fclose(yyin);
    return result;
}
