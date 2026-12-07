#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Label {
    const char *name;
    size_t address;
    struct Label *next;
} Label;

typedef struct Instruction
{
    enum
    {
        INSTRUCTION_PUSH,
        INSTRUCTION_POP,
        INSTRUCTION_PRINT,
        INSTRUCTION_CALL,
        INSTRUCTION_RET,
        INSTRUCTION_HALT
    } instruction;
    unsigned char operands[4];
} Instruction;

typedef struct Ast {
    Instruction *instructions;
    size_t instruction_count;
} Ast;

typedef struct Stack {
    uint32_t *data;
    size_t size;
    size_t capacity;
    uint32_t last_popped;
    bool has_popped;
    size_t resume;
    struct Stack *caller;
} Stack;

static bool identifier(const char *name)
{
    const char *letters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_";
    return *name && strchr(letters, *name) &&
           name[strspn(name, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789")] == '\0';
}

static Label *lookup(Label *labels, const char *name)
{
    for (; labels; labels = labels->next)
        if (strcmp(labels->name, name) == 0)
            return labels;
    return nullptr;
}

// The first pass records instruction indices; the second emits resolved operands.
static bool assemble(char *source, Ast *ast)
{
    const char *ws = " \t\r\n\v\f";
    Label *labels = nullptr;
    bool ok = false;
    char *definitions = strdup(source);
    if (!definitions) {
        perror("Failed to copy source");
        return false;
    }
    for (int pass = 0; pass < 2; ++pass) {
        size_t pc = 0;
        for (char *word = strtok(pass ? source : definitions, ws); word;
             word = strtok(nullptr, ws)) {
            size_t len = strlen(word);
            if (word[len - 1] == ':') {
                word[len - 1] = '\0';
                if (!identifier(word)) {
                    fprintf(stderr, "basic_03.asm: invalid label '%s'\n", word);
                    goto done;
                }
                if (!pass) {
                    if (lookup(labels, word)) {
                        fprintf(stderr, "basic_03.asm: duplicate label '%s'\n", word);
                        goto done;
                    }
                    Label *entry = malloc(sizeof *entry);
                    if (!entry) {
                        perror("Failed to allocate label");
                        goto done;
                    }
                    *entry = (Label){word, pc, labels};
                    labels = entry;
                }
                continue;
            }

            Instruction inst = {0};
            uint32_t operand = 0;
            if (strcmp(word, "push") == 0) {
                char *arg = strtok(nullptr, ws);
                if (!arg || arg[strspn(arg, "0123456789")]) {
                    fprintf(stderr, "basic_03.asm: expected a number after 'push'\n");
                    goto done;
                }
                errno = 0;
                unsigned long value = strtoul(arg, nullptr, 10);
                if (errno == ERANGE || value > UINT32_MAX) {
                    fprintf(stderr, "basic_03.asm: operand '%s' exceeds 32 bits\n", arg);
                    goto done;
                }
                inst.instruction = INSTRUCTION_PUSH;
                operand = (uint32_t)value;
            } else if (strcmp(word, "call") == 0) {
                char *arg = strtok(nullptr, ws);
                if (!arg || !identifier(arg)) {
                    fprintf(stderr, "basic_03.asm: expected a label after 'call'\n");
                    goto done;
                }
                inst.instruction = INSTRUCTION_CALL;
                if (pass) {
                    Label *target = lookup(labels, arg);
                    if (!target || target->address >= ast->instruction_count || target->address > UINT32_MAX) {
                        fprintf(stderr, "basic_03.asm: invalid call target '%s'\n", arg);
                        goto done;
                    }
                    operand = (uint32_t)target->address;
                }
            } else if (strcmp(word, "pop") == 0) {
                inst.instruction = INSTRUCTION_POP;
            } else if (strcmp(word, "print") == 0) {
                inst.instruction = INSTRUCTION_PRINT;
            } else if (strcmp(word, "ret") == 0) {
                inst.instruction = INSTRUCTION_RET;
            } else if (strcmp(word, "halt") == 0) {
                inst.instruction = INSTRUCTION_HALT;
            } else {
                fprintf(stderr, "basic_03.asm: unknown instruction '%s'\n", word);
                goto done;
            }
            if (pass) {
                for (size_t i = 0; i < sizeof inst.operands; ++i)
                    inst.operands[i] = (unsigned char)(operand >> (8 * i));
                ast->instructions[pc] = inst;
            }
            ++pc;
        }
        if (!pass && pc) {
            ast->instruction_count = pc;
            ast->instructions = calloc(pc, sizeof *ast->instructions);
            if (!ast->instructions) {
                perror("Failed to allocate instructions");
                goto done;
            }
        }
    }
    ok = true;
done:
    while (labels) {
        Label *next = labels->next;
        free(labels);
        labels = next;
    }
    free(definitions);
    return ok;
}

int main(void)
{
    // Open the basic_03.asm file for reading
    //
    FILE *stack_asm = fopen("basic_03.asm", "r");
    if (stack_asm == nullptr) {
        perror("Failed to open basic_03.asm");
        return 1;
    }

    // Read the contents of the file into a buffer
    //
    fseek(stack_asm, 0, SEEK_END);
    long file_size = ftell(stack_asm);
    fseek(stack_asm, 0, SEEK_SET);
    char *buffer = malloc(file_size + 1);
    if (buffer == nullptr) {
        perror("Failed to allocate memory");
        fclose(stack_asm);
        return 1;
    }
    fread(buffer, 1, file_size, stack_asm);
    buffer[file_size] = '\0'; // Null-terminate the string
    fclose(stack_asm);

    // Lexical analysis
    //
    // Strip comments before splitting on whitespace.
    for (char *p = buffer; (p = strchr(p, ';')) != nullptr; ) {
        size_t length = strcspn(p, "\r\n");
        memset(p, ' ', length);
        p += length;
    }

    Ast ast = {0};
    int status = assemble(buffer, &ast) ? EXIT_SUCCESS : EXIT_FAILURE;
    free(buffer);

    // AST to binary
    //
    if (status == EXIT_SUCCESS) {
        FILE *stack_bin = fopen("stack.bin", "wb");
        if (stack_bin == nullptr) {
            perror("Failed to open stack.bin");
            status = EXIT_FAILURE;
        } else {
            for (size_t i = 0; i < ast.instruction_count; ++i) {
                Instruction *instruction = &ast.instructions[i];
                fwrite(&instruction->instruction, sizeof instruction->instruction,
                       1, stack_bin);
                fwrite(instruction->operands, sizeof instruction->operands, 1,
                       stack_bin);
            }
            fclose(stack_bin);
        }
    }

    // Read binary
    //
    FILE *stack_bin = status == EXIT_SUCCESS ? fopen("stack.bin", "rb") : nullptr;
    if (status == EXIT_SUCCESS && stack_bin == nullptr) {
        perror("Failed to open stack.bin");
        status = EXIT_FAILURE;
    }

    // Execute the binary instructions and maintain a stack
    for (size_t i = 0; status == EXIT_SUCCESS && i < ast.instruction_count; ++i) {
        Instruction *inst = &ast.instructions[i];
        if (fread(&inst->instruction, sizeof inst->instruction, 1, stack_bin) != 1 ||
            fread(inst->operands, sizeof inst->operands, 1, stack_bin) != 1) {
            if (ferror(stack_bin))
                perror("Failed to read stack.bin");
            else
                fprintf(stderr, "stack.bin: truncated instruction\n");
            status = EXIT_FAILURE;
            break;
        }

    }
    if (stack_bin != nullptr)
        fclose(stack_bin);

    Stack root = {0};
    Stack *page = &root;
    size_t pc = 0;
    while (status == EXIT_SUCCESS && pc < ast.instruction_count) {
        Instruction inst = ast.instructions[pc++];
        uint32_t value = 0;
        for (size_t i = 0; i < sizeof inst.operands; ++i)
            value |= (uint32_t)inst.operands[i] << (8 * i);

        switch (inst.instruction) {
        case INSTRUCTION_CALL: {
            if (value >= ast.instruction_count) {
                fprintf(stderr, "stack.bin: call target out of range\n");
                status = EXIT_FAILURE;
                break;
            }
            Stack *child = calloc(1, sizeof *child);
            if (!child) {
                perror("Failed to allocate stack page");
                status = EXIT_FAILURE;
                break;
            }
            child->caller = page;
            child->resume = pc;
            page = child;
            pc = value;
            break;
        }
        case INSTRUCTION_RET: {
            if (!page->caller) {
                fprintf(stderr, "stack.bin: ret without call\n");
                status = EXIT_FAILURE;
                break;
            }
            Stack *caller = page->caller;
            pc = page->resume;
            free(page->data);
            free(page);
            page = caller;
            break;
        }
        case INSTRUCTION_HALT:
            goto finished;
        case INSTRUCTION_PUSH: {
            if (page->size == page->capacity) {
                if (page->capacity > SIZE_MAX / sizeof *page->data / 2) {
                    fprintf(stderr, "stack.bin: stack too large\n");
                    status = EXIT_FAILURE;
                    break;
                }

                size_t capacity = page->capacity == 0 ? 16 : page->capacity * 2;
                uint32_t *data = realloc(page->data, capacity * sizeof *data);
                if (data == nullptr) {
                    perror("Failed to grow stack");
                    status = EXIT_FAILURE;
                    break;
                }
                page->data = data;
                page->capacity = capacity;
            }

            page->data[page->size++] = value;
            break;
        }
        case INSTRUCTION_POP:
            if (page->size == 0) {
                fprintf(stderr, "stack.bin: pop on empty stack\n");
                status = EXIT_FAILURE;
                break;
            }
            page->last_popped = page->data[--page->size];
            page->has_popped = true;
            break;

        case INSTRUCTION_PRINT:
            if (!page->has_popped) {
                fprintf(stderr, "stack.bin: print before first pop\n");
                status = EXIT_FAILURE;
            } else if (printf("%lu\n", (unsigned long)page->last_popped) < 0) {
                perror("Failed to print value");
                status = EXIT_FAILURE;
            }
            break;

        default:
            fprintf(stderr, "stack.bin: unknown opcode %u\n",
                    (unsigned)inst.instruction);
            status = EXIT_FAILURE;
            break;
        }
    }

    if (status == EXIT_SUCCESS && page != &root) {
        fprintf(stderr, "stack.bin: reached end of routine without ret\n");
        status = EXIT_FAILURE;
    }
finished:
    while (page != &root) {
        Stack *caller = page->caller;
        free(page->data);
        free(page);
        page = caller;
    }
    free(root.data);
    free(ast.instructions);
    return status;
}
