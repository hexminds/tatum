# bios-port —— IBM 5150 BIOS 移植与对拍

把 IBM 5150（PC/XT 前期，ROM 日期 `04/24/81`）的 MASM 源码翻译成 tatum
`lang` 前端可编译的 `.tasm`，并逐条对拍原始 ROM。两个脚本都**不进 CTest**：
输入材料是外部文件（不入库），目的是可复现地验证「真实程序能编出正确 8KB
ROM」，而不是回归门禁。回归门禁见 `tests/compare_nasm/`。

## 输入材料（自备，不入库）

| 文件 | 说明 |
| --- | --- |
| `temp/bios/PCBIOS.ASM` | BIOS 的 MASM 源码（IBM 公开的 5150 BIOS 汇编清单） |
| `temp/bios/BIOS_IBM5150_24APR81_5700051_U33.BIN` | 原始 8KB ROM 镜像，用于对拍 |
| `temp/bios/PCBIOS.TXT` | 原始清单的**差异说明**：列出 MASM/LINK 与真实 ROM 的全部已知出入（`JMP` 用 `E9` 而非 `EB xx 90`、`FFDA`–`FFEF` 应为 `FF`、`FFF0` 起 16 字节向量…）。判「谁该改」时先看它 |

默认目录为 `<repo>/temp/bios`，可用环境变量 `TATUM_BIOS_DIR` 指向别处。
`temp/` 在 `.gitignore` 内，两件材料都不提交。

## 用法

```bash
# 1. 翻译（--tatum 指到已构建的 tatum，用来两趟定位复位向量）
python tools/bios-port/masm2tatum.py --tatum temp/build-v2/bin/Debug/tatum.exe

# 2. 汇编（第 1 步已顺带做了；单独重编时务必带 -l，清单是数据区判定的依据）
temp/build-v2/bin/Debug/tatum.exe --no-config --frontend lang -f bin \
    -l temp/bios/tatum/pcbios.lst \
    -o temp/bios/tatum/pcbios.bin temp/bios/tatum/pcbios.tasm

# 3. 字节级对拍（需要 Python 包 iced-x86）
python tools/bios-port/cmp_rom.py \
    temp/bios/BIOS_IBM5150_24APR81_5700051_U33.BIN temp/bios/tatum/pcbios.bin \
    --lst temp/bios/tatum/pcbios.lst

# 4. 语义级校验（判据：只许差编码选择，不许差语义）
#    --lst 必给：靠清单把 db/dw/resb 产出的数据区排除，否则数据被当指令解码
python tools/bios-port/verify_rom.py \
    temp/bios/BIOS_IBM5150_24APR81_5700051_U33.BIN temp/bios/tatum/pcbios.bin \
    --lst temp/bios/tatum/pcbios.lst
```

`--tatum` 不可省：复位向量必须落在映像偏移 `0x1FF0`，而代码段实际长度要
汇编一趟才知道，脚本先按占位编一次拿长度、把填充量写成 `db 0xff`，再按
成品算 ROM 校验字节回填复编。**两趟都带 `-l` 刷新 `pcbios.lst`**——清单给出
哪些区间是 `db`/`dw`/`resb`，是 `verify_rom.py` 排除数据区的唯一依据；留在
上一轮的清单会让数据区落在错误地址上，把数据误判成代码差异。
`--nasm` 选项另出一份 NASM 语法版交叉汇编。

两个校验脚本分工不同，**别只看字节差**：

| 脚本 | 回答的问题 | 判据 |
| --- | --- | --- |
| `cmp_rom.py` | 字节哪里不同 | difflib 对解码流做序列比对，输出「同长异写 / 长度差」hunks，带源行 |
| `verify_rom.py` | **语义哪里不同** | 按助记符对齐后逐操作数比较，ROM 内地址按局部漂移**区间**补偿；`test`/`xchg` 等可交换指令按寄存器集合比 |

漂移（drift）指「原始偏移 − tatum 偏移」。它随地址单调不减（tatum 只会更短），
所以落在两个对齐点之间的地址（数据表、表基址）真实漂移必然在两点之间，
判据用**区间**而不是外推值——这不是人为容差，是单调性推出来的。放行的每一
条都会打印明细，`by_bracket` 计数为 0 时说明没有任何一条需要靠区间放水。

## 当前状态（2026-11-18）

- 产物 **8192 字节**，**字节和 mod 256 = 0**（`0x5150` 的 POST 会累加 8KB
  校验；此前 tatum 产物是 117，真机/模拟器会报 checksum error 拒绝启动）。
  校验字节当前为 `0x43`。
- 复位向量 `EA 5B E0 00 F0`、ROM 日期 `04/24/81` 与原始 ROM 逐字节一致；
  `FFDA`–`FFEF` 按 `PCBIOS.TXT` 的要求全 `FF`。
- 语义级校验（`--lst` 排除数据区）：原始 3901 条 / tatum 3912 条（多出的
  条数是 0xFF 填充被解码成的伪指令），对齐 3858 组 → **编码选择不同 530 组、
  语义差异 0 组**，数据区跳过 806 组（13 段 / 1663 字节）。
  **没有一条是靠内容指纹或漂移区间放行的**（`by_fingerprint`/`by_bracket`
  计数均为 0，即全部由「严格相等」判定）。
- 结构差异 **6 段**（另有 16 段落在数据区，两侧都是把数据当指令解码，无意义）：
  **全部**是 1981 年汇编器插入的 `nop`（`PCBIOS.TXT` 已说明）。此前还有 2 段
  是 `XLAT CS:表` 的等价替换，TC-012/TC-013 之后归零。
- 长度差 **33 字节**（`-27` 编码更紧 + `-6` 缺 6 个 nop）：tatum 只做分支松弛与
  `83 /r ib` 短立即数，产物比原始 ROM 更紧。这是**质量差异不是缺陷**，但会让
  数据表整体前移，因此不能靠字节相等来判对错（逐位置比对只有 747/8192 字节
  相同，全是位移造成的）。完整拆解见
  [`docs/comparison/bios-5150-port-report.md`](../../docs/comparison/bios-5150-port-report.md) §5.4。

## 已知的刻意差异

| 写法 | tatum | NASM / 原始 | 原因 |
| --- | --- | --- | --- |
| `mov bx, cx` 之类寄存器传送 | `89 CB` | `8B D9` | 方向位选择；tatum 与 NASM 一致，1981 汇编器相反 |
| `jmp` / `jcc` 近距离跳转 | 短形式 2 字节 | 原始 ROM 用 `E9`/`EB xx 90` | 分支松弛（ADR-0012 D1）；语义相同，布局因此紧 33 字节 |
| `and dx, 0x0E` 类 | `83 /4 ib`（3 字节） | `81 /4 iw`（4 字节） | tatum 选符号扩展 8 位形式 |
| `mov al, [msg]`（符号绝对地址） | ModRM 形式，多 1 字节 | `A0` moffs | ADR-0012 D5：moffs 只收常量偏移 |
| 64 位下的 `inc ax` 等 | 不选短编码 | 选 | ADR-0012 D1：短编码只在 `bits 16` 生效 |

## 已修项与遗留说明

- **BUG-018 的问题 (a)**（**已修复**，TC-015 / ADR-0015，2026-11-18）：`<标识符>:`
  曾无条件当标签定义、寄存器名也不拦，于是 `cs: xlatb` 静默编成 `D7`。现在标签
  定义处校验名字——命中寄存器表、宽度词或字面量 `st` 即报
  `label name 'cs' is a register`；`cs xlatb` 仍编 `2E D7`，段超越
  `mov ax, cs:[si]` 字节不变。
  问题 (b)「隐含内存访问指令的段超越」由 ADR-0013 / TC-012 的段前缀词解决，
  本移植脚本已改为直译 `cs xlatb`（`2E D7`，与原始 ROM 一致）。
- **BUG-016 的 32 位部分**：`bits 32` 在 tatum 里尚未实现，同类取值域问题
  推迟到 G4。
- 530 组编码差异**不追**（判据在语义层），构成如下，供以后核对：
  - **方向位 329 组**：`MOV 8A→88` 117、`MOV 8B→89` 48、`SUB 2B→29` 40、
    `XOR 32→30`/`OR 0A→08`/`ADD 03→01` 各 21……（tatum 与 NASM 一致，1981
    汇编器相反）。
  - **立即数与位移随漂移 44 组**：`MOV B8`/`BE`/`BB` 等把段内偏移当立即数，
    值随布局前移而变；`XCHG`、`SUB/CMP/TEST imm16` 同类。
  - **相对分支 136 组**：`CALL rel16` 53、`JMP rel16` 48、`JMP rel8` 14、
    `Jcc rel8` 21——目标地址已逐条核对。
  - **长度不同 21 组**（净短 27 字节）：`JMP E9→EB` 4（分支松弛）、
    `AND/CMP 81→83` 4、`MOV 8B/89/C7` 13（地址前移后 ModRM 位移域收窄）。

