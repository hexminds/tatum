---
title: 架构决策记录（ADR）索引与规则
doc_id: ADR-INDEX
version: 1.198
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# 架构决策记录（ADR）

ADR 记录**为什么这样设计**，而不是「设计了什么」。设计内容在 `design-insn-tables.md`、`high-level-design.md`、`syntax-v0.1.md`；规则在 `../AGENTS.md`。ADR 只负责决策与理由。

> **读法**：§3 主表只给编号、标题、状态与分卷锚点；完整摘要在 [`digests/`](digests/) 按编号区间分卷。先在主表定位，再点「摘要」进分卷；决策权威始终是对应的 ADR 文件本身。主表已加入 `development-status.md` 的「禁止整读」清单。

## 1. 何时必须新开 ADR

按 `../process/change-control.md` 的分级，**L2 / L3 变更一律需要 ADR**。本项目的具体触发条件：

- 语言可见行为变化：`syntax-v0.1.md` 中的规范性条款、语法或语义调整，新增/删除助记符的**语义**（纯数据补行不算）。
- 公共契约变化：`include/tatum/tatum.h` 的 API、诊断格式（`file:line:col: error|warning|note:`）、CLI 选项、stdout/stderr 分工、退出码语义。
- 指令表三层边界变化：新增编码种类（需要改 `lang_asm.c`）、类型词语义调整、寄存器类扩展机制变化。
- 生成物契约变化：新增生成物、改变生成器与检查脚本的对应关系、允许手改生成物。
- 验证与门禁策略变化：验证矩阵（`../testing.md` §1.1）、跳过语义（如 Node 缺失 → SKIP 77）、外部核对工具引入或版本要求。
- 构建与跨平台策略变化：构建系统、编译器选项基线、平台抽象层边界、换行/编码策略。
- 引入新的**运行时**依赖（测试期/生成期工具不算，但必须在 `testing.md` 登记版本与缺失时的跳过语义）。

**不需要 ADR**：修 bug、第一层纯数据补行（只改 `insns.dat`）、补测试、文档措辞、不改变契约的内部重构（L0/L1）。

> 判断不清时开 ADR。写一份被否决的 ADR 几乎没有成本；漏记一个决策造成的漂移很难回收。

## 2. 状态机

```
Proposed ──▶ Accepted ──▶ Superseded（由新 ADR 明确指向）
    │              └────▶ Deprecated（不再适用，但无替代）
    └──────▶ Rejected（记录否决理由，编号不回收）
```

- 只有 `Accepted` 的 ADR 具有约束力。
- `Superseded` / `Deprecated` 的 ADR **不删除**，正文顶部必须写明替代者。
- 编号四位递增、全局唯一、**永不复用**；被否决的提案也保留编号。
- 修改 `Accepted` ADR 的实质内容应新开 ADR 并把旧的标为 `Superseded`，而不是原地改写。

## 3. 索引

| 编号 | 标题 | 状态 | 全文摘要 |
| --- | --- | --- | --- |
| [ADR-0001](0001-instruction-table-three-layers.md) | Instruction tables use a three-layer data-driven boundary | Accepted | [摘要](digests/0001-0050.md#adr-0001) |
| [ADR-0002](0002-first-match-ordering.md) | Instruction matching uses first-match, with data row order expressing precedence | Accepted | [摘要](digests/0001-0050.md#adr-0002) |
| [ADR-0003](0003-generated-artifacts.md) | Generated artifacts must come from their generator, byte for byte | Accepted | [摘要](digests/0001-0050.md#adr-0003) |
| [ADR-0004](0004-macro-arg-splitting.md) | Macro arguments split by depth/brace rules, done before the syntax layer | Accepted | [摘要](digests/0001-0050.md#adr-0004) |
| [ADR-0005](0005-docs-only-verification.md) | Documentation-only changes skip the rebuild and run only the documentation checks | Accepted | [摘要](digests/0001-0050.md#adr-0005) |
| [ADR-0006](0006-two-frontends-one-binary.md) | Preprocessor and assembler share one executable with two front ends | Accepted | [摘要](digests/0001-0050.md#adr-0006) |
| [ADR-0007](0007-agents-slimming.md) | Contract slimming assumes section numbers stay unchanged | Superseded | [摘要](digests/0001-0050.md#adr-0007) |
| [ADR-0008](0008-agents-contract-form-and-task-cards.md) | AGENTS.md becomes a contract summary, and task cards become a gate | Accepted | [摘要](digests/0001-0050.md#adr-0008) |
| [ADR-0009](0009-seg-override-and-far-pointer.md) | Syntax and encoding boundaries for 16-bit segment overrides and far pointers | Accepted | [摘要](digests/0001-0050.md#adr-0009) |
| [ADR-0010](0010-8086-encoding-correctness.md) | Encoding correctness for the 8086 target: capability boundary and the implicit-1 form | Accepted | [摘要](digests/0001-0050.md#adr-0010) |
| [ADR-0011](0011-desc-insn-operand-size-prefix.md) | 16-bit operands of descriptor-table instructions must emit 0x66 | Accepted | [摘要](digests/0001-0050.md#adr-0011) |
| [ADR-0012](0012-8086-completeness.md) | 8086 target completeness: short encodings, 0F gating and long-branch expansion | Accepted | [摘要](digests/0001-0050.md#adr-0012) |
| [ADR-0013](0013-seg-prefix-word-implicit-memory.md) | Segment prefix words for instructions with implicit memory access | Accepted | [摘要](digests/0001-0050.md#adr-0013) |
| [ADR-0014](0014-fixed-non-64-mode-qualifier.md) | The FIXED spec gains a "non-64-bit" mode qualifier, closing the silent acceptance of segment-register push/pop | Accepted | [摘要](digests/0001-0050.md#adr-0014) |
| [ADR-0015](0015-label-name-reserved-words.md) | Reject label-definition names that the operand position would claim first | Accepted | [摘要](digests/0001-0050.md#adr-0015) |
| [ADR-0016](0016-moffs-symbol-offset.md) | `moffs` absolute addresses accept symbolic offsets (amending ADR-0012 D5) | Accepted | [摘要](digests/0001-0050.md#adr-0016) |
| [ADR-0017](0017-fs-gs-segment-registers.md) | The `fs`/`gs` segment registers and "register-level CPU tiers" | Accepted | [摘要](digests/0001-0050.md#adr-0017) |
| [ADR-0018](0018-mov-sreg-operand-width.md) | Operand-width semantics of `mov` with segment registers (`8C`/`8E`) | Accepted | [摘要](digests/0001-0050.md#adr-0018) |
| [ADR-0019](0019-enter-double-immediate.md) | The double-immediate form of `enter` (`imm16` + `imm8`) | Accepted | [摘要](digests/0001-0050.md#adr-0019) |
| [ADR-0020](0020-386-32bit-operand-size.md) | 80386 instruction-set completion (stage one: 32-bit operand size) | Accepted | [摘要](digests/0001-0050.md#adr-0020) |
| [ADR-0021](0021-386-new-instructions.md) | 80386 instruction-set completion (stage two: 386 additions) | Accepted | [摘要](digests/0001-0050.md#adr-0021) |
| [ADR-0022](0022-control-debug-test-registers.md) | 80386 instruction-set completion (stage three: control/debug/test registers) | Accepted | [摘要](digests/0001-0050.md#adr-0022) |
| [ADR-0023](0023-32bit-addressing.md) | 80386 instruction-set completion (stage four: 32-bit addressing) | Accepted | [摘要](digests/0001-0050.md#adr-0023) |
| [ADR-0024](0024-bits-32.md) | 80386 instruction-set completion (stage five: `bits 32`) | Accepted | [摘要](digests/0001-0050.md#adr-0024) |
| [ADR-0025](0025-short-form-selection.md) | Short forms and immediate-width selection | Accepted | [摘要](digests/0001-0050.md#adr-0025) |
| [ADR-0026](0026-sys-286-family.md) | The 80286 system-instruction family: LAR / LSL / ARPL… | Accepted | [摘要](digests/0001-0050.md#adr-0026) |
| [ADR-0027](0027-far-pointer-symbol.md) | Symbol evaluation in far pointers (bin) and the boundary of "no relocations" | Accepted | [摘要](digests/0001-0050.md#adr-0027) |
| [ADR-0028](0028-listing-symbols-xref.md) | The listing's symbol table and cross-reference appendix | Accepted | [摘要](digests/0001-0050.md#adr-0028) |
| [ADR-0029](0029-perf-reg-lookup.md) | Performance: register lookup as a generated sorted index + binary search | Accepted | [摘要](digests/0001-0050.md#adr-0029) |
| [ADR-0030](0030-small-fixes.md) | Pre-existing encoding/listing cleanups (xchg short form, les explicit width, listing seg:off) | Accepted | [摘要](digests/0001-0050.md#adr-0030) |
| [ADR-0031](0031-correctness-gaps.md) | Correctness gaps closed (imm64, rax accumulator, aliases, 64-bit segment override, ELF alignment, character constants) | Accepted | [摘要](digests/0001-0050.md#adr-0031) |
| [ADR-0032](0032-length-optimization.md) | Encoding-length selection (zero-extended mov imm32 short form, [reg*s] address compression) | Accepted | [摘要](digests/0001-0050.md#adr-0032) |
| [ADR-0033](0033-name-lookup-scaling.md) | Name lookup at scale (symbol-table growth, sorted binary search for global and relocations) | Accepted | [摘要](digests/0001-0050.md#adr-0033) |
| [ADR-0034](0034-listing-xref-scaling.md) | Listing cross-references at scale ((name,line) hash set plus sorted grouping) | Accepted | [摘要](digests/0001-0050.md#adr-0034) |
| [ADR-0035](0035-const-scope-lookup.md) | `#const` scope lookup at scale (linear for small scopes, hashing for large ones) | Accepted | [摘要](digests/0001-0050.md#adr-0035) |
| [ADR-0036](0036-relax-pass-merge.md) | Reuse the final relaxation round as the first pass | Accepted | [摘要](digests/0001-0050.md#adr-0036) |
| [ADR-0037](0037-text-interning.md) | Text interning pool (token text becomes borrowed) | Accepted | [摘要](digests/0001-0050.md#adr-0037) |
| [ADR-0038](0038-slice-aliasing.md) | Token arrays become slice aliases (AST aliases the lexer vector, IR aliases the AST) | Accepted | [摘要](digests/0001-0050.md#adr-0038) |
| [ADR-0039](0039-multi-error-recovery.md) | Multi-error recovery: continue within a layer, do not cascade across layers, and introduce --max-errors | Accepted | [摘要](digests/0001-0050.md#adr-0039) |
| [ADR-0040](0040-preproc-nasm-parity.md) | Accept the .nolist modifier and make single-line macro redefinition and %undef of an undefined macro silent | Accepted | [摘要](digests/0001-0050.md#adr-0040) |
| [ADR-0041](0041-32bit-register-availability-check.md) | Move the 16/32-bit register-availability check into the single form-emission entry point | Accepted | [摘要](digests/0001-0050.md#adr-0041) |
| [ADR-0042](0042-vmovq-wig-encoding.md) | Use WIG encoding for vmovq's memory forms and split the GPR and memory-source data rows | Accepted | [摘要](digests/0001-0050.md#adr-0042) |
| [ADR-0043](0043-3dnow-suffix-encoding.md) | Adopt a dedicated encoding kind (kind=10) for 3DNow!'s `0F 0F /r + suffix imm8` shape | Accepted | [摘要](digests/0001-0050.md#adr-0043) |
| [ADR-0044](0044-prefetchw-feature-bits.md) | Switch PREFETCHW / PREFETCHWT1 to their own feature bits, no longer gated on sse | Accepted | [摘要](digests/0001-0050.md#adr-0044) |
| [ADR-0045](0045-win64-coff-output.md) | Adopt a win64 (COFF AMD64) object file output | Accepted | [摘要](digests/0001-0050.md#adr-0045) |
| [ADR-0046](0046-symbol-type-directive.md) | The symbol `type` directive (STT_FUNC / STT_OBJECT) | Accepted | [摘要](digests/0001-0050.md#adr-0046) |
| [ADR-0047](0047-macho64-output.md) | Add macho64 (Mach-O x86-64) object file output | Accepted | [摘要](digests/0001-0050.md#adr-0047) |
| [ADR-0048](0048-32bit-object-formats.md) | Add 32-bit object file output (elf32 / win32 / macho32) | Accepted | [摘要](digests/0001-0050.md#adr-0048) |
| [ADR-0049](0049-lang-macro-parity-decisions.md) | P13 language-side alignment: `%rotate` / `%00` / `%?` not included in lang syntax | Accepted | [摘要](digests/0001-0050.md#adr-0049) |
| [ADR-0050](0050-assign-charconst-preserve.md) | `%assign` preserves the raw text when given a pure character constant | Superseded | [摘要](digests/0001-0050.md#adr-0050) |
| [ADR-0051](0051-assign-charconst-numeric-warning.md) | `%assign` restores pure numeric semantics, warns where a character constant folds | Accepted | [摘要](digests/0051-0100.md#adr-0051) |
| [ADR-0052](0052-interactive-assembler-frontend.md) | Add the `tatum-dbg` interactive assembly frontend (DOS … | Accepted | [摘要](digests/0051-0100.md#adr-0052) |
| [ADR-0053](0053-disassembler-shared-tables.md) | The disassembler and assembler share the single insns.dat data source | Accepted | [摘要](digests/0051-0100.md#adr-0053) |
| [ADR-0054](0054-match-select-encode-layering.md) | The three-layer responsibilities of matching / selection / encoding, and how width defaults are evidenced | Accepted | [摘要](digests/0051-0100.md#adr-0054) |
| [ADR-0055](0055-memory-safety-sanitizer-fuzz.md) | Memory safety validation: ASan build configuration and mutation-fuzz smoke… | Accepted | [摘要](digests/0051-0100.md#adr-0055) |
| [ADR-0056](0056-diagnostic-codes.md) | Diagnostic grading and stable error codes | Accepted | [摘要](digests/0051-0100.md#adr-0056) |
| [ADR-0057](0057-diagnostic-suppression.md) | Per-code diagnostic suppression | Accepted | [摘要](digests/0051-0100.md#adr-0057) |
| [ADR-0058](0058-disassembler-dbg-diagnostics.md) | Diagnostics in the disassembler and interactive frontend (DS / DB) | Accepted | [摘要](digests/0051-0100.md#adr-0058) |
| [ADR-0059](0059-suppress-scope-review-and-show-suppressed.md) | Suppression-scope review and --show-suppressed… | Accepted | [摘要](digests/0051-0100.md#adr-0059) |
| [ADR-0060](0060-listing-stats.md) | The listing's statistics appendix | Accepted | [摘要](digests/0051-0100.md#adr-0060) |
| [ADR-0061](0061-data-trunc.md) | An explicit truncation construct for data directives | Accepted | [摘要](digests/0051-0100.md#adr-0061) |
| [ADR-0062](0062-xref-columns.md) | The listing cross-reference is precise to the column | Accepted | [摘要](digests/0051-0100.md#adr-0062) |
| [ADR-0063](0063-listing-macro-origin.md) | The listing annotates macro-expansion origin (position channel: `%line` carries the macro name) | Accepted | [摘要](digests/0051-0100.md#adr-0063) |
| [ADR-0064](0064-listing-trace-chain.md) | The listing's expansion chain and %rep iteration number | Accepted | [摘要](digests/0051-0100.md#adr-0064) |
| [ADR-0065](0065-xref-access.md) | Access classification in the listing xref (read/write/read-modify-write/address-taken) | Accepted | [摘要](digests/0051-0100.md#adr-0065) |
| [ADR-0066](0066-disasm-throughput-nfr.md) | The disassembly-throughput criterion (NFR-08) and the rework of output-text generation | Accepted | [摘要](digests/0051-0100.md#adr-0066) |
| [ADR-0067](0067-clang-baseline-ubsan.md) | Adopt a clang-cl validation baseline and land UBSan (trap… | Accepted | [摘要](digests/0051-0100.md#adr-0067) |
| [ADR-0068](0068-number-overflow-mode.md) | The semantics of narrowing sites and the two --number-overflow modes | Accepted | [摘要](digests/0051-0100.md#adr-0068) |
| [ADR-0069](0069-quote-escape-semantics.md) | Align quoted-literal escape semantics with NASM (single/double quotes do not escape, … | Accepted | [摘要](digests/0051-0100.md#adr-0069) |
| [ADR-0070](0070-preproc-listing.md) | The classic frontend (preproc) also supports -l and emits a preprocessor listing | Accepted | [摘要](digests/0051-0100.md#adr-0070) |
| [ADR-0071](0071-assemble-pipeline.md) | The classic frontend does "macro expansion + assembly" in one command, -E emits only the expansion | Accepted | [摘要](digests/0051-0100.md#adr-0071) |
| [ADR-0072](0072-default-frontend-assemble.md) | Default frontend switched to the assembly pipeline: one command produces the artifact | Accepted | [摘要](digests/0051-0100.md#adr-0072) |
| [ADR-0073](0073-times-directive.md) | Introducing times and the $$ section-start offset: layout computes repeat counts from the current position | Accepted | [摘要](digests/0051-0100.md#adr-0073) |
| [ADR-0074](0074-nasm-syntax-mode.md) | Introducing --syntax=nasm: providing NASM-compatible syntax on top of the preprocessor | Accepted | [摘要](digests/0051-0100.md#adr-0074) |
| [ADR-0075](0075-nasm-single-line-macros.md) | Single-line macros and expressions aligned with NASM (%[...], the %? family, %defalias, … | Accepted | [摘要](digests/0051-0100.md#adr-0075) |
| [ADR-0076](0076-nasm-macro-param-specs.md) | Multi-line macro parameter specs aligned with NASM (greedy MIN+/MIN-*, %{A:B}, %+N/%-N, … | Accepted | [摘要](digests/0051-0100.md#adr-0076) |
| [ADR-0077](0077-nasm-preprocessor-functions.md) | Preprocessor functions aligned with NASM (25 functions + the %is*() predicate family) | Accepted | [摘要](digests/0051-0100.md#adr-0077) |
| [ADR-0078](0078-cond-misc-directives.md) | Completing conditional and miscellaneous directives (%ifdirective/%iffile/%note/%pragma/%line) | Accepted | [摘要](digests/0051-0100.md#adr-0078) |
| [ADR-0079](0079-context-locals-and-stackframe.md) | Context-local names and stack-frame directives (%$/$$, %pop name, %stacksize/%arg/%local) | Accepted | [摘要](digests/0051-0100.md#adr-0079) |
| [ADR-0080](0080-standard-macros.md) | Standard macros (__?…?__ builtin macro family, struc NAME, base, … | Accepted | [摘要](digests/0051-0100.md#adr-0080) |
| [ADR-0081](0081-standard-macro-packages.md) | Standard macro packages (%use, capability predicates and six embedded packages) | Accepted | [摘要](digests/0051-0100.md#adr-0081) |
| [ADR-0082](0082-bin-section-align.md) | -f bin multi-section concatenation aligned the NASM way | Accepted | [摘要](digests/0051-0100.md#adr-0082) |
| [ADR-0083](0083-default-rel-abs.md) | NASM default rel\|abs global addressing defaults | Accepted | [摘要](digests/0051-0100.md#adr-0083) |
| [ADR-0084](0084-bracket-seg-override.md) | NASM segment override inside brackets [es:di] | Accepted | [摘要](digests/0051-0100.md#adr-0084) |
| [ADR-0085](0085-incbin.md) | NASM incbin reads an external binary file | Accepted | [摘要](digests/0051-0100.md#adr-0085) |
| [ADR-0086](0086-bin-global-untyped.md) | Accepting untyped global/extern under NASM -f bin | Accepted | [摘要](digests/0051-0100.md#adr-0086) |
| [ADR-0087](0087-db-dw-floats.md) | NASM db/dw 8/16-bit float literals | Accepted | [摘要](digests/0051-0100.md#adr-0087) |
| [ADR-0088](0088-dw-ties-to-even.md) | db/dw float rounding switches to round-half-even | Accepted | [摘要](digests/0051-0100.md#adr-0088) |
| [ADR-0089](0089-obj-global-sym-type.md) | Accepting NASM global sym:function under object formats | Accepted | [摘要](digests/0051-0100.md#adr-0089) |
| [ADR-0090](0090-wrt-gotpc.md) | NASM ELF wrt ..gotpc modifier | Accepted | [摘要](digests/0051-0100.md#adr-0090) |
| [ADR-0091](0091-nasm-opt-level.md) | NASM -O optimization-level switch | Accepted | [摘要](digests/0051-0100.md#adr-0091) |
| [ADR-0092](0092-wrt-family.md) | NASM ELF wrt sibling modifiers (..gotoff/..got/..plt/..sym) | Accepted | [摘要](digests/0051-0100.md#adr-0092) |
| [ADR-0093](0093-obj-sym-bind-vis.md) | Object-format symbol bind/visibility and Mach-O private_extern | Accepted | [摘要](digests/0051-0100.md#adr-0093) |
| [ADR-0094](0094-macho-subsections-via-symbols.md) | Mach-O %pragma macho subsections_via_symbols | Accepted | [摘要](digests/0051-0100.md#adr-0094) |
| [ADR-0095](0095-srcmap-diagnostic-remap.md) | Diagnostic source mapping (lang-stage line numbers to source lines) | Accepted | [摘要](digests/0051-0100.md#adr-0095) |
| [ADR-0096](0096-preproc-stream-read-buffer.md) | Preprocessor switchable streaming input and buffer growth | Accepted | [摘要](digests/0051-0100.md#adr-0096) |
| [ADR-0097](0097-lx-diagnostic-source-map.md) | Making lexer diagnostics report source coordinates (closing the LX… gap) | Accepted | [摘要](digests/0051-0100.md#adr-0097) |
| [ADR-0098](0098-macro-definition-note.md) | Macro-body diagnostics gain a definition-site note (closing the D5 gap) | Accepted | [摘要](digests/0051-0100.md#adr-0098) |
| [ADR-0099](0099-dwarf-debug-info.md) | Assembler frontend -g DWARF debug info (stage one: ELF32/ELF64) | Accepted | [摘要](digests/0051-0100.md#adr-0099) |
| [ADR-0100](0100-warning-error-policy.md) | Warning grading (-W/-w option family and warning→error promotion) | Accepted | [摘要](digests/0051-0100.md#adr-0100) |
| [ADR-0101](0101-debug-info-other-formats.md) | Other object formats for assembler frontend -g debug info (Mach-O DWARF / win CodeView 8) | Accepted | [摘要](digests/0101-0150.md#adr-0101) |
| [ADR-0102](0102-debug-consumer-compatibility.md) | Debug artifact consumer compatibility fixes (ELF aranges / COFF symbol table / CodeView) | Accepted | [摘要](digests/0101-0150.md#adr-0102) |
| [ADR-0103](0103-terminal-color-theme.md) | Terminal colors and configurable themes for tatum and tatum-dbg | Accepted | [摘要](digests/0101-0150.md#adr-0103) |
| [ADR-0104](0104-dbg-raw-mode-line-editor.md) | tatum-dbg's raw-mode line editor and live syntax highlighting | Accepted | [摘要](digests/0101-0150.md#adr-0104) |
| [ADR-0105](0105-coverage-guided-fuzz.md) | Coverage-guided fuzz: an in-process libFuzzer harness | Accepted | [摘要](digests/0101-0150.md#adr-0105) |
| [ADR-0106](0106-listing-chain-and-nobits-size.md) | Expansion chain and empty-byte lines in listings (-l) | Accepted | [摘要](digests/0101-0150.md#adr-0106) |
| [ADR-0107](0107-ubsan-location-and-structured-mutation.md) | UBSan source-line locations and libFuzzer structured mutation | Accepted | [摘要](digests/0101-0150.md#adr-0107) |
| [ADR-0108](0108-windows-vt-input-bracketed-paste.md) | Switching Windows raw input to a VT byte stream to support bracketed paste | Accepted | [摘要](digests/0101-0150.md#adr-0108) |
| [ADR-0109](0109-multiline-paste-line-queue.md) | Multi-line paste is queued by line instead of merged into one | Accepted | [摘要](digests/0101-0150.md#adr-0109) |
| [ADR-0110](0110-paste-line-position-hint.md) | Paste queue line shows a line-start position hint (1/3) | Accepted | [摘要](digests/0101-0150.md#adr-0110) |
| [ADR-0111](0111-paste-queue-saturation.md) | Paste-queue saturation drops whole lines and says so | Accepted | [摘要](digests/0101-0150.md#adr-0111) |
| [ADR-0112](0112-execution-engine-scope.md) | Scope and start conditions for the machine-code execution engine | Accepted | [摘要](digests/0101-0150.md#adr-0112) |
| [ADR-0113](0113-db-debug-command-set.md) | tatum-dbg debug command-set expansion (memory, breakpoints, flags) | Accepted | [摘要](digests/0101-0150.md#adr-0113) |
| [ADR-0114](0114-db-conditional-breakpoints-watchpoints.md) | tatum-dbg conditional breakpoints and memory watchpoints | Accepted | [摘要](digests/0101-0150.md#adr-0114) |
| [ADR-0115](0115-insn-coverage-audit.md) | Criteria and corpus for the instruction-coverage audit | Accepted | [摘要](digests/0101-0150.md#adr-0115) |
| [ADR-0116](0116-sse-predicate-alias.md) | SSE predicate-comparison mnemonic aliases | Accepted | [摘要](digests/0101-0150.md#adr-0116) |
| [ADR-0117](0117-sse-reciprocal-family.md) | SSE/VEX approximate reciprocal and reciprocal-square-root encodings | Accepted | [摘要](digests/0101-0150.md#adr-0117) |
| [ADR-0118](0118-vcmp-predicate-family.md) | The full vcmp predicate-alias family (a parsed alias entry point) | Accepted | [摘要](digests/0101-0150.md#adr-0118) |
| [ADR-0119](0119-pcmpgtq-family.md) | The pcmpgtq family (SSE4.2 and VEX) encodings | Accepted | [摘要](digests/0101-0150.md#adr-0119) |
| [ADR-0120](0120-size-hint-diagnostic-priority.md) | Diagnostic priority when a memory operand lacks an explicit size | Accepted | [摘要](digests/0101-0150.md#adr-0120) |
| [ADR-0121](0121-pclmul-alias-family.md) | The PCLMULQDQ alias family (4 legacy names and 4 VEX names) | Accepted | [摘要](digests/0101-0150.md#adr-0121) |
| [ADR-0122](0122-x87-cw-bcd-int-compare.md) | The x87 control word and BCD/integer compare family (with WAIT prefix order and the m80 type word) | Accepted | [摘要](digests/0101-0150.md#adr-0122) |
| [ADR-0123](0123-vex-legacy-moves-mxcsr.md) | The VEX legacy move and MXCSR state family (vmovhlps and 9 others) | Accepted | [摘要](digests/0101-0150.md#adr-0123) |
| [ADR-0124](0124-system-new-instructions.md) | A small family of new system instructions (rdpid/cldemote/movdiri/ptwrite/senduipi/umwait/tpause/lkgs, 8 mnemonics) | Accepted | [摘要](digests/0101-0150.md#adr-0124) |
| [ADR-0125](0125-cpu-feat-128-bit-mask.md) | Expanding the CpuFeat capability mask to 128 bits (two words) | Accepted | [摘要](digests/0101-0150.md#adr-0125) |
| [ADR-0126](0126-address-operand-instructions.md) | Three instructions whose operand is the address (umonitor, movdir64b, enqcmd/enqcmds) | Accepted | [摘要](digests/0101-0150.md#adr-0126) |
| [ADR-0127](0127-change-level-glossary.md) | Change-level terms into the glossary | Accepted | [摘要](digests/0101-0150.md#adr-0127) |
| [ADR-0128](0128-roles-and-process-glossary.md) | Document role model and process glossary | Accepted | [摘要](digests/0101-0150.md#adr-0128) |
| [ADR-0129](0129-avx512-integer-gap.md) | AVX-512 integer gap-fill (VNNI, VBMI2, BITALG/VPOPCNTDQ, DQ bit-logic, and vpermw) | Accepted | [摘要](digests/0101-0150.md#adr-0129) |
| [ADR-0130](0130-avx512-fp-gap.md) | AVX-512 floating-point gap-fill (vinsert/vextract lane family, vfixupimmps/pd, scalar vrcp14/vrsqrt14) | Accepted | [摘要](digests/0101-0150.md#adr-0130) |
| [ADR-0131](0131-avx512-scalar-fp-gap.md) | AVX-512 scalar floating-point gap-fill (vfixupimmss/sd, vfpclassss/sd, vgetmantss/sd) and vrcp28sd/vrsqrt28sd tuple correction | Accepted | [摘要](digests/0101-0150.md#adr-0131) |
| [ADR-0132](0132-vround-and-unsigned-convert.md) | P20 Batch 12 gap-fill: VEX rounding (vroundss/sd, vroundps/pd) and EVEX unsigned conversion (vcvt{t,}{ss,sd}2usi) | Accepted | [摘要](digests/0101-0150.md#adr-0132) |
| [ADR-0133](0133-avx10-fp16-bf16-map5-6.md) | P20 Batch 13: EVEX map 5/6 foundation and AVX10 FP16/BF16 basic arithmetic | Accepted | [摘要](digests/0101-0150.md#adr-0133) |
| [ADR-0134](0134-avx10-fp16-convert-fma.md) | P20 Batch 14: AVX512-FP16 vector conversion and FMA family | Accepted | [摘要](digests/0101-0150.md#adr-0134) |
| [ADR-0135](0135-avx10-fp16-scalar-convert.md) | P20 Batch 15: AVX512-FP16 scalar conversion | Accepted | [摘要](digests/0101-0150.md#adr-0135) |
| [ADR-0136](0136-avx10-fp8-saturating-convert.md) | P20 Batch 16: AVX10.1/10.2 FP16/FP8 conversion extensions | Accepted | [摘要](digests/0101-0150.md#adr-0136) |
| [ADR-0137](0137-avx512-bf16-convert-ne-convert.md) | P20 Batch 17: AVX512-BF16 conversion and AVX-NE-CONVERT | Accepted | [摘要](digests/0101-0150.md#adr-0137) |
| [ADR-0138](0138-avx10-2-nonconvert-fp.md) | P20 Batch 18: AVX10.2 floating-point non-conversion items | Accepted | [摘要](digests/0101-0150.md#adr-0138) |
| [ADR-0139](0139-avx10-2-vnni-media.md) | P20 Batch 19: AVX10.2 integer VNNI and media instructions | Accepted | [摘要](digests/0101-0150.md#adr-0139) |
| [ADR-0140](0140-avx512-fp16-nonconvert-leftovers.md) | P20 Batch 20: AVX-512 FP16 leftover non-conversion instructions | Accepted |
| [ADR-0141](0141-hint-nop-family.md) | P20 Batch 21: HINT_NOP reserved multi-byte NOP family | Accepted |
| [ADR-0142](0142-xsave64-movrs-prefetch-small.md) | P20 Batch 22: XSAVE64 leftovers and the MOVRS/PREFETCHI small memory-access family | Accepted |
| [ADR-0143](0143-nasm-vex-prefix.md) | P20 prerequisite decision: NASM {vex} statement prefix | Accepted |
| [ADR-0144](0144-avx-vnni-vex-family.md) | P20 Batch 23: AVX-VNNI VEX family | Accepted |
| [ADR-0145](0145-zero-extending-partial-vector-copy.md) | P20 Batch 24: Zero-extending partial vector copy | Accepted |
| [ADR-0146](0146-avx512-fp16-nonconvert-second.md) | P20 Batch 25: AVX-512 FP16 leftover non-conversion instructions (second batch) | Accepted |
| [ADR-0147](0147-fp16-getmant-compare.md) | P20 Batch 26: AVX-512 FP16 final gap-fill (getmant / compare) | Accepted |
| [ADR-0148](0148-avx10-2-saturating-conversions.md) | P20 Batch 27: AVX10.2 saturating conversions and AVX-512F unsigned conversion gap-fill | Accepted |
| [ADR-0149](0149-hint-nop-first-half.md) | P20 Batch 28: HINT_NOP reserved NOP family gap-fill (hint_nop1–hint_nop20) | Accepted |
| [ADR-0150](0150-masked-vmovw-load.md) | P20 Batch 29: Masked VMOVW load form | Accepted | [摘要](digests/0101-0150.md#adr-0150) |
| [ADR-0151](0151-x87-implicit-zero-operand.md) | P20 Batch 30: x87 implicit zero-operand forms | Accepted | [摘要](digests/0151-0200.md#adr-0151) |
| [ADR-0152](0152-hint-nop-second-half.md) | P20 Batch 31: HINT_NOP reserved NOP family completion (hint_nop0 and hint_nop44–hint_nop63) | Accepted | [摘要](digests/0151-0200.md#adr-0152) |
| [ADR-0153](0153-xop-encoding-and-tbm-lwp.md) | P20 Batch 32: XOP encoding-kind foundation and the TBM/LWP instruction families | Accepted | [摘要](digests/0151-0200.md#adr-0153) |
| [ADR-0154](0154-xop-vector-family.md) | P20 Batch 33: XOP vector families (VFRCZ/VPHADD/VPHSUB/VPROT/VPSHA/VPSHL) | Accepted | [摘要](digests/0151-0200.md#adr-0154) |
| [ADR-0155](0155-xop-vpcom.md) | P20 Batch 34: XOP compare family (VPCOM) | Accepted | [摘要](digests/0151-0200.md#adr-0155) |
| [ADR-0156](0156-xop-is4.md) | P20 Batch 35: XOP /is4 four-operand families (VPCMOV/VPPERM/VPMAC) | Accepted | [摘要](digests/0151-0200.md#adr-0156) |
| [ADR-0157](0157-tbm-bextr.md) | P20 Batch 36: TBM BEXTR immediate form (XOP +id) | Accepted | [摘要](digests/0151-0200.md#adr-0157) |
| [ADR-0158](0158-keylocker.md) | P20 Batch 37: Intel Key Locker (kl/aeskle/widekl) | Accepted | [摘要](digests/0151-0200.md#adr-0158) |
| [ADR-0159](0159-amx.md) | P20 Batch 38: Intel AMX (tile registers and seven subfamilies) | Accepted | [摘要](digests/0151-0200.md#adr-0159) |
| [ADR-0160](0160-amx-complex-tf32.md) | P20 Batch 39: Intel AMX-COMPLEX and AMX-TF32 | Accepted | [摘要](digests/0151-0200.md#adr-0160) |
| [ADR-0161](0161-amx-avx512.md) | P20 Batch 40: Intel AMX-AVX512 (6 mnemonics / 12 forms) | Accepted | [摘要](digests/0151-0200.md#adr-0161) |
| [ADR-0162](0162-asm86-rom-byte-identical.md) | Natively assembling the IBM 5150 BIOS: --syntax asm86, absolute-segment ROM image and ASM86-compatible encoding | Accepted | [摘要](digests/0151-0200.md#adr-0162) |
| [ADR-0163](0163-asm86-v2-compat-profile.md) | ASM86 V2.0 compatibility profile --compat asm86-v2 | Accepted | [摘要](digests/0151-0200.md#adr-0163) |
| [ADR-0164](0164-avx512-evex-tail.md) | P20 Batch 41: AVX-512 EVEX tail gaps (audit candidate closure) | Accepted | [摘要](digests/0151-0200.md#adr-0164) |
| [ADR-0165](0165-sha512-sm3-sm4.md) | P20 Batch 42: SHA512 / SM3 / SM4 instruction families | Accepted | [摘要](digests/0151-0200.md#adr-0165) |
| [ADR-0166](0166-rao-int.md) | P20 Batch 43: Intel RAO-INT instruction family | Accepted | [摘要](digests/0151-0200.md#adr-0166) |
| [ADR-0167](0167-nasm-aliases-movsxd.md) | P20 Batch 44: NASM aliases and the movsxd r32 gap | Accepted | [摘要](digests/0151-0200.md#adr-0167) |
| [ADR-0168](0168-empty-data-and-standalone-oprefix.md) | P20 Batch 45: empty data declarations, empty org and standalone o16/o32 prefixes | Accepted | [摘要](digests/0151-0200.md#adr-0168) |
| [ADR-0169](0169-future-isa-msr-and-bitrev.md) | P20 Batch 46: URDMSR/UWRMSR and AVX512BMM VBITREV | Accepted | [摘要](digests/0151-0200.md#adr-0169) |
| [ADR-0170](0170-apx-push2-pop2-prelude.md) | APX PUSH2/POP2 family prerequisite plan and first batch of EVEX map4 gap-fill | Accepted | [摘要](digests/0151-0200.md#adr-0170) |
| [ADR-0171](0171-apx-rex2-push-pop.md) | APX REX2 PUSH/POP gap-fill (ADR-0170 batch two) | Accepted | [摘要](digests/0151-0200.md#adr-0171) |
| [ADR-0172](0172-apx-egpr.md) | APX EGPR R16–R31 integration (ADR-0170 batch three) | Accepted | [摘要](digests/0151-0200.md#adr-0172) |
| [ADR-0173](0173-movsx-movzx-r16-dest.md) | r16 destination forms of movsx / movzx | Accepted | [摘要](digests/0151-0200.md#adr-0173) |
| [ADR-0174](0174-apx-integer-nf-add.md) | APX integer promotion family prerequisite plan and first add batch (including NF and {evex} selection) | Accepted | [摘要](digests/0151-0200.md#adr-0174) |
| [ADR-0175](0175-apx-add-three-operand-nd.md) | APX three-operand ND forms (add batch two: role=4/5 and the NOOPT line flag) | Accepted | [摘要](digests/0151-0200.md#adr-0175) |
| [ADR-0176](0176-apx-add-immediate-shapes.md) | APX batch three: add immediate forms (trailing ibs/iz immediates on EVEX map4) | Accepted | [摘要](digests/0151-0200.md#adr-0176) |
| [ADR-0177](0177-apx-rex2-egpr-auto.md) | APX batch four: {rex2} and EGPR auto-selection (prefix mode and the R2OK line flag) | Accepted | [摘要](digests/0151-0200.md#adr-0177) |
| [ADR-0178](0178-apx-arith-batch5.md) | APX batch five: EVEX forms and REX2 expansion for the remaining arith members | Accepted | [摘要](digests/0151-0200.md#adr-0178) |
| [ADR-0179](0179-apx-unary-shift-batch6.md) | APX batch six: EVEX forms for unary and shift integer promotion | Accepted | [摘要](digests/0151-0200.md#adr-0179) |
| [ADR-0180](0180-apx-rex2-mov-jmp-call.md) | APX batch seven: REX2 expansion for `mov`/`jmp`/`call` | Accepted | [摘要](digests/0151-0200.md#adr-0180) |
| [ADR-0181](0181-apx-rex2-push-pop.md) | APX batch eight: REX2 expansion for legacy `push`/`pop` | Accepted | [摘要](digests/0151-0200.md#adr-0181) |
| [ADR-0182](0182-apx-rex2-0f-map-families.md) | APX batch nine: REX2 expansion for `test`/`imul`/`mul`/`div`/`idiv` and `mov cr/dr` | Accepted | [摘要](digests/0151-0200.md#adr-0182) |
| [ADR-0183](0183-apx-rex2-unary-shift.md) | APX batch ten: REX2 expansion for legacy unary and shift instructions | Accepted | [摘要](digests/0151-0200.md#adr-0183) |
| [ADR-0184](0184-apx-egpr-memory-push-imm.md) | APX batch eleven: EGPR memory base/index and `push` immediates | Accepted | [摘要](digests/0151-0200.md#adr-0184) |
| [ADR-0185](0185-apx-lea-bt-shift-rex2.md) | APX batch twelve: REX2 expansion for `lea` and the `shld`/`shrd`/`bt` families | Accepted | [摘要](digests/0151-0200.md#adr-0185) |
| [ADR-0186](0186-apx-rex2-segment-push-pop.md) | APX batch thirteen: REX2 support for `push`/`pop` of segment registers (fs/gs) | Accepted | [摘要](digests/0151-0200.md#adr-0186) |
| [ADR-0187](0187-apx-egpr-32bit-address.md) | APX batch fourteen: 32-bit EGPR addresses (`r16d`–`r31d` and `0x67`) | Accepted | [摘要](digests/0151-0200.md#adr-0187) |
| [ADR-0188](0188-apx-egpr-8bit-16bit-names.md) | APX batch fifteen: 8/16-bit EGPR names (`r16w`–`r31w`, `r16b`–`r31b`) | Accepted | [摘要](digests/0151-0200.md#adr-0188) |
| [ADR-0189](0189-apx-bt-no-evex-nf.md) | APX batch sixteen: the `bt` family has no EVEX/NF shapes (closing a gap) | Accepted | [摘要](digests/0151-0200.md#adr-0189) |
| [ADR-0190](0190-apx-rex2-vex-conflict.md) | APX batch seventeen: conflict diagnostics for `{rex2}` against `{vex}`/`{evex}`/`{nf}` (closing a gap) | Accepted | [摘要](digests/0151-0200.md#adr-0190) |
| [ADR-0191](0191-vcmp-eq-oq-k-target.md) | NASM dialect: the k-destination forms of `vcmpeq_oq*` (closing an acceptance gap) | Accepted | [摘要](digests/0151-0200.md#adr-0191) |
| [ADR-0192](0192-vgetexp-scalar-nds.md) | Scalar `vgetexpss`/`vgetexpsd` become the SDM three-operand NDS | Accepted | [摘要](digests/0151-0200.md#adr-0192) |
| [ADR-0193](0193-scalar-reduce-rndscale-nds.md) | Scalar `vreduce*`/`vrndscale*` become three-operand NDS, closing the omitted middle operand of scalar `vgetmant*`/`vgetexpsh` | Accepted | [摘要](digests/0151-0200.md#adr-0193) |
| [ADR-0194](0194-vpclmulqdq-evex-128-256.md) | Complete the EVEX 128/256-bit forms of VPCLMULQDQ | Accepted | [摘要](digests/0151-0200.md#adr-0194) |
| [ADR-0195](0195-disasm-evex-short-forced.md) | The disassembler emits `{evex}` for forced EVEX 128/256-bit forms | Accepted | [摘要](digests/0151-0200.md#adr-0195) |
| [ADR-0196](0196-apx-ccmp-ctest-map4-scc.md) | APX conditional compare and conditional test `ccmp`/`ctest` (map4 SCC encoding) | Accepted | [摘要](digests/0151-0200.md#adr-0196) |
| [ADR-0197](0197-amd-fma4-is4.md) | Complete the AMD FMA4 digit-less mnemonics (VEX `/is4` four-operand) | Accepted | [摘要](digests/0151-0200.md#adr-0197) |
| [ADR-0198](0198-wide-data-directives.md) | Wide data directives dt/do/dy/dz and the reserve directives rest/reso/resy/resz | Accepted | [摘要](digests/0151-0200.md#adr-0198) |
| [ADR-0199](0199-wide-float-initializers.md) | The 80/128-bit float initialisers of dt/do | Accepted | [摘要](digests/0151-0200.md#adr-0199) |
| [ADR-0200](0200-avx512-general-family.md) | AVX-512 general-family closure (VPCMP/VPTEST/VPERM/BLEND/min-max/broadcast) | Accepted | [摘要](digests/0151-0200.md#adr-0200) |
| [ADR-0201](0201-fp16-4fmaps-amx-jmpabs.md) | FP16 complex / 4FMAPS / 4VNNIW / AMX transpose and APX JMPABS | Accepted | [摘要](digests/0201-0232.md#adr-0201) |
| [ADR-0202](0202-system-vendor-scope.md) | Support scope for system, virtualisation and vendor extensions | Accepted | [摘要](digests/0201-0232.md#adr-0202) |
| [ADR-0203](0203-external-tool-bug-log-location.md) | Move the external-tool defect log into docs/external-tools | Accepted | [摘要](digests/0201-0232.md#adr-0203) |
| [ADR-0204](0204-form-audit-remaining-scope.md) | Correcting the accounting for the remaining form-audit rejects | Accepted | [摘要](digests/0201-0232.md#adr-0204) |
| [ADR-0205](0205-vex-map7-msr-immediate.md) | Encoding support for VEX MAP7 and the MSR imm32 forms | Accepted | [摘要](digests/0201-0232.md#adr-0205) |
| [ADR-0206](0206-explicit-implicit-operands.md) | The 24 forms that spell out implicit operands (blendv/mwait families) | Accepted | [摘要](digests/0201-0232.md#adr-0206) |
| [ADR-0207](0207-key-locker-wide-scope.md) | Erratum: the scope statement about Key Locker wide forms (implemented, no longer a non-goal) | Accepted | [摘要](digests/0201-0232.md#adr-0207) |
| [ADR-0208](0208-bracket-pseudo-instructions.md) | NASM bracket pseudo-instructions (7 mapping forms) supported under --syntax=nasm | Accepted | [摘要](digests/0201-0232.md#adr-0208) |
| [ADR-0209](0209-absolute-space.md) | NASM `[absolute]` space supported under --syntax=nasm (constant-based implementation) | Accepted | [摘要](digests/0201-0232.md#adr-0209) |
| [ADR-0210](0210-bracket-list.md) | NASM `[list]` listing toggle supported under --syntax=nasm | Accepted | [摘要](digests/0201-0232.md#adr-0210) |
| [ADR-0211](0211-bracket-warning.md) | NASM `[warning]` assembler warning toggle supported under --syntax=nasm | Accepted | [摘要](digests/0201-0232.md#adr-0211) |
| [ADR-0212](0212-bracket-map.md) | NASM `[map]` map file supported under --syntax=nasm | Accepted | [摘要](digests/0201-0232.md#adr-0212) |
| [ADR-0213](0213-opt-levels.md) | NASM -O0/-O1 encoding levels (three-tier best-form model) | Accepted | [摘要](digests/0201-0232.md#adr-0213) |
| [ADR-0214](0214-push-imm-operand-size.md) | `push imm` explicit operand size (word/dword/qword) | Accepted | [摘要](digests/0201-0232.md#adr-0214) |
| [ADR-0215](0215-push-imm-size-syntax-roundtrip.md) | `push imm` operand-size expression and disassembly round-trip | Accepted | [摘要](digests/0201-0232.md#adr-0215) |
| [ADR-0216](0216-cmake-minimum-3.23.md) | Minimum CMake version raised to 3.23 | Accepted | [摘要](digests/0201-0232.md#adr-0216) |
| [ADR-0217](0217-masm-syntax-dialect.md) | Add a separate --syntax masm MASM compatibility dialect (first batch) | Accepted | [摘要](digests/0201-0232.md#adr-0217) |
| [ADR-0218](0218-masm-simplified-segments.md) | --syntax masm simplified segment model (first batch, tiny/small) | Accepted | [摘要](digests/0201-0232.md#adr-0218) |
| [ADR-0219](0219-linker-introduction.md) | Introduce the tatum-link linker (L3) | Accepted | [摘要](digests/0201-0232.md#adr-0219) |
| [ADR-0220](0220-elf64-linking.md) | ELF64 executable linking (static and glibc dynamic) | Accepted | [摘要](digests/0201-0232.md#adr-0220) |
| [ADR-0221](0221-macho64-linking.md) | Mach-O 64 executable linking (static and libSystem dynamic) | Accepted | [摘要](digests/0201-0232.md#adr-0221) |
| [ADR-0222](0222-32bit-linking.md) | tatum-link 32-bit three-format linking (PE32 / ELF32 / Mach-O 32) (L2) | Accepted | [摘要](digests/0201-0232.md#adr-0222) |
| [ADR-0223](0223-omf-dos-linking.md) | 16-bit OMF object files and DOS MZ/COM linking (L2) | Accepted | [摘要](digests/0201-0232.md#adr-0223) |
| [ADR-0224](0224-omf32-writer.md) | 32-bit OMF object file writing (L2) | Accepted | [摘要](digests/0201-0232.md#adr-0224) |
| [ADR-0225](0225-omf32-linking.md) | Reading 32-bit OMF and linking to PE32 (L2) | Accepted | [摘要](digests/0201-0232.md#adr-0225) |
| [ADR-0226](0226-ar-archive-writer.md) | The OMF archiver tatum-ar (L2) | Accepted | [摘要](digests/0201-0232.md#adr-0226) |
| [ADR-0227](0227-ar-incremental.md) | tatum-ar incremental operations: r merge and d delete (L2) | Accepted | [摘要](digests/0201-0232.md#adr-0227) |
| [ADR-0228](0228-charter-capability-calibration.md) | Calibrating the charter capability table and fixing the disassembler non-goal (L3) | Accepted | [摘要](digests/0201-0232.md#adr-0228) |
| [ADR-0229](0229-omf-far-pointers.md) | OMF far-pointer relocations: LOC=11 / LOC=3 (L2) | Accepted | [摘要](digests/0201-0232.md#adr-0229) |
| [ADR-0230](0230-omf-seg32-loc13.md) | OMF 32-bit segment base relocation: LOC=13 (L2) | Accepted | [摘要](digests/0201-0232.md#adr-0230) |
| [ADR-0231](0231-masm-completeness.md) | MASM dialect completeness: batch plan and boundaries (L2/L3) | Accepted | [摘要](digests/0201-0232.md#adr-0231) |
| [ADR-0232](0232-docs-index-architecture.md) | Documentation index architecture governance (L3 structural improvement) | Accepted | [摘要](digests/0201-0232.md#adr-0232) |
| [ADR-0233](0233-doc-names-no-numbering.md) | Remove numeric numbering from baseline documents in favour of semantic names | Accepted | [摘要](digests/0233-0282.md#adr-0233) |
| [ADR-0234](0234-bilingual-docs-english-source.md) | Bilingual documentation site with English as the source of truth | Accepted | [摘要](digests/0233-0282.md#adr-0234) |
| [ADR-0235](0235-format-gate-and-generated-ai-indexes.md) | Enforce clang-format in the commit gate and generate the .ai indexes | Accepted | [摘要](digests/0233-0282.md#adr-0235) |
> 0001 ~ 0006 为 2026-11-15 **回溯型 ADR**：记录的是既有实现中已经生效的决策，出处见各文件「依据」节。回溯型 ADR 不改变任何行为，只把分散在设计与规范文档中的理由集中留痕。此后的新决策走 `Proposed → Accepted` 流程。

## 4. 编写规则

1. **必须写备选方案与否决理由**。没有备选的 ADR 只是通知，不是决策记录。
2. **必须写负面后果**。只列好处的 ADR 会让后来者无法判断何时该推翻它。
3. **必须写复审触发条件**（可观测、可判定），不能写「必要时」。
4. **必须引用出处**：设计文档章节、`AGENTS.md` 条款或提交哈希。
5. 结论要可证伪：写「因为 X 所以选 A」，而不是「A 是业界最佳实践」。
6. frontmatter 字段齐全；`status` 属于 §2 状态机中的合法值。

## 5. 与其他文档的关系

```
规范/需求(syntax-v0.1) ──产生──▶ ADR(本目录) ──约束──▶ 设计(architecture /
                                                         design-*) ──落地──▶ 代码
                                     │                                    │
                                     └──────── development-log 记录批次 ───┘
```

`tests/check_docs.py` 会验证：ADR 编号连续、frontmatter 完整、状态合法、索引与实际文件一致、正文引用的 `ADR-NNNN` 都能在索引中找到。
