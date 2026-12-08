#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char * read_file(const char *file_name, long file_size)
{
    FILE *fp = fopen(file_name, "rb");
    if (!fp)
    {
        perror(file_name);
        exit(EXIT_FAILURE);
    }

    // Allocate buffer for file content
    unsigned char *buffer = malloc(file_size);
    if (!buffer)
    {
        perror("Allocating buffer");
        fclose(fp);
        exit(EXIT_FAILURE);
    }

    // Read file content into buffer
    size_t read_size = fread(buffer, 1, file_size, fp);
    if (read_size != file_size)
    {
        fprintf(stderr, "Error reading file: %s\n", file_name);
        free(buffer);
        fclose(fp);
        exit(EXIT_FAILURE);
    }

    fclose(fp);

    return buffer;
}

static long get_file_size(const char *file_name)
{
    FILE *fp = fopen(file_name, "rb");
    if (!fp)
    {
        perror(file_name);
        exit(EXIT_FAILURE);
    }
    fseek(fp, 0, SEEK_END);
    long file_size = ftell(fp);
    fclose(fp);
    return file_size;
}

static void dump_segment(const char *name, const unsigned char *memory,
                         size_t base, size_t size)
{
    enum { ROW_BYTES = 8 };

    for (size_t offset = 0; offset < size; ) {
        size_t count = size - offset;
        if (count > ROW_BYTES)
            count = ROW_BYTES;

        printf("[segment:%s] [address:0x%04zX]", name, base + offset);
        for (size_t i = 0; i < count; ++i)
            printf(" %02X", (unsigned)memory[base + offset + i]);
        putchar('\n');

        offset += count;
    }
}

int main(int argc, char *argv[])
{
    if (argc != 2)
    {
        fprintf(stderr, "Usage: %s <program3.bin>\n", argv[0]);
        return EXIT_FAILURE;
    }

    long file_size = get_file_size(argv[1]);
    if (file_size <= 0)
    {
        fprintf(stderr, "File is empty or cannot determine size: %s\n", argv[1]);
        return EXIT_FAILURE;
    }

    unsigned char *buffer = read_file(argv[1], file_size);
    if (!buffer)
    {
        fprintf(stderr, "Failed to read file: %s\n", argv[1]);
        return EXIT_FAILURE;
    }

    // Virtual memory map to hold the contents of the binary file
    //
    unsigned char *virtual_memory = malloc(file_size);
    if (!virtual_memory)
    {
        perror("Allocating virtual memory");
        free(buffer);
        return EXIT_FAILURE;
    }

    // Zero-initialize the virtual memory
    memset(virtual_memory, 0, file_size);

    // Headers segment loading (First 6-bytes)
    //
    size_t headers_size = 6; // Size of the headers segment
    memcpy(virtual_memory, buffer, headers_size); // Copy the .headers segment from the binary
    dump_segment("headers", virtual_memory, 0, headers_size);

    // .rodata segment loading.
    //
    size_t rodata_size = buffer[2];
    memcpy(virtual_memory + headers_size, buffer + headers_size, rodata_size); // Copy the .rodata segment from the binary
    dump_segment("rodata", virtual_memory, headers_size, rodata_size);

    // .text segment loading.
    //
    size_t text_size = buffer[4];
    memcpy(virtual_memory + headers_size + rodata_size, buffer + headers_size + rodata_size, text_size); // Copy the .text segment from the binary
    dump_segment("text", virtual_memory, headers_size + rodata_size, text_size);

    printf("\n\n");

    // Start executing the program from the entry point specified in the headers segment
    //
    uint16_t base_address = (uint16_t)(buffer[0] | (buffer[1] << 8)); // Read the base address from the headers segment
    uint16_t entry_offset = (uint16_t)(buffer[2] | (buffer[3] << 8)); // Read the entry offset from the headers segment
    uint16_t entry_point = base_address + entry_offset; // Calculate the entry point address

    printf("Base address of .text segment: 0x%04X\n", base_address);
    printf("Entry point address: 0x%04X\n", entry_point);
    printf("Offset in .text segment: 0x%04X\n", entry_offset);

    // Print binary content that should be executed starting from the entry point
    //
    size_t instruction_count = text_size / 8; // Each instruction is 8 bytes
    for (size_t i = 0; i < instruction_count; ++i)
    {
        size_t instruction_offset = headers_size + rodata_size + (i * 8);
        uint32_t op = (uint32_t)(buffer[instruction_offset] |
                                 (buffer[instruction_offset + 1] << 8) |
                                 (buffer[instruction_offset + 2] << 16) |
                                 (buffer[instruction_offset + 3] << 24));
        uint32_t arg = (uint32_t)(buffer[instruction_offset + 4] |
                                  (buffer[instruction_offset + 5] << 8) |
                                  (buffer[instruction_offset + 6] << 16) |
                                  (buffer[instruction_offset + 7] << 24));

        printf("Instruction %zu: op=0x%08X, arg=0x%08X\n", i, op, arg);
    }

    // Memory cleanup
    //
    free(virtual_memory);

    return EXIT_SUCCESS;
}
