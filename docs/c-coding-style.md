---
title: C Coding Style
doc_id: STYLE
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-18
category: quality
source_of_truth: true
---

# C Coding Style

## 1. Purpose

This document defines the uniform coding style for C source code in the project.

All C source files, header files, test code, and related implementations must follow this specification.

The purposes of this specification are to:

- Improve code readability and maintainability.
- Keep code style consistent within the project.
- Reduce memory-management and resource-management errors.
- Avoid undefined behavior and implementation-defined behavior.
- Improve code portability.
- Make code review, debugging, and automated testing easier.

If this specification conflicts with an explicit design decision already made by the project, the established design decision takes precedence, and this specification should be updated promptly.

## 2. C Language Standard

### 2.1 Standard Requirements

The project must use an explicit ISO C standard and must not rely on compiler default language extensions.

- Prefer the C11 standard.
- If an existing module explicitly requires C99, the C99 standard may be used.
- Do not introduce features from newer standards without evaluation.
- Do not depend on non-standard extensions of GCC, Clang, or MSVC.
- Do not treat compiler extensions as standard C language features.

### 2.2 Strict Compilation

The project build enables the following warning options uniformly (see the top-level `CMakeLists.txt`):

GCC / Clang:

```bash
-std=c11
-Wall
-Wextra
-Wpedantic
```

MSVC:

```bash
/W4
/utf-8
```

Requirements:

- New code must not introduce new compiler warnings.
- Do not mask code problems by disabling warnings, lowering warning levels, or casually adding warning-suppression options.
- If a warning truly cannot be avoided, explain the reason explicitly and keep the suppression scope as narrow as possible.
- Stricter options such as `-pedantic-errors`, `-Wconversion`, and `-Wshadow` may be used as local pre-commit checks; they are not yet part of the project build. Before enabling them, all new warnings must be resolved and the build must be verified on every platform, and only then may the build configuration be updated.

## 3. File Organization

### 3.1 File Naming

- C source files use the `.c` extension.
- C header files use the `.h` extension.
- Prefer lowercase letters in file names.
- Separate multiple words with underscores.
- A file name should reflect its primary responsibility.

For example:

```text
lexer.c
lexer.h
parser.c
parser.h
macro_processor.c
macro_processor.h
expression.c
expression.h
symbol_table.c
symbol_table.h
```

### 3.2 Source File Organization

Each source file should have a clear functional boundary.

The recommended order of contents is:

1. File header comment.
2. Project-internal header files.
3. Standard library header files.
4. Third-party header files.
5. Private macro definitions.
6. Private type definitions.
7. Static function declarations.
8. Global function implementations.
9. Private function implementations.

Avoid implementing multiple unrelated modules in a single source file.

### 3.3 Header File Organization

Header files should expose the types, constants, and function declarations that a module makes public.

Header files must use include guards:

```c
#ifndef PROJECT_LEXER_H
#define PROJECT_LEXER_H

/* Public declarations. */

#endif /* PROJECT_LEXER_H */
```

Requirements:

- Include guard names must be unique.
- Do not define unnecessary global variables in header files.
- Avoid implementing complex functions in header files.
- Avoid unnecessary header dependencies.
- Prefer forward declarations where they are sufficient.
- A header file must be independently includable.
- Do not rely on other header files to include required declarations indirectly.

## 4. Naming Conventions

Names should carry clear meaning and stay consistent across the whole project.

### 4.1 General Rules

- Avoid names with no real meaning.
- Avoid excessive abbreviation.
- Avoid ambiguous names.
- Use consistent names for the same concept across modules.
- Avoid name conflicts with standard library functions, keywords, and the project's public interfaces.

### 4.2 Variables and Functions

`snake_case` is recommended:

```c
int token_count;
int parse_expression(void);
void initialize_lexer(void);
```

Function names should express an action or behavior.

Variable names should express the data or state they hold.

### 4.3 Type Names

Structures, enumerations, and type definitions should follow the project's uniform naming style.

For example:

```c
typedef struct Token {
    int type;
    const char *text;
} Token;

typedef enum TokenType {
    TOKEN_IDENTIFIER,
    TOKEN_NUMBER,
    TOKEN_STRING
} TokenType;
```

Do not arbitrarily mix several type naming styles across modules.

### 4.4 Macros and Constants

Preprocessor macros use uppercase letters and underscores:

```c
#define MAX_TOKEN_LENGTH 256
#define DEFAULT_BUFFER_SIZE 4096
```

Macro names should have clear meaning.

Avoid defining function-like macros that easily produce side effects. For complex expressions or operations that need type checking, prefer functions or `static inline` functions.

## 5. Code Formatting

The normative source for every rule below is the repository root `.clang-format`. This section
explains what those settings mean and why they were chosen; it does not override them. When this
section and the config file disagree, **the config file wins and this document is the bug**. The
gate is `python tools/format.py --check`; usage and the excluded files are in §9.

### 5.1 Indentation

- Indent with 4 spaces (`IndentWidth: 4`, `TabWidth: 4`).
- Do not indent code with tabs (`UseTab: Never`).
- Keep indentation consistent within a code block.
- Do not mix different indentation styles.

Continuation lines are indented by the formatter, not by hand: `AlignAfterOpenBracket: Align`
aligns arguments after an open parenthesis, and a continuation that cannot be aligned gets a
4-space hanging indent. Never pad with spaces to line something up — the next `format.py` run will
move it.

### 5.2 Braces

Opening braces stay on the same line as the statement or the function signature
(`BreakBeforeBraces: Attach`). The uniform style is:

```c
if (condition) {
    do_something();
} else {
    do_something_else();
}
```

Single-statement bodies also use braces (`readability-braces-around-statements`, with
`ShortStatementLines: 1` so a one-line body still gets them):

```c
if (condition) {
    do_something();
}
```

Function definitions use the same style:

```c
int parse_token(void) {
    return 0;
}
```

A brace on its own line (Allman style) is not used anywhere in this project.

### 5.3 Spacing

- Put spaces on both sides of binary operators and assignment operators.
- Put one space after a comma and after a semicolon inside a `for` header.
- Put one space between a keyword and its opening parenthesis (`if (`, `while (`, `return (`).
- Put no space between a function name and its parameter list (`parse_token(`).
- Bind the asterisk to the name, not the type (`PointerAlignment: Right`): `TokVec *tv`, not
  `TokVec* tv`.
- Keep cast expressions clear: `(Tok *)realloc(...)`, with one space after the cast.

For example:

```c
int result = left + right;

if (result > 0) {
    process_result(result);
}
```

### 5.4 Line Length

Keep a single line within 100 characters (`ColumnLimit: 100`).

Anything longer is wrapped by the formatter: argument lists break at commas, boolean chains break
before the operator, and long ternaries break after the condition. Do not hand-wrap and do not
insert padding to force an alignment — both are undone by the next run.

Two things the formatter cannot break, and which are therefore allowed to exceed the limit:
string literals (its contents are never rewritten, so a long format string stays on one line) and
a single unbreakable token. Prefer splitting such a string into adjacent literals over leaving an
exceptionally long line.

Do not break readability merely to satisfy the line-length limit; if a construct is genuinely
clearer on one long line, keep it and the gate will agree as long as it is inside the limit.

### 5.5 Comments

Comments should explain the purpose of the code, its constraints, and non-obvious implementation details.

Avoid restating what the code already makes clear.

Recommended:

```c
/*
 * Expand a macro invocation.
 *
 * Returns zero on success and a non-zero error code on failure.
 */
int expand_macro(Macro *macro);
```

Complex algorithms, special boundary conditions, and counter-intuitive behavior should be explained as needed.

## 6. Data Types

### 6.1 Fundamental Types

Choose data types according to actual semantics.

- When `char` represents character or byte data, state its signedness requirement explicitly.
- Use `int` for general integer arithmetic.
- Use `size_t` for object sizes and array indices.
- Use `ptrdiff_t` for pointer differences.
- Use the fixed-width integer types from `<stdint.h>` for data with an explicit bit width.

For example:

```c
#include <stddef.h>
#include <stdint.h>

uint8_t opcode;
uint32_t instruction;
uint64_t address;
size_t buffer_size;
```

Do not assume that `int`, `long`, and pointers have the same width on different platforms.

### 6.2 Fixed-Width Integers

When machine-instruction encoding, file formats, and binary data are involved, prefer integer types with explicit bit widths.

For example:

```c
uint8_t opcode;
uint16_t operand;
uint32_t displacement;
uint64_t address;
```

Do not define binary file formats directly in terms of the host platform's integer widths.

### 6.3 Boolean Type

Use `bool`, `true`, and `false` from `<stdbool.h>`.

```c
#include <stdbool.h>

bool is_valid = true;
```

Unless there is an explicit interface-compatibility requirement, do not simulate booleans with integers.

### 6.4 Enumeration Types

Enumerations represent a finite set of discrete states.

```c
typedef enum ParserStatus {
    PARSER_OK,
    PARSER_ERROR,
    PARSER_EOF
} ParserStatus;
```

All valid states of an enumeration should be handled explicitly.

Enumeration values that come from external input must be validated.

## 7. Variables and Memory Management

### 7.1 Initialization

Variables must be initialized before first use.

Prefer initialization at definition:

```c
int token_count = 0;
char *buffer = NULL;
```

Never read an uninitialized variable.

### 7.2 Pointers

- Pointer variables should be initialized explicitly.
- Confirm a pointer's validity before using it.
- Never dereference a null pointer.
- Never use memory that has already been freed.
- Never return the address of a local automatic variable.
- Never perform arithmetic on an invalid pointer.
- Never free the same dynamic memory twice.

Recommended:

```c
char *buffer = NULL;

buffer = malloc(buffer_size);

if (buffer == NULL)
{
    return ERROR_OUT_OF_MEMORY;
}
```

### 7.3 Dynamic Memory

Dynamic memory must follow explicit ownership rules.

For every dynamically allocated object, the following must be clear:

- Who allocates it.
- Who owns the object.
- Who frees it.
- The object's valid lifetime.
- Whether multiple modules may share access.

The following must be guaranteed:

- No memory leaks.
- No double frees.
- No out-of-bounds access.
- No use after free.
- No unnecessary memory copies.

When using `realloc`, accept the return value through a temporary pointer so the original pointer is not lost if allocation fails.

```c
void *new_buffer = realloc(buffer, new_size);

if (new_buffer == NULL)
{
    /* The original buffer remains valid. */
    return ERROR_OUT_OF_MEMORY;
}

buffer = new_buffer;
```

### 7.4 Buffers

Every buffer operation must consider capacity and boundary conditions.

Check:

- Whether the buffer is null.
- Whether the current length exceeds capacity.
- Whether growth arithmetic may overflow.
- Whether the copy length is valid.
- Whether the string needs room for a terminator.

Do not assume that input data matches the expected length.

## 8. Function Design

### 8.1 Single Responsibility

A function should be responsible for one clear task wherever possible.

Avoid mixing lexing, parsing, macro expansion, and instruction encoding in a single function.

### 8.2 Parameters

Function parameters should have clear input and output semantics.

For multiple output parameters, make their purpose explicit in the interface design.

For large structures, pass by pointer as appropriate to avoid unnecessary copying.

### 8.3 Return Values

Functions must have clear return-value semantics.

- Success and failure states must be distinguishable.
- Do not ignore important return values. If a function returns a status, the caller either checks it
  or states why it cannot fail at this call site.
- Keep one error-representation scheme per module: either a status code returned directly, or an
  out-parameter plus a status, never both for the same function.
- A function returning a pointer signals failure with `NULL` and documents what `NULL` means,
  including whether the caller owns the result.
- Do not encode failure in a value that is also a legal result (for example returning `-1` for both
  "error" and "the answer was -1"); use an out-parameter or a status code.

## 9. Automated Formatting and Static Analysis

Formatting is not a matter of taste in this repository: one config file decides, one command applies
it, and the commit gate enforces it. This section is the operating manual for that chain.

### 9.1 Configuration

The only normative formatting file is `.clang-format` at the repository root. Its contents:

```yaml
Language: Cpp
BasedOnStyle: LLVM
IndentWidth: 4
TabWidth: 4
UseTab: Never
AlignAfterOpenBracket: Align
AccessModifierOffset: -4
ColumnLimit: 100
BreakBeforeBraces: Attach
PointerAlignment: Right
```

Each setting maps to a rule in §5:

| Setting | Value | Rule |
| --- | --- | --- |
| `IndentWidth` / `TabWidth` / `UseTab` | 4 / 4 / Never | §5.1 — spaces only, 4 per level |
| `AlignAfterOpenBracket` | `Align` | §5.1 — arguments line up after `(` |
| `AccessModifierOffset` | `-4` | §5.1 — `public:`/`private:` outdent by one level |
| `BreakBeforeBraces` | `Attach` | §5.2 — opening brace on the same line |
| `PointerAlignment` | `Right` | §5.3 — `TokVec *tv` |
| `ColumnLimit` | 100 | §5.4 — line length |

`BasedOnStyle: LLVM` supplies everything not listed; do not add settings "just to be safe" without
adding the corresponding rule in §5, and do not change a value here without changing §5 in the same
commit.

**Version matters.** Different LLVM releases wrap differently even with an identical config. The
baseline is clang-format 23.1.4, which is what `.github/workflows/ci.yml` pins. Upgrading the
binary means re-running `python tools/format.py` and reviewing the resulting diff as a formatting
change of its own, never mixed into a feature commit.

### 9.2 Running the formatter

`tools/format.py` is the entry point; it locates clang-format, applies `--style=file` so the
repository config is always used, and skips the files in §9.3.

| Command | Effect |
| --- | --- |
| `python tools/format.py` | Rewrite every managed file in place. |
| `python tools/format.py --check` | Report non-conforming files and exit 1; write nothing. |
| `python tools/format.py --check --staged` | Same, restricted to files staged for commit. This is what the hook runs. |
| `python tools/format.py <paths>` | Same as above but limited to the given files. |
| `python tools/format.py --tidy` | Run clang-tidy instead of clang-format (§9.4). |

Managed files are the git-tracked C sources and headers under `src/` and `include/tatum/`, minus
§9.3.

### 9.3 Excluded files

Five files are outside the formatter's reach on purpose:

| File | Why |
| --- | --- |
| `src/diag_codes_table.h` | Generated by `tests/gen_diag_codes.py`; reformatting breaks `--check`. |
| `src/lang_cpu_tables.h` | Generated by `tools/gen_cpu_tables.py`; same reason. |
| `src/lang_insn_tables.h` | Generated by `tools/gen_insn_tables.py`; same reason. |
| `src/lang_asm_reserved.h` | Generated by `tools/gen_nasm_unimplemented.py`; same reason. |
| `src/nasm_use_pkgs.h` | NASM 3.02 `macros/*.mac` copied verbatim; the bytes are the point. |

Generated files are edited by changing their generator's output and regenerating, never by hand and
never by the formatter. If a new generated header is added, add it to `EXCLUDE` in
`tools/format.py` in the same commit that adds the generator.

### 9.4 Static analysis

`.clang-tidy` carries the analysis baseline: `clang-analyzer-*`, `bugprone-*`, a selected set of
`cppcoreguidelines-*` (goto, uninitialised variables, narrowing conversions, C-style casts,
reinterpret/const cast, member init, slicing), `google-*` (using-namespace in headers, explicit
constructors, readability casting), and `modernize-*` / `performance-*` / `readability-*` checks
that push toward C11 idioms. `WarningsAsErrors` is deliberately empty: the findings are advisory,
because a few of them (notably `modernize-avoid-c-arrays` on fixed-size instruction tables) would be
wrong to "fix" mechanically.

Run it with:

```sh
cmake -S . -B build -DCMAKE_EXPORT_COMPILE_COMMANDS=ON   # once, to produce the database
python tools/format.py --tidy
```

clang-tidy is **not** part of the commit hook: it needs the compilation database, and a cold run
over the tree is minutes, not milliseconds. It is a review aid — run it on the files you touched
before asking for review, and treat every finding as a question to answer, not a command to obey.

### 9.5 Commit gate and CI

- `.githooks/pre-commit` runs `python tools/format.py --check --staged`. Only the files in the
  commit are checked, so the hook stays fast and an untouched file cannot block unrelated work.
- If staged C/H files exist but clang-format is missing on the machine, the script exits 2 and the
  hook treats that as a failure too, so the commit cannot skip the format test. Install LLVM and
  re-commit. A commit with no C/H files does not need clang-format (`tools/format.py` returns 0
  before looking for the tool).
- `.github/workflows/ci.yml` runs the full `--check` over every managed file on a pinned
  clang-format, so a bypassed local hook cannot land non-conforming code.
- Bypassing the hook with `--no-verify` is a violation (`AGENTS.md` §8). If the gate is red, run
  `python tools/format.py` and re-stage; do not hand-edit to satisfy it and do not disable it.
