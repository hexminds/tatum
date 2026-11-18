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

# 2. 汇编
temp/build-v2/bin/Debug/tatum.exe --no-config --frontend lang -f bin \
    -o temp/bios/tatum/pcbios.bin temp/bios/tatum/pcbios.tasm

# 3. 字节级对拍（需要 Python 包 iced-x86）
python tools/bios-port/cmp_rom.py \
    temp/bios/BIOS_IBM5150_24APR81_5700051_U33.BIN temp/bios/tatum/pcbios.bin \
    --lst temp/bios/tatum/pcbios.lst

# 4. 语义级校验（判据：只许差编码选择，不许差语义）
python tools/bios-port/verify_rom.py \
    temp/bios/BIOS_IBM5150_24APR81_5700051_U33.BIN temp/bios/tatum/pcbios.bin
```

`--tatum` 不可省：复位向量必须落在映像偏移 `0x1FF0`，而代码段实际长度要
汇编一趟才知道，脚本先按占位编一次拿长度、把填充量写成 `db 0xff`，再按
成品算 ROM 校验字节回填复编。`--nasm` 选项另出一份 NASM 语法版交叉汇编。

两个校验脚本分工不同，**别只看字节差**：

| 脚本 | 回答的问题 | 判据 |
| --- | --- | --- |
| `cmp_rom.py` | 字节哪里不同 | difflib 对解码流做序列比对，输出「同长异写 / 长度差」hunks，带源行 |
| `verify_rom.py` | **语义哪里不同** | 按助记符对齐后逐操作数比较，ROM 内地址按局部漂移补偿；xchg 按可交换处理 |

## 当前状态（2026-11-18）

- 产物 **8192 字节**，**字节和 mod 256 = 0**（`0x5150` 的 POST 会累加 8KB
  校验；此前 tatum 产物是 117，真机/模拟器会报 checksum error 拒绝启动）。
- 复位向量 `EA 5B E0 00 F0`、ROM 日期 `04/24/81`、`FFFF` 校验字节位与原始
  ROM 同构；未用区按 `PCBIOS.TXT` 的要求填 `0xFF`（原先填 `0x00`）。
- 语义级校验：3854 组对齐指令对中，**编码选择不同 534 组、语义差异 13 组**；
  26 段结构差异全部是 1981 年汇编器的 `EB xx 90`（短跳+NOP 填充）与数据表
  解码错位。
- 长度差 **30 字节**：tatum 只做分支松弛与 `83 /r ib` 短立即数，产物比原始
  ROM 更紧。这是**质量差异不是缺陷**，但会让数据表整体前移，因此不能靠
  字节相等来判对错，必须用 `verify_rom.py`。

## 已知的刻意差异

| 写法 | tatum | NASM / 原始 | 原因 |
| --- | --- | --- | --- |
| `mov bx, cx` 之类寄存器传送 | `89 CB` | `8B D9` | 方向位选择；tatum 与 NASM 一致，1981 汇编器相反 |
| `jmp` / `jcc` 近距离跳转 | 短形式 2 字节 | 原始 ROM 用 `E9`/`EB xx 90` | 分支松弛（ADR-0012 D1）；语义相同，布局因此紧 30 字节 |
| `and dx, 0x0E` 类 | `83 /4 ib`（3 字节） | `81 /4 iw`（4 字节） | tatum 选符号扩展 8 位形式 |
| `mov al, [msg]`（符号绝对地址） | ModRM 形式，多 1 字节 | `A0` moffs | ADR-0012 D5：moffs 只收常量偏移 |
| 64 位下的 `inc ax` 等 | 不选短编码 | 选 | ADR-0012 D1：短编码只在 `bits 16` 生效 |

## 未解决

- **BUG-016 / TC-011**：tatum 拒收 `0x8000`–`0xFFFF` 的 disp16，移植侧
  曾用 `表-0xE000` 绕过，导致 6 处表地址（`M5`/`M6`/`M7`/`M1`/`K7X`/`V1`）
  静默少 `0xE000`。修掉 tatum 后要删掉该绕法并重跑语义校验。

