#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Token {
    enum { TOKEN_PUSH, TOKEN_POP, TOKEN_PRINT, TOKEN_NUMBER } type;
    char *value;
    struct Token *next;
} Token;

typedef struct Instruction
{
    enum
    {
        INSTRUCTION_PUSH,
        INSTRUCTION_POP,
        INSTRUCTION_PRINT
    } instruction;
    unsigned char operands[4];
} Instruction;

typedef struct Ast {
    Instruction *instructions;
    size_t instruction_count;
} Ast;

typedef struct Stack {
    int *data;
    size_t size;
    size_t capacity;
} Stack;

int main(void)
{
    // Open the stack.asm file for reading
    //
    FILE *stack_asm = fopen("stack.asm", "r");
    if (stack_asm == nullptr) {
        perror("Failed to open stack.asm");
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

    Token *tokens = nullptr;
    Token **tail = &tokens;
    int status = EXIT_SUCCESS;
    const char *whitespace = " \t\r\n\v\f";

    for (char *word = strtok(buffer, whitespace); word != nullptr;
         word = strtok(nullptr, whitespace)) {
        Token token = { .value = word, .next = nullptr };

        if (strcmp(word, "push") == 0) {
            token.type = TOKEN_PUSH;
        } else if (strcmp(word, "pop") == 0) {
            token.type = TOKEN_POP;
        } else if (strcmp(word, "print") == 0) {
            token.type = TOKEN_PRINT;
        } else if (word[strspn(word, "0123456789")] == '\0') {
            token.type = TOKEN_NUMBER;
        } else {
            fprintf(stderr, "stack.asm: unknown token '%s'\n", word);
            status = EXIT_FAILURE;
            break;
        }

        Token *node = malloc(sizeof *node);
        if (node == nullptr) {
            perror("Failed to allocate token");
            status = EXIT_FAILURE;
            break;
        }
        *node = token;
        *tail = node;
        tail = &node->next;
         }

    // Create an AST from the tokens
    Ast ast = { .instructions = nullptr, .instruction_count = 0 };

    if (status == EXIT_SUCCESS) {
        size_t count = 0;
        for (const Token *t = tokens; t != nullptr; t = t->next) {
            if (t->type != TOKEN_NUMBER)
                ++count;
        }

        if (count != 0) {
            ast.instructions = calloc(count, sizeof *ast.instructions);
            if (ast.instructions == nullptr) {
                perror("Failed to allocate instructions");
                status = EXIT_FAILURE;
            }
        }
    }

    for (const Token *t = tokens; status == EXIT_SUCCESS && t != nullptr;
         t = t->next) {
        Instruction instruction = {0};

        switch (t->type) {
        case TOKEN_PUSH: {
            t = t->next;
            if (t == nullptr || t->type != TOKEN_NUMBER) {
                fprintf(stderr, "stack.asm: expected a number after 'push'\n");
                status = EXIT_FAILURE;
                break;
            }

            errno = 0;
            unsigned long value = strtoul(t->value, nullptr, 10);
            if (errno == ERANGE || value > UINT32_MAX) {
                fprintf(stderr, "stack.asm: operand '%s' exceeds 32 bits\n",
                        t->value);
                status = EXIT_FAILURE;
                break;
            }

            instruction.instruction = INSTRUCTION_PUSH;
            for (size_t i = 0; i < sizeof instruction.operands; ++i) {
                instruction.operands[i] = (unsigned char)(value & 0xffu);
                value >>= 8;
            }
            break;
        }
        case TOKEN_POP:
            instruction.instruction = INSTRUCTION_POP;
            break;
        case TOKEN_PRINT:
            instruction.instruction = INSTRUCTION_PRINT;
            break;
        case TOKEN_NUMBER:
            fprintf(stderr, "stack.asm: expected an instruction, found '%s'\n",
                    t->value);
            status = EXIT_FAILURE;
            break;
        }

        if (status != EXIT_SUCCESS)
            break;
        ast.instructions[ast.instruction_count++] = instruction;
    }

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
    FILE *stack_bin = fopen("stack.bin", "rb");
    if (stack_bin == nullptr) {
        perror("Failed to open stack.bin");
        status = EXIT_FAILURE;
    }

    // Execute the binary instructions and maintain a stack
    Stack stack = {0};
    uint32_t last_popped = 0;
    bool has_popped = false;

    while (status == EXIT_SUCCESS) {
        Instruction inst;
        size_t n = fread(&inst.instruction, 1, sizeof inst.instruction, stack_bin);
        if (n == 0 && feof(stack_bin) && !ferror(stack_bin))
            break;

        if (n != sizeof inst.instruction ||
            fread(inst.operands, 1, sizeof inst.operands, stack_bin) != sizeof inst.operands) {
            if (ferror(stack_bin))
                perror("Failed to read stack.bin");
            else
                fprintf(stderr, "stack.bin: truncated instruction\n");
            status = EXIT_FAILURE;
            break;
        }

        switch (inst.instruction) {
        case INSTRUCTION_PUSH: {
            if (stack.size == stack.capacity) {
                if (stack.capacity > SIZE_MAX / sizeof *stack.data / 2) {
                    fprintf(stderr, "stack.bin: stack too large\n");
                    status = EXIT_FAILURE;
                    break;
                }

                size_t capacity = stack.capacity == 0 ? 16 : stack.capacity * 2;
                uint32_t *data = realloc(stack.data, capacity * sizeof *data);
                if (data == nullptr) {
                    perror("Failed to grow stack");
                    status = EXIT_FAILURE;
                    break;
                }
                stack.data = data;
                stack.capacity = capacity;
            }

            uint32_t value = 0;
            for (size_t i = 0; i < sizeof inst.operands; ++i)
                value |= (uint32_t)inst.operands[i] << (8 * i);
            stack.data[stack.size++] = value;
            break;
        }
        case INSTRUCTION_POP:
            if (stack.size == 0) {
                fprintf(stderr, "stack.bin: pop on empty stack\n");
                status = EXIT_FAILURE;
                break;
            }
            last_popped = stack.data[--stack.size];
            has_popped = true;
            break;

        case INSTRUCTION_PRINT:
            if (!has_popped) {
                fprintf(stderr, "stack.bin: print before first pop\n");
                status = EXIT_FAILURE;
            } else if (printf("%lu\n", (unsigned long)last_popped) < 0) {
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

    if (stack_bin != nullptr)
        fclose(stack_bin);
    free(stack.data);
    free(ast.instructions);
    while (tokens != nullptr) {
        Token *next = tokens->next;
        free(tokens);
        tokens = next;
    }
    free(buffer);
}
