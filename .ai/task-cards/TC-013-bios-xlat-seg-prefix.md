---
card_id: TC-013
title: BIOS 移植器把 XLAT CS:表 直译成 cs xlatb
level: L1
status: Done
owner: funnyddq
created: 2026-11-18
related_adr: [ADR-0013]
related_task: [BIOS 移植]
related_inv: [INV-01]
---

# TC-013 BIOS 移植器把 `XLAT CS:表` 直译成 `cs xlatb`

## 目标

`tools/bios-port/masm2tatum.py` 翻译 `XLAT CS:K11` 时从产出
`mov al, cs:[bx]`（`2E 8A 07`，3 字节）改为产出 `cs xlatb`（`2E D7`，2 字节），
与原始 ROM 逐字节一致。改完后 IBM 5150 的判决指标应变为：

| 指标 | TC-012 前 | 目标 |
| --- | --- | --- |
| 语义差异 | 0 组 | 0 组（不许退化） |
| 结构差异 | 8 段（6 个 `nop` + 2 处 `xlat`） | **6 段**（只剩汇编器插的 `nop`） |
| 长度差 | 31 字节 | **33 字节**（`-27 - 6`；兜底每处多 1 字节，去掉后更短） |
| 那两处 `xlat` 字节 | `2E 8A 07`（tatum）/ `2E D7`（原始） | 两侧都是 `2E D7` |

## 依据

- ADR-0013（Accepted，2026-11-18）：`xlat`/`xlatb` 可用段前缀词
- FR-73（`docs/03-requirements.md`）
- 原始 ROM：`.ai/bug-log.md` BUG-018 追记、`tools/bios-port/README.md`
- `docs/comparison/bios-5150-port-report.md` §5.6（差异 D 类）

## 变更级别与理由

**L1**：只改移植工具（`tools/bios-port/`），不改编译器行为、不改语言可见
契约、不改公共 API/CLI。设卡的理由是它会改变 BIOS 产物的对拍基线与报告
数字，必须留下授权与验收记录（按 `process/change-control.md` §1 判 L1）。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/bios-port/masm2tatum.py`：`mnem == 'xlat'` 分支改为
     `cs xlatb` / `xlatb`；头注释里那条规则与「为什么改写」的说明整段重写。
   - `tools/bios-port/README.md`：差异表里 `XLAT CS:表` 一行改为「无差异」，
     「已知的刻意差异」从 5 条降到 4 条，当前状态数字更新。
   - `docs/comparison/bios-5150-port-report.md`：D 类差异删除、长度差算式与
     结构差异数字更新。
2. **取向**：翻译器只认「`XLAT` + 含 `cs:` 的操作数」这一种形态（源码里
   只有 `CS:K11`/`CS:K9` 两处），其余仍直译 `xlatb`。**不做通用段名映射**
   ——MASM 的 `XLAT DS:表` 与裸 `XLAT` 同义，多写一层映射没有样本可验。
3. **兼容性与影响面**：只影响 BIOS 产物与对拍基线；`es:`/`ss:` 形态源码里
   不存在；tatum 侧不新增风险（TC-012 已覆盖编码）。
4. **被否决的方案**：保留 `mov al, cs:[bx]` 不动——语义等价，但每处多 1
   字节，会让「长度差能否算平」这条判据永远有一项人为差异。
5. **验证方式**：重跑翻译 + `verify_rom.py`（语义差异必须仍为 0、结构差异
   6 段）+ `cmp_rom.py`（那两处字节应从差异块里消失）+ 尾部硬约束核对。

## 允许改动的文件（白名单）

- `tools/bios-port/masm2tatum.py`
- `tools/bios-port/README.md`
- `docs/comparison/bios-5150-port-report.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-013-bios-xlat-seg-prefix.md`

## 明确禁止

- 不得改编译器源码或测试（TC-012 已收口）。
- 不得手改 `temp/bios/tatum/` 下的产物（由翻译器重新生成）。
- 通用禁止项引用 `AGENTS.md` §8。

## 测试计划

- 无新增单元测试（工具脚本；判据是对拍结果）。
- 验证命令：
  ```
  python tools/bios-port/masm2tatum.py --tatum temp/build-v2/bin/Debug/tatum.exe
  python tools/bios-port/verify_rom.py temp/bios/BIOS_IBM5150_24APR81_5700051_U33.BIN \
      temp/bios/tatum/pcbios.bin --lst temp/bios/tatum/pcbios.lst
  ```
- 期望：`语义差异 0 组`、`结构差异 6 段`、长度差 33；`FFDA-FFEF` 全 `FF`、
  字节和 mod 256 = 0。

## 验收

- [x] 语义差异仍为 0，结构差异 8 → 6 段
- [x] 长度差 31 → 33，算式 `-27 - 6` 对平
- [x] ROM 硬约束（8192 字节、校验和 0、尾部向量）不变
- [x] 受控文档已升版且只做一轮 `+0.1`
- [x] 无新增编译警告（本卡不编译 C）

## 需要同步的文档

- [x] `tools/bios-port/README.md`
- [x] `docs/comparison/bios-5150-port-report.md`
- [x] `docs/development-status.md`、`docs/development-log.md`

## 实际改动 / 偏离项（完成后填写）

**实际改动**

- `tools/bios-port/masm2tatum.py`：`xlat` 分支改产 `cs xlatb`/`xlatb`；
  头注释的规则表与「为什么直译」整段重写；**`assemble()` 补 `-l`**（见偏离项 1）。
- `tools/bios-port/README.md`、`docs/comparison/bios-5150-port-report.md`：
  状态数字、刻意差异表、D 类段落、BUG-018 的处置全部更新。

**实测结果**

| 指标 | 改前 | 改后 |
| --- | --- | --- |
| 语义差异 | 0 | **0** |
| 结构差异 | 8 段（6 `nop` + 2 `xlat`） | **6 段**（全 `nop`） |
| 编码选择不同 | 535 | **530** |
| 长度差 | 31 | **33**（`-27 - 6`） |
| 逐字节相同 | — | 747 / 8192 |
| ROM | 8192、校验和 0、`FFDA-FFEF` 全 `FF`、`FFF0` 起 15 字节与原始一致 | 同 |

产物中 `2E D7` 出现在 `EBC3`/`EC15`，原始在 `EBDA`/`EC2C`（差 23 = 当时的漂移），
两侧字节相同。

**偏离项**

1. **额外修了移植器的一个真缺陷（不在白名单描述内，但属同一文件）**：
   `assemble()` 一直没有传 `-l`，`pcbios.lst` 停在上一轮（09:15 的旧清单，
   二进制 10:14）。`verify_rom.py` 用清单判数据区，于是两段数据
   （`F02D` 表尾、`FED4` 向量表）被当成代码差异，报出 `loope`/`aam`/`std`
   这类伪指令，结构差异虚增到 8 段。修法：两趟汇编都写 `-l`；README 写明
   「清单与二进制必须同批产出」。
2. **长度差方向再次确认**：改为直译后产物比原来更短 2 字节，所以长度差
   31 → 33 而不是 29。本卡目标表已按实测订正（原写 29 是预测错误）。
3. **数据区字节数 1661 → 1663**：长度差变大 2 字节，尾部填充随之多 2 字节。
4. **未做通用段名映射**：只认 `cs:` 前缀（材料里只有 `CS:K11`/`CS:K9`），
   `ds:`/`es:`/`ss:` 形态无样本可验，按方案保持不做。
