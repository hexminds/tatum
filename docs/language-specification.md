---
title: Macro Preprocessing Language Specification
doc_id: LANGSPEC
version: 0.11
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-23
category: design
source_of_truth: true
---

# Macro Preprocessing Language Specification

## 1. Document positioning and implementation status

This document specifies the **macro preprocessing language** of the `nasm` dialect (`--syntax=nasm`): macro expansion, conditional assembly, file inclusion and text generation before assembly. Under `--syntax=nasm` this stage expands and assembles in one command, and `-E` stops after expansion (ADR-0260). `--syntax=masm|asm86` use the separate MASM text preprocessor, and the native `tatum` dialect (`--syntax=tatum`, the default) has its own `#` macro system specified in [`docs/syntax-v0.1.md`](syntax-v0.1.md); those are **not** covered by this document.

Implemented in this preprocessor:

- Lexing, expressions, the macro system, conditional directives, `%include`, `%depend`, the context stack and string directives of the preprocessing language; syntax and semantics are in [`docs/keywords.md`](keywords.md).
- The macro system's data structures and expansion algorithm, in [`docs/macro-system.md`](macro-system.md).
- The command-line interface and output-file safety behavior, in [`docs/keywords.md`](keywords.md) §7.

Specified in [`docs/syntax-v0.1.md`](syntax-v0.1.md) (the native `tatum` dialect's normative spec) rather than here:

- Syntax and semantics of assembly instructions and pseudo-ops.
- Assembly semantics of sections/segments, symbols, relocations, immediates and addressing modes.
- Machine-code encoding and object-file (ELF/COFF/Mach-O, etc.) generation.

## 2. Translation unit

- Input is processed as a **byte stream**, with no assumption about character encoding.
- A physical line ends with `\n` (`\r\n` is also accepted); the file may lack a final newline.
- When the last character of a line is `\`, it is joined with the next physical line into one logical line; trailing whitespace after `\` does not form a continuation.
- The logical line is the basic unit of processing; except for continuations and multi-line block comments, directives, expressions and macro invocations do not span lines. Line comments and strings do not span lines either.

## 3. Output contract

Preprocessor output is **text** handed to the downstream assembler, with the following rules:

- Comments are classified along two orthogonal dimensions: **form** (line/block comment) and **retention** (retainable/non-retainable); retention only determines whether a comment goes into the output or is removed, and comments are transparent to the semantic layer. The default rule table provides four representations: `;` retainable line comment, `;;` non-retainable line comment, `/* */` retainable block comment, `/** **/` non-retainable block comment; when a start token conflicts, the non-retainable rule wins by default, and `comment-priority`/`--comment-priority` can switch to retainable-first. The rule table can also be configured via the `comments` config key or the `--comment` command-line option (see [`docs/keywords.md`](keywords.md) §1.2 and §7.1). Block comments do not nest by default; config key `comment-nesting` or `--comment-nesting on` enables nesting, where inner start/end delimiters pair up (max 32 levels).
- Lines not modified by macro expansion or directives and containing no non-retainable comments are output byte-for-byte as input (including leading whitespace and comments).
- Modified lines are re-rendered by tokens: with `whitespace` = `preserve` (default), each token's original whitespace bytes are emitted (spaces and tabs preserved as-is; in-place replacement: macro text deleted/replaced, other whitespace retained); with `normalize`, leading whitespace is kept at its original column and whitespace between tokens is normalized to a single space. When an empty macro is deleted, its leading whitespace is merged into the next token; if whitespace exists both before and after the empty macro, config key `empty-ws` (or `--empty-ws`) = `keep` (default) retains both leading and following whitespace, while `drop` retains only the leading whitespace. Retainable comments are output as-is. The mode is selected via config key `whitespace` or `--whitespace`, with the command-line option taking precedence.
- Non-retainable line comments are deleted; non-retainable block comments are deleted but their internal newlines are preserved, so output line count matches input; in normalize mode a single space is emitted when there is no internal newline, while in preserve mode no extra space is inserted.
- Lines inside macro bodies are always rendered by tokens, never taking the byte-level fast path; `%rep` bodies follow the rules of their location (rendered when inside a macro body; unmodified lines at top level may still take the byte-level fast path).
- Every output logical line ends with one `\n`; if the input's last line lacks a newline, the output still appends one.
- Preprocessor directive lines produce no output; `%dnl` can delete a whole line or the trailing content of a line.
- `--line-markers` inserts a `%line <line> "<file>"` line whenever the source position changes, for the downstream assembler to reconstruct source positions; when the line comes from a macro body or `%rep`, additional fields are appended (`%line 7 "a.asm" "two"`, `%line 9 "a.asm" "m" "@2" "outer"`, ADR-0063 / ADR-0064: inner to outer, `@n` is the `%rep` round, more than 8 levels written as `...`).
- In `-M` mode the preprocessor text above is not output; instead one Make dependency rule is emitted: dependencies come from the main input file, successfully opened `%include` files and files referenced by `%depend` (deduplicated in first-appearance order); the rule is written to the file specified by `-o` or to stdout. No dependency rule is emitted when a diagnostic error occurs during processing. Target derivation and path-escaping rules are in [`docs/keywords.md`](keywords.md) §7.
- On Windows, files are read/written in text mode, so `\r\n` and `\n` may be normalized into each other.

## 4. Diagnostics and exit codes

- Syntax, macro, expression and I/O errors are all reported with a source location, in the default format `file:line: error|warning: message`; when unrelated to a file, `tatum: error: message` is used. Unterminated strings and block comments report `unterminated string` / `unterminated block comment`, located at the line of the starting token.
- Diagnostic errors do not by default stop processing of subsequent lines/files; the error count determines the final result. The sole exception is `%fatal`: after reporting the error it terminates all processing immediately (exit code 1). When writing to stdout, content already written before termination is retained; with `-o`, the temporary file is deleted and the target file left unchanged.
- Exit codes: 0 success; 1 processing error; 2 command-line usage error or memory allocation failure.
- Memory allocation failure is fatal: `out of memory` is reported and the process exits immediately with code 2 (public API behavior is in [`docs/high-level-design.md`](high-level-design.md) §8).
- When an output file is specified, writes are atomic: write `<output>.tmp` first, replace the target only on success; on failure the existing output is preserved and no temporary file remains.
- Input and output pointing to the same file is a direct error (exit code 1), without truncating the source.

## 5. Boundary with the downstream assembler

The preprocessing stage does not understand assembly semantics:

- Except for literals, macro names and directive names, identifiers are never resolved as symbols.
- Expressions only perform compile-time constant evaluation and produce no relocation entries.
- Content on a line other than directive prefixes and their tokens is passed through as text, with no instruction-validity checking.

Therefore preprocessor output must still be a syntactically complete assembly source file; if macro expansion produces illegal assembly text, it is reported by the downstream assembler.
