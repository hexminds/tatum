---
card_id: TC-326
title: MASM 诊断归口：.FARDATA? 与语句头保留字
level: L1
status: Confirmed
owner: funnyddq
created: 2026-12-11
confirmed: 2026-12-11
related_adr: [ADR-0231, ADR-0217, ADR-0218]
related_inv: [INV-01, INV-06]
---

# TC-326 MASM 诊断归口

## 目标

- `.model small` + `.fardata?` 不再被静默当成 `.fardata`（当前会写出
  初始化字节并占文件），改为 `AS282` 显式拒绝，与 ADR-0218 D6 一致。
- `OPTION`、`EXTERNDEF`、`INCLUDELIB`、`COMM`、`GROUP`、`STRUCT`、
  `UNION`、`RECORD`、`TYPEDEF`、`ENDM`、`ENDS`、`ENDIF`、`ELSE`、
  `ELSEIF`、`INVOKE`、`PROTO` 作为语句头出现时报 `AS282`
  「unsupported MASM construct」，不再落到通用指令路径报 `AS067`
  （far pointer 段必须是常量）这类与原因无关的诊断。
- `guide-user-manual.md` §2.2 对 `masm`/`nasm` 的 `§9.5.x` 引用指向
  实际承载该内容的 `syntax-v0.1.md`。

## 依据

- ADR-0231 D2（B1）、ADR-0218 D6（`.FARDATA?` 不做）、ADR-0217 D4
  （白名单外统一 `AS282`）
- 实测（2026-12-11，`build/bin/Debug/tatum.exe`）：
  `.model small` + `.fardata?` + `buf db 1,2,3` 返回 0，产物在 16 字节
  对齐处写出 `01 02 03`；`OPTION CASEMAP:NONE` 报 `AS067`。

## 变更级别与理由

L1：只改诊断的归口与文案，不改任何已接受构造的字节；`.FARDATA?`
从「静默产出」变为「报错」属于修正与 ADR 不符的行为。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/lang_asm_directive.c`：`.fardata` 分支检查 `body + 1` 是否为
  `?` 标点，是则报 `AS282`；新增 `masm_reject_head()` 与语句头检查。
- `tests/unit/test_lang_asm.c`：MASM 块补 `.FARDATA?` 与 `OPTION`/
  `EXTERNDEF` 的负例。
- `docs/guide-user-manual.md`：§2.2 引用改指 `syntax-v0.1.md`。

### 2. 取向

- 语句头检查放在 `masm_processor()` 之后、`name <伪指令>` 分派之前，
  只对 `a->masm` 生效；带冒号的写法（`option:` 作标签）不拦，避免把
  用户标签当指令。
- 词表与既有 `masm_reject_word()` 分开：`masm_reject_word()` 判的是
  「第二个记号」，新函数判「语句头」，两者交集允许重复。
- `.FARDATA?` 的拒绝文案写明「ADR-0218 D6 未实现」，不复用
  `.FARDATA requires .MODEL` 的文案。

### 3. 兼容性与影响面

- 既有 `test_lang_asm` 的 MASM 用例：`.fardata`（无 `?`）行为不变；
  `FOO MACRO`、`INCLUDE DOS.INC`、`S STRUCT` 的 `AS282` 文案不变。
- 新增拒绝面只影响此前「静默产出」或「报错位错」的写法。

### 4. 被否决的方案与理由

- 直接把 `.FARDATA?` 实现为 BSS 段：ADR-0218 D6 明写不做，且需要
  同时定义 `FAR_BSS` 的段序与 `@DataSize`，超出 L1。
- 在通用指令路径上把 `AS067` 改成 `AS282`：`AS067` 对真正的
  `seg:off` 常量误用仍然正确，不能一刀切。

### 5. 验证方式

- `test_lang_asm`：`.FARDATA?` 断言 `AS282` 且消息含 `.FARDATA?`；
  `OPTION CASEMAP:NONE` 与 `EXTERNDEF foo:WORD` 断言 `AS282`；
  `.fardata`（无 `?`）保持成功且字节不变。
- 全量 Debug/Release ctest 与五项门禁。

## 白名单

- `src/lang_asm_directive.c`、`tests/unit/test_lang_asm.c`
- `docs/guide-user-manual.md`、`docs/adr/0231-masm-completeness.md`、
  `docs/adr/README.md`、`docs/development-status.md`、
  `docs/development-log.md`
- `.ai/sessions/`、本卡

## 明确禁止

- 不得实现 `.FARDATA?` 的段语义；不得改 `.fardata`（无 `?`）的字节。
- 不得把 `AS067` 的既有含义改掉。通用禁止项见 `AGENTS.md` §8。

## 风险

- 词表误伤标签：`option:`、`group:` 这类带冒号的写法必须放行；用
  既有用例与新增「标签名撞关键字」用例钉住。
- 大小写：`Option`、`EXTERNDEF` 都必须命中；用 `strcasecmp`。

## DoD

- [x] 两处诊断归口修正并有用例
- [x] 手册引用修正
- [x] 全量 ctest 与五项门禁通过
- [x] 文档与交接同步
- [ ] 未提交改动等待授权

## 实际改动 / 偏离项

- 实现：`masm_reject_word()` 补 `option`/`externdef`/`includelib`；新增
  `masm_reject_orphan()` 拦孤立 `ENDM`/`ENDS`/`ENDIF`/`ELSE`/`ELSEIF`；
  `.fardata` 分支识别 `?` 报 `AS282`；手册 §2.2 引用改指
  `syntax-v0.1.md` §9.5.3/§9.5.4。
- 偏离：`ends` 一度加进 `masm_reject_word()`，导致合法的 `_T ENDS`
  被拒；已移出，只由 `masm_reject_orphan()` 拦语句头形态。
- 验证：`test_lang_asm` 新增 4 条负例；全量 Debug/Release ctest
  308/308；五项门禁通过。
