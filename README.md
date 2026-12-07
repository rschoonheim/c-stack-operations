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
| `call name` | Save the address of the next instruction and jump to `name` with an empty stack page and no remembered value. Calls can nest. |
| `ret` | Discard the current page and resume immediately after the caller's `call`, restoring its stack and remembered value. Returning without a caller is an error. |
| `halt` | Stop the entire program, even inside a call. |

Instructions are lowercase. Whitespace separates tokens, and `;` starts a comment that runs to the end of the line.

## Labels and calls

`name:` names the next instruction without emitting one. Names are case-sensitive: start with an ASCII letter or `_`, then use letters, digits, or `_`. A `call` can refer to a label defined earlier or later. Duplicate labels and calls to undefined labels or labels with no instruction after them are assembly errors.

Execution starts at the first instruction and runs through labels. Put `halt` before routines placed after the main code to avoid falling into them. Reaching the end of the file is allowed in the main program but is an error with an outstanding call.

```asm
push 42
call outer
pop
print        ; 42: the caller's stack was preserved
halt

outer:
	push 7
	pop
	call inner
	print    ; 7: the caller's remembered value was preserved
	ret

inner:
	push 99
	pop
	print    ; 99
	push 1   ; discarded by ret
	ret
```

This prints `99`, `7`, then `42` on separate lines.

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