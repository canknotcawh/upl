#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ir.h"
#include "opt.h"
#include "pass.h"
#include "tac.h"

#define MAX_QUADS 8

static int failures;
static TacProgram program;
static Quad quads[MAX_QUADS];
static Type temp_types[MAX_QUADS];

static Operand nothing(void) {
    Operand op;

    memset(&op, 0, sizeof(op));
    op.kind = OP_NONE;
    op.type = TY_INT;
    return op;
}

static Operand var(const char *name, int slot) {
    Operand op = nothing();

    op.kind = OP_VAR;
    op.name = name;
    op.id = slot;
    return op;
}

static Operand constant(long value) {
    Operand op = nothing();

    op.kind = OP_CONST;
    op.value = value;
    return op;
}

static Operand temp(int id) {
    Operand op = nothing();

    op.kind = OP_TEMP;
    op.id = id;
    return op;
}

static Operand label(int id) {
    Operand op = nothing();

    op.kind = OP_LABEL;
    op.id = id;
    return op;
}

static Quad assignment(Operand target, Operand value) {
    Quad quad;

    memset(&quad, 0, sizeof(quad));
    quad.op = ASSIGN;
    quad.result = target;
    quad.arg1 = value;
    quad.line = 1;
    quad.col = 1;
    return quad;
}

static Quad binary(TacOp op, Operand left, Operand right, Operand result) {
    Quad quad;

    memset(&quad, 0, sizeof(quad));
    quad.op = op;
    quad.arg1 = left;
    quad.arg2 = right;
    quad.result = result;
    quad.line = 1;
    quad.col = 1;
    return quad;
}

static Quad print_quad(Operand value) {
    Quad quad;

    memset(&quad, 0, sizeof(quad));
    quad.op = PRINT;
    quad.arg1 = value;
    quad.line = 1;
    quad.col = 1;
    return quad;
}

static Quad label_quad(int id) {
    Quad quad;

    memset(&quad, 0, sizeof(quad));
    quad.op = LABEL;
    quad.result = label(id);
    quad.line = 1;
    quad.col = 1;
    return quad;
}

static Quad goto_quad(int id) {
    Quad quad;

    memset(&quad, 0, sizeof(quad));
    quad.op = GOTO;
    quad.result = label(id);
    quad.line = 1;
    quad.col = 1;
    return quad;
}

static Quad if_quad(TacOp op, Operand value, int id) {
    Quad quad;

    memset(&quad, 0, sizeof(quad));
    quad.op = op;
    quad.arg1 = value;
    quad.result = label(id);
    quad.line = 1;
    quad.col = 1;
    return quad;
}

/* Start a program with `count` quads and the given label count; every quad and
   temporary is valid, so a test only breaks what it exercises. */
static void begin(int count, int temps, int labels) {
    int index;

    memset(&program, 0, sizeof(program));
    memset(quads, 0, sizeof(quads));
    memset(temp_types, 0, sizeof(temp_types));
    for (index = 0; index < MAX_QUADS; ++index) {
        quads[index].line = 1;
        quads[index].col = 1;
        temp_types[index] = TY_INT;
    }
    program.quads = quads;
    program.count = count;
    program.capacity = MAX_QUADS;
    program.temp_count = temps;
    program.temp_types = temp_types;
    program.temp_capacity = MAX_QUADS;
    program.label_count = labels;
    program.name = "main";
}

static void report(const char *what, int passed, const char *detail) {
    printf("%s %s", passed ? "ok" : "FAIL", what);
    if (!passed && detail != NULL && detail[0] != '\0') printf(": %s", detail);
    putchar('\n');
    if (!passed) ++failures;
}

static void expect_valid(const char *what) {
    char message[256];

    report(what, ir_validate(&program, message, sizeof(message)), message);
}

static void expect_invalid(const char *what) {
    char message[256];

    if (ir_validate(&program, message, sizeof(message))) {
        report(what, 0, "accepted an invalid program");
    } else if (message[0] == '\0') {
        report(what, 0, "rejected without a message");
    } else {
        report(what, 1, message);
    }
}

/* Read back a dump written to a temporary file, without overflowing `size`. */
static int read_file_text(FILE *out, char *text, size_t size) {
    long length;

    if (out == NULL || text == NULL || size == 0) return 0;
    fflush(out);
    length = ftell(out);
    if (length < 0) return 0;
    rewind(out);
    if ((size_t)length >= size) length = (long)size - 1;
    if (fread(text, 1, (size_t)length, out) != (size_t)length) return 0;
    text[length] = '\0';
    return 1;
}

static void test_valid(void) {
    begin(2, 0, 0);
    quads[0] = assignment(var("a", 0), constant(1));
    quads[1] = print_quad(var("a", 0));
    expect_valid("valid straight line");
}

static void test_bad_operand_kind(void) {
    begin(1, 0, 0);
    quads[0] = goto_quad(0);
    quads[0].result = temp(0);
    expect_invalid("jump without a label operand");
}

static void test_temp_out_of_range(void) {
    begin(1, 1, 0);
    quads[0] = print_quad(temp(3));
    expect_invalid("temporary out of range");
}

static void test_no_temp_types(void) {
    begin(1, 1, 0);
    quads[0] = print_quad(constant(1));
    program.temp_types = NULL;
    expect_invalid("temporaries without a type table");
}

static void test_use_before_definition(void) {
    begin(2, 1, 0);
    quads[0] = print_quad(temp(0));
    quads[1] = assignment(temp(0), constant(1));
    expect_invalid("temporary used before its definition");
}

/* `&&` and `||` define their merge temporary twice, once per operand. */
static void test_merge_temporary(void) {
    begin(3, 1, 0);
    quads[0] = assignment(temp(0), constant(1));
    quads[1] = assignment(temp(0), constant(2));
    quads[2] = print_quad(temp(0));
    expect_valid("merge temporary defined twice");
}

static void test_duplicate_label(void) {
    begin(2, 0, 1);
    quads[0] = label_quad(0);
    quads[1] = label_quad(0);
    expect_invalid("label defined twice");
}

static void test_undefined_label(void) {
    begin(1, 0, 1);
    quads[0] = goto_quad(0);
    expect_invalid("jump to an undefined label");
}

static void test_no_source_position(void) {
    begin(1, 0, 0);
    quads[0] = assignment(var("a", 0), constant(1));
    quads[0].line = 0;
    expect_invalid("instruction without a source position");
}

static void test_bad_bool_constant(void) {
    begin(1, 0, 0);
    quads[0] = assignment(var("a", 0), constant(2));
    quads[0].arg1.type = TY_BOOL;
    expect_invalid("bool constant other than 0 and 1");
}

static void test_bad_call(void) {
    begin(1, 0, 0);
    quads[0] = assignment(temp(0), nothing());
    quads[0].op = CALL;
    quads[0].result = temp(0);
    quads[0].arg1 = constant(1);
    quads[0].arg2 = constant(0);
    program.temp_count = 1;
    expect_invalid("call without a callee name");
}

static void test_loop_program(void) {
    begin(4, 2, 1);
    quads[0] = assignment(var("i", 0), constant(0));
    quads[1] = label_quad(0);
    quads[2] = binary(LT, var("i", 0), constant(3), temp(0));
    quads[3] = if_quad(IF_TRUE, temp(0), 0);
    expect_valid("loop with a label and a temporary");
}

static int run_nothing(TacProgram *p, PassStats *stats) {
    (void)p;
    (void)stats;
    return 0;
}

static int run_changed(TacProgram *p, PassStats *stats) {
    (void)p;
    stats->changed = 1;
    return 0;
}

static int run_corrupt(TacProgram *p, PassStats *stats) {
    (void)stats;
    p->name = NULL;
    return 0;
}

static void test_pass_stats(void) {
    const IrPass *pass;
    PassStats stats;
    char message[256];
    int count;

    begin(3, 1, 0);
    quads[0] = binary(ADD, constant(2), constant(3), temp(0));
    quads[1] = assignment(var("a", 0), temp(0));
    quads[2] = print_quad(var("a", 0));
    pass = ir_pass_pipeline(1, &count)[0];
    if (count != 1 || pass == NULL || strcmp(pass->name, "fold-const") != 0) {
        report("pipeline has fold-const", 0, "wrong pipeline");
        return;
    }
    if (ir_pass_run(pass, &program, &stats, message, sizeof(message)) != 0) {
        report("constant folding pass", 0, message);
        return;
    }
    if (stats.instructions != 3 || stats.kept != 2 || stats.removed != 1 ||
        stats.folded != 1 || stats.changed != 1) {
        report("constant folding statistics", 0, "wrong counts");
    } else {
        report("constant folding statistics", 1, NULL);
    }
    if (program.count != 2 || program.quads[0].op != ASSIGN ||
        program.quads[0].arg1.value != 5 || program.quads[1].op != PRINT ||
        program.quads[1].arg1.kind != OP_VAR) {
        report("constant folding result", 0, "wrong program");
    } else {
        report("constant folding result", 1, NULL);
    }
    expect_valid("folded program is valid");
    {
        FILE *out = tmpfile();
        char text[256];

        if (out == NULL) {
            report("statistics line", 0, "no temporary file");
            return;
        }
        ir_pass_stats_print(pass, &stats, out);
        if (!read_file_text(out, text, sizeof(text))) {
            fclose(out);
            report("statistics line", 0, "cannot read the statistics");
            return;
        }
        fclose(out);
        report("statistics line",
               strcmp(text,
                      "pass fold-const: instructions=3->2 removed=1 folded=1 temps=1->0 "
                      "blocks=1->1 changed=1\n") == 0,
               text);
    }
}

static void test_pass_contract(void) {
    /* Bit 6 is not an analysis any provider computes. */
    static const IrPass needs_cfg = {"needs-unknown", (IrAnalysis)(1u << 6), IR_CHANGE_NONE, 0,
                                     run_nothing};
    static const IrPass undeclared = {"undeclared", IR_ANALYSIS_TAC, IR_CHANGE_NONE, 0,
                                     run_changed};
    static const IrPass corrupt = {"corrupt", IR_ANALYSIS_TAC, IR_CHANGE_QUADS, 1, run_corrupt};
    PassStats stats;
    char message[256];

    begin(1, 0, 0);
    quads[0] = assignment(var("a", 0), constant(1));
    if (ir_pass_run(&needs_cfg, &program, &stats, message, sizeof(message)) == 0) {
        report("pass requiring an unknown analysis is refused", 0, "ran without a provider");
    } else {
        report("pass requiring an unknown analysis is refused", 1, NULL);
    }
    if (ir_pass_run(&undeclared, &program, &stats, message, sizeof(message)) == 0) {
        report("pass changing without declaring it is refused", 0, "accepted the change");
    } else {
        report("pass changing without declaring it is refused", 1, NULL);
    }
    if (ir_pass_run(&corrupt, &program, &stats, message, sizeof(message)) == 0) {
        report("pass producing invalid IR is refused", 0, "accepted the result");
    } else {
        report("pass producing invalid IR is refused", 1, NULL);
    }
}

static void test_registry(void) {
    const IrPass *pass;
    int count;

    ir_pass_pipeline(0, &count);
    report("level 0 has no passes", count == 0, "wrong count");
    ir_pass_pipeline(2, &count);
    report("level 2 runs five passes", count == 5, "wrong count");
    pass = ir_pass_find("cse");
    report("find a pass by name", pass != NULL && strcmp(pass->name, "cse") == 0, "not found");
    report("unknown pass name", ir_pass_find("no-such-pass") == NULL, "found a pass");
}

static int run_named(const char *name, char *message, size_t size) {
    const IrPass *pass = ir_pass_find(name);
    PassStats stats;

    if (pass == NULL) return 1;
    return ir_pass_run(pass, &program, &stats, message, size);
}

static void test_dce_pass(void) {
    char message[256];

    begin(3, 1, 0);
    quads[0] = binary(ADD, constant(1), constant(2), temp(0));
    quads[1] = assignment(var("a", 0), constant(5));
    quads[2] = print_quad(var("a", 0));
    if (run_named("dce", message, sizeof(message)) != 0) {
        report("dce removes an unused temporary", 0, message);
        return;
    }
    report("dce removes an unused temporary", program.count == 2, "wrong instruction count");
}

static void test_const_prop_pass(void) {
    char message[256];

    begin(3, 1, 0);
    quads[0] = assignment(var("a", 0), constant(4));
    quads[1] = binary(ADD, var("a", 0), constant(1), temp(0));
    quads[2] = print_quad(temp(0));
    if (run_named("const-prop", message, sizeof(message)) != 0) {
        report("const-prop propagates a variable", 0, message);
        return;
    }
    report("const-prop propagates a variable",
           program.quads[1].op == ASSIGN && program.quads[1].arg1.kind == OP_CONST &&
               program.quads[1].arg1.value == 5,
           "the addition was not folded");
}

static void test_copy_prop_pass(void) {
    char message[256];

    begin(3, 2, 0);
    quads[0] = assignment(temp(0), constant(9));
    quads[1] = assignment(temp(1), temp(0));
    quads[2] = print_quad(temp(1));
    if (run_named("copy-prop", message, sizeof(message)) != 0) {
        report("copy-prop rewrites a use", 0, message);
        return;
    }
    report("copy-prop rewrites a use",
           program.quads[2].arg1.kind == OP_TEMP && program.quads[2].arg1.id == 0,
           "the use still names the copy");
}

static void test_cse_pass(void) {
    char message[256];

    begin(3, 2, 0);
    quads[0] = binary(ADD, var("a", 0), var("b", 1), temp(0));
    quads[1] = binary(ADD, var("b", 1), var("a", 0), temp(1));
    quads[2] = print_quad(temp(1));
    if (run_named("cse", message, sizeof(message)) != 0) {
        report("cse reuses a commutative expression", 0, message);
        return;
    }
    report("cse reuses a commutative expression",
           program.quads[1].op == ASSIGN && program.quads[1].arg1.kind == OP_TEMP &&
               program.quads[1].arg1.id == 0,
           "the second expression was not replaced");
}

/* A call's callee is a variable with slot -1, so a pass must not use that slot
   as an array index. */
static void test_call_operand(void) {
    static const char *const names[] = {"fold-const", "const-prop", "copy-prop", "cse", "dce"};
    char message[256];
    int index;

    for (index = 0; index < (int)(sizeof(names) / sizeof(names[0])); ++index) {
        begin(3, 1, 0);
        quads[0] = assignment(temp(0), nothing());
        quads[0].op = CALL;
        quads[0].result = temp(0);
        quads[0].arg1 = var("f", -1);
        quads[0].arg2 = constant(0);
        quads[1] = assignment(var("a", 0), temp(0));
        quads[2] = print_quad(var("a", 0));
        if (run_named(names[index], message, sizeof(message)) != 0) {
            report(names[index], 0, message);
        } else if (!ir_validate(&program, message, sizeof(message))) {
            report(names[index], 0, message);
        } else {
            char label[128];
            snprintf(label, sizeof(label), "%s accepts a call callee slot of -1", names[index]);
            report(label, 1, NULL);
        }
    }
}

static void test_dumps(void) {
    char message[256];
    char first[1024];
    char second[1024];
    FILE *out;

    begin(2, 0, 0);
    quads[0] = assignment(var("a", 0), constant(1));
    quads[1] = print_quad(var("a", 0));

    out = tmpfile();
    if (out == NULL || ir_dump(&program, IR_TEXT_TAC, out, message, sizeof(message)) != 0 ||
        !read_file_text(out, first, sizeof(first))) {
        report("TAC dump", 0, out == NULL ? "no temporary file" : message);
        if (out != NULL) fclose(out);
    } else {
        fclose(out);
        report("TAC dump", strcmp(first, "    a@0 = 1\n    print a@0\n") == 0, first);
    }

    out = tmpfile();
    if (out == NULL || ir_dump(&program, IR_TEXT_CFG, out, message, sizeof(message)) != 0 ||
        !read_file_text(out, second, sizeof(second))) {
        report("CFG dump", 0, out == NULL ? "no temporary file" : message);
        if (out != NULL) fclose(out);
    } else {
        fclose(out);
        report("CFG dump", strncmp(second, "digraph upl {\n", 14) == 0 &&
                               strstr(second, "cluster_0") != NULL,
               second);
    }

    out = tmpfile();
    if (out != NULL) {
        if (ir_dump(&program, IR_TEXT_TAC, out, message, sizeof(message)) == 0 &&
            read_file_text(out, first, sizeof(first))) {
            report("TAC dump is deterministic", strcmp(first, "    a@0 = 1\n    print a@0\n") == 0,
                   first);
        }
        fclose(out);
    }

    if (ir_dump(&program, IR_TEXT_STACK, stdout, message, sizeof(message)) == 0) {
        report("Stack IR is refused", 0, "dumped a missing IR");
    } else {
        report("Stack IR is refused", message[0] != '\0', message);
    }
}

int main(void) {
    test_valid();
    test_bad_operand_kind();
    test_temp_out_of_range();
    test_no_temp_types();
    test_use_before_definition();
    test_merge_temporary();
    test_duplicate_label();
    test_undefined_label();
    test_no_source_position();
    test_bad_bool_constant();
    test_bad_call();
    test_loop_program();
    test_pass_stats();
    test_pass_contract();
    test_registry();
    test_dce_pass();
    test_const_prop_pass();
    test_copy_prop_pass();
    test_cse_pass();
    test_call_operand();
    test_dumps();
    if (failures != 0) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    return 0;
}
