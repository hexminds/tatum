---
title: NASM -O0/-O1 编码档次（三档择优模型）
adr_id: ADR-0213
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: true
---

# ADR-0213 NASM `-O0`/`-O1` 编码档次（三档择优模型）

- **状态**：Accepted（2026-12-10 用户批准「好的，
  执行吧」；取代 ADR-0091 的 D2/D5/D6）
- **日期**：2026-12-10
- **影响范围**：`include/tatum/tatum.h`（`TatumOptions`）、
  `src/cli_internal.h` / `src/cli_args.c` / `src/cli_run.c`（选项与透传）、
  `src/lang_asm.h` / `src/lang_asm_internal.h`
  /`src/lang_asm.c` /`src/lang_asm_output.c`（策略与分支）、
  `src/lang_asm_encode.c`（立即数选择）、`src/lang_run.c`（选项映射）、
  `tools/insns.dat` 与 `tools/gen_insn_tables.py`（`O2` 形式旗标）、
  生成物 `src/lang_insn_tables.h`、`tests/` 与文档
- **相关**：ADR-0091（`-O` 的 CLI 面与「只支持 -O2 档」的原决策）、
  ADR-0074 §4.2（NASM 方言缺口表）、
  ADR-0031 / ADR-0032（`mov r64` 的 `io`/`idz`/`iz` 与符号扩展口径）、
  ADR-0036（分支松弛）、ADR-0094 D2（macho `subsections_via_symbols` 的单条「全近」
  开关）、ADR-0181（`push` 立即数的 `0x66` 既有缺口）

## 1. 背景

`-O0`/`-O1` 目前报 `CL022` 拒收：
ADR-0091 D2 认为 tatum 只有一档择优（与 NASM `-O2`+ 逐字节等价），
而 NASM 在 `-O0`/`-O1` 下产出不同字节，静默接受就会变成用户侧不报错的 `diff`。
该决定把两档登记为 ADR-0074 §4.2 的 gap，并把「出现真实需求再重开」写进 ADR-0091 §6。

2026-12-10 用户要求起草实现方案。重新取证后确认：NASM 3.02 的编码面只有 **三档**，
且三档的差异可以完整归约为「立即数缩短」「`mov r64` 立即数形态」
「`jmp` 松弛」「`jcc` 松弛」四件事，不需要复刻 NASM 的通用多趟优化器。

## 2. 实测事实

### 2.1 三档字节表（NASM 3.02，2026-12-10）

沿用 TC-127 留下的 `temp/opt/*-O0/-O1/-O2/-Ox.bin` 级别矩阵，
并用本轮 `temp/opt/probe*.py` 补齐 16/64 位与显式宽度声明。
默认 `bits 32`，未注明者均为 `-f bin`：

| 写法 | `-O0` | `-O1` | `-O2`/`-Ox` |
| --- | --- | --- | --- |
| `add eax, 1` | `05 01 00 00 00` | `83 C0 01` | `83 C0 01` |
| `or eax, 0x7f` | `0D 7F 00 00 00` | `83 C8 7F` | `83 C8 7F` |
| `and eax, -1` | `25 FF FF FF FF` | `83 E0 FF` | `83 E0 FF` |
| `add eax, 127` | `05 7F 00 00 00` | `83 C0 7F` | `83 C0 7F` |
| `add eax, 128` | `05 80 00 00 00` | 同左 | 同左 |
| `push 1` | `68 01 00 00 00` | `6A 01` | `6A 01` |
| `imul eax, eax, 2` | `69 C0 02 00 00 00` | `6B C0 02` | `6B C0 02` |
| `add eax, byte 1` | `83 C0 01` | 同左 | 同左 |
| `add eax, dword 1` | `05 01 00 00 00` | `83 C0 01` | `83 C0 01` |
| `mov rax, 1`（bits 64） | `48 B8 01 …`（10 字节） | 同左 | `B8 01 00 00 00` |
| `mov r8, 1`（bits 64） | `49 B8 01 …`（10 字节） | 同左 | `41 B8 01 00 00 00` |
| `mov rax, -1`（bits 64） | `48 B8 FF …`（10 字节） | 同左 | `48 C7 C0 FF FF FF FF` |
| `mov qword [rax], 1` | `48 C7 00 01 00 00 00` | 同左 | 同左 |
| `jmp l`（前向 0 / 后向 1） | `E9 rel32` | 同左 | `EB rel8` |
| `jz l`（前向 0） | `74 00` | `0F 84 00 00 00 00` | `74 00` |
| `jz l`（后向 1） | `74 FD` | `0F 84 F9 FF FF FF` | `74 FD` |
| `jz l`（前向 127 / 128） | `74 7F` / `0F 84 80 00 00 00` | 两例都 near | 同 `-O0` |
| `jmp short l` / `jz near l` | 显式形式照写 | 同左 | 同左 |
| `bits 16` 的 `jmp l`（前向 0） | `E9 00 00` | 同左 | `EB 00` |
| `bits 16` 的 `jz l`（前向 0） | `74 00` | `0F 84 00 00` | `74 00` |

**勘误**：ADR-0091 §2.2 把 `mov rax, 1` 的 `-O1` 写成 `B8 01 00 00 00`。
本次同版本 NASM 3.02 在 `-f bin` 与 `-f elf64` 下复核都是 `48 B8 …`（10 字节）；
`B8` 只在 `-O2`/`-Ox` 出现。本 ADR 以新实测为准。

三档的边界因此是：

- **`-O0`**：不缩符号扩展 imm8；`mov r64` 只走 `movabs`（`B8+io`）；
  `jmp` 固定近形；`jcc` 仍按 rel8 是否放得下选短/近（`74` vs `0F 84`）。
- **`-O1`**：缩 imm8；`mov r64` 仍只走 `movabs`；`jmp` 与 `jcc` 都固定近形。
- **`-O2`+**：imm8、`mov r64` 的 32 位立即数形态、
  `jmp`/`jcc` 松弛全开（tatum 当前行为）。

`-O1` 的 `jcc` 比 `-O0` 更长，级别之间**非单调**，
这是 NASM 的趟数实现细节，照抄必须显式建模，不能写成「档位越高越短」。

### 2.2 非单调性的来源（NASM 源码开关）

`docs/comparison/nasm-architecture-analysis.md` §3 记录了 NASM 的档位旗标：

| 档位 | 旗标 |
| --- | --- |
| `-O0` | `STRICT_INSTR \| STRICT_OSIZE \| STRICT_OPER \| NO_JMP_RELAX` |
| `-O1` | `STRICT_INSTR \| STRICT_OSIZE \| NO_Jcc_RELAX \| DISABLE_FWREF` |
| `-O2`/`-Ox` | 全部优化打开 |

对应到实测：`STRICT_OPER` 关掉只在 `-O1` 发生（所以 imm8 缩短从 `-O1` 开始）；
`NO_JMP_RELAX` 在 `-O0`/`-O1` 都开（`jmp` 恒近）；
`NO_Jcc_RELAX` 只在 `-O1` 开（所以 `jcc` 在 `-O1` 反而恒近）；
`STRICT_INSTR`/`STRICT_OSIZE` 在 `-O0`/`-O1` 都开（`mov r64` 不改指令/操作数尺寸，
仍是 10 字节 `movabs`）。本 ADR 的 D2 直接按这四件事建模，不引入通用优化器。

### 2.3 择优面之外

以下写法在三档逐字节相同，`-O` 不改变内存寻址、
累加器短形、移位 1 或 `xchg` 的选择，本次也不动它们：

- `lea eax, [eax+0]` = `8D 00`；`mov [eax], ecx` = `89 08`；
  `mov [eax+ecx*4], edx` = `89 14 88`（disp8=0 是否省略不随档位变）。
- `shl eax, 1` = `D1 E0`；`xchg eax, eax` = `90`；`mov ax, 1` = `66 B8 01 00`；
  `cmp eax, 0x100` = `3D 00 01 00 00`。
- 显式 `byte` 宽度声明在 `-O0` 仍强制 imm8（`add eax, byte 1` = `83 C0 01`），
  显式 `short`/`near` 在所有档都照写；`strict` 的既有语义不变。

## 3. 决策

### D1 接受 `-O0`/`-O1`，形成三档；保持与方言正交

- `-O0` → 档 0，`-O1` → 档 1，`-O2`…`-O99`/`-Ox` → 档 2（默认）。
- 与 `--syntax` 正交：`tatum` 与 `nasm` 两种方言都按同一档位选择编码；
  逐字节对拍判据只对 `--syntax=nasm` 生效。
- 重复出现最后生效；仍是纯短选项，不新增长选项；**不进配置文件、
  不进 `--show-config`**（维持 ADR-0091 D3）。
- `-O2`+ 的产物与不带 `-O` 逐字节相同；既有默认行为零变化。

### D2 三档语义（实现契约）

| 档位 | imm8 符号扩展（`83`/`6B`/`6A`） | `mov r64` 32 位立即数 | `jmp`（无条件） | `jcc`（条件） |
| --- | --- | --- | --- | --- |
| 0（`-O0`） | 关（显式 `byte`/`strict` 除外） | 关（只走 `movabs`） | 恒近形 | rel8 放得下就短 |
| 1（`-O1`） | 开 | 关（只走 `movabs`） | 恒近形 | 恒近形 |
| 2（默认/`-O2`+） | 开 | 开 | 放得下就短 | 放得下就短 |

- `call` 只有近形，`loop`/`jcxz` 一族只有短形，两族不受档位影响。
- 显式 `short`/`near`（`br_dist`）
  优先于档位；`strict`/显式 `byte` 优先于立即数档位。

### D3 立即数选择：用数据旗标，不在 C 里硬编码助记符

- 在 `tools/insns.dat` 给两行 `mov gpr64,imm` 加新旗标 `O2`：
  `B8/o+idz`（2027 行）与 `C7/0+iz`（2028 行）。语义是「只有档 2 参与形式选择」；
  内存目的行 `mov gprmW,imm C7/0+iz`（2036 行）**不加**，
  否则 `mov qword [rax], 1` 会在 `-O0`/`-O1` 无形式可用。
- 生成器把 `O2` 解析为 `InsnForm.opt2`，并写进生成的 `src/lang_insn_tables.h`；
  `insn_imm_selectable()` 在档位 < 2 时对 `f->opt2` 返回 `IMM_SEL_BLOCKED`，
  自然回落到 `B8/o+io`（`movabs`）。
- `-O0`（档 0）另加一条通用策略：`IMM_IBS` 在档 0 返回 `IMM_SEL_BLOCKED`，
  但 `iop->decl_w == 1`（显式 `byte`）
  与 `iop->strict` 的既有分支先行放行。宽形式已在表内（`83`→`81`/`05`、
  `6B`→`69`、`6A`→`68`），不需要新增数据行。
- 判断只看形式属性与档位，不按助记符或操作码字符串分支（INV-03）。

### D4 分支选择：复用既有松弛，新增「`jmp` 恒近」一个分支

- 档 1（`-O1`）：直接复用 `branch_relax = NONE` 的既有路径——不建松弛表，
  `jmp`/`jcc` 都发近形；显式 `short` 仍短。
- 档 0（`-O0`）：松弛照常运行（`jcc` 由 `relax_check_branches()` 升级），
  但普通 `jmp` 在 `emit_branch_form()` 里强制 `mode = 1`（近形），
  并且不进入 `a->branches` 记录；显式 `short`/`near` 前面的判据先命中。
  这样既得到「`jmp` 恒近」，又保留「`jcc` 放得下就短」。
- 档 2：现状。
- `--branch-relax none` 仍是「全部近形」的强制开关，对三档都生效；
  `auto` 不能越过档位上限（`-O0`/`-O1` 下不会把 `jmp` 缩回短形）。
- macho `subsections_via_symbols` 的「全近」初值优先；
  `--compat asm86` 的相位槽路径不受 `-O` 影响（档 0 的 `jmp` 规则加 `!compat_asm86` 条件）。

### D5 选项与 API 的承载

- `TatumOptions` 增加 `int opt_level`，零值 = 档 2（默认全择优），
  1 = `-O0`，2 = `-O1`。零值保持现状，源代码兼容，不需要调用方迁移。
- 常量放 `include/tatum/tatum.h`：`TATUM_OPT_FULL 0`、
  `TATUM_OPT_NONE 1`、`TATUM_OPT_IMM 2`。
- `CliArgs` 增加 `int opt_level`（初值 0）；`cli_parse_args()` 解析后写入，
  档 2 及以上归一为 0；`cli_run()` 赋给 `TatumOptions`。
- `LangAsmOptions` / `Asm` 增加同值字段；
  `lang_run.c` 映射；`asm_init()` 增加参数并传给两处调用。
- `CL022` 只保留「取值非法」一种含义（非数字、负数、空值、大写 `X` 等）；
  `-O0`/`-O1` 不再报错。诊断码不增不减，文案同步删除「-O0/-O1 不支持」。

### D6 非目标

- 不实现 `-Ov`、`--info`、趟数报告或多趟优化器；`-Oz` 仍拒收。
- 不修 `push dword/word <imm>` 的操作数尺寸前缀（`0x66`）
  既有缺口（ADR-0181 D6、`syntax-v0.1.md` §9.7）；
  `-O0` 只改变它的立即数宽度选择，档位矩阵不覆盖该写法。**2026-12-10 补：
  该缺口已由 TC-302 / ADR-0214 关闭汇编侧，档位矩阵仍不覆盖 `push imm` 的显式尺寸。**
- 不改 `-O1` + 8086/286 上 `jcc` 近形的 `AS204` 口径（继承
  `--branch-relax none` 的既有严格性；NASM 不做 CPU 门控）。
- 不改反汇编、对象格式语义与 `--show-config`。

## 4. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 维持 `CL022` 拒收（ADR-0091 现状） | 真实 NASM 构建脚本写 `-O0`/`-O1` 就编不动；用户已明确要求实现 |
| 接受 `-O0`/`-O1` 但继续产 `-O2` 字节 | 静默 `diff`，比拒收更危险（ADR-0091 D2 的理由仍然成立） |
| 只实现 `-O1`，`-O0` 继续拒收 | 两档的差异已完全取证，拆开只会留下第二个待办；且 `-O0` 是调试期更常用的一档 |
| 复刻 NASM 通用多趟优化器 / 趟数 | 三档之外的字节没有差异，成本换不到收益；`-Ov` 属独立项 |
| 在编码器里按 `mov`/`0xC7` 硬编码 | 违反 INV-03（指令行为由数据驱动），且同类优化将来会继续漂 |
| 把 `-O` 做成配置键 | 改配置项要同步四处（默认值、合并、文档、Golden），ADR-0091 D3 已决定不做 |

## 5. 后果

**正面**

- `-O0`/`-O1` 可直接迁移；三档字节与 NASM 3.02 可逐字节对拍。
- 新增面只有两个数据旗标与一个分支模式，复用既有松弛与形式选择。
- 默认档位零变化，既有 Golden 与产物不受影响。

**负面**

- `-O0`/`-O1` 会产生与过去不同的字节（预期内）；
  CLI 测试中「0/1 报 `CL022`」的断言必须改写。
- `-O` 与方言正交，意味着 tatum 方言也会出现三档差异，文档必须写明。
- 公共结构体 `TatumOptions` 增加一个字段；
  生成表增加一个字段，需要重新生成并跑检查脚本。
- `-O0` 的 `jcc` 短形与 `-O1` 的全近形非单调，
  容易被后来者误当 bug「修复」，需要在 ADR、设计与测试注释里钉住。

## 6. 复审触发条件

- NASM 后续改变三档边界（例如 `-O1` 恢复 `jcc` 松弛）→ 重跑级别矩阵。
- 出现 `-O0`/`-O1` 下内存寻址或其他族产生字节差的真实语料。
- 需要 `-O3`+ 与 `-O2` 区分，或需要 `-Ov`/`--info`。
- `push` 立即数的 `0x66` 缺口修掉后，把 `bits 16` 的 `push dword` 纳入矩阵。
  **2026-12-10：已修（TC-302 / ADR-0214），`tc302-*` 覆盖三模式。**

## 7. 依据与验证

- NASM 3.02（`NASM version 3.02 compiled on Jun 28 2026`）
  实测：`temp/opt/*.asm` 与 `*-O0/-O1/-O2/-Ox.bin` 级别矩阵，
  外加本轮 `temp/opt/probe*.py`（16/64 位、显式宽度、临近阈值、`-Ov`）。
- 档位旗标：`docs/comparison/nasm-architecture-analysis.md` §3。
- 既有编码口径：ADR-0031 / ADR-0032（`io`/`idz`/`iz`）、
  ADR-0036（松弛）、ADR-0094 D2（全近开关）。
- 验收：TC-301 的单元断言 + `nasm_syntax_matrix` 的 `-O0`/`-O1` 用例（两侧同档、
  判 `same`）+ 完整 Debug/Release CTest + 生成物检查与文档门禁。
