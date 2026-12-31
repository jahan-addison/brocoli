# Architecture

This document maps how the pieces of Credence fit together, from a Brocoli source file down to ARM64 and x86-64 assembly. Each directory has a README for its implementation details, and this file is the high-level guide to how they connect.

> Table of Contents

* [Design Principles](#design-principles)
* [Overview](#overview)
* [Walkthrough](#walkthrough)
  * [Source to AST](#source-to-ast)
  * [AST to HIR](#ast-to-hir)
  * [AST to ITA](#ast-to-ita)
  * [ITA to Frames](#ita-to-frames)
  * [Frames to Assembly](#frames-to-assembly)
* [Code Map](#code-map)
* [Errors](#errors)
* [Testing](#testing)

# Design Principles

* **Target-agnostic until the IR**: Everything before `ir::make_ir` knows nothing about the target architecture. A backend only ever reads the object table and the ITA, never the AST.
* **Definitions are frozen after semantic analysis**: Once the HIR is checked, the functions, vectors, unions, and globals in the object table are `const`. Later passes attach frames and records beside them rather than mutating the original definitions.
* **Typed values from the HIR onward**: Values travel as `(value:type:size)` tuples (such as `(3:int:4)`), so every downstream pass can read a value's type and byte size directly from the value itself.
* **Classes only for invariants**: State that doesn't need to protect an invariant is kept as a plain context struct passed to free functions, such as `ITA_Context` in the IR.
* **One file per case**: Each statement, assignment, or expression kind has a handler in a separate file (see `ir/statement/` and `ir/assignment/`).

# Overview

```mermaid
flowchart LR
    A[Brocoli source] --> B(Parser)
    B --> H(Hoisting)
    B --> S(Semantic analysis)
    H --> S
    B --> I(ITA)
    H --> I
    S --> O(Object table)
    I --> F(ir::Frame_Visitor)
    O --> F
    F --> M1(ARM64 Memory_Accessor)
    F --> M2(x86-64 Memory_Accessor)
    M1 --> E1(ARM64 assembly)
    M2 --> E2(x86-64 assembly)

    style A fill:#2d2d2d,stroke:#888,color:#fff
    style B fill:#2d2d2d,stroke:#888,color:#fff
    style H fill:#2d2d2d,stroke:#888,color:#fff
    style S fill:#2d2d2d,stroke:#888,color:#fff
    style I fill:#2d2d2d,stroke:#888,color:#fff
    style O fill:#2d2d2d,stroke:#888,color:#fff
    style F fill:#2d2d2d,stroke:#888,color:#fff
    style M1 fill:#2d2d2d,stroke:#888,color:#fff
    style M2 fill:#2d2d2d,stroke:#888,color:#fff
    style E1 fill:#2d2d2d,stroke:#888,color:#fff
    style E2 fill:#2d2d2d,stroke:#888,color:#fff
```

The parser and hoisting pass feed two separate consumers over the same AST: semantic analysis, which defines and validates every symbol in the object table, and the ITA, which lowers each function into linear quadruples. `ir::make_ir` drives both passes, then runs `ir::Frame_Visitor` to record each function's frame in the object table. From there, a backend takes the object table and the ITA and emits target assembly. Nothing upstream of the backend knows or cares what architecture is being targeted.

# Walkthrough

To see how a program moves through the compiler, we can trace [`examples/walkthrough.b`](examples/walkthrough.b), a small program that reads from a global vector, calls a helper function, and prints `23`. You can reproduce every stage below using [`scripts/trace.sh`](scripts/trace.sh):

```bash
scripts/trace.sh examples/walkthrough.b
```

## Source to AST

**Entry point**: [`language::parser::parse`](credence/language/parser/parser.h)

The `re2c` lexer tokenizes the source and feeds a hand-written recursive-descent parser that constructs the AST. Immediately after parsing, [`hoist_symbols`](credence/language/hoisting.h) walks the tree to record every top-level name in the program before any later pass tries to resolve them.

<table>
<tr><th>Source</th><th>AST</th></tr>
<tr>
<td>

```c
main() {
  auto x;
  extrn scores;
  x = add(scores[1], 3);
  printf("%d\n", x);
}

add(a, b) {
  return(a + b);
}

scores [3] 10, 20, 30;
```

</td>
<td>

```
program "root"
├── function_definition "main"
│   └── statement "block"
│       ├── statement "auto"
│       │   └── lvalue "x"
│       ├── statement "extrn"
│       │   └── lvalue "scores"
│       ├── statement "rvalue"
│       │   └── assignment_expression =
│       │       ├── lvalue "x"
│       │       └── function_expression "add"
│       │           ├── lvalue "add"
│       │           ├── vector_lvalue "scores"
│       │           │   └── integer_literal 1
│       │           └── integer_literal 3
│       └── ...
├── function_definition "add"
│   └── ...
└── vector_definition "scores"
    ├── v_size 3
    ├── integer_literal 10
    ├── integer_literal 20
    └── integer_literal 30
```

</td>
</tr>
</table>

## AST to HIR

**Entry point**: [`hir::analysis::analyze`](credence/language/hir/analysis/analysis.h)

Semantic analysis populates the object table with definitions for `main`, `add`, and the global vector `scores`. It then transforms each expression into the HIR, a tree of expression kinds with typed `(value:type:size)` tuples at the leaves, and type checks it.

```
main:
pointer
└── symbol
    ├── lvalue x
    └── pointer
        └── function add
            ├── lvalue scores[1]
            └── literal 3:int:4

add:
pointer
└── relation +
    ├── lvalue a
    └── lvalue b
```

## AST to ITA

**Entry point**: [`ir::make_ita_instructions`](credence/ir/ita.h)

Each statement kind is handled by a function in [`ir/statement/`](credence/ir/statement/statement.h). Expressions are converted into reverse polish notation via `expression::transform` and `Shunting_Yard`, then lowered into quadruples in [`ir/temporary/`](credence/ir/temporary/temporary.h). In the output below, `_p` prefixes mark arguments prepared for the upcoming `CALL`, and `_t` prefixes mark temporaries.

<table>
<tr><th>Source</th><th>ITA</th></tr>
<tr>
<td>

```c
main() {
  auto x;
  extrn scores;
  x = add(scores[1], 3);
  printf("%d\n", x);
}

add(a, b) {
  return(a + b);
}
```

</td>
<td>

```asm
__main():
 BeginFunc ;
    LOCL x;
    GLOBL scores;
    _p2_1 = scores[1];
    _p3_2 = (3:int:4);
    PUSH _p3_2;
    PUSH _p2_1;
    CALL add;
    POP 16;
    _t4 = RET;
    x = _t4;
    _p5_3 = ("%d\n":string:3);
    _p6_4 = x;
    PUSH _p6_4;
    PUSH _p5_3;
    CALL printf;
    POP 16;
_L1:
    LEAVE;
 EndFunc ;

__add(a,b):
 BeginFunc ;
    _t2 = a + b;
    RET _t2;
_L1:
    LEAVE;
 EndFunc ;
```

</td>
</tr>
</table>

## ITA to Frames

**Entry point**: [`ir::Frame_Visitor`](credence/ir/visitor.h)

The frame visitor makes a single pass over the ITA and builds a frame record for each function in the object table. For `walkthrough.b`, it records `main`'s local `x` and its temporaries, along with `add`'s parameters (`a`, `b`) and return expression (`_t2` as `a + b`). Backends query these frames for all local and parameter metadata.

## Frames to Assembly

**Entry points**: [`arm64::emit`](credence/target/arm64/generator.h) and [`x86_64::emit`](credence/target/x86_64/generator.h)

Each backend emits the data section first so that globals like `scores` and string literals like `"%d\n"` have concrete labels. Its visitor then dispatches each ITA instruction to an inserter, which emits the target assembly. The target's `Memory_Accessor` resolves where each lvalue lives: `x` is placed on the stack on both targets (on ARM64 because `main` makes function calls, and on x86-64 because all locals live on the stack), while `scores[1]` resolves to 4 bytes past the `scores` label.

<table>
<tr><th>ARM64</th><th>x86-64</th></tr>
<tr>
<td>

```asm
_start:
    stp x29, x30, [sp, #-32]!
    mov x29, sp
    adrp x6, scores@PAGE
    add x6, x6, scores@PAGEOFF
    ldr w10, [x6, #4]
    str w10, [sp, #20]
    ldr w0, [sp, #20]
    mov x1, #3
    bl add
    mov w8, w0
    ldr w10, [sp, #16]
    mov w10, w0
    str w10, [sp, #16]
    adrp x0, ._L_str1__@PAGE
    add x0, x0, ._L_str1__@PAGEOFF
    ldr w1, [sp, #16]
    bl _printf
    ldp x29, x30, [sp], #32
    mov w0, #0
    mov x16, #1
    svc #0x80

add:
    stp x29, x30, [sp, #-16]!
    mov x29, sp
    mov w8, w0
    add w8, w8, w1
    mov w0, w8
    ldp x29, x30, [sp], #16
    ret
```

</td>
<td>

```asm
_start:
    push rbp
    mov rbp, rsp
    sub rsp, 16
    mov r11d, dword ptr [rip + scores+4]
    mov dword ptr [rbp - 8], r11d
    mov edi, dword ptr [rbp - 8]
    mov r8d, 3
    call add
    mov dword ptr [rbp - 4], eax
    lea rdi, [rip + ._L_str1__]
    mov esi, dword ptr [rbp - 4]
    call printf
    add rsp, 16
    mov rax, 33554433
    mov rdi, 0
    syscall

add:
    push rbp
    mov rbp, rsp
    mov eax, edi
    add eax, r8d
    mov eax, eax
    leave
    ret
```

</td>
</tr>
</table>

**Note**: `main` is emitted as the `_start` entry point and exits directly via a syscall rather than returning to a C runtime.

# Code Map

## `credence/`

Contains the CLI entry point ([`main.cc`](credence/main.cc)) and the foundational types shared across all passes: typed value tuples in [`types.h`](credence/types.h), `Ordered_Map` in [`map.h`](credence/map.h), and error reporting and assertions in [`error.h`](credence/error.h).

## `credence/language/` - [README](credence/language/README.md)

The frontend: lexing, parsing, symbol hoisting, semantic analysis, and HIR construction.

* `parser/` - Hand-written recursive-descent parser consuming tokens from [`lexer.re`](credence/language/lexer.re) to build an `AST_Node` tree.
* `hoisting.h` - Collects all program-level names before any analysis pass runs.
* `hir/analysis/` - Semantic analysis, which defines functions, vectors, unions, and globals in the object table and validates expressions.
* `hir/type_checking/` - Resolves the storage and type of each HIR expression.
* `expression/` and `shunting.h` - Transforms rvalue expressions into the HIR, then converts them to reverse polish queues for the ITA.

**Architecture Invariant**: Semantic analysis always runs before IR generation. A program rejected by semantic analysis never reaches the ITA.

## `credence/object/` - [README](credence/object/README.md)

The object table, which holds both the static definitions produced by semantic analysis and the per-function frames populated by `Frame_Visitor`.

* `definition.h` - Declared functions, vectors, unions, and globals, all `const` once semantic analysis completes.
* `frame.h` - Per-function locals, labels, local vectors, and union variables.
* `table.h` - Query interface over definitions and frames, such as the rvalue of an lvalue in a given frame.

**Architecture Invariant**: A local vector belongs to its function's frame, and the vectors stored on the table are globals.

**Architecture Invariant**: A union variable's record only reflects the active tag after the IR's *last* assignment to it. Backends must read tag metadata from the union's definition, never from the mutable record.

## `credence/ir/` - [README](credence/ir/README.md)

The ITA (a linear sequence of quadruples per function) and the frame visitor.

* `ita.h` and `statement/` - Top-level program lowering and per-statement handler functions.
* `temporary/` - Converts reverse polish expression queues into quadruples and temporaries.
* `assignment/` - Resolves the typed value of each assignment, with a dedicated handler per assignment kind.
* `visitor.h` - `Frame_Visitor`, which populates each function's frame in the object table.
* `instruction.h` - The IR instruction set and the `IR_Visitor` interface implemented by each backend.

**API Boundary**: `make_ir` in `generator.h` is the final target-agnostic step in the pipeline.

## `credence/target/` - [README](credence/target/README.md)

The ARM64 and x86-64 backends for Linux and Darwin. Both targets are built from the same four components, parameterized over their own registers and instruction sets:

* **Architecture**: `<target>/architecture.h` defines the registers and operand sizes as compile-time constants, such as the argument registers and the accumulator for each byte size.
* **Memory_Accessor**: The shared memory layers live in `common/accessor.h` and are written once for all targets. Each target provides two target-specific layers in `<target>/memory.h`: the device layer, which decides whether a local lives in a register or on the stack, and the address layer, which computes the address of an lvalue.
* **Inserters**: `<target>/inserter.cc` lowers each expression family (arithmetic, relational expressions, calls, etc.) into target assembly, implementing the interfaces in `common/inserter.h`.
* **Visitor and emitter**: `<target>/visitor.cc` dispatches each ITA instruction to its inserter, and `<target>/generator.cc` emits the text and data sections.

The main differences between targets are where locals live and how globals are addressed. ARM64 keeps locals in registers for functions that make no calls and addresses globals by page offset, while x86-64 places every local on the stack and addresses globals relative to `rip`. Full details on registers, stack frames, calling conventions, and data sections live on each target's machine page: [ARM64](credence/target/arm64/README.md) and [x86-64](credence/target/x86_64/README.md).

Some ITA instructions need to pass short-lived context to the instruction immediately following them. Inserters coordinate this through `accessor_->state()`:

* **Signal register**: Holds a value meant for the next lvalue that reads it, such as a syscall return value.
* **Held temporary**: Tracks a temporary and its assigned register until the next instruction consumes it.
* **Relational jump**: Set when a relational expression has already emitted the conditional jump for the following `IF`.
* **Address assignment**: Set while an address-of expression is being stored into an lvalue.

Instructions can also carry a `flag` (such as `flag::Indirect`) to alter how a downstream step emits them.

**API Boundary**: An inserter may only reach a memory layer through its role on `Memory_Accessor` (such as `accessor_->devices()` or `accessor_->addresses()`), never by reaching through another layer.

# Errors

**Entry point**: [`error.h`](credence/error.h)

Credence stops at the first error it encounters. Every error is thrown as a `Credence_Exception`, which `main.cc` prints under `Credence Error ::`. Errors fall into three categories:

* **Syntax errors**: Raised by the parser when it hits an unexpected token, reporting that token's line and column, such as `syntax error at line 3 column 3: expected ';' but found 'x'`.
* **Compile errors**: Raised by semantic analysis via `throw_compiletime_error` with the offending symbol and the rule it violated, such as `identifier does not exist in current scope` for an undefined name. The object table and backends only raise compile errors for rules checked after semantic analysis, such as a function declaring more parameters than the target has argument registers.
* **Internal errors**: Raised by `credence_error` and the `credence_assert` macros to mark states a valid program should never reach, meaning a failure here is a compiler bug. Each reports the file, line, and function where it failed, and `Ordered_Map::at` includes a backtrace in debug builds.

```
Credence Error ::
  Credence could not compile source:
    on symbol 'y'
    with: "identifier does not exist in current scope, did you mean to use extrn?"
  > from line 0 column 0:0
```

**Note**: Syntax errors are raised through `credence_error`, so the parser's source file and line are printed before the error message. A compile error on a symbol prints `from line 0 column 0:0`, since the AST does not carry source positions.

See [Troubleshooting](development.md#troubleshooting) in `development.md` for what each error usually means.

# Testing

* `test/` - `doctest` unit tests for each subsystem, plus golden assembly fixtures in `test/arm64/expected/` and `test/x86_64/expected/`.
* `test/e2e/` - Full programs compiled, executed, and diffed against `.out` files on each target. Known failures are tracked in `.xfail` files (see [`docs/known_bugs.md`](docs/known_bugs.md)).
* `scripts/trace.sh` - Prints every pipeline stage for a single `.b` file, as used in the walkthrough above.

See [`development.md`](development.md) for build and test commands.
