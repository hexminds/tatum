---
title: 机器码执行引擎设计（离线解释执行）
doc_id: DESIGN-EXEC
version: 0.27
status: Draft
owner: funnyddq
last_reviewed: 2027-01-02
category: design
source_of_truth: false
---

# 机器码执行引擎设计（离线解释执行）

> 本设计由 ADR-0112 授权启动，对应实施卡 TC-159。本文是执行引擎的单一事实源；ADR-0112 记录范围决策与启动条件，本文定义模型、白名单与验收判据。

## 1. 范围与定位

### 1.1 本批做什么

给 `tatum-dbg` 增加**离线解释执行**：单步（`T`）、查看与设置寄存器（`R`）。执行引擎只解释本文件 §6 白名单内的整数指令；其余指令一律拒绝且不改变 CPU 状态。

TC-159 已实现 16 位整数子集；TC-160 扩展 **32/64 位整数**与 `G` 连续执行。寄存器模型（§3）从 TC-159 起就定义到 64 位，未推翻状态布局。

TC-475（ADR-0281）在本引擎之上增加无头 C11 嵌入接口（`tatum_embed`）：`exec_init_mem` 可配置大于 64 KiB 的平坦内存，取指与数据访问按 `mem_size` 做边界检查，失败步同时回滚 CPU 状态与内存，可选的单步写回调只在 `EXEC_OK` 时投递合并后的字节变化（§2.1）。下文平坦模型不变；段式翻译、端口 I/O 与中断仍在范围之外（§1.2）。

TC-477（ADR-0284）在同一引擎上增加嵌入 Phase 2 能力：`ExecCpu` 增加 `CpuDef *profile` 门控（`EXEC_ERR_UD` / `TATUM_EMBED_EXEC_UD`）与确定性 `CPUID`（`0F A2`，叶 0/1/7/`0x80000000`/`0x80000001`），以及可选的 16 位段式实模式（`seg << 4` 翻译、CS/SS/DS 默认、段超越前缀、A20 门）（§2.2、§6.3）。

TC-478（ADR-0285）在同一引擎上增加嵌入 Phase 3 能力：宿主端口 I/O 钩子（`IN`/`OUT` 的 imm8 与 `DX` 形式）、`INT n`/`INT3`/64 位 `SYSCALL` 的宿主陷阱覆盖、`INT`/`INT3`/`IRET` 的实模式 IVT 帧投递与 `STI`/`CLI`、单向量中断注入（`exec_inject_irq`）、确定性 `insn_count`/`cycle_count`、全模式 halted 强制以及架构状态快照（`TatumEmbedCpuState` 读写）（§2.3–§2.6、§6.4）。

TC-479（ADR-0286）在同一引擎上增加嵌入 Phase 4 能力：整数 ALU 补全（`AND`/`OR`/`XOR`/`TEST`/`NOT`/`NEG`、`SHL`/`SHR`/`SAR`、`LEA`、group-1 立即数）、`PUSHF`/`POPF`、`INTO`、段寄存器 `MOV`/`PUSH`/`POP`，以及经 IVT 向量 6 的实模式 `#UD` 投递与新增结果码 `EXEC_ERR_FAULT`（§2.7、§6.5）。

TC-480（ADR-0287）在同一引擎上增加嵌入 Phase 5 能力：`ADC`/`SBB`/`XCHG`、带可移植 128 位辅助函数的 `MUL`/`IMUL`/`DIV`/`IDIV` 与 `#DE`（`EXEC_ERR_DIVIDE = 9`，段式 16 位经 IVT 向量 0 投递并返回 `EXEC_ERR_FAULT`）、`CBW`/`CWD`/`CWDE`/`CDQ`/`CDQE`/`CQO`、`CLC`/`STC`/`CMC`、循环移位（`ROL`/`ROR`/`RCL`/`RCR`）、带 `REP`/`REPE`/`REPNE` 的字符串指令与 `CLD`/`STD`、`LOOP`/`LOOPE`/`LOOPNE`/`JCXZ`/`JECXZ`/`JRCXZ` 以及 `RET imm16`；单步写日志容量由 256 字节提升到 4096 字节（§2.8、§6.6）。

TC-481（ADR-0288）在同一引擎上增加嵌入 Phase 6 能力：8086 基线补充项 `LAHF`/`SAHF`/`XLAT`、186/386 整数形式 `PUSHA`/`POPA`（仅 16/32 位）、`PUSH imm`、`ENTER`/`LEAVE`、二/三操作数 `IMUL` 与 `MOVZX`/`MOVSX`，以及按指令 CPU 配置门控（186 形式要求 `i80186`，386 形式要求 `i386`，`CPUID` 的 `i486` 检查并入同一辅助宏）（§2.9、§6.7）。

TC-482（ADR-0289）在同一引擎上增加嵌入 Phase 7 能力：386 条件与位操作形式 `SETcc`、`BT`/`BTS`/`BTR`/`BTC`、`BSF`/`BSR` 与 `SHLD`/`SHRD`，486 交换形式 `XADD`/`CMPXCHG`/`BSWAP`，P6 条件传送 `CMOVcc`，以及按指令 CPU 配置门控（`SETcc`/`BT*`/`BSF`/`BSR`/`SHLD`/`SHRD` 要求 `i386`，`XADD`/`CMPXCHG`/`BSWAP` 要求 `i486`，`CMOVcc` 要求 `i686`）（§2.10、§6.8）。

TC-483（ADR-0290）在同一引擎上增加嵌入 Phase 8 能力：在既有白名单的可锁定内存形式上接受 `F0` LOCK 前缀（单线程排序提示，结果与无锁形式一致；非可锁定操作码或寄存器目的返回 `EXEC_ERR_UNSUPPORTED`），`CMPXCHG8B`/`CMPXCHG16B`（`0F C7 /1`），带由既有计数器/IP 推导的确定性数值与总是成功标志的 `RDRAND`/`RDSEED`（`0F C7 /6`、`/7`），以及按指令 CPU 配置门控（`cx8`/`cx16`/`rdrand`/`rdseed`）与 ModRM 优先的 `0F C7` 分派（§2.11、§6.9）。

TC-484（ADR-0291）在同一引擎上增加嵌入 Phase 9 能力：确定性计时计数器（`RDTSC` `0F 31`、`RDTSCP` `0F 01 F9`、`RDPMC` `0F 33`）、提示与未定义指令形式（`PAUSE` `F3 90`、`UD2` `0F 0B`）、扩展控制寄存器（`XGETBV` `0F 01 D0`、`XSETBV` `0F 01 D1`）、传统系统入口（`SYSENTER` `0F 34`、`SYSEXIT` `0F 35` 全模式走 `EXEC_TRAP_SYSCALL`）、规范 512 字节 `FXSAVE`/`FXRSTOR`（`0F AE /0`、`/1`），以及按指令 CPU 配置门控（`i586`/`rdtscp`/`i686`/`sse2`/`i386`/`xsave`/`fxsr`）与 ModRM 优先的 `0F 01`/`0F AE` 分派（§2.12、§6.10）。TC-488（ADR-0292）增加 Phase 10：`0F AE` 组 `LFENCE`/`MFENCE`/`SFENCE`/`CLFLUSH`/`LDMXCSR`/`STMXCSR`、`F3 0F` 位操作 `POPCNT`/`TZCNT`/`LZCNT` 与 `MOVBE`（`0F 38 F0/F1`）。TC-489（ADR-0293）增加 Phase 11：`CLFLUSHOPT`/`CLWB`（`66 0F AE /7`、`/6`）、`CRC32`（`F2 0F 38 F0/F1`）与 `ADCX`/`ADOX`（`66/F3 0F 38 F6`）。TC-490（ADR-0294）增加 Phase 12：`ENDBR64`/`ENDBR32`（`F3 0F 1E FA/FB`，`cet`）、`SERIALIZE`（`0F 01 E8`，`serialize`）、`RDPID`（`F3 0F C7 /7`，确定性返回 `0`，`rdpid`），以及带 1 字节越界检查的 `PREFETCHNTA`/`T0`/`T1`/`T2`/`PREFETCHW`/`PREFETCHWT1`（`0F 18 /0..3`、`0F 0D /1..2`，`sse`/`prefetchw`/`prefetchwt1`）。TC-492（ADR-0295）增加 Phase 13：多字节 `NOP r/m`（`0F 1F /0`，`i686`，仅解码跳过、不访存）、带 1 字节越界检查的 `CLDEMOTE`（`0F 1C /0`，`cldemote`）与 3DNow! `PREFETCH`（`0F 0D /0`，`amd3dnow`），以及基线 `WAIT`/`FWAIT`（`9B`）。TC-493（ADR-0296）增加 Phase 14：精简 VEX 3 字节（`C4`）GPR 前缀解码器（32/64 位模式，map `0F38`，`L=0`，`pp=0`）与 `BMI1`（`ANDN`/`BEXTR`/`BLSR`/`BLSMSK`/`BLSI`，门控 `bmi1`）。TC-494（ADR-0297）增加 Phase 15：VEX3 map `0F3A`/`pp` 扩展与 `BMI2`（`BZHI`/`PEXT`/`PDEP`/`MULX`/`SHLX`/`SARX`/`SHRX`/`RORX`，门控 `bmi2`）。

### 1.2 明确不做

| 不做 | 理由 |
| --- | --- |
| JIT / 调用宿主 CPU 执行 | ADR-0112 §3：跨平台确定性（INV-08）无法保证 |
| 向量指令（MMX/SSE/AVX/VEX/EVEX） | ADR-0112 §2 第 4 条：分批，先整数 |
| 系统 I/O、中断、保护模式、分页 | 无设备模型：端口 I/O 与陷阱只走宿主回调（`NULL` 拒绝该步）；Phase 3 在 `tatum_embed` 中增加实模式 IVT 帧投递（`INT`/`INT3`/`IRET`）、`STI`/`CLI`、单向量 IRQ 注入与 64 位 `SYSCALL` 宿主陷阱（ADR-0285，§2.3–§2.4）；Phase 4 增加经 IVT 向量 6 的实模式 `#UD` 投递（ADR-0286，§2.7）；Phase 5 增加经 IVT 向量 0 的实模式 `#DE` 投递（ADR-0287，§2.8）。PIC/APIC、保护模式与分页仍不在范围 |
| 32/64 位全地址空间 | `tatum-dbg` 镜像仍只有 64 KiB（访存按低 16 位回绕）；`tatum_embed` 可配置 `mem_size >= 64 KiB` 的平坦内存（默认 `0x110000`，覆盖 VGA `0xA0000`/`0xB8000`），按严格边界而非回绕访问（ADR-0281，§2.1）；寄存器保留完整宽度 |
| 段式地址翻译（默认） | 默认仍是 DOS DEBUG 式扁平模型（CS=DS=ES=SS=0，线性地址 = 偏移）。`tatum_embed` 可选启用 16 位实模式 `seg << 4` 翻译与 A20（ADR-0284，§2.2）；保护模式描述符/选择子/分页与 32/64 位段基址（FS/GS）仍不在范围 |
| 浮点 / x87 | 同上，整数子集外 |

### 1.3 架构取向

新增独立模块 `src/exec.{h,c}`：

- 所有可变状态集中在调用方持有的 `ExecCpu` 结构中，**没有文件级全局状态**，保持 `tatum_core` 的可重入性（ADR-0112 §3 否决「塞进 tatum_core 现有文件」）。
- `src/CMakeLists.txt` 把 `exec.c` 加入 `tatum_core` 源列表；`tatum` 批处理路径不引用本模块，产物字节与 CLI 契约零变化（INV-07/INV-08）。
- `tatum-dbg` 的 `Dbg` 结构持有 `ExecCpu`；`T`/`R` 命令是唯一入口。
- 反汇编显示复用 `lang_disasm_one()` / `lang_disasm_print_row()`，不在执行模块里重写第二份文本渲染。

## 2. 地址与内存模型

- `tatum-dbg` 中内存为 64 KiB 扁平数组（`uint8_t mem[0x10000]`），索引即线性地址；旧 `exec_init` 路径对该 64 KiB 窗口保持 `& 0xFFFF` 回绕语义。
- `A` 模式成功装配出的 flat 镜像按当前 `org` 拷入内存；`O` / `B` 切换后重载。
- 初始状态：`IP = org`；`SP = 0xFFFE`（32/64 位为 `0xFFFFFFFC` / `0xFFFFFFFFFFFFFFF8`）；段寄存器全 0；`mem` 其余字节为 0。
- `R SP=...` 可改栈指针；越界写入（地址 ≥ 0x10000）拒绝，CPU 状态不变。
- 16 位模式在每步后只截断 16 位 `IP` 寄存器，不截断内存下标：`T` 的 `IP` 运算在 64 KiB 回绕，取指与数据访问使用真实平坦地址。
- 栈向低地址增长：`PUSH` 先减 2 再写，`POP` 先读再增 2（SDM Vol.2 `PUSH`/`POP` 的 Operation 小节）。

### 2.1 可配置平坦内存与单步写跟踪（TC-475 / ADR-0281）

- `exec_init_mem(cpu, bits, org, mem, mem_size)` 接受任意 `mem_size >= 64 KiB`（旧 `exec_init` 以 `EXEC_MEM_SIZE = 0x10000` 转调并保留 `wrap_64k`）。`ExecCpu.image_start` 与 `image_len` 均为 64 位；`exec_load_image` 最多拷贝 `min(len, mem_size - image_start)` 字节且不回绕（公共 `tatum_embed_cpu_load_image` 先做全量校验，调用方看不到静默截断）。
- **边界模型**：取指要求字节落在已装载镜像 `[image_start, image_start + image_len)` 且 `< mem_size`（否则 `EXEC_ERR_TRUNCATED`）；数据/栈读写要求完整宽度落在 `[0, mem_size)`，与 `image_len` 无关（镜像外的 VGA `0xB8000` 与栈 RAM 仍可访问），否则 `EXEC_ERR_MEM_RANGE`。
- **失败步无部分状态变更**：多字节写入在写第一个字节前先做整段范围检查，并记入内嵌的单步写日志（`step_writes`，按 ADR-0287 D3 容量为每步 4096 字节，零堆分配）。任何非 `EXEC_OK` 退出都会直接恢复日志里的 `old_byte`，并从步前快照恢复 `gpr[]`/`seg[]`/`flags`/`ip`/`halted`，失败步完全无副作用。
- **写回调**：`exec_set_mem_write_cb`（公开为 `tatum_embed_cpu_set_mem_write_cb`）只在 `EXEC_OK` 步之后按首次触达顺序投递 `fn(user, addr, old_byte, new_byte)`，每个变化的字节地址只调用一次（同字节多次写入合并为首个 `old_byte` 与最后 `new_byte`；`old_byte == new_byte` 不投递）。`exec_load_image`、宿主内存写入/探针与关闭回调（`NULL`）都不产生事件且不改变结果。在回调内重入 `exec_step` 返回 `EXEC_ERR_UNSUPPORTED` 且不改状态。

### 2.2 段式实模式与 A20（TC-477 / ADR-0284）

- 仅在 `ExecCpu.segmented` 为真时启用翻译（只支持 16 位模式；`tatum_embed_cpu_create` 拒绝 `segmented != 0` 且 bits 为 32/64）。`linear = ((uint32_t)seg << 4) + offset16`；`a20_enabled == 0` 时结果与 `0xFFFFF` 相与（位 20 强制 0，1 MiB 回绕），否则可达 21 位地址 `0x10FFEF`。
- 段选择：取指与立即数/位移读取使用 `CS`（每个字节按 16 位回绕的 `IP` 计算）；栈访问（`push`/`pop`/`call`/`ret`）使用 `SS`；ModRM 数据操作数默认 `DS`，但以 BP 为基址的 16 位形式（`[BP+SI]`、`[BP+DI]`、`[BP]`，含 mod=1/2 位移形式）默认 `SS`，直接 `[disp16]`（mod=0，rm=6）默认 `DS`。操作码前的段超越前缀 `26` ES、`2E` CS、`36` SS、`3E` DS 覆盖该指令数据访问的默认段；多个前缀时最后一个生效。段超越仅在 16 位段式模式识别；平坦模式与 32/64 位模式仍返回 `EXEC_ERR_UNSUPPORTED`。
- 每次取指/数据/栈字节访问都按 16 位回绕后的偏移翻译。`image_ok` 把翻译后的线性地址与 `[image_start, image_start + image_len)` 及 `mem_size` 比较；数据/栈边界与 `[0, mem_size)` 比较。失败码仍为 `EXEC_ERR_TRUNCATED` / `EXEC_ERR_MEM_RANGE`，失败步保持无副作用。
- 宿主内存 API（`tatum_embed_cpu_mem_read`/`mem_write`、`exec_mem_peek`/`poke`）仍接收线性地址。`tatum_embed_cpu_set_a20`/`tatum_embed_cpu_a20` 切换/读取 `a20_enabled`，不改寄存器与内存；`tatum_embed_cpu_reset` 清零段寄存器并保留 `profile`/`segmented`/`a20_enabled`。

### 2.3 端口 I/O 钩子（TC-478 / ADR-0285 D2）

- 白名单 `E4..E7`（`IN`/`OUT` 的 `AL`/`AX`/`EAX`，`imm8` 端口）与 `EC..EF`（`DX` 端口）。`imm8` 端口零扩展到 16 位；`DX` 端口取 `DX` 低 16 位。`AL` 形式宽度为 1；`AX`/`EAX` 形式在 16 位模式或带 `66` 前缀时宽度为 2，其余为 4。忽略 `REX.W`（不存在 64 位端口形式）。
- `exec_set_port_cb`（公开为 `tatum_embed_cpu_set_port_cb`）原子安装 `on_port_in`/`on_port_out` 与单个 `user` 指针。`IN` 将回调返回值按访问宽度截断后写入 `AL`/`AX`/`EAX`（高位保留）；`OUT` 传入按访问宽度截断的累加器值。标志不变。
- 回调在全部指令字节校验通过后调用。执行方向缺少回调时该步以 `EXEC_ERR_UNSUPPORTED` 拒绝且零状态变化。回调在 reset 后保留。

### 2.4 陷阱、实模式 IVT 帧与 IRQ 注入（TC-478 / ADR-0285 D3/D4）

- `exec_set_trap_cb`（公开为 `tatum_embed_cpu_set_trap_cb`）安装 `fn(user, kind, vector)`；类别为 `EXEC_TRAP_INT = 0`（`TATUM_EMBED_TRAP_INT`）与 `EXEC_TRAP_SYSCALL = 1`（`TATUM_EMBED_TRAP_SYSCALL`）。`CD ib`（`INT imm8`，向量 = imm8）、`CC`（`INT3`，向量 3）与 `0F 05`（`SYSCALL`，仅 64 位模式，向量 0）在指令字节校验通过后查询该回调。返回非零表示宿主已处理：`IP` 前进，不建帧，不改寄存器与标志。
- `NULL` 或返回 0 走默认投递。段式 16 位模式下 `INT`/`INT3` 按序把 16 位 `FLAGS`、`CS`、`IP` 压入 `SS` 栈（16 位 `SP` 回绕），清除 `IF`（位 9）与 `TF`（位 8），并从原始线性 IVT 的 `vector * 4` 与 `vector * 4 + 2` 读取 `IP`/`CS`（不做段翻译）。平坦或 32/64 位模式下该步返回 `EXEC_ERR_UNSUPPORTED`。`IRET`（`CF`）仅支持段式 16 位：弹出 `IP`、`CS`、`FLAGS`（恢复全部 16 个标志位）并使 `SP` 加 6。`STI`/`CLI`（`FB`/`FA`）在所有模式下只置位/清零 `IF`。未处理的 `SYSCALL`（或非 64 位模式）返回 `EXEC_ERR_UNSUPPORTED`，非 64 位模式不查询该回调。
- 所有栈写入与 IVT 读取在首次写入前完成边界检查；越界返回 `EXEC_ERR_MEM_RANGE` 并完整回滚、不触发写回调。栈写入走既有的提交时合并写回调。
- `exec_inject_irq(cpu, vector)`（公开为 `tatum_embed_cpu_inject_irq`）在段式 16 位模式的指令之间投递一次中断。`IF == 0` 时返回 `EXEC_ERR_IRQ_MASKED`（`7`、`TATUM_EMBED_EXEC_IRQ_MASKED`，文案 `interrupt masked by IF=0`）且零状态变化（已 halted 的 CPU 保持 halted）；`NULL`、向量超出 `0..255`、模式不符或重入返回 `-1`；边界失败返回 `EXEC_ERR_MEM_RANGE` 并完整回滚；成功投递 IVT 帧、清除 `halted`（唤醒 `HLT`）、提交写回调并恢复 `IP`/`CS`/`SP`/`FLAGS` 后返回 `EXEC_OK`。它从不改动 `insn_count`/`cycle_count`。回调内重入 `step`/`inject_irq` 被拒绝。
- `EXEC_ERR_HALTED` 现在在 32/64 位模式与 16 位模式下同样生效（取指前检查，零状态变化）。

### 2.5 确定性计数（TC-478 / ADR-0285 D4）

- `ExecCpu.insn_count` 统计成功步数；`ExecCpu.cycle_count` 以确定性近似计算每步周期：`1 + 数据访存字节数 + 端口访问次数`。数据访存字节数计入 ModRM 数据操作数、栈读写，以及 IVT 投递的 6 个栈字节与 4 个原始 IVT 字节（不计指令取指字节）。每次端口访问加 1。`exec_insn_count`/`exec_cycle_count`（公开为 `tatum_embed_cpu_insn_count`/`cycle_count`）在 `NULL` 时返回 0。
- 失败步绝不推进任一计数。reset 清零两个计数。

### 2.6 架构状态快照（TC-478 / ADR-0285 D5）

- `TatumEmbedCpuState` 包含 `struct_size`、`bits`、`ip`、`flags`（低 16 位）、`gpr[16]`（原始 64 位槽位）、`seg[4]`、`halted`、`insn_count` 与 `cycle_count`。`tatum_embed_cpu_state_init` 清零结构并设置 `struct_size = sizeof(TatumEmbedCpuState)`。
- `struct_size` 沿用配置结构约定：`0` 表示当前尺寸；较小的非零值只读写前导若干字节（`set_state` 缺失的尾部字段按 0 读取，`get_state` 不写这些字节）；大于 `sizeof` 时返回 `-1`。
- `tatum_embed_cpu_set_state` 校验 `bits == 句柄 bits` 且 `halted` 属于 `{0, 1}`，把 `ip` 截断到模式宽度，原样复制 `gpr`/`seg`，并在步/回调进行中（`in_step`）以 `-1` 拒绝且不改状态。内存、profile、段式模式、A20、回调与 `initial_sp` 归宿主所有，`get_state`/`set_state` 不触碰；reset 保留回调并清零计数。

### 2.7 Phase 4 指令语义（TC-479 / ADR-0286）

- **整数 ALU 补全**：`AND`/`OR`/`XOR`（`08..0D`、`20..25`、`30..35`）、`TEST`（`84/85`、`A8/A9`、`F6 /0 /1`、`F7 /0 /1`）、`NOT`（`F6 /2`、`F7 /2`）、`NEG`（`F6 /3`、`F7 /3`）、`SHL`/`SHR`/`SAR`（`C0/C1`、`D0/D1`、`D2/D3`，仅 `/4`、`/5`、`/7`）、`LEA`（`8D /r`）与 group-1 立即数（`80 /0 /1 /4..7`、`81`、`83`）。逻辑/测试标志清零 `CF`/`OF`，按结果推导 `SF`/`ZF`/`PF`，`AF` 保持不变；`NOT` 不改任何标志；`NEG` 按 `SUB 0 - operand` 计算标志且 `CF = (operand != 0)`。移位计数按 5 位掩码（64 位操作数为 6 位）；计数为 0 时数值与标志都不变（目的操作数仍被访问），`CF` 为最后移出位，`SF`/`ZF`/`PF` 随结果，`AF` 不变，`OF` 仅在计数为 1 时更新（`SHL`：`MSB(result) ^ CF`；`SHR`：`MSB(original)`；`SAR`：0）。计数大于等于操作数宽度时沿用同一逐位模拟（`SHL`/`SHR` 结果为 0，`SAR` 符号填充）。`LEA` 把 `decode_modrm` 计算出的有效地址按 `md.width` 写入目的寄存器，不增加数据字节。`ADC`/`SBB`、循环移位（`/0..3`、`/6`）、`F6/F7 /4..7` 与 `LEA` 寄存器形式在本批返回 `EXEC_ERR_UNSUPPORTED` 且零状态变化（ADC/SBB、循环移位 `/0..3` 与 `F6/F7 /4..7` 已由 TC-480 补上，见 §2.8；循环移位 `/6` 与 `LEA` 寄存器形式仍不支持）。
- **`PUSHF`/`POPF`**（`9C`/`9D`）：栈槽为 `md.stack_w`（16 位模式或带 `66` 时为 2，32 位为 4，64 位为 8）；`PUSHF` 压入零扩展的 16 位 `FLAGS`；`POPF` 将弹出的低 16 位写入 `FLAGS`（包含 `IF`/`TF`/`DF` 在内的全部 16 个建模位，无特权检查）并使 `SP` 前进一个栈槽。周期 = `1 + 槽宽`。
- **`INTO`**（`CE`）：`OF=0` 为单字节空操作；64 位模式下该操作码非法（`EXEC_ERR_UNSUPPORTED`，零状态变化）；`OF=1` 时经共享的 `int_deliver` 辅助函数按 `INT 4` 处理（先查陷阱回调 `EXEC_TRAP_INT` 向量 4，否则段式 16 位 IVT 帧压入下一条 `IP`，再否则不支持）。
- **段寄存器**：`8C /r`（`MOV r/m16, Sreg`）与 `8E /r`（`MOV Sreg, r/m16`）无论 `66`/`REX.W` 都固定 16 位操作数；`8C` 接受 reg 0..3，`8E` 接受 ES/SS/DS（reg 1 加载 CS 不支持），FS/GS/保留 reg 字段返回 `EXEC_ERR_UNSUPPORTED`。`PUSH ES/CS/SS/DS`（`06/0E/16/1E`）与 `POP ES/SS/DS`（`07/17/1F`）仅存在于 16/32 位模式（64 位返回 `EXEC_ERR_UNSUPPORTED`）；压栈/出栈按 `md.stack_w` 零扩展的 16 位段值处理，加载 `SS` 不建模单指令中断影子。FS/GS 形式仍不在范围。
- **实模式 `#UD` 投递**（`EXEC_ERR_FAULT = 8`、`TATUM_EMBED_EXEC_FAULT`）：全部 `#UD` 站点（模式基线配置门控、`CPUID` 的 `i486` 门控、Phase 6 按指令门控，§2.9，与 Phase 7 按指令门控，§2.10）都走 `raise_ud(c, snap_ip, &new_ip)`。段式 16 位模式下经 IVT 向量 6 投递（`FLAGS`/`CS`/出错指令起始 `snap_ip` 压入 `SS` 栈，清 `IF`/`TF`，从 `IVT[6]` 装载 `IP`/`CS`），忽略 `IF` 且从不查询陷阱回调；该步返回 `EXEC_ERR_FAULT`，将 6 个帧字节按首次触达顺序提交给写回调，`insn_count`/`cycle_count` 不变。平坦与 32/64 位模式保持 `EXEC_ERR_UD` 且零状态变化。栈越界返回 `EXEC_ERR_MEM_RANGE` 并完整回滚、不触发回调；白名单外操作码与非法形式不投递。

### 2.8 Phase 5 指令语义（TC-480 / ADR-0287）

- **`ADC`/`SBB`/`XCHG`**：`ADC`/`SBB` 将 0/1 进位/借位计入 `CF`/`OF`/`SF`/`ZF`/`PF`/`AF`，覆盖完整的 `00..05`/`10..15`/`18..1D`/`28..2D`/`38..3D` 族及 group-1 `/2` `/3`；`XCHG` 覆盖 `86/87` 与 `90+r`（`90` 带 `REX.B` 为 `XCHG r8..r15, rAX`，无 `REX.B` 仍为 `NOP`；标志不变）。
- **`MUL`/`IMUL`/`DIV`/`IDIV`**：`F6/F7 /4..7` 计算双倍宽乘积或对隐式 `DX:AX`/`EDX:EAX`/`RDX:RAX` 对做除法；`CF=OF` 表示高半部非零（无符号）或不是低半部的符号扩展（有符号）。64 位乘除使用可移植 C11 辅助函数（`mul_u64`、`mul_s64`、`div_u128_u64`、`div_s128_s64`），不依赖 `__int128`。`#DE`（除数为零或商溢出，含有符号溢出）触发向量 0 故障，压栈 `IP` 为出错指令起始；段式 16 位模式经 IVT 投递并返回 `EXEC_ERR_FAULT`，平坦/32/64 位模式返回 `EXEC_ERR_DIVIDE`（`9`，文案 `divide error (no real-mode IVT delivery)`）且零状态变化。操作数读取越界与截断优先于 `#DE`。
- **转换与标志**：`98`/`99` 按 `md.width`（16、32 或 `REX.W` 64；`66` 选择 16 位形式）分别为 `CBW`/`CWD`、`CWDE`/`CDQ` 或 `CDQE`/`CQO`；`CLC`/`STC`/`CMC`（`F8`/`F9`/`F5`）只改 `CF`。
- **循环移位**：`C0/C1`、`D0/D1`、`D2/D3` 的 `/0..3` 实现 `ROL`/`ROR`/`RCL`/`RCR`；计数先按 5 位掩码（64 位为 6 位），`RCL`/`RCR` 再对 `(操作数位数 + 1)` 取模。计数为 0 时数值与标志不变（目的操作数仍被访问）；`CF` 为最后移出位，`SF`/`ZF`/`AF`/`PF` 不变，`OF` 仅在计数为 1 时更新（`ROL`/`RCL`：`MSB(result) ^ CF`；`ROR`/`RCR`：`MSB(result) ^ MSB-1(result)`）。`/6` 与 `REX.R` 仍不支持。
- **字符串与 `REP`**：`F2`/`F3` 前缀在所有模式（含 16 位）解析，后出现者生效，且仅对 `A4..A7`/`AA..AF` 合法；其他操作码带 REP 返回 `EXEC_ERR_UNSUPPORTED` 且零状态变化。`CLD`/`STD` 切换 `DF`；`MOVS`/`CMPS`/`STOS`/`LODS`/`SCAS` 使用模式地址宽度（`SI`/`DI`/`CX` 16/32/64）、操作数宽度（`md.width`，字节形式为 1），源为 `DS`（段式 16 位可被段超越覆盖）、目的为 `ES`，按操作数宽度前进/后退。非 `REP` 形式无论 `CX` 为何都执行一次；`REP` 计数为 0 时不访存；`F3` 对 `CMPS`/`SCAS` 在 `ZF=1` 时重复，`F2` 在 `ZF=0` 时重复，`MOVS`/`STOS`/`LODS` 无条件重复。`CMPS`/`SCAS` 每次比较设置标志，其余字符串指令不改标志。一条 `REP` 指令计为一条指令，周期为 `1 + 数据字节数`；写日志容量为 4096 字节（4000 字节的 `rep stosw` 可通过，4097 字节及以上以 `EXEC_ERR_UNSUPPORTED` 失败并完整回滚）。
- **循环与 `RET imm16`**：`E0`/`E1`/`E2`（`LOOPNE`/`LOOPE`/`LOOP`）不改标志地递减模式宽度计数器，新计数非零时按 `rel8` 分支（`E0`/`E1` 还分别要求 `ZF=0`/`ZF=1`）；`E3`（`JCXZ`/`JECXZ`/`JRCXZ`）在计数器为零时按 `rel8` 分支且不修改计数器；`C2` 按 `md.stack_w` 弹出返回地址并把零扩展的 `imm16` 加到 `SP`；`RETF`（`CB`/`CA`）仍不支持。

### 2.9 Phase 6 指令语义（TC-481 / ADR-0288）

- **8086 基线补充项**：`LAHF`（`9F`）把 `AH` 写为 `SF:ZF:0:AF:0:PF:1:CF`（位 7 `SF`、位 6 `ZF`、位 5 `0`、位 4 `AF`、位 3 `0`、位 2 `PF`、位 1 `1`、位 0 `CF`），忽略 `REX`；`SAHF`（`9E`）从 `AH[7,6,4,2,0]` 载入 `SF`/`ZF`/`AF`/`PF`/`CF`，`OF`/`TF`/`IF`/`DF` 不变；`XLAT`/`XLATB`（`D7`）按模式地址宽度读取 `AL = [seg:BX/EBX/RBX + AL]`（16 位偏移回绕，默认 `DS`，段式 16 位支持段超越前缀；平坦/32/64 位以计算出的偏移作为线性地址），计 1 个数据字节。三者对所有模式（含 64 位）都是基线（无 `LAHF_LM` 门控），不改其他标志。
- **`PUSHA`/`POPA`**（`60`/`61`）：仅 16/32 位模式；64 位返回 `EXEC_ERR_UNSUPPORTED` 且零状态变化。操作数宽度 `md.width`（16 位或带 `66` 为 2，否则 4），栈槽 `md.stack_w`，栈指针宽度 `sp_w = md.bits == 16 ? 2 : 8`（16 位回绕）。`PUSHA` 依次压入 `AX`/`EAX`、`CX`/`ECX`、`DX`/`EDX`、`BX`/`EBX`、原始 `SP`/`ESP`（指令前取值）、`BP`/`EBP`、`SI`/`ESI`、`DI`/`EDI`；`POPA` 依次弹出 `DI`、`SI`、`BP`，丢弃 `SP` 槽，再弹 `BX`、`DX`、`CX`、`AX`。标志不变；8 个槽（`8 × md.stack_w` 数据字节）经写日志记录。
- **`PUSH imm`**（`6A ib`、`68 iw/id`）：`6A` 读 1 字节；`68` 在 `md.width == 2` 时读 2 字节，否则读 4 字节（64 位模式符号扩展到 64 位）；数值符号扩展到 `md.stack_w` 后按 `md.stack_w` 压栈。标志不变。
- **`ENTER`/`LEAVE`**（`C8 iw ib` / `C9`）：帧宽度为 `md.stack_w`（64 位模式为 8，带 `66` 为 2）。`ENTER`：`alloc = imm16`，`level = imm8 & 31`；压入 `BP`/`EBP`/`RBP`；`frame_temp = SP`；若 `level > 0`，重复 `level - 1` 次 `BP = (BP - md.stack_w)`（按帧宽度掩码）并压入 `BP` 处的 `md.stack_w` 字节值（段式 16 位经 `SS` 相对栈辅助函数），然后压入 `frame_temp`；置 `BP = frame_temp`；`SP -= alloc`（16 位回绕）。最坏情况 `level == 31` 写 `(1 + 30 + 1) × 8 = 256` 字节，在 4096 字节写日志内。`LEAVE`：`SP := BP`，弹出 `md.stack_w` 字节到 `BP`，`SP += md.stack_w`。标志不变。
- **二/三操作数 `IMUL`**（`0F AF /r`、`69 iw/id`、`6B ib`）：目的 `rm.reg` 按 `md.width`（2/4/8，无 8 位形式）接收有符号乘积低半部；`69` 在 `md.width == 2` 时读 2 字节立即数，否则读 4 字节（64 位模式符号扩展到 64 位），`6B` 读 1 字节并符号扩展到 `md.width`。完整有符号乘积放不进 `md.width`（高半部不是低半部的符号扩展）时 `CF = OF = 1`；`SF`/`ZF`/`AF`/`PF` 不变。64 位乘积使用 `mul_s64`，16/32 位使用 `int64_t`。
- **`MOVZX`/`MOVSX`**（`0F B6/B7/BE/BF`）：目的 `rm.reg` 按 `md.width`（16、32 或 `REX.W` 64；`66` 选 16）；源宽度固定为 1（`B6`/`BE`）或 2（`B7`/`BF`），与 `md.width` 无关；寄存器源遵循常规 8 位寄存器组规则（无 `REX` 时 `AH`–`BH`，有 `REX` 时 `R8B`–`R15B`）；`B6`/`B7` 零扩展，`BE`/`BF` 符号扩展；标志不变。16 位 `0F` 拒绝收窄，使这五个操作码在 16 位模式也能译码。
- **按指令 CPU 配置门控**（`exec_step_core` 中的 `GATE_FEAT` 宏，ADR-0288 D4）：`60`/`61`/`68`/`6A`/`69`/`6B`/`C8`/`C9` 要求 `CPU_FEAT_I80186`；`0F AF`/`0F B6`/`0F B7`/`0F BE`/`0F BF` 要求 `CPU_FEAT_I386`；`9E`/`9F`/`D7` 只需模式基线。门控在取到操作码（以及 `0F` 第二字节）之后、读取 ModRM/立即数与操作数访存之前执行：操作码字节本身截断仍返回 `EXEC_ERR_TRUNCATED`，而过旧配置下缺失的 ModRM/立即数字节会返回 `#UD`/`EXEC_ERR_UD`（或投递向量 6 帧）；64 位模式下非法的 `60`/`61` 在门控之前返回 `EXEC_ERR_UNSUPPORTED`。`CPUID` 的 `i486` 检查使用同一宏。`profile == NULL` 或 `"all"` 时不做门控。

### 2.10 Phase 7 指令语义（TC-482 / ADR-0289）

- **条件物化**：`SETcc`（`0F 90..9F /0`）按 SDM `Jcc` 条件表由 `CF`/`PF`/`ZF`/`SF`/`OF` 求值，并把 `cond ? 1 : 0` 作为 1 字节写入 `r/m8` 目的（字节寄存器组：无 `REX` 用 `AH`–`BH`，有 `REX` 用 `SPL`–`DIL`/`R8B`–`R15B`；`66`/`REX.W` 不改变字节操作数）。ModRM reg 字段非 `/0`（含 `REX.R`）在译码后返回 `EXEC_ERR_UNSUPPORTED` 且零状态变化。`CMOVcc`（`0F 40..4F /r`）总是按 `md.width` 读取 `r/m` 源，仅在条件成立时写 `rm.reg`；两种形式标志都不变。
- **位测试与扫描**：`BT`/`BTS`/`BTR`/`BTC`（`0F A3/AB/B3/BB /r`、`0F BA /4..7 ib`）把 `CF` 置为原始位，除 `BT` 外还更新该位；位索引对操作数宽度取模。寄存器目的直接掩码位索引；内存目的按 SDM Vol.1 §3.1.2.5 位串规则：`delta = (有符号位偏移) >> 4/5/6`，调整后的字地址为 `addr + delta * md.width`（16 位模式对偏移做 16 位回绕，段式翻译保留段），位索引取偏移的低 4/5/6 位。`0F BA` 的 reg 超出 `4..7`（含 `REX.R`）在译码后返回 `EXEC_ERR_UNSUPPORTED`。`BSF`/`BSR`（`0F BC/BD /r`）写入最低/最高置位位索引；源为 0 时置 `ZF=1` 且目的不变；只改 `ZF`。
- **双倍宽移位**：`SHLD`（`0F A4 imm8`、`0F A5 CL`）与 `SHRD`（`0F AC imm8`、`0F AD CL`）对目的与源的 `2 × md.width` 拼接串移位。计数按 5 位掩码（64 位操作数为 6 位）；掩码后计数为 0 时仍访问目的（含内存数据字节），但数值与标志不变。`count <= width` 时结果为标准拼接移位，`CF` 为最后移出位；16 位计数 `17..31` 采用确定性 2×width 延续：`SHLD: (src << (count - 16)) & 0xFFFF`，`SHRD: (src >> (count - 16)) & 0xFFFF`，且 `CF = 0`。`SF`/`ZF`/`PF` 随结果，`AF` 不变，`OF` 仅在计数为 1 时更新（`SHLD`：`MSB(result) ^ CF`；`SHRD`：`MSB(original dest) ^ MSB(result)`）。
- **交换与字节交换**：`XADD`（`0F C0/C1 /r`）按宽度 `1`/`md.width` 计算 `sum = dst + src`，把 `sum` 写入目的、把原目的写入 `rm.reg`，六个算术标志同 `ADD`。`CMPXCHG`（`0F B0/B1 /r`）用 `CMP` 标志比较累加器（`AL`/`AX`/`EAX`/`RAX`）与目的；相等时把 `rm.reg` 写入目的，否则把目的写入累加器且不改内存（不触发写回调）。`BSWAP`（`0F C8..CF`）按 `md.width`（4 或 8）反转字节；`md.width == 2`（16 位模式无 `66`，或 32 位模式带 `66`）在门控之前返回 `EXEC_ERR_UNSUPPORTED`；标志不变。
- **按指令 CPU 配置门控**（ADR-0289 D5）：`SETcc`/`BT*`/`BSF`/`BSR`/`SHLD`/`SHRD` 要求 `CPU_FEAT_I386`，`XADD`/`CMPXCHG`/`BSWAP` 要求 `CPU_FEAT_I486`，`CMOVcc` 要求 `CPU_FEAT_I686`。门控在取到 `0F` 第二操作码字节之后、`DECODE_RM`/立即数读取之前执行，因此过旧配置下缺失的 ModRM/立即数字节与内存边界不会被触及，该步返回 `#UD`/`EXEC_ERR_UD`（段式 16 位模式投递向量 6 并返回 `EXEC_ERR_FAULT`）；`BSWAP` 的 `md.width == 2` 在门控之前返回 `EXEC_ERR_UNSUPPORTED`。门控复用既有 `CpuDef` 键：`tools/cpus.dat` 把 `i486` 建模在 `i386` 之上、`i686` 建模在 `i586` 之上；注意 `pentium` 配置列出 `cx8`，而 `cx8` 的父级是 `i686`，因此其特性闭包包含 `i686`（仅 i586 的边界用 `k5` 验证）。`profile == NULL` 或 `"all"` 时不做门控。

### 2.11 Phase 8 指令语义（TC-483 / ADR-0290）

- **`LOCK` 前缀（`F0`）**：在每种模式的前缀循环中解析（16/32/64 位，可位于 `66`/`REX`/段超越/`F2`/`F3` 之前或之后；重复 `F0` 无害）。它是单线程排序提示，没有原子性模型：带锁指令产生的寄存器、标志、内存字节、写回调、`insn_count` 与 `cycle_count` 都与对应无锁形式相同。`F0` 仅在既有白名单的可锁定内存形式上被接受（对应 `src/lang_asm_names.c` 的 `lock_allowed_mnemonic` + AS170 内存优先规则）：`ADD`/`OR`/`ADC`/`SBB`/`AND`/`SUB`/`XOR` 的 `r/m, r`（`00/01`、`08/09`、`10/11`、`18/19`、`20/21`、`28/29`、`30/31`）、group-1 立即数 `80/81/83` 的 `/0..6`（不含 `/7` CMP）、`XCHG` `86/87` 内存形式、`INC`/`DEC` `FE/FF`、`NEG`/`NOT` `F6/F7` 的 `/2../3`、`0F AB/B3/BB`（不含 `A3` BT）、`0F BA` 的 `/5../7`（不含 `/4` BT）、`0F C0/C1` XADD、`0F B0/B1` CMPXCHG、`0F C7 /1` CMPXCHG8B/16B。`F0` 配其他任何操作码（或 `0F` 第二字节，或子操作码如 `/7` CMP、`/0` TEST、`/4` MUL、`/4` BT、`/6` RDRAND、`/7` RDSEED），或配寄存器目的（`rm.mod == 3`，含 `90+r` XCHG 形式），返回 `EXEC_ERR_UNSUPPORTED` 且零状态变化；非可锁定操作码在取到操作码（或 `0F` 第二）字节后立即拒绝，先于 `DECODE_RM()`/立即数读取且不进行任何内存访问。可锁定操作码在过旧配置上仍先执行自身门控（位于操作码字节之后、`DECODE_RM()` 之前），因此 `#UD` 优先于寄存器目的拒绝。`F0` 后没有操作码字节返回 `EXEC_ERR_TRUNCATED`。`F0` 与 `F2`/`F3` 同时出现时被拒绝（`EXEC_ERR_UNSUPPORTED`）：字符串操作码不可锁定，非字符串操作码过不了 REP 检查。
- **`CMPXCHG8B` / `CMPXCHG16B`**（`0F C7 /1`）：64 位形式（`REX.W`，仅 64 位模式）为 `CMPXCHG16B`（门控 `CPU_FEAT_CX16`）；其余所有模式/宽度（16 位、32 位、64 位无 `REX.W`，或带 `66`）为 `CMPXCHG8B`（门控 `CPU_FEAT_CX8`）。目的必须是内存（`rm.mod != 3`；寄存器形式在译码后返回 `EXEC_ERR_UNSUPPORTED`）。`CMPXCHG8B` 用 32 位视图 `EDX:EAX` 与 64 位内存操作数比较（相等时低双字 = `EBX`、高双字 = `ECX`）；`CMPXCHG16B` 用 64 位 `RDX:RAX` 与 128 位操作数比较（相等时低四字 = `RBX`、高四字 = `RCX`）。相等时 `ZF=1`，替换对以一次 8/16 字节存储写入（段式 16 位模式下 16 字节形式拆成两次 `SS` 相对 8 字节写入并做 16 位偏移回绕）；不等时 `ZF=0`，把内存操作数载入 `EDX:EAX`（`CMPXCHG8B` 用 32 位 `reg_set(..., 4, ...)` 写入，保留 `RDX:RAX` 高 32 位；`CMPXCHG16B` 用完整 64 位写入），内存不变且不触发写回调。只改 `ZF`；`CF`/`PF`/`AF`/`SF`/`OF` 保持不变。周期 = `1 + 2 × 字节数`（`CMPXCHG8B` 为 `17`，`CMPXCHG16B` 为 `33`）；8/16 字节读取在任何变更前做边界检查，跨 `mem_size` 返回 `EXEC_ERR_MEM_RANGE` 并完整回滚。
- **`RDRAND` / `RDSEED`**（`0F C7 /6`、`0F C7 /7`）：仅寄存器目的（`rm.mod == 3`；内存形式在门控与完整 ModRM 译码后返回 `EXEC_ERR_UNSUPPORTED`）。总是成功：`CF=1`，`OF`/`SF`/`ZF`/`AF`/`PF=0`；`TF`/`IF`/`DF` 与其他未建模位保持不变。返回值为确定性且与宿主无关：`x = snap_ip ^ (insn_count * 0x9E3779B97F4A7C15) ^ (cycle_count << 32) ^ (0xC7 << 8) ^ reg`，其中 `RDRAND` 取 `reg = 6`、`RDSEED` 取 `reg = 7`（使用步前 `insn_count`/`cycle_count`），随后 `x ^= x >> 30; x *= 0xBF58476D1CE4E5B9; x ^= x >> 27; x *= 0x94D049BB133111EB; x ^= x >> 31`，按 `md.width` 掩码并以 `reg_set(c, rm.rm, md.width, x)` 写入（支持 `REX.B` 扩展寄存器；16 位模式或 `66` 掩码到 16 位并保留槽高位）。周期 = 1。门控：`CPU_FEAT_RDRAND` / `CPU_FEAT_RDSEED`。
- **`0F C7` 分派与门控时机**（ADR-0290 D4.2）：形式选择子位于 ModRM reg 字段，因此 `0F C7` 分支先取 ModRM 字节（`NEED(1)`；缺失 ModRM 在任何配置上都返回 `EXEC_ERR_TRUNCATED`），计算 `reg = ((mb >> 3) & 7) | (REX.R ? 8 : 0)`，对其他 `/reg` 值（含置位 `REX.R`）在 ModRM 字节之后、任何门控之前返回 `EXEC_ERR_UNSUPPORTED`，再执行所选形式的 `GATE_FEAT`，之后才译码 SIB/displacement 并校验 `mod`。因此在过旧配置上缺失 SIB/displacement 或越界操作数不会被触及（`#UD`/`EXEC_ERR_UD`，段式 16 位模式投递向量 6 并返回 `EXEC_ERR_FAULT`）；具备所需键的配置则返回 `EXEC_ERR_TRUNCATED`/`EXEC_ERR_MEM_RANGE`。`profile == NULL` 或 `"all"` 时不做门控。

### 2.12 Phase 9 指令语义（TC-484 / ADR-0291）

- **计时计数器（`RDTSC` `0F 31`、`RDTSCP` `0F 01 F9`、`RDPMC` `0F 33`）**：读取步前快照计数器（INV-08，时间旅行重放安全）：`RDTSC`（门控 `i586`）写 `EDX:EAX = cycle_count`；`RDTSCP`（门控 `rdtscp`）写 `EDX:EAX = cycle_count` 且 `ECX = 0`；`RDPMC`（门控 `i686`）在 `ECX == 0` 返回 `cycle_count`、`ECX == 1` 返回 `insn_count`、其余选择子返回 `EXEC_ERR_UNSUPPORTED`。三者均采用 32 位 `reg_set(..., 4, ...)` 写入（64 位模式下保留高 32 位），标志不变，周期加 1。
- **`PAUSE`（`F3 90`）与 `UD2`（`0F 0B`）**：非字符串 REP 检查对 `op == 0x90 && md.rep == 1 && !md.rex_b` 放行；`PAUSE` 门控 `CPU_FEAT_SSE2` 并在所有模式下作为空操作提示执行（`F2 90`、`F3 41..4F 90` 与 `F0 F3 90` 保持 `EXEC_ERR_UNSUPPORTED`）。`UD2` 门控 `CPU_FEAT_I386` 并走 `raise_ud(c, snap_ip, &new_ip)`（平坦 `EXEC_ERR_UD` 零状态变化；段式 16 位向量 6 `EXEC_ERR_FAULT` 投递 6 字节帧）。
- **`XGETBV`（`0F 01 D0`）、`XSETBV`（`0F 01 D1`）、`SYSENTER`（`0F 34`）、`SYSEXIT`（`0F 35`）**：`XGETBV`（门控 `xsave`）要求 `ECX == 0`，把按配置推导的 `XCR0` 掩码写入 `EDX:EAX`（位 0 `x87`、位 1 `sse`、位 2 `avx`、位 5/6/7 `avx512f`；无配置为 `0xE7`）。`XSETBV`（门控 `xsave`）校验 `ECX == 0`、位 0 置位、无不支持位、AVX 需 SSE、AVX-512 需 SSE+AVX，合法时作为空操作接受（非法返回 `EXEC_ERR_UNSUPPORTED`）。`SYSENTER`/`SYSEXIT`（门控 `i686`）在所有模式下调用 `c->on_trap(c->on_trap_user, EXEC_TRAP_SYSCALL, 0)`（非零推进 `IP`；`NULL`/0 返回 `EXEC_ERR_UNSUPPORTED`）。
- **`FXSAVE`/`FXSAVE64`（`0F AE /0`）与 `FXRSTOR`/`FXRSTOR64`（`0F AE /1`）**：仅内存操作数（`rm.mod != 3`；门控 `fxsr`）。`FXSAVE` 在首次写入前校验完整 512 字节边界并写入规范确定性镜像（偏移 0 `FCW = 0x037F`、偏移 4 `FTW = 0xFF`、偏移 24 `MXCSR = 0x1F80`、偏移 28 `MXCSR_MASK = 0xFFFF`，其余全零；`step_data_bytes = 512`，`cycle_count += 513`）。`FXRSTOR` 校验边界、读取并丢弃 512 字节（`cycle_count += 513`），不改变任何状态。
- **`0F 01` 与 `0F AE` 的 ModRM 优先分派**（ADR-0291 D3.4/D4.1）：两分支均先取 ModRM 字节再门控（`NEED(1)` -> 任何配置均返回 `EXEC_ERR_TRUNCATED`）；非 Phase 9 形式（`0F 01` 上的 `SGDT`/`SIDT`/`SWAPGS` 等，`0F AE` 上的 `/2../7` 栅栏/`CLFLUSH`/`LDMXCSR`/`STMXCSR` 或 `REX.R`）在任何门控之前返回 `EXEC_ERR_UNSUPPORTED`。`LOCK`（`F0`）在全部 Phase 9 操作码上均被拒绝。

## 3. 寄存器模型

`ExecCpu` 内部按 64 位宽度保存通用寄存器，按 `bits` 决定读写宽度：

| bits | 通用寄存器 | 指令指针 | 可见宽度 |
| --- | --- | --- | --- |
| 16 | AX CX DX BX SP BP SI DI | IP | 16 位，高 16/32 位忽略 |
| 32 | EAX ECX EDX EBX ESP EBP ESI EDI | EIP | 32 位 |
| 64 | RAX RCX RDX RBX RSP RBP RSI RDI + R8–R15 | RIP | 64 位 |

- 16 位模式额外可选高字节寄存器 AH/CH/DH/BH（ModRM 寄存器号 4–7 且操作数为 8 位）。
- 段寄存器 `CS/DS/ES/SS` 各 16 位，仅用于 `R` 显示，不参与地址计算。
- `FLAGS` 保存 CF/PF/AF/ZF/SF/TF/IF/DF/OF 九个标志；算术/逻辑/移位/循环移位指令改 CF/PF/AF/ZF/SF/OF，控制标志 TF/IF/DF 可由 `R FLAGS=` 直接设置，`DF` 另由 `CLD`/`STD` 改变，`IF` 另由 `STI`/`CLI` 改变（§2.8）。
- `R` 在 32/64 位状态下查看/设置对应宽度的寄存器；TC-159 的 `T` 在这些位宽下报 `DB012`，TC-160 起可执行（见 §6.2）。

## 4. 标志位语义

按 SDM Vol.1 §3.4.3 与各指令页的 Flags Affected 小节：

- `ADD` / `ADC` / `SUB` / `SBB` / `CMP`：按宽度计算 CF（无符号进位/借位，`ADC`/`SBB` 计入 0/1 进位/借位）、OF（有符号溢出）、SF（结果最高位）、ZF（全零）、PF（低 8 位中 1 的个数为偶数）、AF（低半字节进位/借位）。
- `INC` / `DEC`：改 OF/SF/ZF/AF/PF，**不改 CF**。
- `MOV` / `XCHG` / `PUSH` / `POP` / `JMP` / `Jcc` / `CALL` / `RET` / `RET imm16` / `LOOP*` / `JCXZ` / `NOP` / `HLT` / `CBW`..`CQO`：不改标志。
- `AND` / `OR` / `XOR` / `TEST`：`CF=0`、`OF=0`，`SF`/`ZF`/`PF` 随结果；`AF` 在 SDM 中未定义，保持不变。
- `NOT`：不改任何标志。`NEG`：标志同 `SUB 0 - operand`，`CF = (operand != 0)`。
- `SHL` / `SHR` / `SAR`：`CF` 为最后移出位，`SF`/`ZF`/`PF` 随结果，`AF` 不变；`OF` 仅在计数为 1 时更新（`SHL`：`MSB(result) ^ CF`，`SHR`：`MSB(original)`，`SAR`：0）；掩码后计数为 0 时数值与标志都不变（SDM Vol.2 `SAL`/`SAR`/`SHL`/`SHR` 页）。
- `ROL` / `ROR` / `RCL` / `RCR`：`CF` 为最后移出位，`SF`/`ZF`/`AF`/`PF` 不变；`OF` 仅在计数为 1 时更新（`ROL`/`RCL`：`MSB(result) ^ CF`，`ROR`/`RCR`：`MSB(result) ^ MSB-1(result)`）；掩码/取模后计数为 0 时数值与标志都不变（§2.8）。
- `SHLD` / `SHRD`：`CF` 为最后移出位，`SF`/`ZF`/`PF` 随结果，`AF` 不变；`OF` 仅在计数为 1 时更新（`SHLD`：`MSB(result) ^ CF`，`SHRD`：`MSB(original dest) ^ MSB(result)`）；掩码后计数为 0 时数值与标志都不变（§2.10）。
- `BT` / `BTS` / `BTR` / `BTC`：只改 `CF`（`CF` = 原始位）。`BSF` / `BSR`：只改 `ZF`（源为 0 时置 `ZF=1` 且目的不变）（§2.10）。
- `SETcc` / `CMOVcc` / `BSWAP`：不改标志。`XADD`：标志同目的与源的 `ADD`。`CMPXCHG`：标志同累加器与目的的 `CMP`（§2.10）。
- `CMPXCHG8B` / `CMPXCHG16B`：只改 `ZF`（相等时 `ZF=1`，否则 `ZF=0`）；`CF`/`PF`/`AF`/`SF`/`OF` 保持不变。`RDRAND` / `RDSEED`：`CF=1`，`OF`/`SF`/`ZF`/`AF`/`PF=0`，`TF`/`IF`/`DF` 不变（§2.11）。`LOCK`（`F0`）自身不改标志。
- `RDTSC` / `RDTSCP` / `RDPMC` / `PAUSE` / `XGETBV` / `XSETBV` / `SYSENTER` / `SYSEXIT` / `FXSAVE` / `FXRSTOR`：不改标志（§2.12）。`UD2`：平坦 `EXEC_ERR_UD` 下不变；段式 16 位向量 6 `#UD` 投递时清 `IF`/`TF`。
- `MUL` / `IMUL`：`CF=OF` 表示低半部溢出（无符号：高半部非零；有符号：高半部不是低半部的符号扩展）；`SF`/`ZF`/`AF`/`PF` 不变。`DIV` / `IDIV`：成功时标志不变；`#DE` 触发向量 0。二/三操作数 `IMUL`（`0F AF`、`69`、`6B`）按 `md.width` 的有符号乘积遵循同一 `CF`/`OF` 规则，且 `SF`/`ZF`/`AF`/`PF` 不变（§2.9）。
- `LAHF`：不改标志，把固定模式 `SF:ZF:0:AF:0:PF:1:CF` 写入 `AH`。`SAHF`：仅从 `AH` 载入 `SF`/`ZF`/`AF`/`PF`/`CF`；`OF`/`TF`/`IF`/`DF` 不变。
- `XLAT`/`XLATB`、`PUSHA`/`POPA`、`PUSH imm`、`ENTER`/`LEAVE`、`MOVZX`/`MOVSX`：不改标志。
- `CLC` / `STC` / `CMC` 只改 `CF`；`CLD` / `STD` 只改 `DF`；`STI` / `CLI` 只改 `IF`。
- `CMPS` / `SCAS`：标志同两操作数做 `SUB`（`REP` 下取最后一次比较）；`MOVS` / `STOS` / `LODS` 不改标志。
- `LEA`、`PUSHF`、段寄存器 `MOV`/`PUSH`/`POP`、`OF=0` 的 `INTO`：不改标志；`POPF` 从栈恢复全部 16 位；`OF=1` 的 `INTO` 在 IVT 投递时与 `INT` 一样清 `IF`/`TF`。
- `Jcc` 按 SDM `Jcc` 页的条件表使用上述标志；`JCXZ`/`JECXZ`/`JRCXZ` 检测模式宽度计数器（§2.8）。

## 5. 单步语义

1. 从 `IP` 取指，调用 `lang_disasm_one()` 得到长度与文本（仅用于显示，不用于执行）；
2. 执行模块独立译码指令：先查白名单，命中才修改状态；
3. 成功：更新 `IP`（顺序或分支目标）、打印下一条反汇编与寄存器快照；
4. 白名单外 / 译码失败 / 越界：报 `DB012`，`IP` 与所有寄存器、内存保持不变；
5. `T n` 连续执行 n 步，任一步失败即停止并报错；`n` 限 1–1000。
6. `HLT` 执行后 `IP` 停在 `HLT` 之后，打印 `halted` 提示；后续 `T` 不再取指。

## 6. 指令白名单（本批）

操作码列以 SDM Vol.2 指令页的 Opcode 表与 NASM 3.02 汇编产物双向核对；语义以同页 Operation / Flags Affected 小节为准。

| 指令 | 操作码 | 说明 | 标志 |
| --- | --- | --- | --- |
| `NOP` | `90` | — | 不变 |
| `HLT` | `F4` | 停机 | 不变 |
| `MOV r8, imm8` | `B0+r` / `B4+r`（16 位 AH–BH） | — | 不变 |
| `MOV r16, imm16` | `B8+r` | — | 不变 |
| `MOV r/m8, r8` · `MOV r8, r/m8` | `88` / `8A` | ModRM 00/01/10 + 11 | 不变 |
| `MOV r/m16, r16` · `MOV r16, r/m16` | `89` / `8B` | 同上 | 不变 |
| `MOV r/m8, imm8` · `MOV r/m16, imm16` | `C6 /0` · `C7 /0` | 同上 | 不变 |
| `ADD` / `ADC` / `SBB` / `SUB` / `CMP` | `00..05`, `10..15`, `18..1D`, `28..2D`, `38..3D` | r/m↔r 与累加器立即数 | 按 §4（ADC/SBB 计入进位/借位） |
| `INC` / `DEC` r16 | `40+r` / `48+r` | 仅 16 位短形 | 按 §4（CF 不变） |
| `INC` / `DEC` r/m8,r/m16 | `FE /0` · `FE /1` · `FF /0` · `FF /1` | ModRM 内存形式 | 按 §4（CF 不变） |
| `JMP rel8` / `rel16` | `EB cb` / `E9 cw` | 有符号相对位移 | 不变 |
| `Jcc rel8` | `70..7F cb` | JO/NO/JB/JAE/JZ/JNZ/JBE/JA/JS/JNS/JP/JNP/JL/JGE/JLE/JG | 不变 |
| `CALL rel16` / `RET` | `E8 cw` / `C3` | 16 位栈 | 不变 |
| `PUSH` / `POP` r16 | `50+r` / `58+r` | 段寄存器形式见 §6.5 | 不变 |
| `AND` / `OR` / `XOR` / `TEST` | `08..0D`、`20..25`、`30..35`、`84/85`、`A8/A9`、`F6 /0 /1`、`F7 /0 /1` | r/m↔r、累加器与 r/m 立即数 | 按 §4 |
| `NOT` / `NEG` | `F6 /2` · `F7 /2`；`F6 /3` · `F7 /3` | group 3 | 不变 / 按 §4 |
| `SHL` / `SHR` / `SAR` | `C0/C1`、`D0/D1`、`D2/D3` | 仅 `/4`、`/5`、`/7`（循环移位见 §6.6）；计数掩码 5 位（64 位为 6 位） | 按 §4 |
| `LEA r, m` | `8D /r` | 仅内存形式（`mod != 11`） | 不变 |
| Group-1 `ADD`/`OR`/`ADC`/`SBB`/`AND`/`SUB`/`XOR`/`CMP` r/m, imm | `80 /0..7`、`81`、`83` | `/2` ADC 与 `/3` SBB 在 §6.6 补入 | 按 §4 |
| `PUSHF` / `POPF` | `9C` / `9D` | 栈槽 2/4/8 字节（§2.7） | 不变 / 从栈恢复全部 16 位 |
| `INTO` | `CE` | 16/32 位；`OF=1` 时向量 4 | 按 §4（INT 帧） |
| `MOV r/m16, Sreg` · `MOV Sreg, r/m16` | `8C` / `8E` | ES/CS/SS/DS；`8E` 不支持加载 CS | 不变 |
| `PUSH` / `POP` Sreg | `06/0E/16/1E` / `07/17/1F` | 仅 16/32 位；FS/GS 不在范围 | 不变 |
| `IN` / `OUT` `AL`\|`AX`\|`EAX`, `imm8` | `E4`–`E7` | 宿主端口钩子；宽度 1/2/4（§2.3） | 不变 |
| `IN` / `OUT` `AL`\|`AX`\|`EAX`, `DX` | `EC`–`EF` | 宿主端口钩子；端口取 `DX` 低 16 位 | 不变 |
| `INT imm8` / `INT3` | `CD ib` / `CC` | 宿主陷阱或实模式 IVT 帧（段式 16 位） | IVT 投递清 IF/TF |
| `IRET` | `CF` | 仅段式 16 位；弹出 IP/CS/FLAGS | 从栈恢复 |
| `STI` / `CLI` | `FB` / `FA` | 全模式；只切换 IF | IF |
| `SYSCALL` | `0F 05` | 仅 64 位宿主陷阱 | 不变 |
| `XCHG` | `86/87`、`90+r` | `90` 带 `REX.B` 为 `XCHG r8..r15, rAX`，否则 `NOP` | 不变 |
| `MUL` / `IMUL` / `DIV` / `IDIV` | `F6/F7` `/4..7` | 双倍宽乘积 / 隐式 `DX:AX`/`EDX:EAX`/`RDX:RAX` 除法 | 按 §4；`#DE` |
| `CBW`/`CWDE`/`CDQE` · `CWD`/`CDQ`/`CQO` | `98` · `99` | 操作数宽度由 `md.width`（16/32/64）决定 | 不变 |
| `CLC` / `STC` / `CMC` | `F8` / `F9` / `F5` | 全模式 | 只改 CF |
| `ROL` / `ROR` / `RCL` / `RCR` | `C0/C1`、`D0/D1`、`D2/D3` | `/0..3`；RCL/RCR 计数对 位数+1 取模 | 按 §4 |
| `MOVS` / `CMPS` / `STOS` / `LODS` / `SCAS` | `A4..A7`、`AA..AF` | 可选 `F2`/`F3`；模式地址宽度 | 按 §4 |
| `CLD` / `STD` | `FC` / `FD` | 全模式 | 只改 DF |
| `LOOP` / `LOOPE` / `LOOPNE` | `E2` / `E1` / `E0` | 模式宽度计数器；`rel8` | 不变 |
| `JCXZ` / `JECXZ` / `JRCXZ` | `E3` | 模式宽度计数器；`rel8` | 不变 |
| `RET imm16` | `C2 iw` | 栈槽 2/4/8 字节；`SP += imm16` | 不变 |
| `LAHF` / `SAHF` | `9F` / `9E` | 全模式；`AH = SF:ZF:0:AF:0:PF:1:CF` / 从 `AH` 载入五个标志 | 不变 / SF,ZF,AF,PF,CF |
| `XLAT`/`XLATB` | `D7` | `AL = [seg:BX/EBX/RBX + AL]`；段式 16 位支持超越 | 不变 |
| `PUSHA` / `POPA` | `60` / `61` | 仅 16/32 位；64 位 `EXEC_ERR_UNSUPPORTED`；`66` 选 16 位 | 不变 |
| `PUSH imm` | `6A ib`, `68 iw/id` | 186；符号扩展到栈槽宽度 | 不变 |
| `ENTER` / `LEAVE` | `C8 iw ib` / `C9` | 186；嵌套层级 `imm8 & 31`；帧宽度 = 栈槽 | 不变 |
| `IMUL r, r/m` | `0F AF /r` | 386；有符号乘积，无 8 位形式 | 按 §4 |
| `IMUL r, r/m, imm` | `69 iw/id`, `6B ib` | 186；有符号乘积，无 8 位形式 | 按 §4 |
| `MOVZX` / `MOVSX` | `0F B6/B7/BE/BF` | 386；目的 `md.width`，源 8/16 位 | 不变 |
| `SETcc r/m8` | `0F 90..9F /0` | 386；全部 16 个条件；非 `/0` 不支持 | 不变 |
| `CMOVcc r, r/m` | `0F 40..4F /r` | P6；总是读取源 | 不变 |
| `BT` / `BTS` / `BTR` / `BTC` | `0F A3/AB/B3/BB /r`, `0F BA /4..7 ib` | 386；内存位串字位移 | 只改 CF |
| `BSF` / `BSR` | `0F BC/BD /r` | 386；源为 0 置 ZF，目的不变 | 只改 ZF |
| `SHLD` / `SHRD` | `0F A4/A5/AC/AD /r` | 386；imm8/CL；计数掩码 5 位（64 位为 6 位） | 按 §4 |
| `XADD` | `0F C0/C1 /r` | 486；`C0` 8 位，`C1` `md.width` | 按 §4（ADD） |
| `CMPXCHG` | `0F B0/B1 /r` | 486；仅相等时写内存 | 按 §4（CMP） |
| `BSWAP` | `0F C8+rd` | 486；仅 32/64 位；宽度 2 返回 `EXEC_ERR_UNSUPPORTED` | 不变 |
| `LOCK` 前缀 | `F0` | 全模式；仅可锁定内存形式；非可锁定操作码/寄存器目的返回 `EXEC_ERR_UNSUPPORTED` | 不变 |
| `CMPXCHG8B` / `CMPXCHG16B` | `0F C7 /1` | `cx8` / `cx16`（64 位 `REX.W`）；仅内存；`EDX:EAX`/`RDX:RAX` 对 m64/m128 | 只改 ZF |
| `RDRAND` / `RDSEED` | `0F C7 /6`、`0F C7 /7` | `rdrand`/`rdseed`；仅寄存器目的；确定性数值（§2.11） | CF=1，OF/SF/ZF/AF/PF=0 |
| `RDTSC` / `RDTSCP` / `RDPMC` | `0F 31` · `0F 01 F9` · `0F 33` | `i586`/`rdtscp`/`i686`；步前 `cycle_count`/`insn_count` 写入 `EDX:EAX`（`RDTSCP` `ECX=0`） | 不变 |
| `PAUSE` / `UD2` | `F3 90` · `0F 0B` | `sse2` 空操作提示（`!REX.B`）/ `i386` 经 `raise_ud` 投递 `#UD` | 不变 / IVT 清 IF,TF |
| `XGETBV` / `XSETBV` | `0F 01 D0` · `0F 01 D1` | `xsave`；`ECX=0`；配置推导 `XCR0`（无配置 `0xE7`）/ 校验空操作 | 不变 |
| `SYSENTER` / `SYSEXIT` | `0F 34` · `0F 35` | `i686`；全模式 `EXEC_TRAP_SYSCALL` 宿主陷阱 | 不变 |
| `FXSAVE` / `FXRSTOR` | `0F AE /0` · `0F AE /1` | `fxsr`；仅内存；规范 512 字节镜像 / 读取并丢弃 512 字节（§2.12） | 不变 |

ModRM 内存形式仅支持 16 位寻址表（`[BX+SI]`、`[BX+DI]`、`[BP+SI]`、`[BP+DI]`、`[SI]`、`[DI]`、`[BP]`、`[BX]`），disp8/disp16 有符号扩展；mod=11 为寄存器直接寻址。不支持 SIB、REX、前缀、立即数扩展与 32/64 位寻址。**（TC-160 已扩展：见 §6.2；本段描述的是 TC-159 的 16 位子集，作为历史记录保留。）**

### 6.1 每条指令的验收来源

测试代码里对每条指令标注来源：`MOV`/`ADD`/`SUB`/`CMP`/`INC`/`DEC`/`Jcc`/ `CALL`/`RET`/`PUSH`/`POP`/`NOP`/`HLT` 均取 SDM Vol.2 对应指令页的 Operation 与 Flags Affected；操作码字节另用 NASM 3.02 汇编同样语句比对。**不用「看起来对」的期望值**；测试里出现的每个立即数与期望标志都由上述语义手工推导，并在测试注释里写出推导式。

### 6.2 32/64 位扩展（TC-160）

- **寄存器**：`gpr[16]`（AX..DI + R8–R15），按 `bits` 与 REX.W 决定可见宽度（16/32/64 位）；`exec_reg_name` 给 R8D/R8W 等别名。
- **前缀**：`66` 切换操作数宽度（16↔32），`REX 40..4F` 的 W/R/X/B 扩展操作数宽度与寄存器号。`F2`/`F3` REP 前缀仅为字符串指令解析（§2.8）；不支持 `67`、段超越、LOCK 以及其他指令上的 REP。**（已扩展：`F0` LOCK 由 TC-483 加入，见 §2.11 与 §6.9。）**
- **寻址**：mod=00 rm=100 → SIB（scale 1/2/4/8，index=100 表示无索引）；mod=00 rm=101 → 32 位绝对 disp32（64 位模式下为 RIP 相对 disp32）；disp8 符号扩展、disp32 按低 16 位访存。
- **指令形式**：现有白名单操作码扩展到 32/64 位；`B8+r + REX.W` 是 `movabs r64,imm64`；`0F 80..8F` 为 `Jcc rel32`；`E8/E9` 在 32/64 位取 rel32；`FF /0 /1` 用于 32/64 位 INC/DEC（32 位短形 `40+r` 仍可用，64 位下同一字节是 REX 前缀）。
- **立即数**：ADD/SUB/CMP 的 imm32 在 64 位模式按符号扩展到 64 位（SDM Vol.2 §2.2.1.6）；32 位直接截断。
- **栈**：32 位 4 字节、64 位 8 字节；`CALL`/`RET` 返回地址同宽。初值按位宽取 `SP=0xFFFE`、`ESP=0xFFFFFFFC`、`RSP=0xFFFFFFFFFFFFFFF8`（低 16 位落在 64 KiB 镜像里）。
- **判据**：仍取 SDM Vol.2 各指令页的 Operation / Flags Affected，REX 与 SIB 的位域取 SDM Vol.2 §2.1.5 / §2.1.7；每条测试注释写推导式。

### 6.3 CPU 配置门控与 `CPUID`（TC-477 / ADR-0284）

- `ExecCpu.profile`（`NULL` 表示不受限）按 `CpuDef.feat` 对每个白名单步做门控：每条指令都要求模式基线（16 位 `i8086`、32 位 `i386`、64 位 `x86-64`）；非基线指令通过 `GATE_FEAT` 检查各自的键（`CPUID` -> `i486`；Phase 6 形式 -> `i80186`/`i386`，§6.7；Phase 7 形式 -> `i386`/`i486`/`i686`，§6.8；Phase 8 形式 -> `cx8`/`cx16`/`rdrand`/`rdseed`，§6.9；与 `tools/insns.dat` 一致）。检查失败在任何状态变更前返回 `EXEC_ERR_UD`（`TATUM_EMBED_EXEC_UD = 6`）（段式 16 位模式经向量 6 投递并返回 `EXEC_ERR_FAULT`，§2.7）；`exec_result_message(EXEC_ERR_UD)` 返回 `undefined instruction for configured CPU profile`。
- `CPUID` 消耗 2 字节，按输入 `EAX`/`ECX` 写入完整 32 位 `EAX`/`EBX`/`ECX`/`EDX`（16 位实模式同样写完整 32 位），不改标志。无配置时所有叶返回全零。有配置时，叶 0 在存在任意叶 7 特性位时返回最大基本叶 `7`（否则 `1`），厂商串取自 `CpuDef.vendor`（`GenuineIntel`/`AuthenticAMD`/`TatumGeneric`）；叶 1 返回确定性签名 `(family << 8) | (model << 4) | stepping` 与特性位；叶 7 子叶 0 返回 D4 特性位（其他子叶为零）；`0x80000000` 返回 `0x80000001`；`0x80000001` 返回扩展位；其他叶返回零（ADR-0284 D4）。
- `CpuDef` 增加 `unsigned char vendor`（`0` generic、`1` intel、`2` amd），由 `tools/cpus.dat` 生成；ISA 级条目的 vendor 为 `0`。`src/lang_cpu_tables.h`/`.c` 由 `tools/gen_cpu_tables.py` 重新生成。

### 6.4 Phase 3 指令（TC-478 / ADR-0285）

- 操作码与语义取自 SDM Vol.2 的 `IN`、`OUT`、`INT n`、`INT3`、`IRET`、`STI`、`CLI`、`SYSCALL` 页：`IN`/`OUT` 端口宽度为 8/16/32（无 64 位形式，忽略 `REX.W`），`INT`/`INT3` 压入 `FLAGS`/`CS`/`IP` 并清 `IF`/`TF`（SDM Vol.1 §6.4），`IRET` 恢复全部 16 个标志位，`SYSCALL` 仅 64 位。
- `IN`/`OUT` 自 8086 起存在，陷阱/标志指令在各模式下均为基线；不新增 `CpuDef` 特性键或配置门控，`#UD` 门控保持不变（从不查询陷阱回调）。

### 6.5 Phase 4 指令（TC-479 / ADR-0286）

- 操作码与语义取自 SDM Vol.2 的 `AND`/`OR`/`XOR`/`TEST`/`NOT`/`NEG`/`SAL`/`SAR`/`SHL`/`SHR`/`LEA`/`PUSHF`/`POPF`/`INTO`/`MOV`/`PUSH`/`POP` 页：所有形式在各模式下均为基线，不新增 `CpuDef` 特性键。
- Group-1 `80/81/83` 接受 `/0` ADD、`/1` OR、`/4` AND、`/5` SUB、`/6` XOR 与 `/7` CMP；`ADC`（`/2`）与 `SBB`（`/3`）在本批不支持且零状态变化，由 TC-480 补上（§6.6）。`81` 在 16 位宽度使用 16 位立即数，64 位模式下 32 位立即数符号扩展到 64 位；`83` 对其 `imm8` 做符号扩展并按操作数宽度掩码，保证进位/借位标志与宽度一致。
- 移位/循环操作码在本批只接受 `/4` SHL、`/5` SHR 与 `/7` SAR；循环移位（`/0..3`）、`/6` 与 `F6/F7` 扩展 `/4..7` 返回 `EXEC_ERR_UNSUPPORTED` 且零状态变化（循环移位与 `F6/F7 /4..7` 已由 TC-480 补上，§6.6；`/6` 仍不支持）。`LEA`（`8D`）对 `mod=11` 返回 `EXEC_ERR_UNSUPPORTED`。
- 段寄存器指令把 ModRM/操作码编号（`0=ES, 1=CS, 2=SS, 3=DS`）映射到 `ExecCpu.seg[]`（`CS=0, DS=1, ES=2, SS=3`）；`8C`/`8E` 强制 16 位操作数，`8E` 拒绝 reg 1（加载 CS），两者都拒绝 FS/GS/保留 reg 字段；`PUSH`/`POP` Sreg 仅存在于 16/32 位模式，`0F A0`（`PUSH FS`）仍不支持。
- 实模式 `#UD` 投递：段式 16 位模式下 `raise_ud` 以出错指令起始（任何前缀之前的 `snap_ip`）作为压栈 `IP` 投递向量 6；投递的帧被提交并返回 `EXEC_ERR_FAULT`（`8`），平坦/32/64 位模式保持 `EXEC_ERR_UD`。越界以 `EXEC_ERR_MEM_RANGE` 回滚；`#UD` 从不查询陷阱回调。

### 6.6 Phase 5 指令（TC-480 / ADR-0287）

- 操作码与语义取自 SDM Vol.2 的 `ADC`/`SBB`/`XCHG`/`MUL`/`IMUL`/`DIV`/`IDIV`/`CBW`/`CWD`/`CWDE`/`CDQ`/`CDQE`/`CQO`/`CLC`/`STC`/`CMC`/`ROL`/`ROR`/`RCL`/`RCR`/`MOVS`/`CMPS`/`STOS`/`LODS`/`SCAS`/`CLD`/`STD`/`LOOP`/`LOOPE`/`LOOPNE`/`JCXZ`/`RET` 页；所有形式在各模式下均为基线，不新增 `CpuDef` 特性键。
- 接受 group-1 `/2` `/3`（`ADC`/`SBB`）与 `F6/F7 /4..7`（`MUL`/`IMUL`/`DIV`/`IDIV`）；opcode 扩展 group 上的 `REX.R` 与循环移位 `/6` 仍不支持且零状态变化。
- `#DE` 走共享的 `raise_fault(c, 0, snap_ip, ...)` 路径：段式 16 位投递向量 0 并返回 `EXEC_ERR_FAULT`；其他模式返回 `EXEC_ERR_DIVIDE`（`9`）。`exec_result_message(EXEC_ERR_DIVIDE)` 返回 `divide error (no real-mode IVT delivery)`。
- `F2`/`F3` 前缀解析覆盖全模式；非字符串指令带 REP 与 `F0` LOCK 仍不支持。写日志容量为 4096 字节（`EXEC_STEP_WRITE_CAP`）。

### 6.7 Phase 6 指令（TC-481 / ADR-0288）

- 操作码与语义取自 SDM Vol.2 的 `LAHF`/`SAHF`/`XLAT`/`PUSHA`/`POPA`/`PUSH`/`ENTER`/`LEAVE`/`IMUL`/`MOVZX`/`MOVSX` 页；`LAHF` 为 `9F`，`SAHF` 为 `9E`。
- `LAHF`/`SAHF`/`XLAT` 在所有模式下都是 8086 基线（无额外配置键；64 位 `LAHF`/`SAHF` 假定存在 `LAHF_LM`，`tools/cpus.dat` 中所有 x86-64 配置都满足）。`PUSHA`/`POPA` 仅存在于 16/32 位模式；64 位模式下 `60`/`61` 返回 `EXEC_ERR_UNSUPPORTED`。
- 186/386 形式复用既有 `CpuDef` 键而不新增：`CPU_FEAT_I80186` 对应 `60`/`61`/`68`/`6A`/`69`/`6B`/`C8`/`C9`，`CPU_FEAT_I386` 对应 `0F AF`/`0F B6`/`0F B7`/`0F BE`/`0F BF`（`tools/cpus.dat` 已把 `i80186` 建模为 `i286`/`i386` 的父级）。`8086` 配置下所有 186/386 形式触发 `#UD`；`80186`/`i286` 配置下 186 形式可执行、386 形式触发 `#UD`；`i386` 及更新配置接受全部形式。
- 门控时机与优先级：`GATE_FEAT` 在取到操作码（以及 `0F` 第二字节）之后、`DECODE_RM`/立即数读取之前执行；操作码字节缺失返回 `EXEC_ERR_TRUNCATED`，而过旧配置下缺失的 ModRM/立即数字节与操作数访存边界不会被触及，该步返回 `#UD`/`EXEC_ERR_UD`（段式 16 位模式投递向量 6 并返回 `EXEC_ERR_FAULT`）。`CPUID` 的 `i486` 检查使用同一辅助宏。

### 6.8 Phase 7 指令（TC-482 / ADR-0289）

- 操作码与语义取自 SDM Vol.2 的 `SETcc`/`CMOVcc`/`BT`/`BTS`/`BTR`/`BTC`/`BSF`/`BSR`/`SHLD`/`SHRD`/`XADD`/`CMPXCHG`/`BSWAP` 页，以及 SDM Vol.1 §3.1.2.5 的 `BT*` 内存位串规则。
- 386/486/686 形式复用既有 `CpuDef` 键而不新增：`SETcc`/`BT*`/`BSF`/`BSR`/`SHLD`/`SHRD` 要求 `CPU_FEAT_I386`，`XADD`/`CMPXCHG`/`BSWAP` 要求 `CPU_FEAT_I486`，`CMOVcc` 要求 `CPU_FEAT_I686`（`tools/cpus.dat` 已把 `i486` 建模在 `i386` 之上、`i686` 建模在 `i586` 之上）。`8086` 配置下所有 Phase 7 形式触发 `#UD`；`386` 配置可执行 i386 形式，i486/i686 形式触发 `#UD`；`486` 配置额外可执行 `XADD`/`CMPXCHG`/`BSWAP`；`i686` 配置（`pentium-pro` 及更新）接受全部形式。`pentium` 配置列出 `cx8`，其父级是 `i686`，因此特性闭包包含 `i686`；仅 i586 的边界用 `k5` 验证。
- `SETcc` 要求 ModRM reg 字段为 `/0`，`0F BA` 要求 `/4..7`；任一处的 `REX.R` 都会使 reg 字段非法，在译码后返回 `EXEC_ERR_UNSUPPORTED` 且零状态变化。`BSWAP` 的 `md.width == 2` 在门控之前返回 `EXEC_ERR_UNSUPPORTED`。全部 Phase 7 分支都位于 `case 0x0F` 块内、16 位拒绝之前。
- 门控时机与优先级：`GATE_FEAT` 在取到 `0F` 第二操作码字节之后、`DECODE_RM`/立即数读取之前执行，因此过旧配置下缺失的 ModRM/立即数字节返回 `#UD`/`EXEC_ERR_UD`（段式 16 位模式投递向量 6 并返回 `EXEC_ERR_FAULT`），而具备所需键的配置对同样的字节返回 `EXEC_ERR_TRUNCATED`。

### 6.9 Phase 8 指令（TC-483 / ADR-0290）

- 操作码与语义取自 SDM Vol.2 的 `CMPXCHG8B`/`CMPXCHG16B`、`RDRAND`/`RDSEED` 页以及 `LOCK` 前缀规则；`LOCK` 是单线程排序提示，没有原子性模型（ADR-0290 D2）。
- `F0` LOCK 仅在既有白名单的可锁定内存形式上被接受（清单与拒绝规则见 §2.11）；寄存器目的与非可锁定操作码返回 `EXEC_ERR_UNSUPPORTED` 且零状态变化。
- `CMPXCHG8B`/`CMPXCHG16B`（`0F C7 /1`）复用既有 `CpuDef` 键 `CPU_FEAT_CX8` / `CPU_FEAT_CX16`（`cx16` 在 `cx8` 之上）；`RDRAND`/`RDSEED`（`0F C7 /6`、`/7`）使用 `CPU_FEAT_RDRAND` / `CPU_FEAT_RDSEED`（`rdrand` 在 `xsave` 之上；`rdseed` 在 `avx2` 之上）。`8086`/`386dx`/`486dx`/`k5` 配置下受门控形式触发 `#UD`（无 `cx8`）；`pentium`/`pentium-pro` 可执行 `CMPXCHG8B`，但 `CMPXCHG16B`/`RDRAND`/`RDSEED` 触发 `#UD`；`sandybridge` 接受 `CMPXCHG8B`/`CMPXCHG16B` 但无 `rdrand`；`ivybridge`/`haswell` 增加 `rdrand`；`broadwell` 接受全部四种。`profile == NULL` 或 `"all"` 时不做门控。
- `0F C7` 分派先取 ModRM 字节再门控（形式选择子位于 ModRM reg 字段，§2.11）；缺失 ModRM 在任何配置上都返回 `EXEC_ERR_TRUNCATED`，其他 `/reg` 值（含 `REX.R`）在任何门控之前返回 `EXEC_ERR_UNSUPPORTED`，具备所需键的配置下缺失 SIB/displacement 返回 `EXEC_ERR_TRUNCATED`，过旧配置则返回 `#UD`。
- `RDRAND`/`RDSEED` 总是成功（`CF=1`，`OF`/`SF`/`ZF`/`AF`/`PF=0`），数值由 ADR-0290 D4 规则 3 确定（§2.11）；不新增结果码、CLI 选项或诊断码。

### 6.10 Phase 9 指令（TC-484 / ADR-0291）

- 操作码与语义取自 SDM Vol.2 的 `RDTSC`/`RDTSCP`/`RDPMC`/`PAUSE`/`UD2`/`XGETBV`/`XSETBV`/`SYSENTER`/`SYSEXIT`/`FXSAVE`/`FXRSTOR` 页与 SDM Vol.1 §10.5（规范 FXSAVE 布局）。
- 门控复用既有 `CpuDef` 键：`i586`（`RDTSC`）、`rdtscp`（`RDTSCP`）、`i686`（`RDPMC`/`SYSENTER`/`SYSEXIT`）、`sse2`（`PAUSE`）、`i386`（`UD2`）、`xsave`（`XGETBV`/`XSETBV`）、`fxsr`（`FXSAVE`/`FXRSTOR`）。注：`tools/cpus.dat` 中仅 `pentium2` 与 `athlon` 列出 `fxsr`（与汇编器 `AS083` 门控一致）。
- `0F 01` 与 `0F AE` 先取 ModRM 字节再门控（同 `0F C7` 的 ModRM 优先规则，§6.9）；非 Phase 9 形式在所有配置上保持 `EXEC_ERR_UNSUPPORTED`，`F0` LOCK 在全部 Phase 9 操作码上被拒绝。不新增结果码、CLI 选项、回调或诊断码。

## 7. 未支持指令与诊断口径

- 新增 `DB012`（error）：`T` 遇到白名单外指令、截断指令、不支持的前缀或越界内存访问；TC-159 阶段也用于非 16 位位宽。文案区分原因。
- 新增 `DB013`（error）：`G` 连续执行超过步数上限（1,000,000 条）——防止死循环把交互器挂住；停在断点或 HLT 不算失败。
- 失败时 `IP` 不变、寄存器（含标志位）与内存不变；打印一条诊断后返回命令态。
- `ExecResult` 在既有值 `0..4` 之后追加 `EXEC_ERR_MEM_RANGE = 5`（ADR-0281）；`exec_result_message(EXEC_ERR_MEM_RANGE)` 返回 `memory access outside configured flat memory`。其后追加 `EXEC_ERR_UD = 6`（ADR-0284）；`exec_result_message(EXEC_ERR_UD)` 返回 `undefined instruction for configured CPU profile`。ADR-0285 再追加 `EXEC_ERR_IRQ_MASKED = 7`；`exec_result_message(EXEC_ERR_IRQ_MASKED)` 返回 `interrupt masked by IF=0`。ADR-0286 追加 `EXEC_ERR_FAULT = 8`；`exec_result_message(EXEC_ERR_FAULT)` 返回 `instruction fault delivered through real-mode IVT`；它是唯一会提交状态的非常规结果（投递的帧，§2.7）。ADR-0287 追加 `EXEC_ERR_DIVIDE = 9`；`exec_result_message(EXEC_ERR_DIVIDE)` 返回 `divide error (no real-mode IVT delivery)`。嵌入 API 将这些码原样返回为 `TATUM_EMBED_EXEC_*`（`TATUM_EMBED_EXEC_DIVIDE = 9`）。
- `U` 对同一字节仍按反汇编器口径显示（可能是合法 x86），两者不矛盾：`U` 回答「这是什么指令」，`T` 回答「本引擎能不能执行」。

## 8. tatum-dbg 命令契约

| 命令 | 语义 |
| --- | --- |
| `R` | 按当前 `bits` 打印 GPR / IP / 段寄存器 / FLAGS |
| `R AX` | 打印单寄存器（名称大小写不敏感；16 位可用 AH/CH/DH/BH） |
| `R AX=1234` | 设置寄存器（十六进制，允许 `0x`；越界值报 `DB004`） |
| `T [n]` | 单步 1 或 n 条；每条后打印反汇编行（复用 `U` 版式）与固定字段摘要行 `AX=… BX=… CX=… DX=… SP=… BP=… SI=… DI=… IP=… FLAGS=…`（16 位四位大写十六进制） |
| `G [addr [bp ...]]` | 连续执行：从 `addr`（缺省当前 IP）跑到 HLT 或断点；`bp` 是最多 8 个十六进制断点地址；停在断点或 HLT 时打印位置与寄存器摘要（ADR-0113 起并入 `P` 的持久断点） |
| `E addr byte [byte ...]` | 按十六进制字节写执行内存（ADR-0113 / TC-161），见 §8.1 |
| `P [addr \| -addr \| *]` | 持久断点的列出/添加/删除/清空（最多 8 个，重装配后保留） |
| `F [flag[=0\|1]]` | 符号列出 9 个标志位或置位/清零单个（SDM Vol.1 §3.4.3 顺序） |
| `D [addr [len]]` | ADR-0113 起转储执行内存 `d->mem`，显式 `addr` 放宽到整个 64 KiB |
| `C [addr expr \| -addr \| *]` | 条件断点的列出/添加/删除/清空（ADR-0114 / TC-162），见 §8.2 |
| `M [addr \| -addr \| *]` | 只写观察点的列出/添加/删除/清空（ADR-0114 / TC-162），见 §8.2 |
| `U [addr [n]]` | 既有反汇编命令，不变 |

### 8.1 调试命令集（ADR-0113）

- `E` 先把全部字节解析到局部数组再写（失败零副作用）；地址/字节非法报 `DB004`，地址超出 `EXEC_MEM_SIZE` 报 `DB005`。不写 `d->image`，下次 `A`/`B`/`O` 重装配会覆盖。
- `P` 断点是会话属性，存 `Dbg.bp[]`；`G` 的显式 bp 与持久 bp 合并去重后用于本次运行，不写回持久表。上限沿用 `DBG_MAX_BREAKPOINTS`。
- `F` 的位号用 `exec.h` 的 `EXEC_F_*`，访问函数为 `exec_flag_get/set`；`D` 的数据源改为 `exec_mem_get` 背后的同一份 `d->mem`。
- `exec_mem_get/set` 与 `exec_flag_get/set` 都是 `ExecCpu` 上的薄访问函数，不改 IP、其余寄存器或执行语义，保持 ADR-0112 的可重入约束。

### 8.2 条件断点与只写观察点（ADR-0114 / TC-162）

- `src/exec.{h,c}` **零改动**：条件求值与观察点检测全部落在 `src/dbg.c`，复用 `exec_reg_index/get`、`exec_flag_get`、`exec_mem_get`。
- `C` 条目存 `{addr, expr[64]}`，上限 `DBG_MAX_BREAKPOINTS`；表达式在每次 `G` 的地址命中处现解析，不缓存求值结果。语法是单个比较 `lhs op rhs`（寄存器/标志/`byte[addr]`/立即数，无符号 64 位比较），解析失败只报 `DB004`、不写入断点表。
- 命中输出为 `breakpoint at XXXX (<expr 原文>)`；求值发生在指令执行前，`print_reg_summary()` 显示的是上一条指令执行后的状态。
- `M` 条目在 `exec_step()` 前后各做一次字节快照，变化即停并输出 `watchpoint at XXXX`（观察地址）。指令内多次写只报净变化，写回原值检测不到；读观察点不在本批（需执行器访问记录，另开 ADR）。
- `C`/`M` 与 `P` 同为会话属性，重装配后保留；`G` 的三类停止条件按「地址断点 → 条件断点 → 执行 → 观察点」顺序判定。

- 管道输入仍不打印提示符（ADR-0052 D6），输出逐行可比对。
- 颜色仍走既有主题体系；`T` 的反汇编行由 `lang_disasm_print_row()` 渲染，不另造版式（ADR-0053 D6）。
- 既有 `A/D/O/B/W/Q/?/U` 的输出逐字节不变（新增命令只扩 `R`/`T`/`G`）。

## 9. 验证矩阵

| 层次 | 用例 | 判据 |
| --- | --- | --- |
| C 单测 `test_exec` | 白名单逐类指令的寄存器、内存与标志语义（16/32/64）、ModRM/SIB 与符号扩展立即数 | SDM 指令页语义 + 手工推导 |
| C 单测 `test_exec` | 未支持指令、截断、不支持前缀与失败路径零副作用 | CPU 快照逐字段不变 |
| C 单测 `test_tatum_embed` | 嵌入 API 汇编/反汇编包装、可配置平坦内存（VGA `0xB8000`、越界回滚）与提交时合并写回调 | ADR-0281 契约 + 与 CLI 逐字节对照 + SDM 推导状态 |
| C 单测 `test_exec` / `test_tatum_embed` | CPU 配置门控/`EXEC_ERR_UD` 回滚、各配置的 `CPUID` 叶、段式实模式默认/超越/A20、公开解剖字节段 | ADR-0284 D2–D5 + SDM Vol.2 `CPUID`/ModRM 表 + `tools/cpus.dat` 闭包 |
| C 单测 `test_exec` / `test_tatum_embed` | 端口 I/O 钩子与宽度/拒绝、陷阱覆盖与 IVT 帧/`IRET`/`STI`/`CLI`/`SYSCALL`、`inject_irq` 掩码/唤醒/回滚、全模式 halted、确定性计数、状态快照与 `struct_size` 前缀 | ADR-0285 D2–D5 + SDM Vol.1 §6.4 / Vol.2 指令页 + 手工推导 |
| C 单测 `test_exec` / `test_tatum_embed` | 整数 ALU 补全（`AND`/`OR`/`XOR`/`TEST`/`NOT`/`NEG`、移位、`LEA`、group-1）、`PUSHF`/`POPF`、`INTO`、段寄存器 `MOV`/`PUSH`/`POP`、实模式 `#UD` 投递与 `EXEC_ERR_FAULT` | ADR-0286 D1–D4 + SDM Vol.2 指令页 + NASM 3.02 字节核对 + 手工推导 |
| C 单测 `test_exec` / `test_tatum_embed` | Phase 5：`ADC`/`SBB`/`XCHG`、带可移植 128 位辅助函数的 `MUL`/`IMUL`/`DIV`/`IDIV` 与 `#DE`（平坦 + 段式向量 0）、`98`/`99`、`CLC`/`STC`/`CMC`、循环移位、带 `REP`/`DF` 的字符串指令与 4096 字节写日志上限、`LOOPcc`/`JCXZ`、`RET imm16` | ADR-0287 D1–D4 + SDM Vol.2 指令页 + NASM 3.02 字节核对 + 手工推导 |
| C 单测 `test_exec` / `test_tatum_embed` | Phase 6：`LAHF`/`SAHF`/`XLAT`、`PUSHA`/`POPA`（16/32 位与 64 位拒收）、`PUSH imm`、`ENTER` 层级 0/1/2、`LEAVE`、二/三操作数 `IMUL`、`MOVZX`/`MOVSX`、按指令配置门控（`i80186`/`i386`）与截断优先级、段式向量 6 投递 | ADR-0288 D1–D4 + SDM Vol.2 指令页 + NASM 3.02 字节核对 + 手工推导 |
| C 单测 `test_exec` / `test_tatum_embed` | Phase 7：`SETcc`/`CMOVcc`、`BT*`/`BSF`/`BSR`/`SHLD`/`SHRD`、`XADD`/`CMPXCHG`/`BSWAP`、按指令配置门控（`i386`/`i486`/`i686`）与截断优先级、段式向量 6 投递 | ADR-0289 D1–D5 + SDM Vol.2 指令页 + SDM Vol.1 §3.1.2.5 + NASM 3.02 字节核对 + 手工推导 |
| C 单测 `test_exec` / `test_tatum_embed` | Phase 8：可锁定内存形式上的 `LOCK`（`F0`）及与无锁形式一致的结果与拒绝、`CMPXCHG8B`/`CMPXCHG16B`、`RDRAND`/`RDSEED` 确定性数值与标志、按指令配置门控（`cx8`/`cx16`/`rdrand`/`rdseed`）与 ModRM 优先的 `0F C7` 分派、截断优先级、段式向量 6 投递 | ADR-0290 D1–D5 + SDM Vol.2 指令页 + NASM 3.02 字节核对 + 手工推导 |
| C 单测 `test_exec` / `test_tatum_embed` | Phase 9：`RDTSC`/`RDTSCP`/`RDPMC`、`PAUSE`（`F3 90`）、`UD2`（`0F 0B`）、`XGETBV`/`XSETBV`、`SYSENTER`/`SYSEXIT`（`EXEC_TRAP_SYSCALL`）、`FXSAVE`/`FXRSTOR` 规范 512 字节镜像/越界/回绕、按指令配置门控（`i586`/`rdtscp`/`i686`/`sse2`/`i386`/`xsave`/`fxsr`）与 ModRM 优先的 `0F 01`/`0F AE` 分派、段式向量 6 投递 | ADR-0291 D1–D6 + SDM Vol.1 §10.5 / Vol.2 指令页 + NASM 3.02 字节核对 + 手工推导 |
| Python 黑盒 `unit_tests_dbg.py` | `R`/`T` 既有用例、`G` 到 HLT、断点与 DB013 步数上限 | 逐行 stdout + stderr 码 + rc |
| 回归 | Debug/Release 全量 CTest、`tatum` 全部 Golden、诊断码门禁 | 零变化 |

新增测试必须先红后绿；`tests/test-cases.cmake` 与生成文档按新用例同步。

## 10. 分批计划

1. **TC-159（已落地）**：`src/exec.{h,c}`、16 位白名单、`R`/`T`、DB012。
2. **TC-160（本批第二批）**：32/64 位整数子集（REX、SIB、disp32）、`G` 连续执行与断点、DB013 步数上限；卡 `tracking/task-cards/TC-160-...`。
3. **TC-475（已落地）**：`exec_init_mem` 可配置平坦内存、边界校验/回滚与提交时写回调，用于无头嵌入 API（ADR-0281，§2.1）。
4. **TC-477（已落地）**：编码解剖、CPU 配置门控/`CPUID`、段式实模式与 A20（ADR-0284，§2.2、§6.3）。
5. **TC-478（已落地）**：嵌入 Phase 3——端口 I/O 钩子、陷阱覆盖、实模式 IVT 帧/`IRET`/`STI`/`CLI`/`SYSCALL`、`inject_irq`、确定性计数、全模式 halted 与状态快照（ADR-0285，§2.3–§2.6、§6.4）。
6. **TC-479（已落地）**：嵌入 Phase 4——整数 ALU 补全、`PUSHF`/`POPF`、`INTO`、段寄存器指令与实模式 `#UD` 投递（ADR-0286，§2.7、§6.5）。
7. **TC-480（已落地）**：嵌入 Phase 5——`ADC`/`SBB`/`XCHG`、带 `#DE` 的 `MUL`/`IMUL`/`DIV`/`IDIV`、转换与标志、循环移位、带 `REP`/`DF` 的字符串指令、`LOOPcc`/`JCXZ` 与 `RET imm16`；写日志容量 4096 字节（ADR-0287，§2.8、§6.6）。
8. **TC-481（已落地）**：嵌入 Phase 6——`LAHF`/`SAHF`/`XLAT`、`PUSHA`/`POPA`、`PUSH imm`、`ENTER`/`LEAVE`、二/三操作数 `IMUL`、`MOVZX`/`MOVSX` 与按指令 CPU 配置门控（ADR-0288，§2.9、§6.7）。
9. **TC-482（已落地）**：嵌入 Phase 7——`SETcc`/`CMOVcc`、`BT*`/`BSF`/`BSR`/`SHLD`/`SHRD`、`XADD`/`CMPXCHG`/`BSWAP` 与按指令 CPU 配置门控（`i386`/`i486`/`i686`）（ADR-0289，§2.10、§6.8）。
10. **TC-483（已落地）**：嵌入 Phase 8——可锁定内存形式上的 `F0` LOCK 前缀、`CMPXCHG8B`/`CMPXCHG16B`、`RDRAND`/`RDSEED` 与按指令 CPU 配置门控（`cx8`/`cx16`/`rdrand`/`rdseed`）（ADR-0290，§2.11、§6.9）。
11. **TC-484（已落地）**：嵌入 Phase 9——确定性计时计数器（`RDTSC`/`RDTSCP`/`RDPMC`）、`PAUSE`/`UD2`、`XGETBV`/`XSETBV`、`SYSENTER`/`SYSEXIT` 宿主陷阱、规范 512 字节 `FXSAVE`/`FXRSTOR` 与按指令 CPU 配置门控（`i586`/`rdtscp`/`i686`/`sse2`/`i386`/`xsave`/`fxsr`）（ADR-0291，§2.12、§6.10）。
12. **TC-488（已落地）**：嵌入 Phase 10——`0F AE` 栅栏/`CLFLUSH`/`LDMXCSR`/`STMXCSR`、`F3 0F` `POPCNT`/`TZCNT`/`LZCNT`、`0F 38` `MOVBE` 与按指令 CPU 配置门控（`sse`/`sse2`/`popcnt`/`bmi1`/`abm`/`movbe`）（ADR-0292，§6.11）。
13. **TC-489（已落地）**：嵌入 Phase 11——`CLFLUSHOPT`/`CLWB`（`66 0F AE /7`、`/6`）、`CRC32`（`F2 0F 38 F0/F1`）、`ADCX`/`ADOX`（`66/F3 0F 38 F6`）与按指令 CPU 配置门控（`sse2`/`sse42`/`adx`）（ADR-0293，§6.12）。
14. **TC-490（已落地）**：嵌入 Phase 12——`ENDBR64`/`ENDBR32`（`F3 0F 1E FA/FB`）、`SERIALIZE`（`0F 01 E8`）、`RDPID`（`F3 0F C7 /7`，确定性返回 `0`），以及带边界检查的 `PREFETCHNTA`/`T0`/`T1`/`T2`/`PREFETCHW`/`PREFETCHWT1`（`0F 18 /0..3`、`0F 0D /1..2`）与按指令 CPU 配置门控（`cet`/`serialize`/`rdpid`/`sse`/`prefetchw`/`prefetchwt1`）（ADR-0294）。
15. **TC-492（已落地）**：嵌入 Phase 13——多字节 `NOP r/m`（`0F 1F /0`，仅解码跳过、不访存）、带边界检查的 `CLDEMOTE`（`0F 1C /0`）与 3DNow! `PREFETCH`（`0F 0D /0`），以及基线 `WAIT`/`FWAIT`（`9B`）与按指令 CPU 配置门控（`i686`/`cldemote`/`amd3dnow`）（ADR-0295）。
16. **TC-493（已落地）**：嵌入 Phase 14——精简 VEX 3 字节（`C4`）GPR 前缀解码器（32/64 位模式，map `0F38`，`L=0`，`pp=0`）与 `BMI1`（`ANDN`/`BEXTR`/`BLSR`/`BLSMSK`/`BLSI`，门控 `bmi1`）（ADR-0296）。
17. **TC-494（已落地）**：嵌入 Phase 15——VEX3 GPR map `0F3A`/`pp` 扩展与 `BMI2`（`BZHI`/`PEXT`/`PDEP`/`MULX`/`SHLX`/`SARX`/`SHRX`/`RORX`，门控 `bmi2`）（ADR-0297）。
18. **不在计划**：向量、系统 I/O、JIT、全地址空间。启动需新 ADR。
