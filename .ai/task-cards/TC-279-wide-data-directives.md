---
card_id: TC-279
title: 实现 DT/DO/DY/DZ 与 REST/RESO/RESY/RESZ
level: L2
status: Draft
owner: funnyddq
created: 2026-12-02
confirmed: -
related_adr: ADR-0078（需改判或新立 ADR）
related_task: 指令覆盖普查 2026-12（TC-273…TC-279）
related_inv: INV-01, INV-04, INV-05
---

# TC-279 实现 DT/DO/DY/DZ 与 REST/RESO/RESY/RESZ

## 目标

实现 NASM 的 80/128/256/512 位数据伪指令 `dt/do/dy/dz` 与对应的
保留伪指令 `rest/reso/resy/resz`，补齐普查中的 4 个数据宽度缺口。

## 依据

- 普查报告 §4：`reso/rest/resy/resz` 4 条。
- 现状：`lang_asm.c` 的 `is_wide_data_directive` 只接受**空写法**
  （产 0 字节），带操作数落回 `AS121`；见
  [`src/lang_asm.c`](../../src/lang_asm.c) 约 317 行。
- [`ADR-0078`](../adr/0078-cond-misc-directives.md) 已把
  `dt/do/dy/dz/rest/reso/resy/resz` 登记为未实现。

## 设计方案

### 1. 改动点与文件

- `src/lang_asm_internal.h`：`is_wide_data_directive`/`data_width`
  扩展为 10、16、32、64 字节。
- `src/lang_asm.c`：去掉「宽数据伪指令只接受空写法」的短路，交给
  `asm_data`。
- `src/lang_asm_data.c`：按宽度发射 10/16/32/64 字节小端初值；
  `rest/reso/resy/resz` 走 `resb` 同一条保留路径，宽度乘数 10/16/32/64。
- `docs/keywords.md` §7、`docs/syntax-v0.1.md`：补指令表与初值规则。
- `tests/test-cases.cmake`、`docs/test-cases.md`：新增用例。
- ADR-0078 改判，或新立 ADR 说明「从非目标转为已实现」。

### 2. 取向

- `dt` 是 **80 位**（10 字节）不是 8/16；`do/dy/dz` 分别是
  16/32/64 字节。与 NASM `db/dw/dd/dq` 同一套初值截断/填充规则。
- `rest/reso/resy/resz` 与 `resb` 共用保留逻辑，只在宽度乘数上不同。
- 空写法行为保持现状（产 0 字节）；带操作数才走新路径。
- 不新增 CLI 选项，不改既有 `db/dw/dd/dq`。

### 3. 兼容性与影响面

- 新增语言可见指令，属 L2；ADR-0078 的「未实现」结论必须同步改判。
- `dt` 的 80 位初值截断/浮点格式要写清，否则与 NASM 字节不一致。
- 既有 `db/dw/dd/dq/resb/resw/resd/resq` 字节不变。

### 4. 被否决的方案

- **把 `do` 当 `dq`**：宽度错 8 字节，直接错误。
- **把 `dy/dz` 实现成 `times` 组合**：表达式/重定位语义不同。
- **保持非目标**：与普查目标冲突；若决定不做，应由 ADR 明确否决本卡。

### 5. 验证方式

- `nasm_diff.py`：`dt 1.0`、`do 0x112233445566778899aabbccddeeff00`、
  `dy`/`dz` 重复初值、`rest 3`/`reso 2` 的字节与长度。
- `res*` 用例断言段大小与全零填充。
- `--dump-tokens`/`--dump-layout` Golden（若已有同类）。
- 完整 Debug/Release ctest。

## 允许改动的文件

- `src/lang_asm_internal.h`、`src/lang_asm.c`、`src/lang_asm_data.c`
- `docs/keywords.md` §7、`docs/syntax-v0.1.md`
- `tests/test-cases.cmake`、`docs/test-cases.md`、`tests/` 下用例
- `docs/adr/0078-cond-misc-directives.md`（改判）或新 ADR

## 明确禁止

- 手改生成物；跳过文档同步。
- 改既有 `db/dw/dd/dq` 字节或截断规则。
- 用 `times`/宏在源码层伪造宽度而不实现真伪指令。

## 验收

- 普查中 4 条 `reso/rest/resy/resz` 转为 `same`；`dt/do/dy/dz` 可用。
- 初值截断、保留长度、空写法三类用例通过。
- ADR 状态与文档一致；完整 Debug/Release ctest 通过。

## 实际改动 / 偏离项

（实施后填写）
