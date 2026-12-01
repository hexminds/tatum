---
card_id: TC-220
title: ASM86 方言词法（--syntax asm86）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-01
related_adr: [ADR-0162]
related_task: [BIO-5150]
related_inv: [INV-01, INV-06, INV-07]
---

# TC-220 ASM86 方言词法（`--syntax asm86`）

## 状态

Confirmed（2026-12-01 用户确认「确认，开始实现」；ADR-0162 已置 Accepted，可以写实现代码）

## 目标

`--syntax asm86 -E` / `--dump-tokens` 能按 ASM86（MASM 兼容）规则切分 `PCBIOS.ASM`：
`;` 是行注释；单引号是多字符串；`60H`/`12Q`/`10110110B` 是合法数字；
`$TITLE(...)` 不报错。默认 `tatum` 与 `nasm` 两种方言的记号流逐字节不变。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01、INV-06、INV-07）
- 设计章节：`docs/syntax-v0.1.md` §4（词法）、§9.3（`--syntax`）
- ADR：ADR-0162（须 Accepted）、ADR-0074（方言隔离先例）
- 上游计划项：无（用户指定的 BIOS 原生编译任务）

## 变更级别与理由

L2：新增语言可见语法方言与 CLI 取值，属于 `docs/adr/README.md` §1 的「语言可见行为变化」
与「公共契约变化」。默认方言不变，既有用例零迁移。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `include/tatum/tatum.h`：新增 `TATUM_SYNTAX_ASM86 2` 与 `syntax` 注释。
   - `src/cli.c`：`--syntax` 接受 `asm86`；usage 文本补第三个取值。
   - `src/lang_run.c`：把 `opt.syntax` 透传到 `LangLexOptions.asm86`。
   - `src/lang_lexer.c`：新增 `asm86` 开关：行注释、引号优先级、数字后缀、
     `$TITLE` 的 `$` 处理；其它方言分支不动。
   - `tests/unit/test_lang_lexer.c`：新增 `TestAsm86Lexer` 覆盖表。
   - `tests/unit/test_opts.c` / `test_config.c`：`--syntax asm86` 解析与默认值。
2. **取向**
   - 复用 `LangLexOptions.nasm` 的开关模式，新增 `asm86`；不新建词法器。
   - 记号种类不变；`IDENT` 保留原拼写，大小写归一化交给语法阶段（TC-221），
     避免词法层改动全局符号表。
   - 数字扫描：先按十进制读，再按后缀定基数；`H`/`Q`/`B`/`D`/`T`/`O` 与
     NASM 的 `readnum` 表不同（ASM86/MASM 前导 `0` 不切八进制），单独实现。
   - 字符串：asm86 模式下 `'` 开启任意长度字符串；字符串内 `;`、`$`、`"` 按普通字节；
     不引入反斜杠转义（ASM86/MASM 子集用不到）。
   - `$TITLE`：`$` 后紧跟 `TITLE` 且下一记号是 `(` 时，整行按标题伪指令吞掉，
     识别为标题伪指令，整行吞掉，不产生记号与字节。
   - `$` 其它用法：asm86 模式下 `$` 不当作标识符字符，报 `AS261`（TC-221 实现该码）。
3. **兼容性与影响面**
   - 默认与 nasm 方言的记号流、Golden、词法 DFA 检查不变；
     `--dump-tokens` 既有输出零变化。
   - 新增的 `syntax` 取值会进入 `--show-config`，需在 TC-223 同步 Golden。
4. **被否决的方案与理由**
   - 在预处理器里把 ASM86/MASM 改写成 Tatum：行号与原文件对不上，`;`/字符串/数字
     规则仍要重写，等于第二套词法器。
   - 复用 `--syntax nasm` 加隐藏开关：`;` 与数字规则的语义不同，混用会让
     两种方言互相污染，且无法单独测试。
   - 词法阶段直接做大小写归一化：会改到所有标识符的显示名与 `-l`/符号表，
     影响面远超本卡。
5. **验证方式**
   - 单测：`TestAsm86Lexer` 覆盖 `;` 注释、字符串内 `;`/`$`、`'....'` 多字符、
     `60H`、`12Q`、`10110110B`、`0FFH`、十进制前导 0、`$TITLE(...)`、
     未闭合字符串、非法后缀。
   - `--dump-tokens` Golden：对一段合成 ASM86/MASM 片段，对比三种方言的记号流。
   - 回归：`test_lexer`、`test_lang_lexer`、`test_opts`、`test_config` 全绿。

## 允许改动的文件（白名单）

- `include/tatum/tatum.h`
- `src/cli.c`
- `src/lang_run.c`
- `src/lang_lexer.c`
- `tests/unit/test_lang_lexer.c`
- `tests/unit/test_opts.c`
- `tests/unit/test_config.c`
- `.ai/sessions/`（交接记录）
- `docs/adr/0162-asm86-rom-byte-identical.md`（仅状态/偏离同步）

## 明确禁止

- 不得改 `src/lang_parser.c`、`src/lang_asm.c` 的语义（留给 TC-221）。
- 不得改默认方言或 nasm 方言的任何记号规则。
- 不得引入正则/外部库；只用 C11 标准库。
- 不得为通过测试改既有 Golden；新增 Golden 必须独立命名。
- 通用禁止项见 AGENTS.md §8。

## 测试计划

### 红阶段（先失败）

- `test_lang_lexer` 新增用例当前报 `LX003` / `LX004` / 未闭合字符串。
- `--syntax asm86` 当前报 `CL001 invalid syntax 'asm86'`。

### 绿阶段

- 词法开关与扫描规则落地；`--dump-tokens` 合成片段通过。
- `test_lang_lexer`、`test_opts`、`test_config` 全绿。

### 验证

- 按 AGENTS.md §2.2「词法 DFA/语料/生成器」行：`check_lexer_dfa.py`、C/JS 差分、
  `--dump-tokens` Golden。
- Debug/Release `--clean-first` 构建与 CTest。

## DoD

- [ ] ADR-0162 置 Accepted；本卡置 Confirmed 后再写实现。
- [ ] 词法规则与单测落地，默认/nasm 方言零回归。
- [ ] 红/绿阶段证据写入交接。
- [ ] 无新增编译警告。

## 需要同步的文档

- 文档升版统一在 TC-223 做一轮 `+0.1`；本卡只记待同步项：
  `docs/syntax-v0.1.md`（§4 词法、§9.3 `--syntax` 取值）、
  `docs/guide-user-manual.md`（方言说明）、`docs/development-status.md`。
