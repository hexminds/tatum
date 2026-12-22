---
title: "裸机 ELF 内核链接：地址溢出护栏与 `--lma-base` VMA/LMA 分离（L2）"
adr_id: ADR-0240
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-21
category: decision
source_of_truth: true
---

# ADR-0240 裸机 ELF 内核链接：地址溢出护栏与 `--lma-base` VMA/LMA 分离（L2）

- **状态**：Accepted（2026-12-17 用户指令「approve ADR-0240 and start TC-382」，接受本 ADR 并确认关联的 `TC-382` 卡片）。
- **范围**：`tatum-link` 的 ELF 输出（ELF64 与 ELF32，仅静态）及其 CLI。PE、Mach-O 与 OMF 路径不变。不新增诊断代码：`LK008`（地址错误）与 `LK009`（CLI 误用）。
- **前序**：ADR-0220（ELF64 可执行链接）、ADR-0222（三种 32 位格式）、下游请求 `matum` 路线图 T-19 ②（裸机内核链接）。

## 1. 背景与问题

`matum` T-19 ② 要求 `tatum-link` 支持裸机与高半区 x64 内核镜像：高半区或裸机基址、VMA/LMA 分离（或轻量链接脚本），以及标准的静态 ELF64 内核链接。2026-12-17 对 `tatum-link` 按 `matum` 需求进行的审计发现了三个事实。

1. **高半区与裸机基址对 ELF64 已经可用。** `tatum --syntax=nasm -f elf64` 加上 `tatum-link --image-base 0xFFFFFFFF80100000 -e _start` 会输出一个格式良好的静态 `ET_EXEC`：`e_entry`、每个 `PT_LOAD` 的 `p_vaddr` 以及每个 `sh_addr` 都携带完整的 64 位基址（`0xFFFFFFFF801000f0`、`0xFFFFFFFF80100000`、……）；静态路径不输出 `PT_INTERP` 或 `PT_DYNAMIC`。无需代码改动 —— 该行为只是缺少回归测试。
2. **基址没有按地址宽度做校验。** 使用 `--image-base 0xFFFFFFFFFFFFF000` 加一个可写节时，`image_base + rw_start` 会静默回绕，第二个 `PT_LOAD` 被写成 `p_vaddr = 0`，而链接仍以退出码 0 结束。`set_section_offsets()` 中现有的护栏只检查相对偏移（`mem_end > 0xFFFFFFFF`），不检查 `image_base + end`。ELF32 在 4 GiB 附近有同样的漏洞。
3. **VMA 与 LMA 无法分离。** `put_ph()` 无条件写 `p_paddr = p_vaddr`。一个把高半区内核拷贝到物理内存的引导加载器没有任何字段告诉它物理加载地址；`p_paddr` 是 ELF 中唯一用于此目的的字段。

节排序是固定的（输入节按标志折叠为 `.text`/`.rodata`/`.data`/`.bss`，见 ADR-0220），且不存在链接脚本。那留给后续批次（§5）。

## 2. 决策

1. **地址宽度溢出护栏（LK008）。** 在 `link_elf_layout()` 中，当某个基址的 `image_base + image_end` 超过目标宽度（ELF32：`0xFFFFFFFF`；ELF64：`UINT64_MAX`）时，报 `LK008`（`image address overflows 32/64 bits`）拒绝。适用于静态与动态输出。不允许任何静默回绕。
2. **新增 `--lma-base <address>` 选项（仅 ELF 静态输出）。**
   - 每个 `PT_LOAD` 段的 `p_paddr` 变为 `lma_base + offset`，其中 `offset` 是该段的镜像偏移（与其文件偏移相同的值：R+X 为 `0`，R+W 为 `rw_start`）。`p_vaddr` 不变（`image_base + offset`）。
   - 当该选项缺失（或等于 `--image-base`）时，输出逐字节不变（`p_paddr = p_vaddr`）。
   - 校验：非 ELF 输出 → `LK009`，退出码 2；ELF 加 `-l`（动态输出）→ `LK009`，退出码 2；数字无法解析 → `LK009`，退出码 2；`lma_base + image_end` 超过宽度（32/64）→ `LK008`，退出码 1。`--image-base` 保留其 4 KiB 对齐规则；`lma_base` 无对齐规则（物理加载地址不要求页对齐）。
   - 非 `PT_LOAD` 程序头（`PT_INTERP`/`PT_DYNAMIC`/`PT_GNU_STACK`）保持 `p_paddr = p_vaddr`。
   - 数据模型：`LinkImage` 增加 `lma_base`（默认等于 `image_base`）与 `has_lma`（默认 false）；`link_main.c` 在给定该选项时设置二者；`link_elf_layout()` 校验 LMA 范围；`link_elf_build()` 把 LMA 写入 `p_paddr`。
3. **链接脚本 / 自定义节排序推迟。** 固定的四节折叠保持不变。它是一项复审触发条件（§5），不属于本决策。

## 3. 替代方案与拒绝理由

| 方案 | 拒绝理由 |
| --- | --- |
| 现在就实现链接脚本（`--script`/`-T`） | 需要解析器、输入节名保留（ELF 读取器目前按标志折叠节名）、逐节 VMA/LMA 与排序 —— 一整个子系统。唯一明确的需求是「一个 VMA + 一个 LMA 的静态内核镜像」，两个基址选项即可覆盖。 |
| 用 `vma:lma` 对语法扩展 `--image-base` | 读起来像是 VMA 与 LMA 可以逐段独立变化；它还会让每条现有错误信息变得有歧义。两个具名选项让 CLI 契约保持显式。 |
| `--lma-offset <delta>` 相对于镜像基址 | 引导加载器知道的是物理加载地址，而不是增量；增量还会把 32/64 位范围检查隐藏在一次减法之后。 |
| 只文档化「不要使用接近 2^64 的基址」 | 让一个静默错误的 ELF（第二个段在 0）成为合法输出；修复只需两次比较。 |
| 对 ELF32 拒绝 `--lma-base` | 同一个 `PT_LOAD` 写入器同时服务两种宽度，护栏也是共享的；支持 ELF32 零成本且符合 ADR-0222 的奇偶对齐规则。 |

## 4. 影响

**正面**

- 高半区与裸机 ELF64 内核输出成为经过测试、文档化的能力。
- 引导加载器可以从 `p_paddr` 读取物理加载地址，而内核运行在高半区 `p_vaddr`。
- 基址回绕成为显式错误，而不是静默损坏的程序头。
- 未传 `--lma-base` 时，现有 ELF 输出不变。

**负面**

- 多一个 CLI 选项（`--lma-base`）与两个 `LinkImage` 字段需要维护；ELF 选项面小幅增加。
- 内核仍无法请求自定义节名/顺序，或超出固定 R+X / R+W 对的段拆分；有此需求的用户需等待 P26-M2。
- `lma_base` 无对齐校验，因此配置错误的非页对齐 LMA 只会在引导加载器中失败。

## 5. 复审触发条件

- 有消费者需要自定义节名、显式节排序，或多个可写段 → 设计轻量链接脚本（P26-M2）。
- 有消费者需要逐段 LMA 值，而不是单个线性 LMA 基址。
- 动态 ELF 输出需要有意义的 `p_paddr`（目前被拒绝）。

## 6. 依据

- 审计探针（2026-12-17，Release 构建）：`tatum --syntax=nasm -f elf64` + `tatum-link`，使用 `--image-base 0xFFFFFFFF80100000` / `0xFFFFFFFFFFFFF000`。
- 代码：`src/link/link_elf_out.c`（`set_section_offsets`、`link_elf_layout`、`put_ph`、`link_elf_build`）、`src/link/link_internal.h`（`LinkImage`）、`src/link/link_main.c`（选项校验与分发）。
- 下游请求：`matum/documents/plan/roadmap.md` T-19 ②。
