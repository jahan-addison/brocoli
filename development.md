# Development

## Building

The recommended way to build Credence during development is in Debug mode with the Address and Undefined Behavior sanitizers enabled:

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug -DUSE_SANITIZER="Address;Undefined" -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DIWYU=OFF
cmake --build build --parallel "$(nproc 2>/dev/null || sysctl -n hw.ncpu)"
```

* `-DIWYU=ON` runs `include-what-you-use` over every C++ target.
* `cmake --build build --target tidy` runs `clang-tidy` over the `credence/` sources.

The pre-commit hooks run `clang-format`, `clang-tidy`, and `cppcheck`, and they expect a `build/` directory containing a compilation database:

```bash
pre-commit install
```

## Cross-compilation

A Docker image and cross-compilation toolchain are available to build and run the compiler for ARM64 on an x86-64 host:

```bash
cmake -B build-arm64 -DCMAKE_TOOLCHAIN_FILE=aarch64-toolchain.cmake -DUSE_SANITIZER=OFF -DCMAKE_BUILD_TYPE=Debug -DIWYU=OFF
cmake --build build-arm64 --parallel "$(nproc 2>/dev/null || sysctl -n hw.ncpu)"
```

The same setup works in reverse for x86-64 on an ARM64 host. `bin/x86_64_runner.sh` runs, traces, or debugs an x86-64 Linux binary inside the `Dockerfile.x86_64` image. Passing `--suite` builds Credence and runs the full test suite with x86-64 code generation inside the container:

```bash
cmake -B build-x86_64 -DCMAKE_TOOLCHAIN_FILE=x86_64-toolchain.cmake -DUSE_SANITIZER=OFF -DCMAKE_BUILD_TYPE=Debug -DIWYU=OFF
cmake --build build-x86_64 --parallel "$(nproc 2>/dev/null || sysctl -n hw.ncpu)"
./bin/x86_64_runner.sh --suite
```

## Test Suite

* `./build/test_suite` runs the `doctest` suite covering the frontend, the IR, and the expected assembly fixtures in `test/arm64/expected/` and `test/x86_64/expected/`.
* `./test/e2e.sh -a arm64` compiles and runs every program in `test/e2e/`, comparing each program's output against its `.out` file. On an Apple Silicon Mac, `-a x86_64` runs the x86-64 binaries under Rosetta, so the ARM64 and x86-64 targets can be tested on one machine.
* `./test/run-tests.sh -a arm64 -d .` runs both suites together, matching what CI and the Docker images execute.

The expected assembly fixtures act as a record of what the backends emit, while the end-to-end suite verifies their correctness. A backend that emits wrong instructions is caught when the compiled binary runs, not just when its assembly text is diffed.

### End-to-End Tests

Each end-to-end test consists of a Brocoli source file in `test/e2e/` paired with matching files beside it:

* `<name>.out` - expected standard output
* `<name>.args` - command-line arguments, on a single line
* `<name>.stdin` - standard input
* `<name>.xfail` or `<name>.<arch>.xfail` - marks a known failure (either globally or for a specific architecture) along with the reason

Adding a test only requires dropping its files into `test/e2e/`, with no script changes needed. A failing test with an `.xfail` file is treated as an expected failure. If an `.xfail` test starts passing, the runner reports it so the `.xfail` file can be removed alongside the fix. All known failures are tracked in [`docs/known_bugs.md`](docs/known_bugs.md). Each `.out` file is written from what the program should print rather than from the compiler's current output, so a bug is never accidentally recorded as expected behavior.

```bash
./test/e2e.sh -a arm64                      # run every test
./test/e2e.sh -a x86_64 globals switch_1    # run specific tests
```

To build the test suite and generate a local coverage report with `llvm-cov`, run:

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug -DUSE_SANITIZER="Address;Undefined" -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DIWYU=OFF -DENABLE_TEST_COVERAGE=ON
cmake --build build --parallel "$(nproc 2>/dev/null || sysctl -n hw.ncpu)"
cmake --build build --target coverage
```

## The Standard Library

The standard library is written in hand-crafted assembly under `stdlib/<arch>/<os>/stdlib.s`, with its compiled object file committed right beside it so the compiler and test suite never have to assemble it. After modifying a `stdlib.s` file, use the `stdlib` target to re-assemble the objects inside the `Dockerfile.stdlib` image:

```bash
cmake --build build --target stdlib
```

* Docker is required. Without it, the target is unavailable and the compiler and test suite fall back to the committed object files.
* Linux objects are assembled with GNU cross binutils, and Darwin objects are assembled with the Clang integrated assembler, so no Mac or macOS SDK is required.
* Only objects whose `stdlib.s` source has changed are re-assembled.
* `CREDENCE_STDLIB_PLATFORMS` filters which platforms are built, such as `-DCREDENCE_STDLIB_PLATFORMS="arm64/linux"`. The cross-compilation toolchains set this automatically for their target platform.

**Note**: Commit the updated `stdlib.o` files alongside any change to `stdlib.s`.

## The Lexer

`credence/language/lexer.cc` is generated from `lexer.re` using [re2c](https://github.com/skvadrik/re2c) and committed to the repository. After editing `lexer.re` (with `re2c` installed), regenerate it with:

```bash
cmake --build build --target regenerate_lexer
```

The `#line` directives in `lexer.cc` are kept relative to the source directory, and the generated file is automatically formatted with `clang-format`.

**Note**: Commit `lexer.cc` alongside any change to `lexer.re`.

## Printing the AST and HIR

The `ast` target prints the AST as JSON, and the `hir` target prints the HIR of each expression on a single line after semantic analysis transforms it. Pass `-p` to print either representation as a tree:

```bash
credence -t hir -p -o stdout examples/unions.b
```

```
main:
pointer
└── symbol
    ├── lvalue v.text
    └── literal "a unit square":string:13
```

Because the `hir` target stops after semantic analysis and does not run the IR, it can still inspect programs that the IR does not lower yet.

## Debugging Tools

### trace.sh

`scripts/trace.sh` prints every stage of the compiler for a single source file, from the AST down to the assembly for each target, with a heading above each stage. Use `-s` to isolate a single stage:

```bash
./scripts/trace.sh examples/walkthrough.b
./scripts/trace.sh -s ir examples/walkthrough.b
```

### The Symbol Table and Queue

* **`-s`**: Prints the hoisted symbol table before the main output, including the target's standard library and syscall functions.
* **`-q`**: Prints each expression's postfix queue before the main output, in the order the IR reads it.
* **`-n`**: Excludes standard library symbols from the symbol table, matching how the expected assembly tests run.

```bash
credence -t ir -q examples/walkthrough.b
```

```
printf _p5_3 ("%d\n":string:3) = _p6_4 x = _p5_3 _p6_4 PUSH PUSH CALL
a b +
```

### Ordered_Map::at

When a key is missing from an `Ordered_Map`, `at` throws an error reporting the missing key along with the caller's file, line, and function name. Debug builds also include a backtrace:

```
Ordered_Map::at: the key 'v.text' does not exist
    in '<the file of the caller>'
    at line <the line of the caller>
  ::: '<the function of the caller>'
<the backtrace>
```

The function listed after `:::` is the direct caller of `at`, and the backtrace below it leads back to the visitor.

### x86_64_runner.sh

`bin/x86_64_runner.sh` executes an x86-64 Linux binary inside the `Dockerfile.x86_64` image. Pass `-t` to trace its syscalls with `strace`, or `-g` to attach a GDB server for debugging. Run it with `--help` to see the remaining options.

## Recipes

### Trace One Statement

To see what a specific statement compiles to, drop it into a small file and compare its ITA against the emitted assembly:

```bash
./scripts/trace.sh -s ir small.b
./scripts/trace.sh -s arm64 small.b
```

Each quadruple in the ITA lowers to a handful of instructions in the same order. Labels carry over as well, so `_L3` in the ITA becomes `._L3__rule` in the assembly.

### Compare With Clang

Clang's `-O0` output is a useful reference for checking an instruction sequence, even though its register choices and frame layout differ from Credence's. Write the equivalent program in C and forward-declare `printf` instead of including `<stdio.h>` so it compiles cleanly for any target:

```bash
clang -S -O0 --target=arm64-apple-macos -o - walk.c
clang -S -O0 --target=x86_64-linux-gnu -masm=intel -o - walk.c
```

### Find the Inserter of an Instruction

Because every emitted instruction goes through `arm64_add_asm` or `x8664_add_asm`, grepping for a mnemonic will locate the inserters that emit it:

```bash
grep -rn "arm64_add_asm(instructions, ldr" credence/target/arm64
```

To narrow the search, start from the ITA instruction. Each `from_<kind>_ita` method in `<target>/visitor.cc` dispatches to the inserter for that kind, such as `from_mov_ita` for an assignment.

### Add an Expected Assembly Test

An expected assembly test has three parts: a Brocoli source file in `test/fixtures/platform/`, its hoisted symbol table and AST in `test/fixtures/platform/ast/`, and its expected assembly for each OS in `test/<target>/expected/<os>/`:

```bash
credence -t ast -s test/fixtures/platform/name.b > test/fixtures/platform/ast/name.json
credence -t arm64 -n test/fixtures/platform/name.b > test/arm64/expected/bsd/name.s
credence -t x86_64 -n test/fixtures/platform/name.b > test/x86_64/expected/bsd/name.s
```

After generating the fixtures, add a `TEST_CASE` to `test/arm64/generator.cc` and `test/x86_64/generator.cc`. Because assembly for a given OS can only be generated on that OS, the `linux` expected files must be generated on a Linux host or inside the Docker images.

**Note**: Inspect the generated assembly by hand and verify the program with the end-to-end suite before committing it as an expected fixture.

## Troubleshooting

### `Ordered_Map::at: the key '...' does not exist`

In the backend, this usually means an lvalue was never assigned a device or a stack address. Check the function name after `:::`, then trace the program to the quadruple that references that lvalue.

### `Credence could not compile source`

This is a semantic error reported by the frontend, such as an undefined symbol or an out-of-range vector index. It is only a compiler bug if the input program is valid.

### An expected assembly test fails

A backend change altered the emitted instructions. Diff the expected `.s` file against `credence -t <target> -n test/fixtures/platform/<name>.b`. If the change is intentional, update the `.s` files and run the end-to-end suite to verify correctness.

### `as` or `ld` fails on macOS, or asks to install the developer tools

An Xcode or Command Line Tools update removed the SDK that `SDKROOT` is pointing to. Reset it to the current SDK:

```bash
export SDKROOT=$(env -u SDKROOT xcrun --sdk macosx --show-sdk-path)
```

### clang-tidy or IntelliSense cannot find a header

`build/compile_commands.json` is stale, which usually happens after adding a new translation unit or updating an SDK. Re-run the CMake configure step on `build/` with `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`.

## Checklists

### Add an IR Instruction

1. `credence/ir/instruction.h` - add the value to the `Instruction` enum, its name in `operator<<`, and its `from_<kind>_ita` hook on `IR_Visitor`
2. `credence/ir/instruction.cc` - add its case to `IR_Visitor::visit`
3. `credence/ir/statement/` or `credence/ir/assignment/` - emit the instruction in the ITA
4. `credence/ir/visitor.h` and `visitor.cc` - implement its hook on `Frame_Visitor`
5. `credence/target/arm64/visitor.h` and `visitor.cc`, and the corresponding files in `x86_64/` - implement the backend visitor hooks
6. `test/ita.cc`, `test/ir/visitor.cc`, and an expected assembly test - add unit and codegen coverage

### Add a Language Feature

1. `credence/language/lexer.re` - add any new tokens and regenerate the lexer
2. `credence/language/grammar.lark` - update the grammar documentation
3. `credence/language/parser/` - parse the feature into the AST
4. `credence/language/hoisting.cc` - hoist any new declaration forms
5. `credence/language/hir/` - add HIR construction and type checking
6. `credence/ir/` - lower the feature to ITA (and add a new IR instruction if existing ones cannot express it)
7. `test/e2e/` - add an end-to-end program with its `.out` file, and document the feature in the language section of the README

## Vocabulary

* **Pass** - a single walk over the program that reads one representation and produces the next
* **Lowering** - a pass that translates to a simpler representation closer to the machine, such as the AST to the IR, or the IR to target assembly
* **Transforming** - rewriting a tree into another tree at the same level of abstraction, such as turning an AST expression into an HIR tree
* **HIR** - the tree representation of a single expression, with typed values at its leaves
* **IR** - the ITA, consisting of linear quadruples for the entire program
* **Semantic analysis** - the checks that validate what a program means, such as verifying that every name is defined and in scope
* **Type checking** - the part of semantic analysis that assigns a storage class and type to each expression
* **Binding** - recording what the IR computes into the object table
