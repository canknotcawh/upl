#include "cfg.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

static int is_jump(TacOp op) {
    return op == GOTO || op == IF_TRUE || op == IF_FALSE;
}

static int append_block(CfgFunction *function, int first, int count) {
    CfgBlock *blocks;
    CfgBlock *block;
    int capacity;

    if (function->block_count == function->block_capacity) {
        capacity = function->block_capacity ? function->block_capacity * 2 : 8;
        blocks = (CfgBlock *)realloc(function->blocks, (size_t)capacity * sizeof(*blocks));
        if (blocks == NULL) return 0;
        function->blocks = blocks;
        function->block_capacity = capacity;
    }
    block = &function->blocks[function->block_count];
    memset(block, 0, sizeof(*block));
    block->id = function->block_count;
    block->first = first;
    block->count = count;
    block->label = -1;
    block->terminator = CFG_FALLTHROUGH;
    ++function->block_count;
    return 1;
}

static int append_predecessor(CfgBlock *block, int id) {
    int *predecessors;
    int capacity;

    if (block->predecessor_count == block->predecessor_capacity) {
        capacity = block->predecessor_capacity ? block->predecessor_capacity * 2 : 4;
        predecessors = (int *)realloc(block->predecessors, (size_t)capacity * sizeof(*predecessors));
        if (predecessors == NULL) return 0;
        block->predecessors = predecessors;
        block->predecessor_capacity = capacity;
    }
    block->predecessors[block->predecessor_count++] = id;
    return 1;
}

static CfgBlock *block_at(CfgFunction *function, int id) {
    return id >= 0 && id < function->block_count ? &function->blocks[id] : NULL;
}

static void add_edge(CfgFunction *function, CfgBlock *block, int target, int taken) {
    CfgBlock *successor;

    successor = block_at(function, target);
    if (successor == NULL) {
        /* A jump to a label that has no block. The validator recomputes the
           edges from the quads and reports the difference. */
        return;
    }
    block->edges[block->edge_count].block = successor->id;
    block->edges[block->edge_count].taken = taken;
    ++block->edge_count;
}

/* Split the quads into blocks and connect them. Returns 0 when memory runs out. */
static int build_function(CfgFunction *function, const TacProgram *p) {
    unsigned char *leader = NULL;
    int *label_index = NULL;
    const Quad *quad;
    int label;
    int index;
    int start;

    if (p->count == 0) {
        function->label_count = p->label_count;
        return 1;
    }
    leader = (unsigned char *)calloc((size_t)p->count, sizeof(*leader));
    if (p->label_count > 0) {
        label_index = (int *)malloc((size_t)p->label_count * sizeof(*label_index));
    }
    if (leader == NULL || (p->label_count > 0 && label_index == NULL)) {
        free(leader);
        free(label_index);
        return 0;
    }
    function->label_count = p->label_count;
    if (p->label_count > 0) {
        function->label_block = (int *)malloc((size_t)p->label_count * sizeof(*function->label_block));
        if (function->label_block == NULL) {
            free(leader);
            free(label_index);
            return 0;
        }
        for (index = 0; index < p->label_count; ++index) function->label_block[index] = -1;
    }
    for (index = 0; label_index != NULL && index < p->label_count; ++index) label_index[index] = -1;
    for (index = 0; index < p->count; ++index) {
        quad = &p->quads[index];
        if (quad->op == LABEL && quad->result.kind == OP_LABEL) {
            label = quad->result.id;
            if (label >= 0 && label < p->label_count) label_index[label] = index;
        }
    }
    /* A block starts at the first quad, at every jump target, and at the quad
       after a jump. */
    leader[0] = 1;
    for (index = 0; index < p->count; ++index) {
        quad = &p->quads[index];
        if (!is_jump(quad->op)) continue;
        if (index + 1 < p->count) leader[index + 1] = 1;
        if (quad->result.kind == OP_LABEL) {
            label = quad->result.id;
            if (label >= 0 && label < p->label_count && label_index[label] >= 0) {
                leader[label_index[label]] = 1;
            }
        }
    }
    free(label_index);
    label_index = NULL;

    index = 0;
    while (index < p->count) {
        start = index;
        ++index;
        while (index < p->count && !leader[index]) ++index;
        if (!append_block(function, start, index - start)) {
            free(leader);
            return 0;
        }
    }
    free(leader);

    for (index = 0; index < function->block_count; ++index) {
        quad = &p->quads[function->blocks[index].first];
        if (quad->op == LABEL && quad->result.kind == OP_LABEL &&
            quad->result.id >= 0 && quad->result.id < function->label_count) {
            function->blocks[index].label = quad->result.id;
            function->label_block[quad->result.id] = index;
        }
    }

    for (index = 0; index < function->block_count; ++index) {
        CfgBlock *block = &function->blocks[index];
        int next = index + 1 < function->block_count ? index + 1 : -1;
        int target;

        quad = &p->quads[block->first + block->count - 1];
        target = -1;
        if (quad->result.kind == OP_LABEL && quad->result.id >= 0 &&
            quad->result.id < function->label_count) {
            target = function->label_block[quad->result.id];
        }
        switch (quad->op) {
        case GOTO:
            block->terminator = CFG_GOTO;
            add_edge(function, block, target, 1);
            break;
        case IF_TRUE:
        case IF_FALSE:
            block->terminator = quad->op == IF_TRUE ? CFG_TRUE : CFG_FALSE;
            add_edge(function, block, target, 1);
            add_edge(function, block, next, 0);
            break;
        default:
            block->terminator = CFG_FALLTHROUGH;
            add_edge(function, block, next, 0);
            break;
        }
    }

    for (index = 0; index < function->block_count; ++index) {
        CfgBlock *block = &function->blocks[index];
        int edge;

        for (edge = 0; edge < block->edge_count; ++edge) {
            if (!append_predecessor(&function->blocks[block->edges[edge].block], index)) {
                return 0;
            }
        }
    }

    {
        int *queue = (int *)malloc((size_t)function->block_count * sizeof(*queue));
        int head = 0;
        int tail = 0;

        if (queue == NULL) return 0;
        function->blocks[0].reachable = 1;
        queue[tail++] = 0;
        while (head < tail) {
            CfgBlock *block = &function->blocks[queue[head++]];
            int edge;

            for (edge = 0; edge < block->edge_count; ++edge) {
                CfgBlock *successor = &function->blocks[block->edges[edge].block];
                if (successor->reachable) continue;
                successor->reachable = 1;
                queue[tail++] = successor->id;
            }
        }
        free(queue);
    }
    return 1;
}

static void free_function(CfgFunction *function) {
    int index;

    for (index = 0; index < function->block_count; ++index) {
        free(function->blocks[index].predecessors);
    }
    free(function->blocks);
    free(function->label_block);
    memset(function, 0, sizeof(*function));
}

static int add_function(Cfg *cfg, const TacProgram *p, const char *name) {
    CfgFunction *functions;
    CfgFunction *function;
    int capacity;

    if (cfg == NULL || p == NULL || name == NULL) return 1;
    if (cfg->function_count == cfg->function_capacity) {
        capacity = cfg->function_capacity ? cfg->function_capacity * 2 : 4;
        functions = (CfgFunction *)realloc(cfg->functions, (size_t)capacity * sizeof(*functions));
        if (functions == NULL) return 1;
        cfg->functions = functions;
        cfg->function_capacity = capacity;
    }
    function = &cfg->functions[cfg->function_count];
    memset(function, 0, sizeof(*function));
    function->tac = p;
    function->name = name;
    ++cfg->function_count;
    if (!build_function(function, p)) {
        free_function(function);
        --cfg->function_count;
        return 1;
    }
    return 0;
}

Cfg *cfg_build(const TacProgram *p, const char *name) {
    Cfg *cfg = (Cfg *)calloc(1, sizeof(*cfg));

    if (cfg == NULL) return NULL;
    if (add_function(cfg, p, name != NULL ? name : "main") != 0) {
        cfg_free(cfg);
        return NULL;
    }
    return cfg;
}

int cfg_add_function(Cfg *cfg, const TacProgram *p, const char *name) {
    return add_function(cfg, p, name);
}

void cfg_free(Cfg *cfg) {
    int index;

    if (cfg == NULL) return;
    for (index = 0; index < cfg->function_count; ++index) free_function(&cfg->functions[index]);
    free(cfg->functions);
    free(cfg);
}

static int invalid(char *message, size_t size, const char *format, ...) {
    if (message != NULL && size > 0) {
        va_list args;

        va_start(args, format);
        vsnprintf(message, size, format, args);
        va_end(args);
    }
    return 0;
}

/* The block that starts at `label`, found by scanning the blocks, so the answer
   does not rely on the table the builder keeps. */
static int scan_label_block(const CfgFunction *function, int label) {
    int index;

    for (index = 0; index < function->block_count; ++index) {
        if (function->blocks[index].label == label) return index;
    }
    return -1;
}

static int validate_function(const CfgFunction *function, char *message, size_t size) {
    const TacProgram *p;
    int index;
    int expected;
    int *predecessors = NULL;
    unsigned char *reachable = NULL;

    if (function->tac == NULL) return invalid(message, size, "a function has no TAC program");
    if (function->name == NULL) return invalid(message, size, "function %d has no name", 0);
    p = function->tac;
    if (p->count == 0) {
        if (function->block_count != 0) {
            return invalid(message, size, "function '%s' has %d blocks for an empty program",
                            function->name, function->block_count);
        }
        return 1;
    }
    if (function->block_count == 0) {
        return invalid(message, size, "function '%s' has no blocks", function->name);
    }
    if (function->blocks[0].first != 0) {
        return invalid(message, size, "function '%s' block %d starts at quad %d, not 0",
                        function->name, 0, function->blocks[0].first);
    }
    expected = 0;
    for (index = 0; index < function->block_count; ++index) {
        const CfgBlock *block = &function->blocks[index];

        if (block->id != index) {
            return invalid(message, size, "function '%s' block %d has id %d", function->name, index,
                           block->id);
        }
        if (block->count <= 0) {
            return invalid(message, size, "function '%s' block %d is empty", function->name, index);
        }
        if (block->first != expected) {
            return invalid(message, size, "function '%s' block %d starts at quad %d, expected %d",
                           function->name, index, block->first, expected);
        }
        expected = block->first + block->count;
        if (block->edge_count < 0 || block->edge_count > 2) {
            return invalid(message, size, "function '%s' block %d has %d successors", function->name,
                           index, block->edge_count);
        }
    }
    if (expected != p->count) {
        return invalid(message, size, "function '%s' blocks cover quads 0..%d of %d", function->name,
                       expected - 1, p->count);
    }

    if (function->label_count != p->label_count) {
        return invalid(message, size, "function '%s' has %d labels, expected %d", function->name,
                       function->label_count, p->label_count);
    }
    for (index = 0; index < function->block_count; ++index) {
        const CfgBlock *block = &function->blocks[index];
        const Quad *first = &p->quads[block->first];

        expected = first->op == LABEL && first->result.kind == OP_LABEL ? first->result.id : -1;
        if (block->label != expected) {
            return invalid(message, size, "function '%s' block %d has label %d, expected %d",
                           function->name, index, block->label, expected);
        }
    }
    for (index = 0; index < function->label_count; ++index) {
        if (function->label_block[index] != scan_label_block(function, index)) {
            return invalid(message, size, "function '%s' maps label %d to block %d", function->name,
                           index, function->label_block[index]);
        }
    }

    for (index = 0; index < function->block_count; ++index) {
        const CfgBlock *block = &function->blocks[index];
        const Quad *last = &p->quads[block->first + block->count - 1];
        int next = index + 1 < function->block_count ? index + 1 : -1;
        int target = last->result.kind == OP_LABEL ? scan_label_block(function, last->result.id) : -1;
        int expected_count;
        int expected_blocks[2];
        int expected_taken[2];
        int edge;

        switch (last->op) {
        case GOTO:
            if (block->terminator != CFG_GOTO) {
                return invalid(message, size, "function '%s' block %d ends in 'goto' but has terminator %d",
                               function->name, index, block->terminator);
            }
            if (target < 0) {
                return invalid(message, size, "function '%s' block %d jumps to label %d, which has no block",
                               function->name, index, last->result.id);
            }
            expected_count = 1;
            expected_blocks[0] = target;
            expected_taken[0] = 1;
            break;
        case IF_TRUE:
        case IF_FALSE: {
            const CfgTerminator conditional = last->op == IF_TRUE ? CFG_TRUE : CFG_FALSE;

            if (block->terminator != conditional) {
                return invalid(message, size,
                               "function '%s' block %d ends in a conditional but has terminator %d",
                               function->name, index, block->terminator);
            }
            if (target < 0) {
                return invalid(message, size,
                               "function '%s' block %d branches to label %d, which has no block",
                               function->name, index, last->result.id);
            }
            expected_count = 0;
            if (target >= 0) {
                expected_blocks[expected_count] = target;
                expected_taken[expected_count++] = 1;
            }
            if (next >= 0) {
                expected_blocks[expected_count] = next;
                expected_taken[expected_count++] = 0;
            }
            break;
        }
        default:
            if (block->terminator != CFG_FALLTHROUGH) {
                return invalid(message, size, "function '%s' block %d falls through but has terminator %d",
                               function->name, index, block->terminator);
            }
            expected_count = next >= 0 ? 1 : 0;
            expected_blocks[0] = next;
            expected_taken[0] = 0;
            break;
        }
        if (block->edge_count != expected_count) {
            return invalid(message, size, "function '%s' block %d has %d successors, expected %d",
                           function->name, index, block->edge_count, expected_count);
        }
        for (edge = 0; edge < expected_count; ++edge) {
            const CfgEdge *successor = &block->edges[edge];

            if (successor->block < 0 || successor->block >= function->block_count) {
                return invalid(message, size, "function '%s' block %d has successor %d",
                               function->name, index, successor->block);
            }
            if (successor->block != expected_blocks[edge] || successor->taken != expected_taken[edge]) {
                return invalid(message, size, "function '%s' block %d successor %d is block %d handover %d",
                               function->name, index, edge, successor->block, successor->taken);
            }
        }
    }

    predecessors = (int *)calloc((size_t)function->block_count, sizeof(*predecessors));
    reachable = (unsigned char *)calloc((size_t)function->block_count, sizeof(*reachable));
    if (predecessors == NULL || reachable == NULL) {
        free(predecessors);
        free(reachable);
        return invalid(message, size, "out of memory while validating '%s'", function->name);
    }
    for (index = 0; index < function->block_count; ++index) {
        const CfgBlock *block = &function->blocks[index];
        int edge;

        for (edge = 0; edge < block->edge_count; ++edge) ++predecessors[block->edges[edge].block];
    }
    for (index = 0; index < function->block_count; ++index) {
        const CfgBlock *block = &function->blocks[index];

        if (block->predecessor_count != predecessors[index]) {
            const int listed = predecessors[index];

            free(predecessors);
            free(reachable);
            return invalid(message, size, "function '%s' block %d has %d predecessors, expected %d",
                           function->name, index, block->predecessor_count, listed);
        }
    }
    for (index = 0; index < function->block_count; ++index) {
        int edge;

        for (edge = 0; edge < function->blocks[index].edge_count; ++edge) {
            --predecessors[function->blocks[index].edges[edge].block];
        }
    }
    for (index = 0; index < function->block_count; ++index) {
        const CfgBlock *block = &function->blocks[index];
        int entry;
        int listed = 0;

        for (entry = 0; entry < block->predecessor_count; ++entry) {
            const int predecessor = block->predecessors[entry];
            int edge;

            if (predecessor < 0 || predecessor >= function->block_count) {
                free(predecessors);
                free(reachable);
                return invalid(message, size, "function '%s' block %d lists predecessor %d",
                               function->name, index, predecessor);
            }
            for (edge = 0; edge < function->blocks[predecessor].edge_count; ++edge) {
                if (function->blocks[predecessor].edges[edge].block == index) break;
            }
            if (edge == function->blocks[predecessor].edge_count) {
                free(predecessors);
                free(reachable);
                return invalid(message, size,
                               "function '%s' block %d lists block %d, which has no edge to it",
                               function->name, index, predecessor);
            }
        }
        for (entry = 0; entry < function->block_count; ++entry) {
            int edge;
            int occurrences = 0;
            int edges = 0;

            for (edge = 0; edge < function->blocks[entry].edge_count; ++edge) {
                if (function->blocks[entry].edges[edge].block == index) ++edges;
            }
            for (edge = 0; edge < block->predecessor_count; ++edge) {
                if (block->predecessors[edge] == entry) ++occurrences;
            }
            if (occurrences != edges) {
                free(predecessors);
                free(reachable);
                return invalid(message, size,
                               "function '%s' block %d lists block %d %d times but has %d edges",
                               function->name, index, entry, occurrences, edges);
            }
            listed += occurrences;
        }
        if (listed != block->predecessor_count) {
            free(predecessors);
            free(reachable);
            return invalid(message, size, "function '%s' block %d lists %d predecessors, expected %d",
                           function->name, index, block->predecessor_count, listed);
        }
    }
    free(predecessors);
    predecessors = NULL;

    reachable[0] = 1;
    {
        int *queue = (int *)malloc((size_t)function->block_count * sizeof(*queue));
        int head = 0;
        int tail = 0;

        if (queue == NULL) {
            free(reachable);
            return invalid(message, size, "out of memory while validating '%s'", function->name);
        }
        queue[tail++] = 0;
        while (head < tail) {
            const CfgBlock *block = &function->blocks[queue[head++]];
            int edge;

            for (edge = 0; edge < block->edge_count; ++edge) {
                const int successor = block->edges[edge].block;

                if (!reachable[successor]) {
                    reachable[successor] = 1;
                    queue[tail++] = successor;
                }
            }
        }
        free(queue);
    }
    for (index = 0; index < function->block_count; ++index) {
        const int computed = reachable[index] != 0;

        if (function->blocks[index].reachable != computed) {
            free(reachable);
            return invalid(message, size, "function '%s' block %d has reachable %d, expected %d",
                           function->name, index, function->blocks[index].reachable, computed);
        }
    }
    free(reachable);
    return 1;
}

int cfg_validate(const Cfg *cfg, char *message, size_t size) {
    int index;

    if (message != NULL && size > 0) message[0] = '\0';
    if (cfg == NULL) return invalid(message, size, "no control-flow graph");
    if (cfg->function_count <= 0) return invalid(message, size, "no function");
    if (cfg->functions == NULL) return invalid(message, size, "no functions array");
    for (index = 0; index < cfg->function_count; ++index) {
        if (!validate_function(&cfg->functions[index], message, size)) return 0;
    }
    return 1;
}

static const char *edge_label(const CfgBlock *block, const CfgEdge *edge) {
    if (block->terminator == CFG_GOTO) return "goto";
    if (block->terminator == CFG_TRUE) return edge->taken ? "true" : "false";
    if (block->terminator == CFG_FALSE) return edge->taken ? "false" : "true";
    return "fallthrough";
}

static int write_block_label(FILE *out, const CfgFunction *function, const CfgBlock *block) {
    const TacProgram *p = function->tac;
    size_t total = 32;
    size_t used = 0;
    char *text;
    int index;

    for (index = 0; index < block->count; ++index) {
        total += tac_format_quad(&p->quads[block->first + index], NULL, 0) + 2;
    }
    text = (char *)malloc(total);
    if (text == NULL) return 0;
    used += (size_t)snprintf(text + used, total - used, "B%d:", block->id);
    for (index = 0; index < block->count; ++index) {
        const Quad *quad = &p->quads[block->first + index];
        const size_t needed = tac_format_quad(quad, NULL, 0);

        used += (size_t)snprintf(text + used, total - used, "\\l");
        tac_format_quad(quad, text + used, total - used);
        used += needed;
    }
    used += (size_t)snprintf(text + used, total - used, "\\l");
    fputs(text, out);
    free(text);
    return 1;
}

int cfg_dump_dot(const Cfg *cfg, FILE *out) {
    int function_index;

    if (cfg == NULL || out == NULL) return 1;
    fputs("digraph upl {\n", out);
    fputs("    node [shape=box, fontname=\"monospace\", fontsize=10];\n", out);
    for (function_index = 0; function_index < cfg->function_count; ++function_index) {
        const CfgFunction *function = &cfg->functions[function_index];
        int index;

        fprintf(out, "    subgraph cluster_%d {\n", function_index);
        fprintf(out, "        label=\"%s\";\n", function->name);
        for (index = 0; index < function->block_count; ++index) {
            const CfgBlock *block = &function->blocks[index];

            fprintf(out, "        f%db%d [label=\"", function_index, block->id);
            if (!write_block_label(out, function, block)) return 1;
            fputs("\"", out);
            if (!block->reachable) fputs(", style=dashed", out);
            fputs("];\n", out);
        }
        for (index = 0; index < function->block_count; ++index) {
            const CfgBlock *block = &function->blocks[index];
            int edge;

            for (edge = 0; edge < block->edge_count; ++edge) {
                fprintf(out, "        f%db%d -> f%db%d [label=\"%s\"];\n", function_index, block->id,
                        function_index, block->edges[edge].block, edge_label(block, &block->edges[edge]));
            }
        }
        fputs("    }\n", out);
    }
    fputs("}\n", out);
    return 0;
}
