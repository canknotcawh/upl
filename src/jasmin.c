#include "jasmin.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <limits.h>
#include <unistd.h>
#endif

int jasmin_default_jar_path(const char *argv0, char *buffer, size_t size) {
    char executable[PATH_MAX];
    char *slash;
    size_t length;

    if (buffer == NULL || size == 0) return 0;
#ifdef _WIN32
    length = (size_t)GetModuleFileNameA(NULL, executable, (DWORD)sizeof(executable));
    if (length == 0 || length >= sizeof(executable)) return 0;
#else
    if (argv0 != NULL && argv0[0] == '/') {
        length = strlen(argv0);
        if (length >= sizeof(executable)) return 0;
        memcpy(executable, argv0, length + 1);
    } else {
        char cwd[PATH_MAX];
        if (getcwd(cwd, sizeof(cwd)) == NULL) return 0;
        if (argv0 == NULL || strchr(argv0, '/') == NULL) {
            if (snprintf(executable, sizeof(executable), "%s/%s", cwd,
                         argv0 == NULL ? "upl" : argv0) >= (int)sizeof(executable)) return 0;
        } else if (snprintf(executable, sizeof(executable), "%s/%s", cwd, argv0) >=
                   (int)sizeof(executable)) return 0;
    }
#endif
    slash = strrchr(executable, '/');
#ifdef _WIN32
    {
        char *backslash = strrchr(executable, '\\');
        if (backslash != NULL && (slash == NULL || backslash > slash)) slash = backslash;
    }
#endif
    if (slash == NULL) return 0;
    *slash = '\0';
#ifdef _WIN32
    return snprintf(buffer, size, "%s\\tools\\jasmin.jar", executable) < (int)size;
#else
    return snprintf(buffer, size, "%s/tools/jasmin.jar", executable) < (int)size;
#endif
}

static void internal_error(const char *code, const char *format, ...) {
    va_list args;

    fprintf(stderr, "upl: internal error [%s]: ", code);
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
}

/* Copy the base name without its extension, keeping only [A-Za-z0-9_] and the
   case as written. Shared by both naming rules below. */
static void class_identifier(const char *source_path, char *buffer, size_t size) {
    const char *base;
    const char *cursor;
    size_t used = 0;

    if (buffer == NULL || size == 0) return;
    buffer[0] = '\0';
    if (source_path == NULL) return;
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
}

/* A JVM class name cannot start with a digit. */
static void prefix_digit(const char *name, char *buffer, size_t size) {
    char shifted[128];
    snprintf(shifted, sizeof(shifted), "Upl%s", name);
    snprintf(buffer, size, "%s", shifted);
}

/* Class name from the source file: basename without its extension, every
   character outside [A-Za-z0-9_] dropped, first character uppercased, and
   "UplProgram" when nothing is left. A leading digit is prefixed with "Upl",
   because a JVM class name cannot start with one. */
void jasmin_class_name(const char *source_path, char *buffer, size_t size) {
    if (buffer == NULL || size == 0) return;
    class_identifier(source_path, buffer, size);
    if (buffer[0] == '\0') {
        snprintf(buffer, size, "UplProgram");
        return;
    }
    if (buffer[0] >= 'a' && buffer[0] <= 'z') buffer[0] = (char)(buffer[0] - 'a' + 'A');
    if (buffer[0] >= '0' && buffer[0] <= '9') prefix_digit(buffer, buffer, size);
}

/* The assignment-02 default: the class is named exactly after the source file
   without its extension (`test01.upl` -> `test01`), so the generated program
   runs as `java -cp . test01`. */
void jasmin_program_class_name(const char *source_path, char *buffer, size_t size) {
    if (buffer == NULL || size == 0) return;
    class_identifier(source_path, buffer, size);
    if (buffer[0] == '\0') {
        snprintf(buffer, size, "UplProgram");
        return;
    }
    if (buffer[0] >= '0' && buffer[0] <= '9') prefix_digit(buffer, buffer, size);
}

static void instruction(FILE *out, const char *format, ...) {
    va_list args;

    fputs("    ", out);
    va_start(args, format);
    vfprintf(out, format, args);
    va_end(args);
    fputc('\n', out);
}

static void label_line(FILE *out, const char *prefix, int label) {
    fprintf(out, "%s%d:\n", prefix, label);
}

static const char *comparison_opcode(StackCmp cmp) {
    switch (cmp) {
    case SIR_LT:
        return "if_icmplt";
    case SIR_LE:
        return "if_icmple";
    case SIR_GT:
        return "if_icmpgt";
    case SIR_GE:
        return "if_icmpge";
    case SIR_EQ:
        return "if_icmpeq";
    case SIR_NE:
        return "if_icmpne";
    }
    return NULL;
}

static int emit_method(FILE *out, const StackModule *module, const StackMethod *method,
                       const char *class_name) {
    char descriptor[64];
    int index;

    if (!stackir_descriptor(method, descriptor, sizeof(descriptor)) ||
        method->slots == NULL || method->instrs == NULL) {
        internal_error("J01", "method '%s' is not valid Stack IR", method->name);
        return 1;
    }
    fprintf(out, ".method public static %s%s\n", method->name, descriptor);
    fprintf(out, "    .limit stack %d\n", method->max_stack);
    fprintf(out, "    .limit locals %d\n", method->max_locals);

    for (index = 0; index < method->count; ++index) {
        const StackInstr *instr = &method->instrs[index];
        const int slot = instr->local >= 0 && instr->local < method->local_count
                             ? method->slots[instr->local]
                             : -1;

        switch (instr->op) {
        case SIR_PUSH_CONST:
            instruction(out, "ldc %d", instr->value);
            break;
        case SIR_LOAD:
            instruction(out, "iload %d", slot);
            break;
        case SIR_STORE:
            instruction(out, "istore %d", slot);
            break;
        case SIR_ADD:
            instruction(out, "iadd");
            break;
        case SIR_SUB:
            instruction(out, "isub");
            break;
        case SIR_MUL:
            instruction(out, "imul");
            break;
        case SIR_DIV:
            instruction(out, "idiv");
            break;
        case SIR_REM:
            instruction(out, "irem");
            break;
        case SIR_COMPARE: {
            const char *opcode = comparison_opcode(instr->cmp);

            if (opcode == NULL) {
                internal_error("J02", "unknown comparison");
                return 1;
            }
            instruction(out, "%s L%d", opcode, instr->label);
            break;
        }
        case SIR_IF_TRUE:
            instruction(out, "ifne L%d", instr->label);
            break;
        case SIR_IF_FALSE:
            instruction(out, "ifeq L%d", instr->label);
            break;
        case SIR_GOTO:
            instruction(out, "goto L%d", instr->label);
            break;
        case SIR_LABEL:
            label_line(out, "L", instr->label);
            break;
        case SIR_PUSH_OUT:
            instruction(out, "getstatic java/lang/System/out Ljava/io/PrintStream;");
            break;
        case SIR_PRINT:
            instruction(out, "invokevirtual java/io/PrintStream/println(%s)V",
                        instr->value ? "Z" : "I");
            break;
        case SIR_INVOKE: {
            const StackMethod *callee;

            if (instr->callee < 0 || instr->callee >= module->count) {
                internal_error("J07", "call to method %d of %d", instr->callee, module->count);
                return 1;
            }
            callee = &module->methods[instr->callee];
            if (!stackir_descriptor(callee, descriptor, sizeof(descriptor))) {
                internal_error("J07", "cannot describe callee '%s'", callee->name);
                return 1;
            }
            instruction(out, "invokestatic %s/%s%s", class_name, callee->name, descriptor);
            break;
        }
        case SIR_RETURN:
            instruction(out, "ireturn");
            break;
        case SIR_RETURN_VOID:
            instruction(out, "return");
            break;
        default:
            internal_error("J02", "unknown Stack IR op %d", (int)instr->op);
            return 1;
        }
    }
    fputs(".end method\n", out);
    return 0;
}

int jasmin_emit_module(const StackModule *module, const char *class_name, FILE *out) {
    char name[128];
    int index;

    if (module == NULL || module->methods == NULL || class_name == NULL || out == NULL) {
        internal_error("J01", "nothing to emit");
        return 1;
    }
    if (module->count <= 0) {
        internal_error("J01", "module has no method");
        return 1;
    }
    /* The caller already derived a class name; keep it verbatim, including its
       case, because `test01.upl` must produce a class called `test01`. */
    class_identifier(class_name, name, sizeof(name));
    if (name[0] == '\0') snprintf(name, sizeof(name), "UplProgram");

    fprintf(out, ".class public %s\n", name);
    fputs(".super java/lang/Object\n", out);
    for (index = 0; index < module->count; ++index) {
        fputc('\n', out);
        if (emit_method(out, module, &module->methods[index], name)) return 1;
    }
    return ferror(out) ? 1 : 0;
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
