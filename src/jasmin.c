#include "jasmin.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const TacProgram *program;
    FILE *out;
    const char *class_name;
    int depth;
    int max_depth;
    int next_slot;
    int comparison_count;
    int failed;
    int *var_slots;
    int var_capacity;
    int *temp_slots;
    int temp_capacity;
    Operand *pending;
    int pending_count;
    int pending_capacity;
    int *tac_label_depths;
    int tac_label_capacity;
    int *true_depths;
    int true_capacity;
    int *end_depths;
    int end_capacity;
} Emit;

static void internal_error(Emit *gen, const char *code, const char *format, ...) {
    va_list args;

    if (gen->failed) return;
    fprintf(stderr, "upl: internal error [%s]: ", code);
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
    gen->failed = 1;
}

/* Every generated instruction goes through here: `delta` updates the simulated
   operand stack, so `.limit stack` is measured instead of guessed. Labels end
   in ':' and stay at column 0, as Jasmin writes them. */
static void emit(Emit *gen, int delta, const char *text) {
    size_t length;

    if (gen->failed) return;
    gen->depth += delta;
    if (gen->depth < 0) {
        internal_error(gen, "J05", "operand stack underflow");
        return;
    }
    if (gen->depth > gen->max_depth) gen->max_depth = gen->depth;
    if (gen->out == NULL) return;
    length = strlen(text);
    if (length > 0 && text[length - 1] == ':') {
        fprintf(gen->out, "%s\n", text);
    } else {
        fprintf(gen->out, "    %s\n", text);
    }
}

/* A map keyed by TAC id or label number, grown on demand; a new entry gets
   `fill` (0 for an unassigned slot, -1 for an unknown depth). */
static int *grow_map(Emit *gen, int **map, int *capacity, int id, int fill) {
    int grown;
    int *resized;

    if (id < 0) return NULL;
    if (id >= *capacity) {
        grown = *capacity ? *capacity * 2 : 8;
        while (grown <= id) grown *= 2;
        resized = (int *)realloc(*map, (size_t)grown * sizeof(*resized));
        if (resized == NULL) {
            internal_error(gen, "J04", "out of memory");
            return NULL;
        }
        memset(resized + *capacity, fill < 0 ? 0xff : 0x00,
               (size_t)(grown - *capacity) * sizeof(*resized));
        *map = resized;
        *capacity = grown;
    }
    return *map + id;
}

/* Slot 0 is the String[] the JVM passes to main; every variable and every
   temporary takes the next free slot at its first use and keeps it, so slots
   are never reused. */
static int map_slot(Emit *gen, int **map, int *capacity, int id) {
    int *slot = grow_map(gen, map, capacity, id, 0);

    if (slot == NULL) return -1;
    if (*slot == 0) *slot = gen->next_slot++;
    return *slot;
}

/* A jump fixes the stack depth at its target, and the label restores it, so
   the linear pass does not count both arms of a comparison on one stack. */
static void mark_depth(Emit *gen, int **map, int *capacity, int id) {
    int *depth = grow_map(gen, map, capacity, id, -1);

    if (depth == NULL) return;
    if (gen->depth > *depth) *depth = gen->depth;
}

static void apply_depth(Emit *gen, int **map, int *capacity, int id) {
    if (id < 0 || id >= *capacity) return;
    if ((*map)[id] >= 0) gen->depth = (*map)[id];
}

static int var_slot(Emit *gen, int id) {
    int slot = map_slot(gen, &gen->var_slots, &gen->var_capacity, id);
    if (slot < 0) internal_error(gen, "J04", "variable has no slot");
    return slot;
}

static int temp_slot(Emit *gen, int id) {
    int slot = map_slot(gen, &gen->temp_slots, &gen->temp_capacity, id);
    if (slot < 0) internal_error(gen, "J04", "temporary has no slot");
    return slot;
}

static void load_operand(Emit *gen, Operand operand) {
    char text[64];

    if (gen->failed) return;
    switch (operand.kind) {
    case OP_CONST:
        snprintf(text, sizeof(text), "ldc %ld", operand.value);
        emit(gen, 1, text);
        break;
    case OP_VAR:
        snprintf(text, sizeof(text), "iload %d", var_slot(gen, operand.id));
        emit(gen, 1, text);
        break;
    case OP_TEMP:
        snprintf(text, sizeof(text), "iload %d", temp_slot(gen, operand.id));
        emit(gen, 1, text);
        break;
    default:
        internal_error(gen, "J03", "operand without a value");
        break;
    }
}

static void store_operand(Emit *gen, Operand operand) {
    char text[64];
    int slot;

    if (gen->failed) return;
    switch (operand.kind) {
    case OP_VAR:
        slot = var_slot(gen, operand.id);
        break;
    case OP_TEMP:
        slot = temp_slot(gen, operand.id);
        break;
    default:
        internal_error(gen, "J06", "result is not a variable or a temporary");
        return;
    }
    snprintf(text, sizeof(text), "istore %d", slot);
    emit(gen, -1, text);
}

static const char *arithmetic_opcode(TacOp op) {
    switch (op) {
    case ADD:
        return "iadd";
    case SUB:
        return "isub";
    case MUL:
        return "imul";
    case DIV:
        return "idiv";
    case MOD:
        return "irem";
    default:
        return NULL;
    }
}

static const char *comparison_opcode(TacOp op) {
    switch (op) {
    case LT:
        return "if_icmplt";
    case LE:
        return "if_icmple";
    case GT:
        return "if_icmpgt";
    case GE:
        return "if_icmpge";
    case EQ:
        return "if_icmpeq";
    case NE:
        return "if_icmpne";
    default:
        return NULL;
    }
}

/* `if (a op b)` jumps to C<k>t and leaves 1 on the stack; the fall-through
   stores 0. The C<k> names cannot collide with the L<n> labels of the TAC. */
static void gen_comparison(Emit *gen, const Quad *quad) {
    const char *opcode = comparison_opcode(quad->op);
    char text[64];
    int index;

    if (opcode == NULL) {
        internal_error(gen, "J02", "unknown comparison operator");
        return;
    }
    index = gen->comparison_count++;
    load_operand(gen, quad->arg1);
    load_operand(gen, quad->arg2);
    snprintf(text, sizeof(text), "%s C%dt", opcode, index);
    emit(gen, -2, text);
    mark_depth(gen, &gen->true_depths, &gen->true_capacity, index);
    emit(gen, 1, "iconst_0");
    snprintf(text, sizeof(text), "goto C%de", index);
    emit(gen, 0, text);
    mark_depth(gen, &gen->end_depths, &gen->end_capacity, index);
    snprintf(text, sizeof(text), "C%dt:", index);
    apply_depth(gen, &gen->true_depths, &gen->true_capacity, index);
    emit(gen, 0, text);
    emit(gen, 1, "iconst_1");
    snprintf(text, sizeof(text), "C%de:", index);
    apply_depth(gen, &gen->end_depths, &gen->end_capacity, index);
    emit(gen, 0, text);
    store_operand(gen, quad->result);
}

static void gen_call(Emit *gen, const Quad *quad) {
    char descriptor[256];
    char text[512];
    const char *name = quad->arg1.name != NULL ? quad->arg1.name : "?";
    long argc = quad->arg2.value;
    size_t length;
    int index;

    if (argc < 0 || argc != gen->pending_count) {
        internal_error(gen, "J07", "call '%s' has %ld argument(s) but %d param(s)",
                       name, argc, gen->pending_count);
        return;
    }
    if (argc > 200) {
        internal_error(gen, "J07", "call '%s' has too many arguments", name);
        return;
    }
    descriptor[0] = '(';
    length = 1;
    for (index = 0; index < (int)argc; ++index) descriptor[length++] = 'I';
    descriptor[length++] = ')';
    descriptor[length++] = 'I';
    descriptor[length] = '\0';

    for (index = 0; index < gen->pending_count; ++index) load_operand(gen, gen->pending[index]);
    snprintf(text, sizeof(text), "invokestatic %s/%s%s", gen->class_name, name, descriptor);
    emit(gen, 1 - (int)argc, text);
    gen->pending_count = 0;
    store_operand(gen, quad->result);
}

static void gen_param(Emit *gen, Operand value) {
    Operand *grown;

    if (gen->pending_count == gen->pending_capacity) {
        int capacity = gen->pending_capacity ? gen->pending_capacity * 2 : 8;
        grown = (Operand *)realloc(gen->pending, (size_t)capacity * sizeof(*grown));
        if (grown == NULL) {
            internal_error(gen, "J04", "out of memory");
            return;
        }
        gen->pending = grown;
        gen->pending_capacity = capacity;
    }
    gen->pending[gen->pending_count++] = value;
}

static void gen_quad(Emit *gen, const Quad *quad) {
    char text[128];
    const char *opcode;

    switch (quad->op) {
    case ASSIGN:
        load_operand(gen, quad->arg1);
        store_operand(gen, quad->result);
        break;
    case ADD:
    case SUB:
    case MUL:
    case DIV:
    case MOD:
        opcode = arithmetic_opcode(quad->op);
        load_operand(gen, quad->arg1);
        load_operand(gen, quad->arg2);
        emit(gen, -1, opcode);
        store_operand(gen, quad->result);
        break;
    case LT:
    case LE:
    case GT:
    case GE:
    case EQ:
    case NE:
        gen_comparison(gen, quad);
        break;
    case LABEL:
        apply_depth(gen, &gen->tac_label_depths, &gen->tac_label_capacity, quad->result.id);
        snprintf(text, sizeof(text), "L%d:", quad->result.id);
        emit(gen, 0, text);
        break;
    case GOTO:
        snprintf(text, sizeof(text), "goto L%d", quad->result.id);
        emit(gen, 0, text);
        mark_depth(gen, &gen->tac_label_depths, &gen->tac_label_capacity, quad->result.id);
        break;
    case IF_TRUE:
        load_operand(gen, quad->arg1);
        snprintf(text, sizeof(text), "ifne L%d", quad->result.id);
        emit(gen, -1, text);
        mark_depth(gen, &gen->tac_label_depths, &gen->tac_label_capacity, quad->result.id);
        break;
    case IF_FALSE:
        load_operand(gen, quad->arg1);
        snprintf(text, sizeof(text), "ifeq L%d", quad->result.id);
        emit(gen, -1, text);
        mark_depth(gen, &gen->tac_label_depths, &gen->tac_label_capacity, quad->result.id);
        break;
    case PRINT:
        emit(gen, 1, "getstatic java/lang/System/out Ljava/io/PrintStream;");
        load_operand(gen, quad->arg1);
        emit(gen, -2, quad->arg1.type == TY_BOOL
                          ? "invokevirtual java/io/PrintStream/println(Z)V"
                          : "invokevirtual java/io/PrintStream/println(I)V");
        break;
    case PARAM:
        gen_param(gen, quad->arg1);
        break;
    case CALL:
        gen_call(gen, quad);
        break;
    default:
        internal_error(gen, "J02", "unknown op");
        break;
    }
}

static void generate(Emit *gen) {
    int index;

    for (index = 0; index < gen->program->count && !gen->failed; ++index) {
        gen_quad(gen, &gen->program->quads[index]);
        if (!gen->failed && gen->depth != 0) {
            internal_error(gen, "J08", "operand stack holds %d value(s) after quad %d",
                           gen->depth, index);
        }
    }
}

static void reset(Emit *gen, const TacProgram *program, const char *class_name, FILE *out) {
    memset(gen, 0, sizeof(*gen));
    gen->program = program;
    gen->class_name = class_name;
    gen->out = out;
    gen->next_slot = 1;
}

/* Free every map and the pending-argument list, and clear the counters that a
   new pass over the same program has to start from zero. */
static void release(Emit *gen) {
    free(gen->var_slots);
    free(gen->temp_slots);
    free(gen->pending);
    free(gen->tac_label_depths);
    free(gen->true_depths);
    free(gen->end_depths);
    gen->var_slots = NULL;
    gen->temp_slots = NULL;
    gen->pending = NULL;
    gen->tac_label_depths = NULL;
    gen->true_depths = NULL;
    gen->end_depths = NULL;
    gen->var_capacity = 0;
    gen->temp_capacity = 0;
    gen->pending_count = 0;
    gen->pending_capacity = 0;
    gen->tac_label_capacity = 0;
    gen->true_capacity = 0;
    gen->end_capacity = 0;
    gen->depth = 0;
    gen->max_depth = 0;
    gen->comparison_count = 0;
    gen->next_slot = 1;
}

/* Begin the emitting pass over the same program, freeing what the measuring
   pass allocated so `-o` does not leak one set of maps per run. */
static void restart(Emit *gen, const TacProgram *program, FILE *out) {
    release(gen);
    gen->program = program;
    gen->out = out;
}

/* Class name from the source file: basename without its extension, every
   character outside [A-Za-z0-9_] dropped, first character uppercased, and
   "UplProgram" when nothing is left. A leading digit is prefixed with "Upl",
   because a JVM class name cannot start with one. */
void jasmin_class_name(const char *source_path, char *buffer, size_t size) {
    const char *base;
    const char *cursor;
    size_t used = 0;

    if (buffer == NULL || size == 0) return;
    buffer[0] = '\0';
    if (source_path == NULL) {
        snprintf(buffer, size, "UplProgram");
        return;
    }
    base = source_path;
    for (cursor = source_path; *cursor != '\0'; ++cursor) {
        if (*cursor == '/' || *cursor == '\\') base = cursor + 1;
    }
    for (cursor = base; *cursor != '\0' && *cursor != '.'; ++cursor) {
        char c = *cursor;
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '_') {
            if (used + 1 < size) buffer[used++] = c;
        }
    }
    buffer[used] = '\0';
    if (used == 0) {
        snprintf(buffer, size, "UplProgram");
        return;
    }
    if (buffer[0] >= 'a' && buffer[0] <= 'z') buffer[0] = (char)(buffer[0] - 'a' + 'A');
    if (buffer[0] >= '0' && buffer[0] <= '9') {
        char shifted[128];
        snprintf(shifted, sizeof(shifted), "Upl%s", buffer);
        snprintf(buffer, size, "%s", shifted);
    }
}

int jasmin_emit(const TacProgram *p, const char *class_name, FILE *out) {
    Emit gen;
    char name[128];
    int status;

    if (p == NULL || class_name == NULL || out == NULL) return 1;
    jasmin_class_name(class_name, name, sizeof(name));

    reset(&gen, p, name, NULL);
    generate(&gen);
    if (gen.failed) {
        release(&gen);
        return 1;
    }

    fprintf(out, ".class public %s\n", name);
    fputs(".super java/lang/Object\n", out);
    fputs("\n.method public static main([Ljava/lang/String;)V\n", out);
    fprintf(out, "    .limit stack %d\n", gen.max_depth > 0 ? gen.max_depth : 1);
    fprintf(out, "    .limit locals %d\n", gen.next_slot > 0 ? gen.next_slot : 1);

    restart(&gen, p, out);
    generate(&gen);
    fputs("    return\n.end method\n", out);
    status = gen.failed ? 1 : 0;
    release(&gen);
    if (status == 0 && ferror(out)) status = 1;
    return status;
}

int jasmin_assemble(const char *j_path, const char *out_dir, const char *jar_path) {
    char command[2048];
    int status;

    if (j_path == NULL || out_dir == NULL || jar_path == NULL) return 1;
#ifdef _WIN32
    /* cmd.exe mishandles a quoted command line that starts with a quote, so the
       whole line gets one extra pair of outer quotes. */
    snprintf(command, sizeof(command), "\"java -jar \"%s\" -d \"%s\" \"%s\"\"",
             jar_path, out_dir, j_path);
#else
    snprintf(command, sizeof(command), "java -jar \"%s\" -d \"%s\" \"%s\"",
             jar_path, out_dir, j_path);
#endif
    status = system(command);
    return status == 0 ? 0 : 1;
}
