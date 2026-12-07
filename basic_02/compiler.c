#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Token
{
    enum
    {
        INSTRUCTION,
        OPERAND,
        LABEL,
        DIRECTIVE,
        COMMENT,
        END_OF_FILE
    } type;

    char *value;
    size_t length;
} Token_t;

typedef struct Instruction
{
    char *mnemonic;
    char **operands;
    size_t operand_count;
} Instruction_t;

typedef struct {
    const Token_t *head;      // INSTRUCTION, LABEL, or DIRECTIVE
    const Token_t *operands;  // First operand, or NULL if none
    size_t operand_count;
} Statement_t;

typedef struct {
    Statement_t *statements;
    size_t count;
} Program_t;

typedef struct {
    const Token_t *name;
    size_t pc;
} BinaryLabel;

enum { OP_PUSH, OP_POP, OP_PRINT, OP_CALL, OP_RET, OP_HALT };

static int token_equals(const Token_t *t, const char *text, size_t length)
{
    return t->length == length && memcmp(t->value, text, length) == 0;
}

static size_t find_label(const BinaryLabel *labels, size_t count,
                         const Token_t *name)
{
    for (size_t i = 0; i < count; ++i) {
        if (token_equals(labels[i].name, name->value, name->length))
            return i;
    }
    return count;
}

static int parse_u32(const Token_t *t, uint32_t *out)
{
    uint32_t value = 0;
    if (!t->length)
        return 0;

    for (size_t i = 0; i < t->length; ++i) {
        char c = t->value[i];
        if (c < '0' || c > '9')
            return 0;
        uint32_t digit = (uint32_t)(c - '0');
        if (value > (UINT32_MAX - digit) / 10)
            return 0;
        value = value * 10 + digit;
    }
    *out = value;
    return 1;
}

static void store_u32_le(uint8_t *dst, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        dst[i] = (uint8_t)(value >> (8 * i));
}

static int write_program(const Program_t *program, const char *path)
{
    static const char *const names[] = {
        [OP_PUSH] = "push", [OP_POP] = "pop", [OP_PRINT] = "print",
        [OP_CALL] = "call", [OP_RET] = "ret", [OP_HALT] = "halt"
    };
    const size_t opcode_count = sizeof names / sizeof names[0];

    BinaryLabel *labels = NULL;
    uint8_t (*code)[8] = NULL;
    size_t label_count = 0, instruction_count = 0, pc = 0;
    int ok = 0;

    if (program->count) {
        labels = calloc(program->count, sizeof *labels);
        if (!labels) {
            perror("Allocating labels");
            goto done;
        }
    }

    // Pass 1: a label names the next instruction; it emits no bytes.
    for (size_t i = 0; i < program->count; ++i) {
        const Token_t *head = program->statements[i].head;
        if (head->type == LABEL) {
            if (find_label(labels, label_count, head) != label_count) {
                fprintf(stderr, "Duplicate label: %.*s\n",
                        (int)head->length, head->value);
                goto done;
            }
            labels[label_count++] = (BinaryLabel){head, instruction_count};
        } else if (head->type == INSTRUCTION) {
            ++instruction_count;
        } else {
            fprintf(stderr, "Unsupported directive: %.*s\n",
                    (int)head->length, head->value);
            goto done;
        }
    }

    if (instruction_count) {
        code = calloc(instruction_count, sizeof *code);
        if (!code) {
            perror("Allocating bytecode");
            goto done;
        }
    }

    // Pass 2: validate operands and encode instructions.
    for (size_t i = 0; i < program->count; ++i) {
        const Statement_t *s = &program->statements[i];
        if (s->head->type == LABEL)
            continue;

        size_t op = 0;
        while (op < opcode_count &&
               !token_equals(s->head, names[op], strlen(names[op])))
            ++op;

        if (op == opcode_count) {
            fprintf(stderr, "Unknown instruction: %.*s\n",
                    (int)s->head->length, s->head->value);
            goto done;
        }

        size_t expected = (op == OP_PUSH || op == OP_CALL) ? 1 : 0;
        if (s->operand_count != expected) {
            fprintf(stderr, "%s expects %zu operand(s), got %zu\n",
                    names[op], expected, s->operand_count);
            goto done;
        }

        uint32_t operand = 0;
        if (op == OP_PUSH && !parse_u32(s->operands, &operand)) {
            fprintf(stderr, "push expects an unsigned 32-bit decimal integer\n");
            goto done;
        }
        if (op == OP_CALL) {
            size_t j = find_label(labels, label_count, s->operands);
            if (j == label_count || labels[j].pc >= instruction_count ||
                labels[j].pc > UINT32_MAX) {
                fprintf(stderr, "Invalid call target: %.*s\n",
                        (int)s->operands->length, s->operands->value);
                goto done;
            }
            operand = (uint32_t)labels[j].pc;
        }

        store_u32_le(code[pc], (uint32_t)op);
        store_u32_le(code[pc] + 4, operand);
        ++pc;
    }

    // Only open the output after the entire program has been validated.
    FILE *out = fopen(path, "wb");
    if (!out) {
        perror(path);
        goto done;
    }
    ok = 1;
    if (pc && fwrite(code, sizeof *code, pc, out) != pc) {
        perror(path);
        ok = 0;
    }
    if (fclose(out) != 0) {
        perror(path);
        ok = 0;
    }

done:
    free(code);
    free(labels);
    return ok;
}

static Token_t *tokenize(const char *source)
{
    Token_t *tokens = NULL;
    size_t count = 0, capacity = 0;
    int at_statement_start = 1;
    const char *p = source;

    for (;;) {
        while (isspace((unsigned char)*p)) {
            if (*p == '\n' || *p == '\r')
                at_statement_start = 1;
            ++p;
        }

        Token_t token = { .value = p };

        if (*p == '\0') {
            token.type = END_OF_FILE;
        } else if (*p == ';') {
            token.type = COMMENT;
            while (*p && *p != '\n' && *p != '\r')
                ++p;
            token.length = (size_t)(p - token.value);
        } else {
            while (*p && !isspace((unsigned char)*p) &&
                   *p != ';' && *p != ':')
                ++p;
            token.length = (size_t)(p - token.value);

            if (*p == ':') {
                if (!at_statement_start || token.length == 0) {
                    fprintf(stderr, "Unexpected ':' at byte %zu\n",
                            (size_t)(p - source));
                    free(tokens);
                    return NULL;
                }
                token.type = LABEL;
                ++p;  // Consume ':' but exclude it from the label name.
                // A statement may follow the label on the same line.
            } else if (at_statement_start) {
                token.type = (*token.value == '.') ? DIRECTIVE : INSTRUCTION;
                at_statement_start = 0;
            } else {
                token.type = OPERAND;
            }
        }

        if (count == capacity) {
            if (capacity > SIZE_MAX / sizeof *tokens / 2) {
                free(tokens);
                return NULL;
            }
            size_t next = capacity ? capacity * 2 : 16;
            Token_t *grown = realloc(tokens, next * sizeof *tokens);
            if (!grown) {
                free(tokens);
                return NULL;
            }
            tokens = grown;
            capacity = next;
        }

        tokens[count++] = token;
        if (token.type == END_OF_FILE)
            return tokens;
    }
}

static int parse_program(const Token_t *tokens, Program_t *out)
{
    *out = (Program_t){0};

    // Count statement heads so the tree needs only one allocation.
    size_t count = 0;
    for (const Token_t *t = tokens; t->type != END_OF_FILE; ++t) {
        if (t->type == INSTRUCTION || t->type == LABEL || t->type == DIRECTIVE)
            ++count;
    }

    Statement_t *statements = count ? calloc(count, sizeof *statements) : NULL;
    if (count && !statements) {
        perror("Allocating statements");
        return 0;
    }

    size_t used = 0;
    const Token_t *t = tokens;
    while (t->type != END_OF_FILE) {
        if (t->type == COMMENT) {
            ++t;
            continue;
        }

        if (t->type != INSTRUCTION && t->type != DIRECTIVE && t->type != LABEL) {
            fprintf(stderr, "Expected a statement, found '%.*s'\n",
                    (int)t->length, t->value);
            free(statements);
            return 0;
        }

        Statement_t *stmt = &statements[used++];
        stmt->head = t++;

        if (stmt->head->type != LABEL && t->type == OPERAND) {
            stmt->operands = t;
            do {
                ++stmt->operand_count;
                ++t;
            } while (t->type == OPERAND);
        }
    }

    *out = (Program_t){ .statements = statements, .count = used };
    return 1;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "Usage: %s <source.asm>\n", argv[0]);
        return EXIT_FAILURE;
    }

    const char *filename = argv[1];

    // Open the file and read its contents
    // into a buffer for processing.
    //
    FILE *fp = fopen(filename, "r");
    if (!fp) {
        perror("Failed to open source file");
        return EXIT_FAILURE;
    }

    fseek(fp, 0, SEEK_END);
    long file_size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    char *buffer = malloc(file_size + 1);
    if (!buffer)
    {
        perror("Failed to allocate memory");
        fclose(fp);
        return EXIT_FAILURE;
    }

    fread(buffer, 1, file_size, fp);
    buffer[file_size] = '\0'; // Null-terminate the string

    fclose(fp);

    // Tokenize the source code
    //
    Token_t *tokens = tokenize(buffer);
    if (!tokens) {
        fprintf(stderr, "Tokenization failed\n");
        free(buffer);
        return EXIT_FAILURE;
    }

    // Parse the tokens into a tree of instructions
    //
    Program_t program;
    if (!parse_program(tokens, &program)) {
        free(tokens);
        free(buffer);
        return EXIT_FAILURE;
    }

    // Write program as binary to filesystem
    //
    int ok = write_program(&program, "basic_02.bin");

    free(program.statements);
    free(tokens);
    free(buffer);
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
