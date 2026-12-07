#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct segment_header
{
    const char* source;
    const char* name;
    size_t offset;
    size_t size;
} segment_header_t;

typedef struct segment_headers
{
    segment_header_t* headers;
    size_t count;
} segment_headers_t;

typedef enum
{
    TOK_SEGMENT, // The name in "segment .rodata" or "segment .text"
    TOK_IDENTIFIER, // Mnemonic, directive, variable name, or label name
    TOK_INTEGER, // Unsigned decimal literal
    TOK_COMMA,
    TOK_COLON,
    TOK_EOF
} TokenKind_t;

typedef struct Token
{
    TokenKind_t kind;
    const char* text; // Source slice, not necessarily null-terminated
    size_t length;
    size_t line; // 1-based
    size_t segment; // Index of owning TOK_SEGMENT; SIZE_MAX for EOF
} Token_t;

typedef struct
{
    const Token_t* name;
    size_t address; // Byte offset in program
    size_t segment_end; // An end-of-segment label is not a valid target
    int is_code;
} AsmSymbol;

enum { ASM_PUSH, ASM_POP, ASM_PRINT, ASM_CALL, ASM_RET, ASM_HALT };

/**
 * @brief   Detects overlapping segments in segment_headers_t
 *          structure. Crashes the program if overlapping segments
 *          are found.
 *
 * @param   {segment_headers_t} headers - The segment headers to check for overlaps.
 *
 * @return  {void}
 */
static void segments_detect_overlaps(const segment_headers_t* headers)
{
    for (size_t i = 0; i < headers->count; ++i)
    {
        const segment_header_t* seg1 = &headers->headers[i];
        size_t seg1_start = seg1->offset;
        size_t seg1_end = seg1->offset + seg1->size;

        for (size_t j = i + 1; j < headers->count; ++j)
        {
            const segment_header_t* seg2 = &headers->headers[j];
            size_t seg2_start = seg2->offset;
            size_t seg2_end = seg2->offset + seg2->size;

            if ((seg1_start < seg2_end) && (seg2_start < seg1_end))
            {
                fprintf(stderr, "Error: Overlapping segments detected:\n");
                fprintf(stderr, "Segment '%s' (offset: %zu, size: %zu)\n",
                        seg1->name, seg1->offset, seg1->size);
                fprintf(stderr, "Segment '%s' (offset: %zu, size: %zu)\n",
                        seg2->name, seg2->offset, seg2->size);
                exit(EXIT_FAILURE);
            }
        }
    }
}

/**
 * @brief   Reads the contents of a file into a buffer.
 *
 * @param   {const char*} filename - The name of the file to read.
 *
 * @return  {char*} - A pointer to the buffer containing the file contents.
 */
static char* read_file(const char* filename)
{
    FILE* file = fopen(filename, "rb");
    if (!file)
    {
        perror(filename);
        exit(EXIT_FAILURE);
    }

    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fseek(file, 0, SEEK_SET);

    char* buffer = malloc(size + 1);
    if (!buffer)
    {
        perror("Allocating buffer");
        fclose(file);
        exit(EXIT_FAILURE);
    }

    fread(buffer, 1, size, file);
    buffer[size] = '\0'; // Null-terminate the buffer
    fclose(file);

    return buffer;
}

static int identifier_start(char c)
{
    return c == '_' || isalpha((unsigned char)c);
}

static int identifier_part(char c)
{
    return identifier_start(c) || isdigit((unsigned char)c);
}

static Token_t* tokenize(const char* source)
{
    Token_t* tokens = NULL;
    size_t count = 0, capacity = 0;
    size_t segment = SIZE_MAX, line = 1;
    int at_line_start = 1;
    const char* p = source;

    for (;;)
    {
        if (*p == '\r' || *p == '\n')
        {
            if (*p == '\r' && p[1] == '\n')
                ++p;
            ++p;
            ++line;
            at_line_start = 1;
            continue;
        }
        if (*p == ' ' || *p == '\t')
        {
            ++p;
            continue;
        }
        if (*p == ';')
        {
            p += strcspn(p, "\r\n");
            continue;
        }

        Token_t token = {.text = p, .line = line, .segment = segment};

        if (*p == '\0')
        {
            token.kind = TOK_EOF;
            token.segment = SIZE_MAX;
        }
        else if (identifier_start(*p))
        {
            do
            {
                ++p;
            }
            while (identifier_part(*p));

            token.kind = TOK_IDENTIFIER;
            if (at_line_start && (size_t)(p - token.text) == 7 &&
                memcmp(token.text, "segment", 7) == 0)
            {
                if (*p != ' ' && *p != '\t')
                    goto bad_segment;
                p += strspn(p, " \t");

                token.text = p;
                if (*p == '.')
                    ++p;
                if (!identifier_start(*p))
                    goto bad_segment;
                do
                {
                    ++p;
                }
                while (identifier_part(*p));

                // Only whitespace or a comment may follow a segment name.
                const char* tail = p + strspn(p, " \t");
                if (*tail && *tail != ';' && *tail != '\r' && *tail != '\n')
                    goto bad_segment;

                token.kind = TOK_SEGMENT;
                segment = count;
                token.segment = segment;
            }
        }
        else if (isdigit((unsigned char)*p))
        {
            token.kind = TOK_INTEGER;
            do
            {
                ++p;
            }
            while (isdigit((unsigned char)*p));
        }
        else if (*p == ',' || *p == ':')
        {
            token.kind = (*p++ == ',') ? TOK_COMMA : TOK_COLON;
        }
        else
        {
            fprintf(stderr, "Line %zu: unexpected character '%c'\n", line, *p);
            goto fail;
        }

        if (token.kind != TOK_EOF && segment == SIZE_MAX)
        {
            fprintf(stderr, "Line %zu: expected a segment declaration first\n", line);
            goto fail;
        }
        token.length = (size_t)(p - token.text);

        if (count == capacity)
        {
            if (capacity > SIZE_MAX / sizeof *tokens / 2)
            {
                fprintf(stderr, "Token array too large\n");
                goto fail;
            }
            size_t next = capacity ? capacity * 2 : 32;
            Token_t* grown = realloc(tokens, next * sizeof *tokens);
            if (!grown)
            {
                perror("Allocating tokens");
                goto fail;
            }
            tokens = grown;
            capacity = next;
        }

        tokens[count++] = token;
        if (token.kind == TOK_EOF)
            return tokens;
        at_line_start = 0;
    }

bad_segment:
    fprintf(stderr, "Line %zu: expected 'segment <name>'\n", line);
fail:
    free(tokens);
    return NULL;
}

static int token_is(const Token_t* t, const char* word)
{
    size_t n = strlen(word);
    return t->kind == TOK_IDENTIFIER && t->length == n &&
        memcmp(t->text, word, n) == 0;
}

/**
 * @brief   Extracts the segments from the source code and
 *          populates the segment_headers_t structure.
 *
 * @param   tokens - The list of tokens to extract segments from.
 * @param   headers - The segment_headers_t structure to populate.
 *
 * @return  void
 */
static void extract_segments(const Token_t* tokens, segment_headers_t* headers)
{
    *headers = (segment_headers_t){0};

    size_t count = 0;
    for (const Token_t* t = tokens; t->kind != TOK_EOF; ++t)
    {
        if (t->kind == TOK_SEGMENT)
            ++count;
    }

    if (count == 0)
        return;

    headers->headers = calloc(count, sizeof *headers->headers);
    if (!headers->headers)
    {
        perror("Allocating segment headers");
        exit(EXIT_FAILURE);
    }

    size_t offset = 0;
    const Token_t* t = tokens;

    while (t->kind != TOK_EOF)
    {
        const Token_t* declaration = t++;
        if (declaration->kind != TOK_SEGMENT)
        {
            fprintf(stderr, "Line %zu: expected a segment declaration\n",
                    declaration->line);
            exit(EXIT_FAILURE);
        }

        char* name = malloc(declaration->length + 1);
        if (!name)
        {
            perror("Allocating segment name");
            exit(EXIT_FAILURE);
        }
        memcpy(name, declaration->text, declaration->length);
        name[declaration->length] = '\0';

        segment_header_t* seg = &headers->headers[headers->count++];
        seg->name = name;
        seg->offset = offset;

        // Start after the declaration line, not at the first body token.
        // This preserves indentation, blank lines, and leading comments.
        const char* body_start = declaration->text + declaration->length;
        body_start += strcspn(body_start, "\r\n");
        if (*body_start == '\r')
            ++body_start;
        if (*body_start == '\n')
            ++body_start;

        while (t->kind != TOK_SEGMENT && t->kind != TOK_EOF)
        {
            const size_t line = t->line;
            const Token_t* end = t + 1;
            while (end->kind != TOK_SEGMENT && end->kind != TOK_EOF &&
                end->line == line)
                ++end;

            const Token_t* p = t;
            t = end; // Advance even when this line contains only labels.

            while (end - p >= 2 && p->kind == TOK_IDENTIFIER &&
                p[1].kind == TOK_COLON)
                p += 2;

            if (p == end)
                continue;

            // Both "var1 db 123, 0" and "db 123, 0" are valid.
            if (end - p >= 2 && p->kind == TOK_IDENTIFIER &&
                token_is(p + 1, "db"))
                ++p;

            size_t bytes = 0;
            if (token_is(p, "db"))
            {
                ++p;
                for (;;)
                {
                    if (p == end || p->kind != TOK_INTEGER)
                    {
                        fprintf(stderr, "Line %zu: expected a db initializer\n",
                                line);
                        exit(EXIT_FAILURE);
                    }
                    ++bytes;
                    ++p;

                    if (p == end)
                        break;
                    if (p->kind != TOK_COMMA)
                    {
                        fprintf(stderr, "Line %zu: expected ',' between values\n",
                                line);
                        exit(EXIT_FAILURE);
                    }
                    ++p;
                }
            }
            else if (token_is(p, "push") || token_is(p, "pop") ||
                token_is(p, "print") || token_is(p, "call") ||
                token_is(p, "ret") || token_is(p, "halt"))
            {
                bytes = 8;
            }
            else
            {
                fprintf(stderr, "Line %zu: unknown statement '%.*s'\n",
                        line, (int)p->length, p->text);
                exit(EXIT_FAILURE);
            }

            if (bytes > SIZE_MAX - offset)
            {
                fprintf(stderr, "Line %zu: segment layout exceeds SIZE_MAX\n",
                        line);
                exit(EXIT_FAILURE);
            }
            offset += bytes;
        }

        seg->size = offset - seg->offset;

        // At EOF, t->text points at '\0'. Otherwise it points at the
        // next segment's name; back up to exclude its entire declaration.
        const char* body_end = t->text;
        if (t->kind == TOK_SEGMENT)
        {
            while (body_end > body_start &&
                body_end[-1] != '\n' && body_end[-1] != '\r')
                --body_end;
        }

        size_t length = (size_t)(body_end - body_start);
        char* body = malloc(length + 1);
        if (!body)
        {
            perror("Allocating segment source");
            exit(EXIT_FAILURE);
        }
        memcpy(body, body_start, length);
        body[length] = '\0';
        seg->source = body;
    }
}

/**
 * @brief   Detect duplicated segment names in segment_headers_t structure.
 *          Crashes the program if duplicates are found.
 *
 * @param   {segment_headers_t} headers - The segment headers to check for duplicates.
 *
 * @return  {void}
 */
static void segments_detect_duplicates(const segment_headers_t* headers)
{
    char* seen_names[headers->count];
    size_t seen_count = 0;
    for (size_t i = 0; i < headers->count; ++i)
    {
        const char* name = headers->headers[i].name;
        for (size_t j = 0; j < seen_count; ++j)
        {
            if (strcmp(name, seen_names[j]) == 0)
            {
                fprintf(stderr, "Error: Duplicate segment name detected: '%s'\n", name);
                exit(EXIT_FAILURE);
            }
        }
        seen_names[seen_count++] = (char*)name;
    }
}

static void asm_error(const Token_t* t, const char* message)
{
    fprintf(stderr, "Line %zu: %s near '%.*s'\n",
            t->line, message, (int)t->length, t->text);
    exit(EXIT_FAILURE);
}

static const AsmSymbol* find_symbol(const AsmSymbol* symbols, size_t count,
                                    const Token_t* name)
{
    for (size_t i = 0; i < count; ++i)
    {
        const Token_t* s = symbols[i].name;
        if (s->length == name->length &&
            memcmp(s->text, name->text, name->length) == 0)
            return &symbols[i];
    }
    return NULL;
}

static void define_symbol(AsmSymbol* symbols, size_t* count, const Token_t* name,
                          size_t address, size_t segment_end, int is_code)
{
    if (find_symbol(symbols, *count, name))
        asm_error(name, "duplicate symbol");

    symbols[(*count)++] = (AsmSymbol){name, address, segment_end, is_code};
}

static uint32_t asm_number(const Token_t* t, uint32_t limit)
{
    if (t->kind != TOK_INTEGER)
        asm_error(t, "expected an unsigned decimal integer");

    uint32_t value = 0;
    for (size_t i = 0; i < t->length; ++i)
    {
        uint32_t digit = (uint32_t)(t->text[i] - '0');
        if (value > limit / 10 ||
            (value == limit / 10 && digit > limit % 10))
            asm_error(t, "integer is out of range");
        value = value * 10 + digit;
    }
    return value;
}

static void asm_store_u32(unsigned char* dst, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        dst[i] = (unsigned char)(value >> (8 * i));
}

static void assemble_program(const Token_t* tokens,
                             const segment_headers_t* headers,
                             unsigned char* program, size_t capacity)
{
    static const char* const mnemonics[] = {
        [ASM_PUSH] = "push", [ASM_POP] = "pop", [ASM_PRINT] = "print",
        [ASM_CALL] = "call", [ASM_RET] = "ret", [ASM_HALT] = "halt"
    };
    const size_t opcode_count = sizeof mnemonics / sizeof mnemonics[0];

    // Every symbol definition consumes at least one identifier token.
    size_t max_symbols = 0;
    for (const Token_t* t = tokens; t->kind != TOK_EOF; ++t)
        if (t->kind == TOK_IDENTIFIER)
            ++max_symbols;

    AsmSymbol* symbols = calloc(max_symbols ? max_symbols : 1, sizeof *symbols);
    if (!symbols)
    {
        perror("Allocating symbol table");
        exit(EXIT_FAILURE);
    }
    size_t symbol_count = 0;

    for (int pass = 0; pass < 2; ++pass)
    {
        const Token_t* t = tokens;

        for (size_t i = 0; i < headers->count; ++i)
        {
            const segment_header_t* seg = &headers->headers[i];
            const Token_t* declaration = t++;
            int is_code = strcmp(seg->name, ".text") == 0;

            if (!is_code && strcmp(seg->name, ".rodata") != 0)
                asm_error(declaration, "unsupported segment");
            if (seg->offset > capacity || seg->size > capacity - seg->offset)
                asm_error(declaration, "segment exceeds program buffer");

            size_t pos = seg->offset;
            const size_t limit = pos + seg->size;

            while (t->kind != TOK_SEGMENT && t->kind != TOK_EOF)
            {
                const Token_t* p = t++;
                while (t->kind != TOK_SEGMENT && t->kind != TOK_EOF &&
                    t->line == p->line)
                    ++t;
                const Token_t* end = t;

                // Accept "outer:" on its own or "outer: push var4".
                while (end - p >= 2 && p->kind == TOK_IDENTIFIER &&
                    p[1].kind == TOK_COLON)
                {
                    if (pass == 0)
                        define_symbol(symbols, &symbol_count, p, pos, limit, is_code);
                    p += 2;
                }
                if (p == end)
                    continue;

                if (!is_code)
                {
                    // Accept "var1 db 123, 0", "var1: db 123", or "db 123".
                    if (end - p >= 2 && p->kind == TOK_IDENTIFIER &&
                        token_is(p + 1, "db"))
                    {
                        if (pass == 0)
                            define_symbol(symbols, &symbol_count, p, pos, limit, 0);
                        ++p;
                    }
                    if (!token_is(p, "db"))
                        asm_error(p, "expected db in .rodata");

                    const Token_t* directive = p++;
                    for (;;)
                    {
                        if (p == end)
                            asm_error(directive, "missing db initializer");
                        if (pos == limit)
                            asm_error(p, "data exceeds segment size");

                        uint32_t value = asm_number(p++, UINT8_MAX);
                        if (pass == 0)
                            program[pos] = (unsigned char)value;
                        ++pos;

                        if (p == end)
                            break;
                        if (p->kind != TOK_COMMA)
                            asm_error(p, "expected ',' between initializers");
                        ++p;
                    }
                    continue;
                }

                const Token_t* instruction = p++;
                size_t op = 0;
                while (op < opcode_count && !token_is(instruction, mnemonics[op]))
                    ++op;
                if (op == opcode_count)
                    asm_error(instruction, "unknown instruction");

                size_t expected = (op == ASM_PUSH || op == ASM_CALL) ? 1 : 0;
                if ((size_t)(end - p) != expected)
                    asm_error(instruction, "wrong number of operands");
                if (limit - pos < 8)
                    asm_error(instruction, "instruction exceeds segment size");

                if (pass == 1)
                {
                    uint32_t operand = 0;
                    if (op == ASM_PUSH && p->kind == TOK_INTEGER)
                    {
                        operand = asm_number(p, UINT32_MAX);
                    }
                    else if (op == ASM_PUSH || op == ASM_CALL)
                    {
                        if (p->kind != TOK_IDENTIFIER)
                            asm_error(p, "expected a symbol name");

                        const AsmSymbol* s = find_symbol(symbols, symbol_count, p);
                        if (!s)
                            asm_error(p, "undefined symbol");
                        if (s->address >= s->segment_end)
                            asm_error(p, "symbol points past the segment");

                        if (op == ASM_PUSH)
                        {
                            if (s->is_code)
                                asm_error(p, "push expects a data symbol");
                            operand = program[s->address];
                        }
                        else
                        {
                            if (!s->is_code)
                                asm_error(p, "call expects a code label");
                            // Calls use instruction indices relative to .text.
                            size_t index = (s->address - seg->offset) / 8;
                            if (index > UINT32_MAX)
                                asm_error(p, "call target exceeds 32 bits");
                            operand = (uint32_t)index;
                        }
                    }

                    asm_store_u32(program + pos, (uint32_t)op);
                    asm_store_u32(program + pos + 4, operand);
                }
                pos += 8;
            }

            if (pos != limit)
                asm_error(declaration, "encoded size differs from segment layout");
        }
    }

    free(symbols);
}

static uint32_t asm_load_u32(const unsigned char* p)
{
    return (uint32_t)p[0]
        | (uint32_t)p[1] << 8
        | (uint32_t)p[2] << 16
        | (uint32_t)p[3] << 24;
}

/**
 * @brief   Main function of the compiler.
 *
 * @param   argc
 * @param   argv
 *
 * @return  int
 */
int main(int argc, char* argv[])
{
    if (argc != 2)
    {
        fprintf(stderr, "Usage: %s <source.asm>\n", argv[0]);
        return EXIT_FAILURE;
    }

    // Obtain the source code from the specified file.
    //
    char* source = read_file(argv[1]);

    // Remove empty lines from the source code.
    //
    const char* read = source;
    char* write = source;

    while (*read)
    {
        const char* start = read;
        const char* end = start + strcspn(start, "\r\n");

        // Advance past the line ending (LF, CRLF, or CR), if present.
        read = end;
        if (*read == '\r')
            ++read;
        if (*read == '\n')
            ++read;

        const char* p = start;
        while (p < end && isspace((unsigned char)*p))
            ++p;

        if (p != end)
        {
            size_t length = (size_t)(read - start);
            memmove(write, start, length);
            write += length;
        }
    }

    *write = '\0';

    // Tokenize the source code into a list of tokens.
    //
    Token_t* tokens = tokenize(source);
    if (!tokens)
    {
        free(source);
        return EXIT_FAILURE;
    }

    // Create segment headers structure to hold segment information
    // for the program.
    //
    segment_headers_t* segment_headers = malloc(sizeof(segment_headers_t));
    segment_headers->headers = nullptr;
    segment_headers->count = 0;

    // Extract segments from the token list and populate
    // the segment_headers structure.
    //
    extract_segments(tokens, segment_headers);

    // Verify the validity of the segments by checking:
    //  - for duplicate segment names
    //  - for overlapping segments
    //
    segments_detect_duplicates(segment_headers);
    segments_detect_overlaps(segment_headers);

    const size_t program_size = 1028;
    unsigned char* program = calloc(program_size, sizeof *program);
    if (!program)
    {
        perror("Allocating program");
        exit(EXIT_FAILURE);
    }

    assemble_program(tokens, segment_headers, program, program_size);


    // Place the segment sources into the program structure at their respective offsets
    //
    for (size_t i = 0; i < segment_headers->count; ++i)
    {
        const segment_header_t* seg = &segment_headers->headers[i];
        memcpy(program + seg->offset, seg->source, seg->size);
    }

    // Print hex on the left and decoded instructions or data on the right.
    //
    for (size_t i = 0; i < segment_headers->count; ++i)
    {
        const segment_header_t* seg = &segment_headers->headers[i];
        int is_text = strcmp(seg->name, ".text") == 0;

        printf("%s (offset=0x%04zX, size=%zu bytes)\n",
               seg->name, seg->offset, seg->size);

        for (size_t j = 0; j < seg->size; j += 8)
        {
            const unsigned char* row = program + seg->offset + j;
            size_t n = seg->size - j;
            if (n > 8)
                n = 8;

            printf("  %04zX:", seg->offset + j);
            for (size_t k = 0; k < n; ++k)
                printf(" %02X", (unsigned)row[k]);
            for (size_t k = n; k < 8; ++k)
                printf("   ");
            printf("  | ");

            if (!is_text)
            {
                printf("db ");
                for (size_t k = 0; k < n; ++k)
                    printf("%s%u", k ? ", " : "", (unsigned)row[k]);
            }
            else if (n != 8)
            {
                printf("<truncated instruction>");
            }
            else
            {
                uint32_t op = asm_load_u32(row);
                unsigned long arg = asm_load_u32(row + 4);

                switch (op)
                {
                case ASM_PUSH: printf("push %lu", arg);
                    break;
                case ASM_POP: printf("pop");
                    break;
                case ASM_PRINT: printf("print");
                    break;
                case ASM_CALL: printf("call %lu", arg);
                    break;
                case ASM_RET: printf("ret");
                    break;
                case ASM_HALT: printf("halt");
                    break;
                default: printf("<unknown opcode 0x%08lX>", (unsigned long)op);
                }
            }
            putchar('\n');
        }
        if (i + 1 < segment_headers->count)
            putchar('\n');
    }

    free(program);
    free(segment_headers->headers);
    free(segment_headers);
    free(tokens);
    free(source);
    return EXIT_SUCCESS;
}
