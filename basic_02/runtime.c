#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

// Must match the opcode values in compiler.c.
enum { OP_PUSH, OP_POP, OP_PRINT, OP_CALL, OP_RET, OP_HALT };
enum { INSTRUCTION_SIZE = 8 };

typedef struct Value {
    uint32_t number;
    struct Value *next;
} Value;

typedef struct Frame {
    Value *top;
    uint32_t last_popped;
    int has_popped;
    size_t return_pc;
    struct Frame *caller;
} Frame;

static uint32_t read_u32_le(const uint8_t *p)
{
    return (uint32_t)p[0]
         | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

static void clear_stack(Frame *frame)
{
    while (frame->top) {
        Value *value = frame->top;
        frame->top = value->next;
        free(value);
    }
}

static int execute(const uint8_t *code, size_t size)
{
    if (size % INSTRUCTION_SIZE != 0) {
        fprintf(stderr, "Truncated bytecode: %zu trailing byte(s)\n",
                size % INSTRUCTION_SIZE);
        return EXIT_FAILURE;
    }

    const size_t count = size / INSTRUCTION_SIZE;
    Frame root = {0};
    Frame *frame = &root;
    size_t pc = 0;
    int status = EXIT_FAILURE;

    while (pc < count) {
        const size_t at = pc++;
        const uint8_t *inst = code + at * INSTRUCTION_SIZE;
        const uint32_t opcode = read_u32_le(inst);
        const uint32_t operand = read_u32_le(inst + 4);

        switch (opcode) {
        case OP_PUSH: {
            Value *value = malloc(sizeof *value);
            if (!value) {
                perror("push");
                goto done;
            }
            *value = (Value){ .number = operand, .next = frame->top };
            frame->top = value;
            break;
        }

        case OP_POP: {
            Value *value = frame->top;
            if (!value) {
                fprintf(stderr, "Instruction %zu: pop on empty stack\n", at);
                goto done;
            }
            frame->last_popped = value->number;
            frame->has_popped = 1;
            frame->top = value->next;
            free(value);
            break;
        }

        case OP_PRINT:
            if (!frame->has_popped) {
                fprintf(stderr, "Instruction %zu: print before pop\n", at);
                goto done;
            }
            if (printf("%" PRIu32 "\n", frame->last_popped) < 0) {
                perror("print");
                goto done;
            }
            break;

        case OP_CALL: {
            if (operand >= count) {
                fprintf(stderr, "Instruction %zu: invalid call target %" PRIu32 "\n",
                        at, operand);
                goto done;
            }
            Frame *callee = malloc(sizeof *callee);
            if (!callee) {
                perror("call");
                goto done;
            }
            // The caller keeps its stack and remembered value.
            *callee = (Frame){ .return_pc = pc, .caller = frame };
            frame = callee;
            pc = operand;
            break;
        }

        case OP_RET: {
            if (!frame->caller) {
                fprintf(stderr, "Instruction %zu: ret without call\n", at);
                goto done;
            }
            Frame *caller = frame->caller;
            pc = frame->return_pc;
            clear_stack(frame);
            free(frame);
            frame = caller;
            break;
        }

        case OP_HALT:
            status = EXIT_SUCCESS;
            goto done;

        default:
            fprintf(stderr, "Instruction %zu: unknown opcode %" PRIu32 "\n",
                    at, opcode);
            goto done;
        }
    }

    if (frame == &root)
        status = EXIT_SUCCESS;
    else
        fprintf(stderr, "Reached end of bytecode without ret\n");

done:
    while (frame != &root) {
        Frame *caller = frame->caller;
        clear_stack(frame);
        free(frame);
        frame = caller;
    }
    clear_stack(&root);
    return status;
}

int main(int argc, char **argv)
{
    if (argc > 2) {
        fprintf(stderr, "Usage: %s [program.bin]\n", argv[0]);
        return EXIT_FAILURE;
    }

    const char *path = argc == 2 ? argv[1] : "basic_02.bin";
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        perror(path);
        return EXIT_FAILURE;
    }

    uint8_t *buffer = NULL;
    int status = EXIT_FAILURE;

    if (fseek(fp, 0, SEEK_END) != 0) {
        perror(path);
        goto done;
    }
    long end = ftell(fp);
    if (end < 0 || (uintmax_t)end > SIZE_MAX) {
        fprintf(stderr, "%s: cannot determine a usable file size\n", path);
        goto done;
    }
    if (fseek(fp, 0, SEEK_SET) != 0) {
        perror(path);
        goto done;
    }

    size_t size = (size_t)end;
    if (size != 0) {
        buffer = malloc(size);
        if (!buffer) {
            perror("Allocating bytecode");
            goto done;
        }
        if (fread(buffer, 1, size, fp) != size) {
            fprintf(stderr, "%s: could not read complete bytecode\n", path);
            goto done;
        }
    }

    status = execute(buffer, size);

done:
    free(buffer);
    fclose(fp);
    return status;
}