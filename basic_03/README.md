# Basic 3: Assembling and loading a stack-machine program

Basic 3 is a learning project. Its purpose is to gain hands-on implementation experience: translating assembly into bytes, choosing a binary layout, and loading that layout into memory.

This is not a complete virtual machine. The [compiler](compiler.c) assembles the [example program](basic_03.asm), and the [runtime](runtime.c) loads the binary and displays its contents. Many elements of a functional system are still missing, including instruction execution, an operand stack, call frames, and a heap available to assembly programs.

## Binary layout

The compiler writes `program3.bin` as a fixed-size, 1,028-byte image. The example uses the segment order expected by the runtime:

| Segment | Contents |
| --- | --- |
| `.headers` | The entry address and the sizes of the data and code segments. |
| `.rodata` | Read-only bytes declared with `db`. |
| `.text` | Stack-machine instructions. |

Unused bytes at the end of the image are filled with zeros. They are padding, not instructions. A loader should use the size of `.text` to find the end of the code rather than searching for a zero byte: zero is also a valid opcode (`push`).

## Header and entry point

The header starts at byte `0` and occupies **6 bytes**. It contains three unsigned 16-bit fields, each stored in little-endian order (low byte first):

| Byte offset | Field | Meaning |
| --- | --- | --- |
| `0x00` | `program_entry` | Absolute byte address of the entry instruction, or zero if unset. |
| `0x02` | `rodata_size` | Size of `.rodata` in bytes. |
| `0x04` | `text_size` | Size of `.text` in bytes, excluding padding. |

The first byte is part of `program_entry`, **not** a header-length field. The compiler calculates both segment sizes; they do not need to be declared in the assembly source.

In the source, `program_entry dw N` specifies a **byte offset relative to the start of `.text`**. In the binary, the compiler stores the **absolute address**:

```text
stored entry address = start of .text + byte offset declared in source
```

For example, if `.text` starts at `0x0012`, `program_entry dw 0` selects the first instruction and stores `0x0012`. To select the second instruction, use `program_entry dw 8`, which stores `0x001A`. An offset of `1` is invalid because it points inside an instruction. The runtime should use the stored address directly, without adding the base again.

## Instruction encoding

Every instruction occupies **8 bytes**: a 4-byte opcode followed by a 4-byte operand, both little-endian. Instructions without an operand, such as `pop`, `print`, and `ret`, use zero for the operand field.

The compiler resolves symbols before writing the binary. For example, if `var1` starts with the byte `123`, `push var1` is encoded as `push 123`. A `call` operand, by contrast, is an **instruction index relative to `.text`**, not an absolute byte address.

## Reading the example image

The example contains 12 bytes of read-only data and 24 instructions (`24 × 8 = 192` bytes). With the 6-byte header first, `.rodata` starts at `0x0006` and `.text` starts at `0x0012`.

```text
Address  Bytes                    Meaning
0000     12 00 0C 00 C0 00        entry=0x0012, rodata_size=12, text_size=192
0006     7B 00 FE 00 2A 00 07 00  .rodata: 123, 0, 254, 0, 42, 0, 7, 0
000E     63 00 01 00              .rodata: 99, 0, 1, 0
0012     00 00 00 00 7B 00 00 00  push 123
001A     01 00 00 00 00 00 00 00  pop
0022     02 00 00 00 00 00 00 00  print
```

## Current runtime limitations

- **Decoding is not execution.** The runtime prints opcodes and operands; it does not perform stack operations or transfer control on `call` and `ret`.
- **Host memory is not a program heap.** The runtime uses C heap allocations for its buffers. The assembly program cannot allocate or free memory.
- **Header decoding is incomplete.** The current loader reads only the low byte of each segment size and adds `rodata_size` to the stored entry address. The format requires reading both bytes of each size and using `program_entry` as an absolute address. For the example above, the correct entry is `0x0012`.
- **No symbol table in the binary.** The compiler tracks labels and data names during assembly, but it does not write them to program3.bin. The runtime can decode call 14 or push 123, but it cannot recover the original names outer or var1 from those instructions.