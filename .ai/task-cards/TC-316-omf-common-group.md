---
card_id: TC-316
title: 16 位 OMF 唯一组时公共符号并入组
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-11
confirmed: 2026-12-11
related_adr: [ADR-0223]
related_task: TC-315
related_inv: [INV-01, INV-02, INV-03, INV-05]
---

# TC-316 16 位 OMF 唯一组时公共符号并入组

## 目标

- 当 `LinkImage` 恰好只有一个组（典型为 `dgroup`）时，布局前把公共符号
  专用节 `.common` 追加为该组成员。
- 公共符号的 16 位偏移与 `SEG` 以组基址为 frame；`mov ax, dgroup` 之后
  可直接访问公共变量，无需单独 `SEG` 装载 `.common`。
- 无组或多个组保持 D11 的独立 `.common` 行为；不含 `common` 的输入字节
  零变化。

## 依据

- ADR-0223 D12（本批次）、D9（组 frame）、D10（组重排）、D11（公共分配）
- 上游：TC-315 已提交 `0712425`

## 变更级别与理由

L2：改变链接器布局与公共符号回填语义，属链接行为可见变化；按
`change-control.md` §1 需 `Accepted` ADR（ADR-0223 D12）与 `Confirmed`
任务卡。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/link/link_omf.c`：`omf_alloc_commons` 创建 `.common` 后，若
  `img->n_groups == 1`，调用 `link_group_add_sec(img, 0, c)`；失败报
  `LK027`。其余解析、重排、回填逻辑不动。
- `tests/unit/test_link_omf.c`：新增唯一组与多组两个用例。
- `tests/link/fixtures/omf16_group_common.asm`、`tests/link/dos_omf_e2e.py`：
  新增组 + 公共 e2e。
- 文档：ADR-0223、ADR 索引、design-linker、guide、09-operations、
  development-status/log、test-cases（生成）。

### 2. 取向

- 判定条件用 `img->n_groups == 1`，不按组名硬编码 `dgroup`；组名语义
  由用户决定，工具只处理“唯一组”这一结构事实。
- 追加到组后由 D10 块重排把 `.common` 排到组块末尾；组基址取组内最小
  rva，公共偏移 = `.common.rva + 节内偏移 - 组基址`。
- 不改 FIXUPP：公共引用仍是外部目标 + `FRAME=5`；回填时
  `target_sec = .common` 在组内，现有 frame=target 分支自动取组基址。

### 3. 兼容性与影响面

- 无组输入：`.common` 仍是独立节，段序与字节不变（既有
  `test_common_merge` 锁定）。
- 多组输入：无法判定公共符号归属，`.common` 保持独立，字节不变。
- 唯一组 + 公共：`.common` 成为最后组员，其 16 位偏移从“节内偏移”
  改为“组内偏移”，`SEG` 从 `.common` 段号改为组段号；属预期变化。
- MZ 重定位表：`SEG` 公共符号仍产生表项，位置不变，只有回填值变化。

### 4. 被否决的方案与理由

- 总是并入第一个组：多个组时会让 `mov ax, <组名>` 选错段，且无法判定
  公共符号应属于哪个组。
- 按组名 `DGROUP` 特判：组名大小写与命名自由，工具不应硬编码用户符号；
  MASM 的 `GROUP` 也未支持。
- 把公共符号复制进每个组：链接期一个符号只能有一个地址，复制会重复
  占位并破坏符号唯一性。
- 改 FIXUPP frame 为组：writer 需预知链接期组归属，破坏模块独立性；
  现有 `FRAME=5` + frame=target 已足够。

### 5. 验证方式

- 红（实现前）：`test_link_omf` 唯一组用例期望组员 3、`.common` 在组内、
  `mov dx, buf` 回填 32、`SEG buf` 回填 1；当前实现回填 0/3，必失败。
- 绿：同一用例通过；多组用例断言 `.common` 不在组内、偏移 0；
  `test_lang_omf` 不变。
- e2e：`omf16_group_common.asm` 断言 MZ `crlc=2`、镜像代码
  `B8 01 00 8E D8 BA 20 00 B8 01 00 B8 00 4C CD 21`、`.common` 区零填充。
- 全量 Debug/Release ctest 与五项文档门禁。

## 白名单

- `src/link/link_omf.c`
- `tests/unit/test_link_omf.c`
- `tests/link/dos_omf_e2e.py`、`tests/link/fixtures/omf16_group_common.asm`
- `tests/test-cases.cmake`、`docs/test-cases.md`（生成）
- `docs/diagnostics.md`（生成，新增一个 `LK027` 调用点）
- `docs/adr/0223-omf-dos-linking.md`、`docs/adr/README.md`
- `docs/design-linker.md`、`docs/guide-user-manual.md`、`docs/09-operations.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/sessions/`、`.ai/handoff-practices.md`、本卡

## 风险

- `.common` 成为组成员后组基址/偏移算错：单元用例同时断言组员、组基址、
  绝对偏移与 `SEG` 值，并用 MZ 表项交叉验证。
- 多组输入被误并入：单独用例锁定 `.common` 不属于任何组。
- 既有公共用例回归：`test_common_merge`/`test_common_real_def`/
  `test_common_com_error` 保持原断言。

## DoD

- [x] ADR-0223 D12 `Accepted`（v0.7），本卡 `Confirmed`
- [x] 先写失败测试并记录命令与失败数
- [x] 唯一组时 `.common` 成为组员，偏移与 `SEG` 按组基址回填
- [x] 无组/多组行为不变；`.COM` 仍报 `LK028`
- [x] 全量 Debug/Release ctest 与文档门禁通过
- [x] 未提交改动等待授权

## 实际改动 / 偏离项（完成后填写）

- 实际改动：`omf_alloc_commons` 在唯一组时调用 `link_group_add_sec`；
  新增 `test_common_group_join` 与 `test_common_multi_group`；新增
  `omf16_group_common.asm` 与 e2e 断言；同步 ADR/索引/design-linker/
  guide/09/status/log/test-cases。
- 红阶段：实现前 `test_link_omf` 4 项失败（组员 2≠3、
  `link_group_of_sec` -1≠0、偏移 0≠32、段值 3≠1）。
- 偏离项：新增一个 `LK027` 调用点使 `docs/diagnostics.md` 的调用点计数
  从 1312 变为 1313，已重新生成该产物并补进白名单；状态文件中的
  `554/1300` 同步为实测的 `555/1313`。
- 验证：`test_link_omf` 383 检查；`dos_omf_e2e` Debug/Release 通过；
  全量 Debug/Release ctest 各 304/304；五项门禁通过。
- 未提交：等待用户授权。
