---
card_id: TC-268
title: 合并 quote.c 与 lineedit.c 的 UTF-8 编码器
level: L1
status: Confirmed
owner: funnyddq
created: 2026-12-02
confirmed: 2026-12-02
related_adr: []
related_task: [P22 可维护性]
related_inv: [INV-01, INV-05, INV-08]
---

# TC-268 合并 `quote.c` 与 `lineedit.c` 的 UTF-8 编码器

## 目标

`src/quote.c` 的 `utf8_encode(unsigned cp, unsigned char *o)` 与
`src/lineedit.c` 的 `utf8_encode(uint32_t cp, char *out)` 是同一个
「码点 -> UTF-8 字节」算法。只保留 `quote.c` 一份导出实现，`lineedit.c`
改为调用它；字节生成规则、返回长度与边界码点（`<0x80`、`<0x800`、
`<0x10000`、其余四字节）保持不变。

## 依据

- 规范：`docs/05-high-level-design.md` §1（`quote` 是引号字面量解码的
  唯一实现，ADR-0069）；`src/lineedit.h`（D3 UTF-8 与显示宽度）。
- 不变量：INV-01、INV-05、INV-08。
- 级别：L1（内部去重，不改外部行为）。

## 设计方案

### 1. 改动点与文件

- `src/quote.h`：新增
  `size_t quote_utf8_encode(unsigned cp, unsigned char *out);`，
  注释说明「码点必须是合法 Unicode（调用方已校验）」。
- `src/quote.c`：原 `static utf8_encode` 去 `static`、改名
  `quote_utf8_encode`；`quote_decode` 内部调用点同步改名。
- `src/lineedit.c`：删除本地 `utf8_encode`，改用
  `quote_utf8_encode(cp, (unsigned char *)out)`；补 `#include "quote.h"`。
- `docs/05-high-level-design.md` §1、`docs/development-status.md`、
  `docs/development-log.md`、`.ai/sessions/`。

### 2. 取向

- 共享实现对**已校验**的码点编码，不做代理区/超范围判断——这些判断
  原本就在 `quote_decode` 里、位于编码之前；`lineedit` 的调用点也只喂
  已解码的合法码点。
- 放在 `quote.c` 而不是 `strutil.c`：`lineedit` 已经只依赖标准库与
  `lineedit.h`，引 `quote.h` 不引入新依赖；`quote` 本来就是码点/转义
  语义的归属地。

### 3. 兼容性与影响面

- 不改公共头、诊断码/文案、CLI、生成物与 Golden。
- UTF-8 字节输出逐字节一致；`le_` 系列显示宽度与回显行为不变。

### 4. 被否决的方案

- **放到 `strutil.c`**：会扩大 `strutil` 的职责（它只有字符串缓冲区与
  基础字符串工具），否决。
- **在 `lineedit.c` 保留一份但用宏开关选实现**：两份实现仍存在，与
  目标相反，否决。
- **改成 `char *` 签名**：`quote.c` 内部按无符号字节写位掩码，改成
  `char *` 需要额外强转，反而更易出错，否决。

### 5. 验证方式

- 基线：改动前 Debug/Release 全量 CTest 各 286/286。
- 改动后：`test_lineedit`（256 检查）、`test_lang_asm`（含反引号串
  `\u`/`\U` 用例）、`unit_python` 与全部 CLI golden 全绿；全量 CTest
  Debug/Release 各 286/286。
- 检查脚本：`check_insn_tables.py`、`gen_test_docs.py --check`、
  `gen_diag_codes.py --check`、`check_docs.py`、`doc_version.py --check`。

## 允许改动的文件（白名单）

- `src/quote.h`
- `src/quote.c`
- `src/lineedit.c`
- `docs/05-high-level-design.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/` 本轮交接记录
- `.ai/task-cards/TC-268-utf8-encode-merge.md`

## 明确禁止

- 不得改 `src/lineedit.h`、公共头、诊断码/文案、CLI 契约与 Golden。
- 不得改变任何码点的编码字节或返回长度。
- 不得顺手改动 `utf8_decode` 或显示宽度逻辑。

## 验收

- [x] Debug/Release 全量 CTest 全绿且用例数不变
- [x] 反引号 `\u`/`\U` 解码与 `lineedit` 回显字节不变
- [x] 五个检查脚本全部通过，无新增编译警告
- [x] 受控文档已升版，提交信息含 `TC-268`

## 实际改动 / 偏离项（完成后填写）

- `src/quote.c` 的 `static utf8_encode` 去 `static`、改名
  `quote_utf8_encode`，`quote_decode` 调用点同步；`src/quote.h` 导出。
- `src/lineedit.c` 删除本地 `utf8_encode`，改用
  `quote_utf8_encode(cp, (unsigned char *)out)` 并补 `#include "quote.h"`。
- 无偏离。
- 验证：Debug/Release 全量 CTest 各 **286/286**；`test_lineedit` 与
  `test_lang_asm` 全绿；五个检查脚本通过。
