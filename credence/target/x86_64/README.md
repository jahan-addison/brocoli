# x86-64

This page covers the x86-64 backend for Linux and Darwin, following the [System V ABI](https://gitlab.com/x86-psABIs/x86-64-ABI) for calls to the standard library. Register definitions and operand sizes live in [`architecture.h`](architecture.h), and register roles are assigned in [`memory.h`](memory.h). All emitted assembly uses Intel syntax via `.intel_syntax noprefix`.

The assembly examples below are taken from [`examples/walkthrough.b`](/examples/walkthrough.b), the running example in [ARCHITECTURE.md](/ARCHITECTURE.md).

## Registers

Each operand uses the register form that matches its byte size, such as `rax`, `eax`, `ax`, or `al`.

```
rax        accumulator for expression expansion, return value, and
           syscall number
rdi, r8, r9, rsi, rdx, rcx
           arguments to a program function
rdi, rsi, rdx, rcx, r8, r9
           standard library arguments, System V
rdi, rsi, rdx, r10, r8, r9
           syscall arguments
xmm0 - xmm7
           standard library float and double arguments
xmm7       float and double literal store register
rcx        address-of register, and shift count in cl
rdx        dividend high half, and idiv remainder
r10        dereference address register
r11        right-hand-side scratch register, idiv divisor, and global
           argument value
r15        argc and argv address on the stack
rbp        frame pointer
```

Locals, parameters, vectors, and vector offsets are always placed on the stack.

## Stack Frame

The stack grows downward, with each local stored at a negative offset below `rbp`. The frame size is chosen to keep `rsp` 16-byte aligned at every call, as required by the System V ABI.

Here is the stack frame for `main`:

```
[rbp + 8]   the return address
[rbp + 0]   the saved rbp
[rbp - 4]   x, a dword
[rbp - 8]   the argument scores[1], a dword
```

```asm
push rbp
mov rbp, rsp
sub rsp, 16                  // allocate the frame
...
add rsp, 16                  // free the frame
```

Every function other than `main` returns with `leave` and `ret`.

## Calling Convention

* **Program functions**: Arguments are passed in `rdi`, `r8`, `r9`, `rsi`, `rdx`, and `rcx` (in that order), and return values are placed in `rax`. A function with more than 6 parameters is a compile error.
* **Standard library**: Arguments are passed in `rdi`, `rsi`, `rdx`, `rcx`, `r8`, and `r9` (or `xmm0` to `xmm7` for floats and doubles), following System V.
* **Syscalls**: Arguments are passed in `rdi`, `rsi`, `rdx`, `r10`, `r8`, and `r9`, with the syscall number in `rax`. On Darwin, the syscall number includes the Unix class prefix (`0x2000000`). See [`syscall.h`](syscall.h).

`main` is emitted as the `_start` entry point and terminates with an exit syscall rather than `ret`:

```asm
add rsp, 16
mov rax, 33554433            // 0x2000000 | 1, exit, and 60 on Linux
mov rdi, 0
syscall
```

At startup, `argc` and `argv` sit at the top of the stack, so `lea r15, [rsp]` runs before the prologue to save their address in `r15`.

## Data Section

Strings and globals live in `.data` on both Linux and Darwin. Globals are addressed relative to `rip`, and vector elements are indexed by byte offset from the vector's label:

```asm
.data
._L_str1__:
    .asciz "%d\n"

    .p2align 3

scores:
    .long 10
    .long 20
    .long 30
```

```asm
mov r11d, dword ptr [rip + scores+4]    // scores[1]
```

## Gotchas

* Program functions pass arguments in a different register order than System V, using `r8` and `r9` before `rsi`, `rdx`, and `rcx`.
* Standard library labels do not carry a leading underscore on Darwin, unlike the ARM64 backend.
* On Apple Silicon Macs, x86-64 Darwin binaries run under Rosetta, allowing both the ARM64 and x86-64 targets to be tested on the same machine.
