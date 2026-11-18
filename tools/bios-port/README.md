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

默认目录为 `<repo>/temp/bios`，可用环境变量 `TATUM_BIOS_DIR` 指向别处。
`temp/` 在 `.gitignore` 内，两件材料都不提交。

## 用法

```bash
# 1. 翻译（--tatum 指到已构建的 tatum，用来两趟定位复位向量）
python tools/bios-port/masm2tatum.py --tatum temp/build-v2/bin/Debug/tatum.exe

# 2. 汇编
temp/build-v2/bin/Debug/tatum.exe --no-config --frontend lang -f bin \
    -o temp/bios/tatum/pcbios.bin temp/bios/tatum/pcbios.tasm

# 3. 与原始 ROM 逐条对拍（需要 Python 包 iced-x86）
python tools/bios-port/cmp_rom.py \
    temp/bios/BIOS_IBM5150_24APR81_5700051_U33.BIN temp/bios/tatum/pcbios.bin
```

`--tatum` 不可省：复位向量必须落在映像偏移 `0x1FF0`，而代码段实际长度要
汇编一趟才知道，脚本先编一次拿长度、再把填充量写成 `resb` 常量重编。
`--nasm` 选项另出一份 NASM 语法版用于交叉汇编。

## 当前状态（2026-11-18，ADR-0012 / TC-009 之后）

- 产物 **8192 字节**（此前 8364 字节，超 8176 上限，靠 TC-009 的短编码压下来）。
- 复位向量 `EA 5B E0 00 F0`、ROM 日期 `04/24/81` 与原始 ROM 一致。
- `cmp_rom.py` 显示代码段前 0x0900 余字节逐条同构；之后两侧都歪在数据表
  （`ASCII_TBL`、`CRT_CHAR_GEN`）里 —— 线性反汇编对数据的必然结果，不是缺陷。
- 唯一实质差异：末尾 3 字节 `FF FF FF` 变 `00 00 00`（`resb` 出零）。

## 已知的刻意差异

| 写法 | tatum | NASM / 原始 | 原因 |
| --- | --- | --- | --- |
| `xor ax, 0xFFFF` | `35 FF FF` | `35 FF FF` 之外还有更短形式 | `ibs` 值域比 NASM 窄 |
| `mov al, [msg]`（符号绝对地址） | ModRM 形式，多 1 字节 | `A0` moffs | ADR-0012 D5：moffs 只收常量偏移 |
| 64 位下的 `inc ax` 等 | 不选短编码 | 选 | ADR-0012 D1：短编码只在 `bits 16` 生效 |
