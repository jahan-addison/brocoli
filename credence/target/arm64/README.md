# ARM64

This page covers the ARM64 backend for Linux and Darwin, following the [ARM64 Procedure Call Standard](https://github.com/ARM-software/abi-aa/blob/main/aapcs64/aapcs64.rst) (AAPCS64) and Apple's [ARM64 platform](https://developer.apple.com/documentation/xcode/writing-arm64-code-for-apple-platforms). Register definitions and operand sizes live in [`architecture.h`](architecture.h), and register roles are assigned in [`memory.h`](memory.h).

The assembly examples below are taken from [`examples/walkthrough.b`](/examples/walkthrough.b), the running example in [ARCHITECTURE.md](/ARCHITECTURE.md), compiled for Darwin.

## Registers

Because ARM64 has no general-purpose registers narrower than 32 bits, any value of word size or smaller uses the 32-bit `w0` to `w30` form of a register.

```
x0 - x7    call arguments, and x0 the return value
x6         data section address register, and the second operand of a
           binary expression in a temporary
  s6       floating point
  d6       double
x7         right-hand-side scratch register
x8         accumulator for expression expansion, and the syscall number
           on Linux
x9, x11 - x14, x16, x17
           locals in a stack frame with no calls, then the stack
x10        stack move register, and address register for a pointer on
           the stack
x15        vector element address on the stack
x16        syscall number on Darwin
x18        platform register on Darwin, never used
x19        argc and argv
x29        frame pointer
x30        link register
```

Any local with its address taken, along with all local vectors and vector offsets, is always placed on the stack.

## Stack Frame

The stack grows downward. The function prologue allocates the frame and saves the frame record (`x29` and `x30`) at the bottom, and locals are placed above the frame record at positive offsets from `sp`. Because ARM64 requires `sp` to be 16-byte aligned on every memory access, the total frame size is always rounded up to a multiple of 16 bytes.

Here is the stack frame for `main`:

```
[sp, #0]    the frame record, x29 and x30
[sp, #16]   x, a word
[sp, #20]   the argument scores[1], a word
[sp, #24]   unused, the frame is aligned to 32 bytes
```

```asm
stp x29, x30, [sp, #-32]!    // allocate the frame, and save the frame record
mov x29, sp
...
ldp x29, x30, [sp], #32      // restore the frame record, and free the frame
```

A function that makes no calls keeps its locals in registers. In `walkthrough.b`, `add` has no locals and makes no calls, so its frame only holds the frame record and exits with `ret`. When `main` reads `argc` or `argv`, `x19` is saved directly above the frame record at `[sp, #16]`.

## Calling Convention

* **Program functions**: Arguments are passed in `x0` to `x7` (or `w0` to `w7` for a word), and return values are placed in `x0` or `w0`. Any function that makes calls stores its parameters on the stack, since those calls will overwrite the argument registers. A function with more than 8 parameters is a compile error.
* **Standard library**: Arguments are passed in `x0` to `x7`, `s0` to `s7`, and `d0` to `d7` depending on their type. On Darwin, standard library labels carry a leading underscore (such as `bl _printf`).
* **Syscalls**: Arguments are passed in `x0` to `x5`. Linux passes the syscall number in `x8` and invokes `svc #0`, while Darwin passes it in `x16` and invokes `svc #0x80`. See [`syscall.h`](syscall.h).

`main` is emitted as the `_start` entry point and terminates with an exit syscall rather than `ret`:

```asm
ldp x29, x30, [sp], #32
mov w0, #0
mov x16, #1                  // exit, x8 and #93 on Linux
svc #0x80
```

On Linux, `argc` and `argv` sit at the top of the stack at startup, and `x19` is pointed to their address. On Darwin, they arrive in `x0` and `x1`, so `argc` is stored on the stack while `x19` holds `argv`.

## Data Section

On Linux, both strings and globals live in `.data`. On Darwin, strings are placed in `__TEXT,__cstring` and globals in `__DATA,__data`.

```asm
.section	__TEXT,__cstring,cstring_literals

._L_str1__:
    .asciz "%d\n"

.section	__DATA,__data

    .p2align 3

scores:
    .long 10
    .long 20
    .long 30
```

Globals are addressed by combining their page address with their offset within that page, and vector elements are indexed by byte offset from the vector's label. Loading `scores[1]` emits:

```asm
adrp x6, scores@PAGE         // adrp x6, scores on Linux
add x6, x6, scores@PAGEOFF   // add x6, x6, :lo12:scores on Linux
ldr w10, [x6, #4]
```

## Gotchas

* `x18` is reserved as the platform register on Darwin, so it is excluded from the pool of local registers.
* The standard library is Credence's runtime, not libc, so `printf` receives its variadic arguments in registers on Darwin as well. Apple's platform ABI normally passes variadic arguments to libc on the stack.
* A word on the stack is always loaded into `w10` (the stack move register) and stored back, even when assigning an immediate value, such as `ldr w10, [sp, #16]`, `mov w10, #2`, `str w10, [sp, #16]`.
