# C Stack Operations

Two C23 implementations of the same stack machine. `basic` assembles and runs a program in one process. `basic_02` separates compilation from execution, so its runtime can run an existing binary without reading the assembly source.

## Projects

| Directory | CMake target | Purpose |
| --- | --- | --- |
| [`basic/`](basic/) | `basic` | [`main.c`](basic/main.c) reads `stack.asm`, writes `stack.bin`, then reopens and executes it. |
| [`basic_02/`](basic_02/) | `basic_02_compiler` | [`compiler.c`](basic_02/compiler.c) takes an assembly source path, resolves labels, and writes `basic_02.bin` in the current working directory. |
| [`basic_02/`](basic_02/) | `basic_02_runtime` | [`runtime.c`](basic_02/runtime.c) executes bytecode directly from a byte buffer. It accepts a binary path and defaults to `basic_02.bin`. |

Each directory has its own `stack.asm` sample. The top-level [`CMakeLists.txt`](CMakeLists.txt) builds all three executables.

## Build

From the repository root, with CMake 4.4 or later and a C23 compiler:

```bash
mkdir -p build/basic build/basic_02
cmake -S . -B build -DCMAKE_RUNTIME_OUTPUT_DIRECTORY="$PWD/build/bin"
cmake --build build
```

The separate `build/bin/` directory matters: CMake copies the first sample to `build/basic/stack.asm`, so `build/basic` must be a directory, not the path of the `basic` executable.

## Run

**All-in-one (`basic`):** Run from the directory containing `stack.asm`. The executable uses the current working directory for both input and output.

```bash
(cd basic && ../build/bin/basic)
```

This runs [`basic/stack.asm`](basic/stack.asm) and writes `basic/stack.bin`.

**Separate compiler and runtime (`basic_02`):** Compile the source, then execute the resulting binary. These commands keep the generated binary in `build/`:

```bash
(
  cd build
  ./bin/basic_02_compiler ../basic_02/basic_03.asm &&
  ./bin/basic_02_runtime basic_02.bin
)
```

After editing [`basic_02/stack.asm`](basic_02/stack.asm), rerun the compiler and runtime; no C rebuild is needed. To rerun unchanged bytecode, only the runtime is needed.

## Instruction set

| Instruction | Behavior |
| --- | --- |
| `push N` | Push an unsigned decimal integer from `0` to `4294967295`. |
| `pop` | Remove the top value and remember it in the current call frame. An empty stack is an error. |
| `print` | Print the frame’s last popped value followed by a newline. Printing before a `pop` in that frame is an error. |
| `call name` | Jump to a label with a fresh stack and no remembered value. Calls can nest. |
| `ret` | Discard the current frame and resume after the caller’s `call`, preserving the caller’s stack and remembered value. Returning without a caller is an error. |
| `halt` | Stop the whole program, including from inside a call. |

Write instructions in lowercase, one per line. `;` starts a comment that extends to the end of the line. A label such as `outer:` names the next instruction without emitting one; calls can refer to labels defined earlier or later. Labels do not stop execution, so put `halt` before routines that follow the main program.

## `basic_02` bytecode

Each instruction occupies 8 bytes: a 32-bit little-endian opcode followed by a 32-bit little-endian operand. For `push`, the operand is the value; for `call`, it is a zero-based **instruction index**, not a byte offset. Other instructions use a zero operand. Labels and comments emit no bytes.

## Sample output

Both included samples print:

```text
123
456
123
99
7
42
```

The last three lines demonstrate nested calls: the inner routine prints `99`, its caller retains the remembered value `7`, and the main program still has `42` on its stack.