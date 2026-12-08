#include <ctype.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    IMAGE_SIZE = 1028,
    INSTRUCTION_SIZE = 8,

    HEADER_ENTRY_OFFSET = 0,
    HEADER_RODATA_SIZE_OFFSET = 2,
    HEADER_TEXT_SIZE_OFFSET = 4,
    HEADER_SIZE = 6
};

typedef enum {
    SEG_HEADERS,
    SEG_RODATA,
    SEG_TEXT,
    SEG_COUNT
} SegmentKind;

typedef enum {
    OP_PUSH, OP_POP, OP_PRINT, OP_CALL, OP_RET, OP_HALT, OP_COUNT
} Opcode;

static const char *const segment_names[SEG_COUNT] = {
    ".headers", ".rodata", ".text"
};

static const char *const opcode_names[OP_COUNT] = {
    "push", "pop", "print", "call", "ret", "halt"
};

typedef struct {
    const char *text;
    size_t length;
    size_t line;
} Token;

typedef struct {
    const char *p;
    const char *end;
    size_t line;
} Cursor;

typedef struct {
    size_t offset;
    size_t size;
    int present;
} Segment;

typedef struct Symbol {
    Token name;
    SegmentKind segment;
    size_t address;
    struct Symbol *next;
} Symbol;

typedef struct {
    Opcode opcode;
    Token operand;
    size_t address;
} Instruction;

typedef struct {
    unsigned char bytes[IMAGE_SIZE];
    size_t used;

    Segment segments[SEG_COUNT];
    SegmentKind order[SEG_COUNT];
    size_t segment_count;

    Token entry;
    Symbol *symbols;

    Instruction instructions[IMAGE_SIZE / INSTRUCTION_SIZE];
    size_t instruction_count;
} Program;

// All addresses and segment sizes in this image fit in a header word.
_Static_assert(IMAGE_SIZE <= UINT16_MAX, "Image exceeds 16-bit header fields");

static void error_at(Token t, const char *message)
{
    fprintf(stderr, "Line %zu: %s", t.line, message);
    if (t.length) {
        fputs(" near '", stderr);
        fwrite(t.text, 1, t.length, stderr);
        fputc('\'', stderr);
    }
    fputc('\n', stderr);
    exit(EXIT_FAILURE);
}

static char *read_file(const char *path)
{
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        perror(path);
        exit(EXIT_FAILURE);
    }

    if (fseek(fp, 0, SEEK_END) != 0) {
        perror(path);
        exit(EXIT_FAILURE);
    }

    long length = ftell(fp);
    if (length < 0 || (uintmax_t)length >= SIZE_MAX) {
        fprintf(stderr, "%s: cannot determine a usable file size\n", path);
        exit(EXIT_FAILURE);
    }

    if (fseek(fp, 0, SEEK_SET) != 0) {
        perror(path);
        exit(EXIT_FAILURE);
    }

    size_t size = (size_t)length;
    char *source = malloc(size + 1);
    if (!source) {
        perror("Allocating source");
        exit(EXIT_FAILURE);
    }

    if (fread(source, 1, size, fp) != size) {
        fprintf(stderr, "%s: incomplete read\n", path);
        exit(EXIT_FAILURE);
    }
    fclose(fp);

    if (memchr(source, '\0', size)) {
        fprintf(stderr, "%s: unexpected null byte in assembly source\n", path);
        exit(EXIT_FAILURE);
    }
    source[size] = '\0';
    return source;
}

static void store_u16(unsigned char *dst, uint16_t value)
{
    dst[0] = (unsigned char)(value & 0xffu);
    dst[1] = (unsigned char)(value >> 8);
}

static uint16_t load_u16(const unsigned char *src)
{
    return (uint16_t)((unsigned)src[0] | ((unsigned)src[1] << 8));
}

static void store_u32(unsigned char *dst, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        dst[i] = (unsigned char)(value >> (8 * i));
}

static uint32_t load_u32(const unsigned char *src)
{
    return (uint32_t)src[0]
         | ((uint32_t)src[1] << 8)
         | ((uint32_t)src[2] << 16)
         | ((uint32_t)src[3] << 24);
}

static int word_is(Token t, const char *word)
{
    size_t n = strlen(word);
    return t.length == n && memcmp(t.text, word, n) == 0;
}

static int is_name(Token t)
{
    if (!t.length)
        return 0;

    unsigned char c = (unsigned char)t.text[0];
    if (c != '_' && !isalpha(c))
        return 0;

    for (size_t i = 1; i < t.length; ++i) {
        c = (unsigned char)t.text[i];
        if (c != '_' && !isalnum(c))
            return 0;
    }
    return 1;
}

// A zero-length token means end of line or start of a comment.
static Token next_token(Cursor *c)
{
    while (c->p < c->end && isspace((unsigned char)*c->p))
        ++c->p;

    const char *start = c->p;
    if (start == c->end || *start == ';')
        return (Token){start, 0, c->line};

    if (*start == ',' || *start == ':') {
        ++c->p;
    } else {
        while (c->p < c->end &&
               !isspace((unsigned char)*c->p) &&
               *c->p != ',' && *c->p != ':' && *c->p != ';')
            ++c->p;
    }
    return (Token){start, (size_t)(c->p - start), c->line};
}

static Token peek_token(Cursor c)
{
    return next_token(&c);
}

static void expect_end(Cursor *c)
{
    Token extra = next_token(c);
    if (extra.length)
        error_at(extra, "unexpected token at end of statement");
}

static uint32_t number(Token t, uint32_t limit)
{
    unsigned base = 10;
    size_t i = 0;

    if (t.length >= 2 && t.text[0] == '0' &&
        (t.text[1] == 'x' || t.text[1] == 'X')) {
        base = 16;
        i = 2;
    }
    if (i == t.length)
        error_at(t, "expected an unsigned integer");

    uint32_t value = 0;
    for (; i < t.length; ++i) {
        char c = t.text[i];
        unsigned digit;

        if (c >= '0' && c <= '9')
            digit = (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f')
            digit = (unsigned)(c - 'a') + 10;
        else if (c >= 'A' && c <= 'F')
            digit = (unsigned)(c - 'A') + 10;
        else {
            error_at(t, "invalid unsigned integer");
            return 0;
        }

        if (digit >= base)
            error_at(t, "invalid digit for integer base");
        if (value > limit / base ||
            (value == limit / base && digit > limit % base))
            error_at(t, "integer is out of range");

        value = value * base + digit;
    }
    return value;
}

static Symbol *find_symbol(const Program *p, Token name)
{
    for (Symbol *s = p->symbols; s; s = s->next) {
        if (s->name.length == name.length &&
            memcmp(s->name.text, name.text, name.length) == 0)
            return s;
    }
    return NULL;
}

static void define_symbol(Program *p, SegmentKind kind, Token name)
{
    if (!is_name(name))
        error_at(name, "invalid symbol name");
    if (find_symbol(p, name))
        error_at(name, "duplicate symbol");

    Symbol *s = malloc(sizeof *s);
    if (!s) {
        perror("Allocating symbol");
        exit(EXIT_FAILURE);
    }
    *s = (Symbol){name, kind, p->used, p->symbols};
    p->symbols = s;
}

static size_t reserve_bytes(Program *p, SegmentKind kind, size_t n, Token at)
{
    if (n > sizeof p->bytes - p->used)
        error_at(at, "program exceeds image capacity");

    size_t address = p->used;
    p->used += n;
    p->segments[kind].size += n;
    return address;
}

static void parse_line(Program *p, SegmentKind *current, Cursor c)
{
    Token head = next_token(&c);
    if (!head.length)
        return;

    if (word_is(head, "segment")) {
        Token name = next_token(&c);
        expect_end(&c);

        size_t i = 0;
        while (i < SEG_COUNT && !word_is(name, segment_names[i]))
            ++i;
        if (i == SEG_COUNT)
            error_at(name, "unsupported segment");

        SegmentKind kind = (SegmentKind)i;
        if (p->segments[kind].present)
            error_at(name, "duplicate segment");
        if (kind == SEG_HEADERS && p->segment_count != 0)
            error_at(name, ".headers must be the first segment");

        p->segments[kind] = (Segment){.offset = p->used, .present = 1};
        p->order[p->segment_count++] = kind;
        *current = kind;

        // Reserve all header fields before laying out any payload.
        if (kind == SEG_HEADERS)
            reserve_bytes(p, kind, HEADER_SIZE, name);
        return;
    }

    if (*current == SEG_COUNT)
        error_at(head, "expected a segment declaration first");

    if (*current == SEG_HEADERS) {
        if (!word_is(head, "program_entry") ||
            !word_is(next_token(&c), "dw"))
            error_at(head, "expected 'program_entry dw <offset>'; sizes are automatic");
        if (p->entry.length)
            error_at(head, "duplicate program_entry");

        p->entry = next_token(&c);
        if (!p->entry.length)
            error_at(head, "missing program_entry offset");
        expect_end(&c);
        return;
    }

    // Labels may stand alone or precede a statement on the same line.
    while (word_is(peek_token(c), ":")) {
        define_symbol(p, *current, head);
        next_token(&c);
        head = next_token(&c);
        if (!head.length)
            return;
    }

    if (*current == SEG_RODATA) {
        // Accept "name db ...", "name: db ...", and "db ...".
        if (!word_is(head, "db")) {
            define_symbol(p, SEG_RODATA, head);
            head = next_token(&c);
        }
        if (!word_is(head, "db"))
            error_at(head, "expected db in .rodata");

        for (;;) {
            Token value = next_token(&c);
            uint32_t byte = number(value, UINT8_MAX);
            size_t address = reserve_bytes(p, SEG_RODATA, 1, value);
            p->bytes[address] = (unsigned char)byte;

            Token separator = next_token(&c);
            if (!separator.length)
                return;
            if (!word_is(separator, ","))
                error_at(separator, "expected ',' between db initializers");
        }
    }

    size_t op = 0;
    while (op < OP_COUNT && !word_is(head, opcode_names[op]))
        ++op;
    if (op == OP_COUNT)
        error_at(head, "unknown instruction");

    Token operand = {0};
    if (op == OP_PUSH || op == OP_CALL) {
        operand = next_token(&c);
        if (!operand.length)
            error_at(head, "missing operand");
    }
    expect_end(&c);

    size_t address = reserve_bytes(p, SEG_TEXT, INSTRUCTION_SIZE, head);
    p->instructions[p->instruction_count++] =
        (Instruction){(Opcode)op, operand, address};
}

static void encode_header(Program *p)
{
    const Segment *header = &p->segments[SEG_HEADERS];
    if (!header->present)
        return;

    const Segment *rodata = &p->segments[SEG_RODATA];
    const Segment *text = &p->segments[SEG_TEXT];
    unsigned char *dst = p->bytes + header->offset;
    uint16_t entry = 0;

    if (p->entry.length) {
        uint32_t relative = number(p->entry, UINT16_MAX);
        if (!text->present || relative >= text->size ||
            relative % INSTRUCTION_SIZE != 0)
            error_at(p->entry, "entry must point to an instruction in .text");

        entry = (uint16_t)(text->offset + relative);
    }

    store_u16(dst + HEADER_ENTRY_OFFSET, entry);
    store_u16(dst + HEADER_RODATA_SIZE_OFFSET, (uint16_t)rodata->size);
    store_u16(dst + HEADER_TEXT_SIZE_OFFSET, (uint16_t)text->size);
}

static void assemble(Program *p, const char *source)
{
    SegmentKind current = SEG_COUNT;
    size_t line = 1;

    // First pass: lay out segments, emit data, and collect symbols.
    while (*source) {
        const char *end = source + strcspn(source, "\r\n");
        parse_line(p, &current, (Cursor){source, end, line});
        source = end;
        if (*source == '\r')
            ++source;
        if (*source == '\n')
            ++source;
        ++line;
    }

    // Segment sizes and absolute offsets are now final.
    encode_header(p);

    // Second pass: resolve operands and encode instructions.
    for (size_t i = 0; i < p->instruction_count; ++i) {
        const Instruction *inst = &p->instructions[i];
        Token arg = inst->operand;
        uint32_t value = 0;

        if (inst->opcode == OP_PUSH && !is_name(arg)) {
            value = number(arg, UINT32_MAX);
        } else if (inst->opcode == OP_PUSH || inst->opcode == OP_CALL) {
            Symbol *s = find_symbol(p, arg);
            if (!s)
                error_at(arg, "undefined symbol");

            SegmentKind expected =
                inst->opcode == OP_CALL ? SEG_TEXT : SEG_RODATA;
            if (s->segment != expected)
                error_at(arg, inst->opcode == OP_CALL
                              ? "call expects a code label"
                              : "push expects a data symbol");

            const Segment *seg = &p->segments[s->segment];
            size_t relative = s->address - seg->offset;
            if (relative >= seg->size)
                error_at(arg, "symbol points past the end of its segment");

            if (inst->opcode == OP_CALL)
                value = (uint32_t)(relative / INSTRUCTION_SIZE);
            else
                value = p->bytes[s->address];
        }

        store_u32(p->bytes + inst->address, (uint32_t)inst->opcode);
        store_u32(p->bytes + inst->address + 4, value);
    }
}

static void dump_program(const Program *p)
{
    for (size_t i = 0; i < p->segment_count; ++i) {
        SegmentKind kind = p->order[i];
        const Segment *seg = &p->segments[kind];

        printf("%s (offset=0x%04zX, size=%zu bytes)\n",
               segment_names[kind], seg->offset, seg->size);

        for (size_t j = 0; j < seg->size; j += INSTRUCTION_SIZE) {
            const unsigned char *row = p->bytes + seg->offset + j;
            size_t n = seg->size - j;
            if (n > INSTRUCTION_SIZE)
                n = INSTRUCTION_SIZE;

            printf("  %04zX:", seg->offset + j);
            for (size_t k = 0; k < n; ++k)
                printf(" %02X", (unsigned)row[k]);
            for (size_t k = n; k < INSTRUCTION_SIZE; ++k)
                fputs("   ", stdout);
            fputs("  | ", stdout);

            if (kind == SEG_HEADERS) {
                printf("program_entry=0x%04X%s, rodata_size=%u, text_size=%u",
                       (unsigned)load_u16(row + HEADER_ENTRY_OFFSET),
                       p->entry.length ? "" : " (unset)",
                       (unsigned)load_u16(row + HEADER_RODATA_SIZE_OFFSET),
                       (unsigned)load_u16(row + HEADER_TEXT_SIZE_OFFSET));
            } else if (kind == SEG_RODATA) {
                fputs("db ", stdout);
                for (size_t k = 0; k < n; ++k)
                    printf("%s%u", k ? ", " : "", (unsigned)row[k]);
            } else {
                uint32_t op = load_u32(row);
                uint32_t arg = load_u32(row + 4);
                if (op >= OP_COUNT)
                    printf("<unknown opcode 0x%08" PRIX32 ">", op);
                else if (op == OP_PUSH || op == OP_CALL)
                    printf("%s %" PRIu32, opcode_names[op], arg);
                else
                    fputs(opcode_names[op], stdout);
            }
            putchar('\n');
        }

        if (i + 1 < p->segment_count)
            putchar('\n');
    }
}

static int write_image(const Program *p, const char *path)
{
    FILE *fp = fopen(path, "wb");
    if (!fp) {
        perror(path);
        return 0;
    }

    int ok = 1;
    if (fwrite(p->bytes, 1, sizeof p->bytes, fp) != sizeof p->bytes) {
        perror(path);
        ok = 0;
    }
    if (fclose(fp) != 0) {
        perror(path);
        ok = 0;
    }
    return ok;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "Usage: %s <source.asm>\n", argv[0]);
        return EXIT_FAILURE;
    }

    char *source = read_file(argv[1]);
    Program program = {0};

    assemble(&program, source);
    dump_program(&program);
    int ok = write_image(&program, "program3.bin");

    while (program.symbols) {
        Symbol *next = program.symbols->next;
        free(program.symbols);
        program.symbols = next;
    }
    free(source);

    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}