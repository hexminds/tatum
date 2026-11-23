---
title: `-f bin` 多节按 NASM 对齐拼接
adr_id: ADR-0082
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-23
source_of_truth: true
---

# ADR-0082 `-f bin` 多节按 NASM 对齐拼接

- **状态**：Accepted（2026-11-23T19:07:46+08:00；TC-118 由用户在「下一张卡」
  选项中选定，目标是消掉语法矩阵唯一的 `diff:`——静默错字节比 `gap`
  更危险）
- **日期**：2026-11-23（TC-118）
- **影响范围**：`src/lang_asm.c` / `src/lang_obj.c` / `src/lang_obj.h` /
  `tests/compare_nasm/nasm_syntax_matrix.py` / `tests/unit/`；
  `docs/adr/0074-nasm-syntax-mode.md` §4 的偏离登记随之改写。
- **相关**：ADR-0074（NASM 方言与逐字节判据）、ADR-0054（取证层级）、
  ADR-0031（节默认属性口径）、ADR-0060（清单节统计）

## 1. 背景

TC-109 在 `nasm_syntax_matrix` 里钉住一条 `diff:bin-section-align`：

```asm
bits 32
section .text
db 0x11
section .data
db 0xAA
```

NASM 3.02 出 `11 00 00 00 aa`，tatum 出 `11 aa`。两侧都接受源码，
但产物静默不同；这不是「暂不支持」而是「已经产出错误字节」，所以优先于
剩余 5 条 `gap` 处理。

ADR-0074 §4 当时明确写「flat binary 的 `section align=` 暂不生效」
「`-f bin` 多节拼接时 NASM 按节对齐（默认 4），tatum 紧排」。本 ADR
取代这两条：只在 `--syntax=nasm -f bin` 下补齐，默认 tatum 方言的
flat binary 紧排语义不动。

## 2. 实测事实

### 2.1 取证口径

- 参考实现：NASM version 3.02 compiled on Jun 28 2026；命令形如
  `nasm -f bin -o out.bin case.asm`，逐字节读回。
- 实现源码：NASM 3.02 标签 `output/outbin.c`，只读查证，不修改其仓。
- 本机脚本：`temp/tc118/probe_section_align.py`（临时取证，不进门禁）。

### 2.2 NASM 源码事实

`binfmt_init()` 在解析源码前先建默认 `.text` 节：

```c
sections = last_section = nasm_zalloc(sizeof(struct Section));
last_section->name = nasm_strdup(".text");
last_section->contents = saa_init(1L);
last_section->flags = TYPE_DEFINED | TYPE_PROGBITS;
```

`bin_secname()` 对按需创建的节只给 `.data`/`.bss` 类型，其中 `.bss`
是 `TYPE_NOBITS` 且 `prev = NULL`；其余新节为 `TYPE_PROGBITS`。

`bin_cleanup()` 的 Step 3 计算节起始地址：

```c
if (!(g->flags & ALIGN_DEFINED)) {
    /* Default to an alignment of 4 if unspecified. */
    g->align = 4;
    g->flags |= ALIGN_DEFINED;
}
g->start = ALIGN(pend, g->align);
```

并且紧跟一行：

```c
/* Ignore zero-length sections. */
if (g->start < pend) continue;
pend = g->start + g->length;
```

`do_output_bin()` 写文件：

```c
if (!(s->flags & TYPE_PROGBITS)) continue;
if (s->length == 0) continue;
nasm_assert(addr <= s->start);
fwritezero(s->start - addr, ofile);
saa_fpwrite(s->contents, ofile);
addr = s->start + s->length;
```

即：**填充字节是 0；空节和 nobits 节不占文件字节，也不推动后续节的文件
偏移；对齐基准是 `org` 后的起始地址，不是输出文件当前长度。**

### 2.3 逐字节样本

| 用例（`bits 32` 起首） | NASM 3.02 输出 |
| --- | --- |
| `.text: db 11` → `.data: db AA` | `11 00 00 00 aa` |
| 两节都 `align=1` | `11 aa` |
| 两节都 `align=2` | `11 00 aa` |
| 两节都 `align=4` | `11 00 00 00 aa` |
| 两节都 `align=8` | `11 00 00 00 00 00 00 00 aa` |
| `.data align=16`（前一节 1 字节） | `11` + 15×`00` + `aa` |
| 中间插一个空节 | 与无空节相同 |
| `.text: db 1` → `.data: db 2` → `.text: db 3` | `01 03 00 00 02` |
| `.data` 先写、`db AA` → `.text` 后写、`db 11` | `11 00 00 00 aa` |
| `org 1` 后两节各 1 字节 | `01 00 00 02` |
| `org 3` 后两节各 1 字节 | `01 02` |
| `.bss resb 3` 夹在两节之间 | 不写 bss 字节，结果同基线 |
| 三个自定义节各 1 字节 | `01 00 00 00 02 00 00 00 03` |

补充事实：`align 16` 伪指令仍在节内填 `0x90`（ADR-0074 D6），与本决策的
**节间零填充**分开；显式 `section .text align=16` 只影响该节自身的起始，
作为首节时看不到效果。

## 3. 决策

- **D1 作用面**：仅 `--syntax=nasm` 且 `-f bin` 时启用 NASM 节对齐拼接。
  默认 tatum 方言、对象格式与 `tatum-dbg` 的既有字节不变。
- **D2 默认节与节序**：NASM bin 模式在汇编开始前预建空 `.text`（progbits），
  当前节即 `.text`；后续新节按首次出现顺序追加。`.bss` 按需创建时标
  nobits，输出时跳过。本卡不支持 `start=` / `follows=` / `vstart=` 与
  `valign=`，遇到仍按既有 `AS153` 拒收；这不是「静默按错顺序输出」。
- **D3 节对齐值**：NASM bin 模式下未显式给 `align=` 的节一律 4，不再继承
  对象格式的 `.text`=16 / `.data`=8；显式 `align=N` 仍要求正的 2 的幂，
  沿用 `AS147` / `AS148`。
- **D4 拼接算法**：`LangObj` 带 `bin_section_align` 与 `org_base` 两个布局
  字段。writer 只在前者为真时：按 `org_base` 初始化地址游标，逐节跳过
  nobits 与零长节，把游标按节的 `align` 上取整后写 `start - addr` 个
  零字节，再写节字节并按 **节大小**推进游标。前者为假时保持原有紧排。
- **D5 诊断**：不新增诊断码。显式对齐值的合法性仍由 `asm_section()` 在
  第一趟检查；节对齐产生的填充不属于任何源语句，不进清单的字节列与
  xref，也不改 `; stats` 的 `size`（ADR-0060 的节 `size` 仍是节内大小）。
- **D6 与 `times`/`$$` 的边界**：`$$` 的既有定义不变（flat binary 为节拼接
  起始）。节间新增的零填充不注入符号值，避免邻接节内的 `$` 因输出布局
  变化而漂移；本卡只改最终文件字节，不改表达式求值口径。

## 4. 替代方案

- **A 只改矩阵用例的期望字节**：掩盖静默错字节，判据失效，否决。
- **B 所有方言、所有格式都按节对齐**：会改掉 tatum 方言既有 flat binary
  产物和大量 golden，超出 `--syntax=nasm` 的隔离边界，否决。
- **C 完整移植 NASM `start=` / `follows=` / `vfollows=` 分组排序**：源码解析
  与诊断面都会显著扩大；当前矩阵和语料没有这些写法，先按 D2 明确拒收，
  留后续独立提案。
- **D 在 `asm_finalize_obj()` 里直接插填充字节**：会把「布局」混进「IR
  移交」，且 writer 仍是最终字节出口，两处都可能再填一次；否决。

## 5. 风险与验证

- bin writer 必须区分 `size` 与 `bytes.len`：nobits 节只有 `size`，用它推进
  游标才能让后续节的对齐基准与 NASM 的虚拟地址一致；实际文件里依然跳过
  nobits 字节。
- 预建 `.text` 会让「源码只写 `.data`」的节序变为 NASM 的 `.text` → `.data`；
  空 `.text` 不占字节，因此单节源码产物不变，但清单的节列表会多一个空
  `.text`。这是 NASM 的初始化行为，接受并在单元用例中钉住。
- 验证：`nasm_syntax_matrix` 删除 `bin-section-align` 的 `diff` 登记，并新增
  显式对齐、源文件顺序、`org`、空节、`.bss` 等正例；`nasm_macro_matrix`
  与 `nasm_corpus_syntax` 不退化；Debug/Release CTest 与
  `tests/unit_tests.py` 全绿；七道文档门禁全绿。
