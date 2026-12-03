#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif

#include "ast.h"
#include "cfg.h"
#include "diag.h"
#include "jasmin.h"
#include "opt.h"
#include "sema.h"
#include "symbol.h"
#include "tac.h"

int yyparse(void);
extern FILE *yyin;
extern int yylineno;
extern Ast *ast_root;

static void usage(const char *program) {
    fprintf(stderr,
            "Usage: %s [--dump-sym] [--tac] [--dump-cfg] [-O] [-o DIR] [--emit-j] [--help] [source.upl]\n",
            program);
}

static void make_output_dir(const char *path) {
#ifdef _WIN32
    _mkdir(path);
#else
    mkdir(path, 0777);
#endif
}

/* Emit <out_dir>/<Name>.j and, unless `only_j`, assemble it into
   <out_dir>/<Name>.class. The class name comes from the source file name. */
static int emit_program(const TacProgram *tac, const char *source, const char *out_dir,
                        int only_j) {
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
    status = jasmin_emit(tac, class_name, out);
    if (fclose(out) != 0 && status == 0) status = 2;
    if (status != 0) return 2;
    if (only_j) return 0;
    if (jasmin_assemble(j_path, out_dir, "tools/jasmin.jar") != 0) return 2;
    return 0;
}

int main(int argc, char **argv) {
    const char *path = NULL;
    const char *out_dir = NULL;
    int dump_sym = 0;
    int dump_tac = 0;
    int dump_cfg = 0;
    int optimize = 0;
    int only_j = 0;
    TacProgram *tac = NULL;
    int result;
    int i;

    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--dump-sym") == 0) {
            dump_sym = 1;
        } else if (strcmp(argv[i], "--tac") == 0) {
            dump_tac = 1;
        } else if (strcmp(argv[i], "--dump-cfg") == 0) {
            dump_cfg = 1;
        } else if (strcmp(argv[i], "-O") == 0) {
            optimize = 1;
        } else if (strcmp(argv[i], "-o") == 0) {
            if (i + 1 >= argc) {
                usage(argv[0]);
                return 2;
            }
            out_dir = argv[++i];
        } else if (strcmp(argv[i], "--emit-j") == 0) {
            only_j = 1;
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

    if (path != NULL) {
        yyin = fopen(path, "r");
        if (yyin == NULL) {
            perror(path);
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
    if (diag_has_errors()) {
        diag_summary();
        ast_free(ast_root);
        symbol_reset();
        if (path != NULL) fclose(yyin);
        return 1;
    }

    tac = tac_generate(ast_root);
    if (optimize && tac != NULL) tac_optimize(tac);

    if (!dump_tac && !dump_cfg && out_dir == NULL) {
        puts("Parse successful. AST:");
        ast_print(ast_root, 0);
    }
    if (dump_sym) symbol_print(symbol_global(), 0);
    if (dump_tac) tac_print(tac, stdout);

    result = 0;
    if (dump_cfg && tac != NULL) {
        Cfg *cfg = cfg_build(tac, "main");
        char message[256];
        int valid = cfg != NULL && cfg_validate(cfg, message, sizeof(message));

        if (!valid) {
            fprintf(stderr, "upl: internal error [C01]: %s\n",
                    cfg != NULL && message[0] != '\0' ? message
                                                     : "cannot build the control-flow graph");
            result = 2;
        } else if (cfg_dump_dot(cfg, stdout) != 0) {
            result = 2;
        }
        cfg_free(cfg);
        if (result != 0) {
            tac_free(tac);
            ast_free(ast_root);
            symbol_reset();
            if (path != NULL) fclose(yyin);
            return result;
        }
    }

    if (out_dir != NULL) result = emit_program(tac, path, out_dir, only_j);

    tac_free(tac);
    ast_free(ast_root);
    symbol_reset();
    if (path != NULL) fclose(yyin);
    return result;
}
