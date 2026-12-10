---
card_id: TC-317
title: 16 位 OMF LIDATA 读写
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-11
confirmed: 2026-12-11
related_adr: [ADR-0223]
related_task: TC-316
related_inv: [INV-01, INV-02, INV-03, INV-05]
---

# TC-317 16 位 OMF LIDATA 读写

## 目标

- writer 在 `-f omf` 数据节中把足够长的重复串写成 `LIDATA(0xA2)`，
  压缩 `times N db/dw ...` 这类数据；其余字节仍写 `LEDATA`。
- linker 读取 `LIDATA(0xA2)`：平铺字面块、嵌套块、多顶层块，并让紧随
  的 `FIXUPP` 按展开后的偏移定位。
- 不含 `LIDATA` 的既有输入与输出字节零变化；32 位 `A3` 仍报 `LK025`。

## 依据

- ADR-0223 D13（本批次）、D1（记录子集）、D2（writer）、D3（linker）
- 上游：TC-316 已提交 `fabd1d4`

## 变更级别与理由

L2：改变 `-f omf` 的记录序列（语言可见输出字节）并新增链接器可读
记录，属格式契约变化；按 `change-control.md` §1 需 `Accepted` ADR
（ADR-0223 D13）与 `Confirmed` 任务卡。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/lang_obj_omf.c`：在 1 KiB 分块内识别重复串并写 `LIDATA`；
  抽出记录级 `LEDATA`/`FIXUPP` 发射辅助，保持既有 FIXUPP 字节。
- `src/link/link_omf.c`：新增 `omf_parse_lidata` 与递归展开；记录分派
  把 `0xA2` 接入，`0xA3` 继续报 `LK025`。
- `src/diag_codes.def`：`LK025` 文案移除 `LIDATA`（仍保留 far COMDEF、
  THREAD、32 位段等）。
- `tests/unit/test_lang_omf.c`：新增单字节周期、双字节周期、重定位旁路
  三个 writer 用例。
- `tests/unit/test_link_omf.c`：新增平铺、嵌套、多顶层块与紧随
  `FIXUPP`、错误码用例。
- `tests/link/fixtures/omf16_lidata.asm`、`tests/link/dos_omf_e2e.py`：
  新增 `times` e2e，断言 `0xA2` 与链接后镜像。
- `tests/test-cases.cmake`、`docs/test-cases.md`（生成）、
  `docs/diagnostics.md`（生成）：同步用例说明与诊断文案。
- 文档：ADR-0223、ADR 索引、design-object-files、design-linker、
  05-high-level-design、testing、development-status/log。
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡。

### 2. 取向

- writer 的重复串周期取 1–4 字节中展开最长者，展开长度 ≥ 8 且为周期
  整数倍；每个串写 `Block Count=0` 的平铺字面块，不写嵌套。
- 重定位字段（2 字节）标记为锁定区，不进入重复串；含字段的
  `LEDATA` 后立即写该记录的 `FIXUPP`。
- linker 用递归函数读取块：`Block Count==0` 读 `count(1)+数据`并按
  `Repeat Count` 重复；否则读指定数量的嵌套块后整体重复。展开结果先
  放临时缓冲，长度上限 64 KiB，再写入输出节。
- `last` 使用展开后的起点/长度，FIXUPP 逻辑不改。

### 3. 兼容性与影响面

- 既有 OMF writer 用例的数据段均无 ≥8 字节重复串，记录序列不变。
- 含重复串的 `-f omf` 输出从多条 `LEDATA` 变为 `LEDATA`+`LIDATA`，
  文件更小；链接后的段数据、MZ/COM 字节不变。
- 不含 `LIDATA` 的 linker 输入路径与回填逻辑不变；`0xA3` 仍报
  `LK025`，错误码集合不变。
- `LK025` 文案变化只影响 `docs/diagnostics.md` 与用户可见消息，不影响
  调用点计数。

### 4. 被否决的方案与理由

- 只让 linker 读、writer 保持 `LEDATA`：用户选定“读写”，且 `LIDATA`
  能压缩重复数据；NASM 不产 `LIDATA` 不作为写入限制。
- writer 对重复串写嵌套块：嵌套只增加编码复杂度，平铺字面块已能表达
  1–4 字节周期；嵌套读取足够互操作。
- 对任意长度重复串都用单字节周期：`dw`/`dd` 重复会被拆成多条记录，
  压缩效果差且记录数多。
- 读到 `LIDATA` 立即展开并登记为 `LEDATA` 同一路径但不改 `last`：
  紧随 `FIXUPP` 会按未展开长度校验，误报越界。

### 5. 验证方式

- 红（实现前）：`test_lang_omf` 的 `LIDATA` 用例找不到 `0xA2`；新增
  `test_link_omf` 用例因 `LK025` 失败。
- 绿：writer 断言 `0xA2` 记录体（段索引、偏移、repeat、block count、
  count 与周期字节）与重定位旁路；linker 断言展开字节、`FIXUPP` 回填、
  嵌套/多顶层块与 `LK024` 错误路径。
- e2e：`omf16_lidata.asm` 产生 `0xA2`，链接后 MZ 镜像中的
  `0xAA`/`0x34 0x12` 重复区与代码回填正确。
- 全量 Debug/Release ctest 与五项文档门禁。

## 白名单

- `src/lang_obj_omf.c`、`src/link/link_omf.c`、`src/diag_codes.def`
- `tests/unit/test_lang_omf.c`、`tests/unit/test_link_omf.c`
- `tests/link/dos_omf_e2e.py`、`tests/link/fixtures/omf16_lidata.asm`
- `tests/test-cases.cmake`、`docs/test-cases.md`（生成）
- `docs/diagnostics.md`（生成）
- `docs/adr/0223-omf-dos-linking.md`、`docs/adr/README.md`
- `docs/design-object-files.md`、`docs/design-linker.md`
- `docs/05-high-level-design.md`、`docs/testing.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡

## 风险

- 重复串切分改变记录边界：单元用例同时断言记录体、展开字节与链接后
  镜像，锁定“记录变化但内存映像不变”。
- 重定位字段被误纳入重复串：单独用例把 2 字节重定位放在重复区中间，
  断言该字段仍由 `LEDATA` 承载并紧随 `FIXUPP`。
- 递归展开栈过深或长度溢出：`LK024` 用例覆盖零 repeat、零 count、
  截断、超深嵌套与超 64 KiB。
- 既有 writer 用例回归：先跑 `test_lang_omf` 全量，确认无重复串的
  数据仍只产 `LEDATA`。

## DoD

- [x] ADR-0223 D13 `Accepted`（v0.8），本卡 `Confirmed`
- [x] 先写失败测试并记录命令与失败数
- [x] writer 对重复串写 `LIDATA`，重定位字段旁路
- [x] linker 读平铺/嵌套/多顶层 `LIDATA`，紧随 `FIXUPP` 正确定位
- [x] 不含 `LIDATA` 的输入/输出字节零变化；`0xA3` 仍报 `LK025`
- [x] 全量 Debug/Release ctest 与文档门禁通过
- [x] 未提交改动等待授权

## 实际改动 / 偏离项（完成后填写）

- writer：`lang_obj_omf.c` 抽出 `omf_emit_ledata`/`omf_emit_lidata`/
  `omf_emit_fixups`，1 KiB 块内按周期 1–4、展开 ≥8 字节切出 `LIDATA`；
  重定位字段锁定 2 字节不进重复串。
- linker：`link_omf.c` 新增 `omf_lidata_block`/`omf_parse_lidata`，支持
  平铺、嵌套、多顶层块与 `A3` 拒绝，错误统一 `LK024`。
- 测试：`test_lang_omf` 105、`test_link_omf` 412 检查；e2e
  `omf16_lidata.asm` 断言 2 条 `0xA2` 与 319 字节镜像。
- 偏离：无实现偏离；调整了两处测试期望（writer 字段偏移按实际 4，
  linker `FIXUPP` 用 `P=0` 目标位移 4 以区分回填）。
- 提交：未提交（未获授权）。
