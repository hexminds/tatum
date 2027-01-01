---
title: "阶段 P28 开发计划：OS 内核与用户态 Shell 工具链启用"
doc_id: PLAN-P28
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
category: plan
source_of_truth: true
---

# 阶段 P28 开发计划：OS 内核与用户态 Shell 工具链启用

> **受众**：接手 `tatum` 中 Phase P28 批次的任何人类或 AI 贡献者。**权威规则**：始终遵循 [`AGENTS.md`](../../AGENTS.md)（所有新增代码/注释/ADR/任务卡/交接/提交用英语；L2 代码前须有 `Proposed → Accepted` 的 ADR；黄区代码前须有 `Confirmed` 任务卡；TDD 先红后绿；完整 Debug/Release `ctest` 与提交前门禁）。

---

## 1. 目标与下游对齐（`matum` T-19 – T-22）

`tatum` 已经提供了 x86-64 裸机 OS 开发所需约 90% 的汇编器与链接器原语（`bits 16/32/64`，特权指令如 `lgdt`/`lidt`/`ltr`/`invlpg`/ `rdmsr`/`wrmsr`/`mov cr*`/`swapgs`/`syscall`/`iretq`/`cli`/`sti`/`hlt`/`fxsave`/`xsave`，`lock` 原子与 `mfence`/`lfence`/`sfence`，以及来自 `TC-382` / ADR-0240 的静态 ELF64 高半区 `--image-base` + `--lma-base` + `R_X86_64_32S` 重定位）。`matum` T-18 已在 Bochs 中引导起一个最小 x64 内核与原型 Shell。

Phase P28 关闭阻止构建一个实用、多任务的 x86-64 OS 内核与独立 Ring-3 命令行 Shell 的**剩余五个具体工具链缺口**（`matum` T-20 → T-22）：

| `matum` OS 里程碑 | 所需 `tatum` 能力 | P28 批次 |
| --- | --- | --- |
| **T-21**（Ring-3 用户态，`syscall`/`sysret` 返回，64 位 FPU 上下文切换） | 64 位 `sysretq`（`48 0F 07`）与 64 位 FPU/XSAVE 形式审计（`fxsave64`/`fxrstor64`/`xsave64`/`xrstor64`） | **P28-M1** |
| **T-20**（启动时 `.bss` 清零，E820 PMM 避开内核镜像，4 级 VMM 按节 RX/RO/RW+NX 映射） | 链接器合成边界符号（`__image_start`、`__text_start`/`__text_end`、`__rodata_start`/`__rodata_end`、`__data_start`/`__data_end`、`__bss_start`/`__bss_end`、`_end`）并带 `PROVIDE` 式覆盖语义 | **P28-M2** |
| **T-20**（简单 16→32→64 引导器的多文件裸机内核镜像，`.multiboot`/`.boot` 头放置，自定义内核表） | `tatum-link` 平铺二进制输出（`--oformat=binary`）与轻量节序/放置（满足 P26-M2 / ADR-0240 §5） | **P28-M3** |
| **T-20 / T-21 / T-22**（对 `#PF`、上下文切换与 Ring-3 转换做 QEMU + GDB 源码级调试） | `tatum-link` ELF64 `.symtab`/`.strtab` 产出与 DWARF `.debug_*` 节保留及重定位 | **P28-M4** |
| **T-22**（独立 Ring-3 ELF64 Shell 与共享 `libuser.a` 的用户程序） | `tatum-ar` 中的 ELF64 `.a` 静态归档与 `tatum-link` 中的按需成员拉取 | **P28-M5** |

### 非目标
- `tatum-link` 内部不做完整的 GNU `ld` 链接脚本语言或图灵完备表达式引擎。
- `tatum` 内部不做 C 标准库或 OS 运行时（属于 `matum` / OS 仓库）。
- OS 内核内部不做动态 ELF64 加载器或 PIC 运行时；P28-M5 面向静态 `.a` 归档。
- 新选项/符号未使用时，不改动现有默认输出（逐字节向后兼容）。

---

## 2. 批次执行顺序与依赖

```mermaid
flowchart LR
    M1["P28-M1: sysretq & 64-bit context insns (L1, TC only)"] --> M2["P28-M2: Linker boundary symbols (L2, ADR)"]
    M2 --> M3["P28-M3: --oformat=binary & light section order (L2, ADR)"]
    M2 --> M4["P28-M4: ELF64 .symtab & DWARF passthrough (L2, ADR)"]
    M4 --> M5["P28-M5: ELF64 .a archives in tatum-ar & tatum-link (L2, ADR)"]
```

| 批次 | 级别 | 需 ADR | 建议顺序 | 主要模块 |
| --- | :---: | :---: | :---: | --- |
| **P28-M1** | L1 | 否（Layer-1 `insns.dat` 行） | 1 | `tools/insns.dat`、`src/lang_insn_tables.{c,h}`、`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c` |
| **P28-M2** | L2 | 是 | 2 | `src/link/link_internal.h`、`src/link/link_merge.c`、`src/link/link_elf_out.c`、`src/link/link_pe.c` |
| **P28-M3** | L2 | 是 | 3 | `src/link/link_main.c`、`src/link/link_internal.h`、`src/link/link_elf_out.c`、`src/link/link_bin.c`（新增） |
| **P28-M4** | L2 | 是 | 4 | `src/link/link_elf.c`、`src/link/link_elf_out.c`、`src/link/link_internal.h` |
| **P28-M5** | L2 | 是 | 5 | `src/ar/ar_elf.c`（新增）、`src/ar/ar_lib.c`、`src/ar/ar_main.c`、`src/link/link_lib.c`、`src/link/link_main.c` |

---

## 3. 详细批次规格（AI 交接就绪）

### P28-M1：64 位 OS 特权指令审计与补齐（L1）

- **问题**：`tools/insns.dat:2624` 只定义了 `sysret`（`FIXED.0F07`，32 位兼容
  模式返回）。从 Ring-0 返回 64 位 Ring-3（`matum` T-21）需要 `REX.W`（`48 0F 07`），
  拼写为 `sysretq`（与 `tools/insns.dat:2786` 的 `iretq`、`FIXED.m64.48CF` 精确镜像）。
- **范围**：
  1. 向 `tools/insns.dat` 增加 `sysretq void FIXED.m64.480F07 x86-64`（在 64 位模式外拒绝，
     保留裸 `sysret` 为 `0F 07`）。
  2. 审计 `fxsave64`、`fxrstor64`、`xsave64`、`xrstor64`（以及 64 位 FPU/SIMD 上下文切换所需的
     `xsaveopt`/`xsaveopt64`，如需要）：补充任何缺失的 Layer-1 行（`REX.W` `48 0F AE /0`、`/1`、
     `/4`、`/5`，带 `B64` / `x86-64` 门控）。
  3. 通过 `python tools/gen_insn_tables.py` 重新生成 `src/lang_insn_tables.{c,h}`。
- **验证**：
  - `tests/unit/test_lang_asm.c`（`bits 64` 中的字节 `48 0F 07`，在 `bits 16`/`bits 32` 中拒绝）
    与 `tests/unit/test_lang_disasm.c` 往返的 TDD 先红后绿。
  - `python tests/check_insn_tables.py`、`tests/compare_nasm/nasm_diff.py`、`iced_check.py`。
  - 完整 Debug/Release `ctest -E "^web_demo_smoke$"`。

---

### P28-M2：`tatum-link` 链接器合成边界符号（L2 / 需 ADR）

- **问题**：`tatum-link` 不定义任何节/镜像边界符号，迫使 OS 内核硬编码镜像大小或依赖外部
  后处理脚本来做 `.bss` 清零、PMM 空闲页发现与 VMM 页表权限设置。
- **目标契约（将在 ADR 中确定）**：
  - 规范链接器提供的符号集（静态 ELF64/ELF32 与 PE32+/PE32）：
    - `__image_start`（镜像基址的 VMA）
    - `__text_start`、`__text_end`（`.text` / RX 代码的起始/结束 VMA）
    - `__rodata_start`、`__rodata_end`（`.rodata` 的起始/结束 VMA）
    - `__data_start`、`__data_end`（`.data` 的起始/结束 VMA）
    - `__bss_start`、`__bss_end`（`.bss` 的起始/结束 VMA）
    - `_end`、`__kernel_end`（整个镜像含 `.bss` 的结束 VMA）
  - **`PROVIDE` 语义**：边界符号**仅当被输入对象引用**且**未被用户代码定义**时合成（同名
    用户定义符号获胜，无重复符号错误）。
  - **解析顺序**：`link_merge_symbols()` 把对已知边界名的未解析引用标记为 `LINK_SYM_SYNTH`
    （而不是报告 `LK002` 未定义符号）；节布局算出最终 VMA 后（`link_elf_layout` /
    `link_pe_layout`），写入器在应用重定位前填充每个 `LINK_SYM_SYNTH` 值（`R_X86_64_64`、
    `R_X86_64_PC32`、`R_X86_64_32S`、COFF `REL32`/`ADDR64`）。
  - 当某节缺席（例如无 `.bss`）时，其 `*_start == *_end` 等于前一节的结束（有效的零长度范围，
    使 `rep stosb` / `while (p < __bss_end)` 成为安全空操作）。
- **验证**：
  - `test_link_elf.c` 与 `test_link_pe.c` 中的单元测试：通过 RIP 相对 `lea` 与 64 位 `dq` 引用
    `__bss_start`/`__bss_end`/`_end`；空 `.bss`（`start == end`）；用户覆盖获胜；
    无边界引用的输出逐字节相同。
  - `tests/link/elf64_e2e.py` 与 `tests/link/pe64_e2e.py` 中的 e2e 检查；完整 Debug/Release `ctest`。

---

### P28-M3：`tatum-link` 平铺二进制输出（`--oformat=binary`）与轻量节序（L2 / 需 ADR）

- **问题**：
  1. 自定义 16→32→64 引导器（如 `matum/tests/x64_os/boot/loader.asm`）常想要从多个 `.o`/`.obj`
     文件在固定 `--image-base` 下链接出平铺原始内核二进制。
  2. `link_elf_out.c` 把全部节折叠进固定 `.text`/`.rodata`/`.data`/`.bss`，阻止内核把
     `.multiboot` / `.boot` 放在偏移 0，或保留自定义表节（`.init_array`、`.drivers`）。
- **目标契约（将在 ADR 中确定；关闭 P26-M2 / ADR-0240 §5）**：
  1. **`--oformat=binary`（或 `tatum-link` 上的 `-f bin`）**：
     - 接受静态 ELF64/ELF32 或 COFF64/COFF32 对象输入（用 `LK009` 拒绝 `-l` 动态导入）。
     - 从 `--image-base`（默认 `0`）起顺序布局节，解析所有重定位与 M2 边界符号，写出按节对齐
       填充的原始 `.text`/`.rodata`/`.data` 字节，并从文件中省略 `.bss` 尾部零（而
       `__bss_start` / `__bss_end` / `_end` 仍反映其内存中的 VMA）。
  2. **轻量节序 / 保留（无完整链接脚本解析器）**：
     - 增加可重复 CLI 选项 `--section-first <name>`（如 `--section-first .multiboot` 或
       `--section-first .boot`），把命名的输入节放在 RX 段最前、`.text` 之前（保持精确输入
       顺序与对齐）。
     - 可选地允许 `--keep-section <name>` 保留命名的只读/可写节，不折叠，并自动合成
       `__start_<name>` / `__stop_<name>` 边界符号（`.init_array` / 驱动表的 GNU ld 惯例）。
- **验证**：
  - 多 `.o` 链接到 `--oformat=binary`，在低物理基址（`0x100000`）与高半区 VMA
    （`0xFFFFFFFF80100000`）验证精确补丁字节与省略 `.bss`。
  - `--section-first .multiboot` 验证 Multiboot2 魔数 `0xE85250D6` 落在文件偏移 `0`。
  - 完整 Debug/Release `ctest`。

---

### P28-M4：`tatum-link` ELF64 `.symtab` 与 DWARF 调试保留（L2 / 需 ADR）

- **问题**：`tatum -g -f elf64` 产出 DWARF 3 `.debug_info`/`.debug_abbrev`/`.debug_line`/
  `.debug_aranges`，但 `tatum-link` 丢弃 `.debug_*` 节且不在链接后的 `ET_EXEC` 中产出
  `.symtab`，阻塞 `QEMU + GDB` 源码级内核调试。
- **目标契约（将在 ADR 中确定）**：
  1. **ELF64 `ET_EXEC` 中的 `.symtab` + `.strtab` 产出**（通过 `-g` / `--emit-symtab` 可选，或
     静态 ELF64 默认——在 ADR 中决定，以在需要时保持现有逐字节精确测试不受影响）：产出带最终
     链接 `st_value` 与 `st_shndx` 的已定义全局/局部符号，使 `gdb -ex "symbol-file kernel.elf"`
     立即解析函数名、地址与回溯。
  2. **DWARF `.debug_*` 透传与重定位**：当输入 `.o` 文件携带 `.debug_info`、
     `.debug_abbrev`、`.debug_line`、`.debug_aranges`（及其 `.rela.debug_*`）时，保留并拼接
     它们到输出 `ET_EXEC`（非 `SHF_ALLOC`，在 `PT_LOAD` 之外），并针对最终节 VMA 应用其
     `.rela.debug_*` 重定位。
- **验证**：
  - 用 `tatum-link` 链接多文件 `tatum -g -f elf64` 对象，在 `test_link_elf.c` 与
    `tests/link/elf64_e2e.py` 中检查输出 ELF64 节头、`.symtab` 条目与重定位后的
    `.debug_line` / `.debug_info` 地址（以及 `llvm-symbolizer` / `objdump`，若存在）。
  - 验证现有非 `-g` ELF64 测试保持不变。

---

### P28-M5：`tatum-ar` 与 `tatum-link` 中的 ELF64 `.a` 静态归档（L2 / 需 ADR）

- **问题**：`tatum-ar` 与 `tatum-link` 目前只处理 OMF 与 COFF `.lib` 归档。
  `matum` T-22 Ring-3 用户态 Shell 与独立 ELF64 用户程序需要可复用的静态库（`libuser.a`）。
- **目标契约（将在 ADR 中确定）**：
  1. **`tatum-ar`**：新增 `src/ar/ar_elf.c` 校验 ELF64 `ET_REL` 成员并收集已定义的
     `STB_GLOBAL`/`STB_WEAK` 符号（用 `AR008` 拒绝 ELF 与 COFF/OMF 混用）。写出标准
     GNU/SVR4 `!<arch>\n` 归档，带 `/`（大端 32 位符号索引）与 `//` 长名（支持 `r`/`d`/`t`/`x`）。
  2. **`tatum-link`**：扩展 `src/link/link_lib.c` + `src/link/link_main.c`，使 ELF64 静态模式
     对 `-l <name>` 在 `-L` 中搜索 `lib<name>.a`，并只拉取定义当前未解析符号的成员（迭代到
     不动点，匹配 `link_lib_resolve_coff()`）。
- **验证**：
  - `test_ar_lib.c` 中的单元测试（ELF64 归档创建/列出/提取/删除 + `AR008` 混用拒绝）。
  - `tests/link/ar_e2e.py` 与 `tests/link/elf64_e2e.py` 中的 e2e 测试：打包多对象 `libuser.a`，
    用 `-L ... -l user` 链接静态 ELF64 程序，验证按需拉取（未引用成员被排除）与精确输出字节；
    完整 Debug/Release `ctest`。

---

## 4. 跨 AI 交接与执行协议

任何 AI 会话接手下一个未完成的 P28 批次都必须遵循以下确切步骤：

1. **启动序列**（`AGENTS.md` §2）：
   - 运行 `python tools/check_context_budget.py --boot`。
   - 读 `docs/development-status.md` + 最新 `.ai/sessions/SESSION-*.md` + 本计划。
2. **代码前授权**：
   - **P28-M1（L1）**：创建英文任务卡 `tracking/task-cards/TC-390-p28-m1-*.md`（`status: Draft` → 确认 → `Confirmed`）。
   - **P28-M2..M5（L2）**：写 C 代码前创建英文 ADR `docs/adr/0245-*.md`（`status: Proposed` → 确认 → `Accepted`）与匹配的任务卡（`Confirmed`）。
3. **TDD 与验证矩阵**（`AGENTS.md` §2.2）：
   - 先写失败测试（记录红相）。
   - 在任务卡白名单内实现；用 `python tools/format.py` 格式化。
   - 运行 `python tests/check_insn_tables.py`（对 M1）、`python tests/gen_diag_codes.py --check`、
     `python tests/gen_test_docs.py --check`，以及完整 **Debug & Release**
     `ctest --test-dir build -C <Config> -E "^web_demo_smoke$" --output-on-failure`。
4. **文档同步与提交**：
   - 更新 `docs/plan/roadmap.md`、`docs/development-status.md`、`tracking/development-log.md`、
     `docs/design-linker.md`（对 M2–M5）与 `docs/adr/README.md`（对 L2）。
   - 受控文档版本只增一次（`python tests/doc_version.py --bump ...`），运行
     `python tools/gen_ai_index.py`，写 `.ai/sessions/SESSION-*.md`，提交前验证所有门禁。
5. **与 `matum` 的跨仓库协调**：
   - 切勿直接编辑 `matum/` 内文件（`AGENTS.md` §6）。P28 批次落地后，若 `matum` 有对应开放
     请求，写一份简明完成回执到 `matum/.ai/inbox/`。