# 硬件写入宽度探针（`8C` 的内存目的）

回答的问题：`8C /r` 往内存写几个字节？`66` 与 `REX.W` 是否改变它？

做法：`ml64` 用 `db` 发**原始字节**（绕开汇编器自己的判断），C 侧把目的
缓冲区填满 `0xFF`，执行后读回。这是唯一不依赖任何解码器/汇编器口径的
取证方式——ADR-0054 §9 的 0.5 条把它放在判据层级的第一位。

## 结论（2026-11-20，`ml64 14.51.36260.0`，Windows x64）

| 字节 | 目的 | 执行后前 8 字节 |
| --- | --- | --- |
| `8C 00` | `[rcx]` | `2B 00 FF FF FF FF FF FF` |
| `66 8C 00` | `[rcx]` | `2B 00 FF FF FF FF FF FF` |
| `48 8C 00` | `[rcx]` | `2B 00 FF FF FF FF FF FF` |
| `8C C0` | `eax`（RAX 预置全 F） | `00 00 00 00 00 00 00 2B` |
| `66 8C C0` | `ax` | `FF FF FF FF FF FF 00 2B` |
| `48 8C C0` | `rax` | `00 00 00 00 00 00 00 2B` |

即**寄存器目的按操作数尺寸写 16/32/64 位，内存目的恒写 2 字节**。

## 重跑

在 VS 2026 已安装的机器上（PowerShell；`cl` 需要 `INCLUDE` / `LIB`，
这里显式给出，避免依赖 `vcvars64.bat`）：

```powershell
$msvc = "C:\Program Files\Microsoft Visual Studio\18\Enterprise\VC\Tools\MSVC\14.51.36231"
$sdk  = "C:\Program Files (x86)\Windows Kits\10"
$sdkv = "10.0.26100.0"
$env:INCLUDE = "$msvc\include;$sdk\Include\$sdkv\ucrt;$sdk\Include\$sdkv\um;$sdk\Include\$sdkv\shared"
$env:LIB     = "$msvc\lib\x64;$sdk\Lib\$sdkv\ucrt\x64;$sdk\Lib\$sdkv\um\x64"
$env:PATH    = "$msvc\bin\Hostx64\x64;$env:PATH"
$out = "temp\probes\hw"          # 产物不进仓库
New-Item -ItemType Directory -Force $out | Out-Null
Copy-Item tools\probes\hw\sreg_mem_width.* $out
Set-Location $out
ml64 /c /nologo sreg_mem_width.asm
cl /nologo /W3 sreg_mem_width.c sreg_mem_width.obj /Fe:hw.exe
.\hw.exe
```

Git Bash 下手敲 `ml64` 仍要 `MSYS2_ARG_CONV_EXCL='*'`（见上层 README）。

## 背景

这条探针直接推翻了两个旧判断：

1. ADR-0018 §1.2 的「`8C 00` 写 4 字节」——依据是 iced 的 `Code` 名
   `MOV_rm32_Sreg`，而同一实现的 `memory_size` 一直是 2，只是没读。
2. 由此得出的「NASM 的内存 `8C` 漏 `66` 是缺陷」——它不漏也是对的，
   两种编码在硬件上等价。

现行数据行（`tools/insns.dat`）是 `r32/m16,sreg` / `r64/m16,sreg`，
与 `8E` 侧同构；`mov dword/qword [rax], es` 报宽度错误（TC-068 / BUG-023）。
