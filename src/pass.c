#include "pass.h"

#include "cfg.h"
#include "ir.h"
#include "opt.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Analyses the pass manager can supply: every fact is derived from the valid
   TAC, and a pass that asks for the CFG gets it built on demand from that
   same TAC, so no pass keeps a second copy of the flow. */
static const unsigned provided_analyses =
    IR_ANALYSIS_TAC | IR_ANALYSIS_USES | IR_ANALYSIS_LABELS | IR_ANALYSIS_CFG;

static int refuse(char *message, size_t size, const char *format, ...) {
    if (message != NULL && size > 0) {
        va_list args;

        va_start(args, format);
        vsnprintf(message, size, format, args);
        va_end(args);
    }
    return 1;
}

/* Distinct temporaries the program defines, before or after a pass. */
static int defined_temps(const TacProgram *p) {
    unsigned char *seen;
    int count = 0;
    int index;

    if (p->temp_count <= 0) return 0;
    seen = (unsigned char *)calloc((size_t)p->temp_count, 1);
    if (seen == NULL) return 0;
    for (index = 0; index < p->count; ++index) {
        const Quad *quad = &p->quads[index];

        if (quad->result.kind != OP_TEMP) continue;
        if (quad->op != ASSIGN && quad->op != CALL && quad->op != ADD && quad->op != SUB &&
            quad->op != MUL && quad->op != DIV && quad->op != MOD && quad->op != LT &&
            quad->op != LE && quad->op != GT && quad->op != GE && quad->op != EQ &&
            quad->op != NE) {
            continue;
        }
        if (seen[quad->result.id]) continue;
        seen[quad->result.id] = 1;
        ++count;
    }
    free(seen);
    return count;
}

static int cfg_blocks(const TacProgram *p) {
    Cfg *cfg = cfg_build(p);
    int count = 0;

    if (cfg != NULL && cfg->function_count == 1) count = cfg->functions[0].block_count;
    cfg_free(cfg);
    return count;
}

int ir_pass_run(const IrPass *pass, TacProgram *program, PassStats *stats, char *message,
                size_t size) {
    char detail[256];
    int result;

    if (pass == NULL || program == NULL || stats == NULL) {
        return refuse(message, size, "no pass, IR program or statistics");
    }
    memset(stats, 0, sizeof(*stats));
    if (pass->name == NULL) return refuse(message, size, "a pass has no name");
    if (pass->run == NULL) return refuse(message, size, "pass '%s' has no run function", pass->name);
    if ((pass->requires & ~provided_analyses) != 0) {
        return refuse(message, size, "pass '%s' requires analysis 0x%x, which no provider computes",
                      pass->name, pass->requires & ~provided_analyses);
    }
    if (!ir_validate(program, detail, sizeof(detail))) {
        return refuse(message, size, "pass '%s' received invalid IR: %s", pass->name, detail);
    }

    stats->instructions = program->count;
    stats->temps = defined_temps(program);
    stats->labels = program->label_count;
    stats->blocks = cfg_blocks(program);
    result = pass->run(program, stats);
    if (result != 0) return refuse(message, size, "pass '%s' failed", pass->name);
    stats->kept = program->count;
    stats->removed = stats->instructions - stats->kept;
    stats->temps_kept = defined_temps(program);
    stats->blocks_kept = cfg_blocks(program);
    if (stats->removed < 0) {
        return refuse(message, size, "pass '%s' added instructions without declaring it",
                      pass->name);
    }
    if (stats->changed && pass->changes == IR_CHANGE_NONE) {
        return refuse(message, size, "pass '%s' changed the IR but declares IR_CHANGE_NONE",
                      pass->name);
    }
    if (pass->validate && !ir_validate(program, detail, sizeof(detail))) {
        return refuse(message, size, "pass '%s' produced invalid IR: %s", pass->name, detail);
    }
    return 0;
}

void ir_pass_stats_print(const IrPass *pass, const PassStats *stats, FILE *out) {
    if (pass == NULL || stats == NULL || out == NULL) return;
    fprintf(out,
            "pass %s: instructions=%d->%d removed=%d folded=%d temps=%d->%d blocks=%d->%d "
            "changed=%d\n",
            pass->name, stats->instructions, stats->kept, stats->removed, stats->folded,
            stats->temps, stats->temps_kept, stats->blocks, stats->blocks_kept,
            stats->changed);
}
