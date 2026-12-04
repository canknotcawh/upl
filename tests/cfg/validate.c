#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "tac.h"

#define MAX_QUADS 8

static int failures;
static TacProgram programs[4];
static Quad quads[4][MAX_QUADS];

static Operand nothing(void) {
    Operand op;

    memset(&op, 0, sizeof(op));
    op.kind = OP_NONE;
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
    return quad;
}

static Quad print_quad(Operand value) {
    Quad quad;

    memset(&quad, 0, sizeof(quad));
    quad.op = PRINT;
    quad.arg1 = value;
    return quad;
}

static Quad goto_quad(int id) {
    Quad quad;

    memset(&quad, 0, sizeof(quad));
    quad.op = GOTO;
    quad.result = label(id);
    return quad;
}

static Quad label_quad(int id) {
    Quad quad;

    memset(&quad, 0, sizeof(quad));
    quad.op = LABEL;
    quad.result = label(id);
    return quad;
}

static Cfg *build(int program, int count, int labels) {
    TacProgram *p = &programs[program];

    p->quads = quads[program];
    p->count = count;
    p->label_count = labels;
    p->name = "main";
    return cfg_build(p);
}

static void report(const char *what, int passed, const char *detail) {
    printf("%s %s", passed ? "ok" : "FAIL", what);
    if (!passed && detail != NULL && detail[0] != '\0') printf(": %s", detail);
    putchar('\n');
    if (!passed) ++failures;
}

static void expect_valid(const char *what, Cfg *cfg) {
    char message[256];

    if (cfg == NULL) {
        report(what, 0, "cfg_build returned NULL");
        return;
    }
    report(what, cfg_validate(cfg, message, sizeof(message)), message);
    cfg_free(cfg);
}

static void expect_invalid(const char *what, Cfg *cfg) {
    char message[256];

    if (cfg == NULL) {
        report(what, 0, "cfg_build returned NULL");
        return;
    }
    if (cfg_validate(cfg, message, sizeof(message))) {
        report(what, 0, "accepted an invalid graph");
    } else if (message[0] == '\0') {
        report(what, 0, "rejected without a message");
    } else {
        report(what, 1, message);
    }
    cfg_free(cfg);
}

static char *dot_text(const Cfg *cfg) {
    FILE *out = tmpfile();
    long size;
    char *text;

    if (out == NULL) return NULL;
    if (cfg_dump_dot(cfg, out) != 0) {
        fclose(out);
        return NULL;
    }
    fflush(out);
    size = ftell(out);
    if (size < 0) {
        fclose(out);
        return NULL;
    }
    rewind(out);
    text = (char *)malloc((size_t)size + 1);
    if (text != NULL && fread(text, 1, (size_t)size, out) != (size_t)size) {
        free(text);
        text = NULL;
    }
    if (text != NULL) text[size] = '\0';
    fclose(out);
    return text;
}

static int contains(const char *text, const char *needle) {
    return text != NULL && strstr(text, needle) != NULL;
}

static void test_straight_line(void) {
    quads[0][0] = assignment(var("a", 0), constant(1));
    quads[0][1] = print_quad(var("a", 0));
    expect_valid("straight line", build(0, 2, 0));
}

static void test_missing_label(void) {
    quads[0][0] = goto_quad(0);
    expect_invalid("jump to a label without a block", build(0, 1, 1));
}

static void test_unreachable_block(void) {
    Cfg *cfg;
    char message[256];

    quads[0][0] = goto_quad(0);
    quads[0][1] = assignment(var("a", 0), constant(1));
    quads[0][2] = label_quad(0);
    cfg = build(0, 3, 1);
    if (cfg == NULL) {
        report("unreachable block", 0, "cfg_build returned NULL");
        return;
    }
    report("unreachable block is valid", cfg_validate(cfg, message, sizeof(message)), message);
    if (cfg->functions[0].block_count != 3) {
        report("unreachable block has three blocks", 0, "wrong block count");
    } else if (cfg->functions[0].blocks[1].reachable != 0 ||
               cfg->functions[0].blocks[2].reachable != 1) {
        report("unreachable block is marked", 0, "wrong reachable flags");
    } else {
        report("unreachable block is marked", 1, NULL);
    }
    if (!contains(dot_text(cfg), "style=dashed")) {
        report("unreachable block is dashed", 0, "DOT has no dashed node");
    } else {
        report("unreachable block is dashed", 1, NULL);
    }
    cfg->functions[0].blocks[1].reachable = 1;
    expect_invalid("wrong reachable flag", cfg);
}

static void test_overlapping_instructions(void) {
    Cfg *cfg;

    quads[0][0] = goto_quad(0);
    quads[0][1] = assignment(var("a", 0), constant(1));
    quads[0][2] = label_quad(0);
    cfg = build(0, 3, 1);
    if (cfg == NULL) {
        report("overlapping instructions", 0, "cfg_build returned NULL");
        return;
    }
    cfg->functions[0].blocks[1].count = 2;
    expect_invalid("overlapping instructions", cfg);
}

static void test_inconsistent_predecessors(void) {
    Cfg *cfg;

    quads[0][0] = goto_quad(0);
    quads[0][1] = assignment(var("a", 0), constant(1));
    quads[0][2] = label_quad(0);
    cfg = build(0, 3, 1);
    if (cfg == NULL) {
        report("inconsistent predecessors", 0, "cfg_build returned NULL");
        return;
    }
    cfg->functions[0].blocks[2].predecessor_count = 1;
    expect_invalid("inconsistent predecessors", cfg);
}

static void test_wrong_terminator(void) {
    Cfg *cfg;

    quads[0][0] = assignment(var("a", 0), constant(1));
    cfg = build(0, 1, 0);
    if (cfg == NULL) {
        report("wrong terminator", 0, "cfg_build returned NULL");
        return;
    }
    cfg->functions[0].blocks[0].terminator = IR_GOTO;
    expect_invalid("wrong terminator", cfg);
}

static void test_bad_successor(void) {
    Cfg *cfg;

    quads[0][0] = goto_quad(0);
    quads[0][1] = assignment(var("a", 0), constant(1));
    quads[0][2] = label_quad(0);
    cfg = build(0, 3, 1);
    if (cfg == NULL) {
        report("successor out of range", 0, "cfg_build returned NULL");
        return;
    }
    cfg->functions[0].blocks[0].edges[0].block = 7;
    expect_invalid("successor out of range", cfg);
}

static void test_two_functions(void) {
    Cfg *cfg;

    quads[0][0] = assignment(var("a", 0), constant(1));
    quads[1][0] = print_quad(constant(2));
    memset(&programs[1], 0, sizeof(programs[1]));
    programs[1].quads = quads[1];
    programs[1].count = 1;
    cfg = build(0, 1, 0);
    if (cfg == NULL) {
        report("two functions", 0, "cfg_build returned NULL");
        return;
    }
    programs[1].name = "second";
    if (cfg_add_function(cfg, &programs[1]) != 0) {
        report("two functions", 0, "cfg_add_function failed");
        cfg_free(cfg);
        return;
    }
    expect_valid("two functions", cfg);
}

static void test_two_function_dot(void) {
    Cfg *cfg;
    char *text;

    quads[0][0] = assignment(var("a", 0), constant(1));
    quads[1][0] = print_quad(constant(2));
    memset(&programs[1], 0, sizeof(programs[1]));
    programs[1].quads = quads[1];
    programs[1].count = 1;
    cfg = build(0, 1, 0);
    programs[1].name = "second";
    if (cfg == NULL || cfg_add_function(cfg, &programs[1]) != 0) {
        report("two function clusters", 0, "build failed");
        cfg_free(cfg);
        return;
    }
    text = dot_text(cfg);
    if (!contains(text, "cluster_1") || !contains(text, "label=\"second\"") ||
        !contains(text, "f1b0")) {
        report("two function clusters", 0, "DOT has no second cluster");
    } else {
        report("two function clusters", 1, NULL);
    }
    free(text);
    cfg_free(cfg);
}

int main(void) {
    test_straight_line();
    test_missing_label();
    test_unreachable_block();
    test_overlapping_instructions();
    test_inconsistent_predecessors();
    test_wrong_terminator();
    test_bad_successor();
    test_two_functions();
    test_two_function_dot();
    if (failures != 0) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    return 0;
}
