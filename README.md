# C Stack Operations

A small assembler and stack machine written in C23. Each run reads [stack.asm](stack.asm), writes the assembled instructions to `stack.bin`, then reopens that binary and executes it.

## Build and run

From the repository root, use CMake 4.4 or later and a C23 compiler:

```sh
cmake -S . -B build
cmake --build build
./build/c_stack_operations
```

The executable looks for `stack.asm` and writes `stack.bin` in the **current working directory**. To try a different program, edit `stack.asm` and rerun the executable; there is no need to rebuild.

## Instructions

| Instruction | Behavior |
| --- | --- |
| `push N` | Push an unsigned decimal integer from `0` to `4294967295` onto the stack. |
| `pop` | Remove the top value and remember it for `print`. Popping an empty stack is an error. |
| `print` | Print the last value removed by `pop`, followed by a newline. It does not change the stack. Printing before the first `pop` is an error. |

Instructions are lowercase. Whitespace separates tokens, and `;` starts a comment that runs to the end of the line.

## Example

The included `stack.asm` demonstrates last-in, first-out order:

```asm
push 123
pop
print

push 123
push 456
pop
print ; 456
pop
print ; 123
```

Output:

```text
123
456
123
```