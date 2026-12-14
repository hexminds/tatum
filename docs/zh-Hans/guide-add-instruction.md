---
title: 新增指令开发指南
doc_id: GUIDE-INSN
version: 0.28
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-12
category: guide
source_of_truth: false
---

# 新增指令开发指南

> **性质**：操作手册，不替代强制规范。与 [`AGENTS.md`](../AGENTS.md) 冲突时，
> 以 [`AGENTS.md`](../AGENTS.md) 为准。
>
> **适用范围**：向 `tools/insns.dat` 新增或修改 x86 指令形式，
> 包括纯数据行、新操作数类型词、新编码种类；
> 也适用于寄存器表与扩展键的相关改动。
>
> **相关文档**：[`docs/design-insn-tables.md`](design-insn-tables.md)
> （三层边界与批次技术记录）、[`docs/testing.md`](testing.md)（测试策略）、
> [`docs/syntax-v0.1.md`](syntax-v0.1.md) §9（用户可见行为）、
> [`docs/development-status.md`](development-status.md)
> （当前数字与未完成事项）。

## 读者与阅读路径

| 读者 | 建议阅读 | 说明 |
| --- | --- | --- |
| 开发者 | §4、§5、§6、§7 | 按 §4 操作，§7 逐项勾选 |
| 测试人员 | §4.3、§4.6、§5.3、§7 | 重点看期望字节来源与测试矩阵 |
| AI Agent | §2、§3、§4、§5、§6、§7、§8 | 强制约束仍以 [`AGENTS.md`](../AGENTS.md) 为准 |
| 只想查编码 | §5、§6 | 数据行字段、元组换算、常见陷阱 |

下文只在明显区分读者的章节标注 `〔人工〕` 或 `〔Agent〕`；
未标注的章节对两者通用。
项目级的“角色 → 文档”索引见 [`index.md`](index.md) §1 的“按角色速查”，
本表只覆盖新增指令流程。

## 1. 目的与范围

本指南回答一个问题：**拿到一条（或一族）
新指令后，按什么顺序、用什么命令、检查哪些点，
才能把它正确、可验证地加入本项目。**

它只描述操作流程；语言行为以
[`docs/syntax-v0.1.md`](syntax-v0.1.md) 为准，
测试强制要求以 [`testing.md`](testing.md) §1.1 为准，
编码数据格式以 `tools/insns.dat` 头部注释为准。

## 2. 总策略

1. **事实先行**：编码、扩展要求、
   元组一律以本机 NASM 汇编结果、
   NASM 源码数据和 iced-x86 解码为准，不凭记忆。
2. **先定层级**：能只改数据就只改数据；
   确实需要新类型词或新编码种类时，
   才动生成器和 C 代码。
3. **测试先行**：先把 NASM 生成的期望字节写成测试，
   确认 RED，再改数据行。
4. **小批推进**：一族指令拆成可验证的子批，
   每批先跑相关测试，再跑完整回归。
5. **收尾同步**：生成物重新生成、
   规范/设计/status/log 更新、
   数字实测、提交信息带验证结果。

## 3. 前置条件与基线

- 已读 [`docs/development-status.md`](development-status.md)
  全文，以及计划中当前任务组。
- `git status` 干净；
  若有未提交改动，先确认归属，不得覆盖。
- 按 status 中的命令构建 Debug 并跑完整 ctest；
  未全绿不开始。
- 确认所加指令不在“已完成批次”中；
  以 status、log 与 git 历史为准。

## 4. 操作步骤

### 4.1 查编码事实

三路交叉，缺一不可：

1. **NASM 源码数据**（静态参考）：
   `~/github/netwide-assembler/nasm/x86/insns.dat`
2. **本机 NASM 实际汇编**（动态事实）：
   `~/AppData/Local/Programs/NASM/nasm.exe`
3. **iced-x86 解码**（第三方复核）：
   Python 包 `iced-x86`（当前 1.22.0；
   模块没有 `__version__` 属性，用 `pip show iced-x86` 查）。

需要记录的事实：

| 字段 | 例子 | 说明 |
| --- | --- | --- |
| 助记符 | `vpaddb` | 是否已有 VEX/传统形式 |
| 操作数表 | `vzx,vzx,vzx/mvzx` | 哪些操作数等宽、谁是内存 |
| map/操作码 | `0F:FC`、`0F38:38`、`0F3A:19` | 注意 0F38/0F3A |
| pp | `NP`/`66`/`F3`/`F2` | pd 常为 66，ps 常为 NP |
| W | W0/W1 | `W` 标志只表示 W=1 |
| NDS/NDD | `EVEX.NDS`/`EVEX.NDD` | NDS=第二操作数进 vvvv；NDD=第一操作数进 vvvv |
| L | `L0`/`L1`/`L2`/`LIG` | 操作数宽度不能唯一确定时强制；`LIG` 为标量形式（LL 被忽略、免 VL 门控） |
| BC | `BC2`/`BC4`/`BC8`/`BC16` | 把 `{1toN}` 的 N 作为匹配条件（同签名多行只差广播数量时必须用） |
| 修饰 | `/r`、`/s`、`+ib`、`+ib2`、`NM` | `/s` 是存储形式，目的在 ModRM.rm；`+ib2` 表示末尾连续两个 imm8 |
| 元组 | `TFV` 或 `T4/T8/T16/T32/T64` | NASM 的 fv/hv/t1s/t2 是元组类型，不是比例值 |
| 扩展键 | `avx512bw`、`avx512dq` | 按形式检查，不是按助记符 |

最小探测命令：

```sh
printf 'bits 64\nvpaddb zmm1, zmm2, zmm3\n' > temp/probe.asm
"$HOME/AppData/Local/Programs/NASM/nasm.exe" \
    -f bin -o temp/probe.bin temp/probe.asm
python -c "print(open('temp/probe.bin','rb').read().hex())"
```

NASM 探测源不需要 `cpu` 指令；
Tatum 测试源需要 `cpu <扩展>` 行。

### 4.2 判断改动层级

| 情况 | 改动位置 |
| --- | --- |
| 现有类型词 + 现有编码种类能表达 | 只改 `tools/insns.dat`（① 纯数据） |
| 需要新操作数类型词 | `tools/gen_insn_tables.py` 的 `TYPE_WORDS`（②） |
| 需要新编码种类/前缀发射 | 生成器 + `src/lang_asm.c` 的 `emit_*`（③） |
| 新寄存器类别 | `tools/regs.dat` |
| 新扩展键 | `tools/cpus.dat` |

能停在 ① 就不要进 ②/③。进入 ②/③ 时，必须同时检查所有调用方，
并在 [`docs/design-insn-tables.md`](design-insn-tables.md)
记录边界变化。

### 4.3 写测试（RED）

期望字节必须来自 NASM（独立来源），
不得用 Tatum 自身输出作为期望值。

```c
{
    const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xFC, 0xCB};
    asm_ok("cpu avx512bw\nvpaddb zmm1, zmm2, zmm3\n", w, sizeof w);
}
asm_fail("cpu avx512f\nvpaddb zmm1, zmm2, zmm3\n");  /* 扩展门控 */
```

正例至少覆盖：

- 每个新形式一次；
- xmm/ymm/zmm 三种宽度（xmm/ymm 的 EVEX 要带装饰符强制选择）；
- disp8 边界：`+N`、`+N-1`、`-N`、`-N-1`；
- 掩码 `{k}`、零合并 `{z}`；
- 广播 `{1toN}`（若有）；
- 寄存器源与内存源。

负例至少覆盖：

- `cpu` 未启用所需扩展；
- 宽度不一致、操作数数量/种类错误；
- 装饰符位置错误、`{z}` 无掩码、
  k 目的带 `{z}`、内存目的带 `{z}`；
- 广播 N 与向量宽度不符、广播词缺装饰符。

构建并运行相关测试，确认 RED：

```sh
"$CMAKE" --build build --config Debug
"$CTEST" --test-dir build -C Debug -R lang_asm --output-on-failure
```

### 4.4 加数据行

硬规则：

- 同一助记符的所有形式必须**连续**；
- **非 EVEX 形式在前，EVEX 在后**（无装饰符时优先命中 VEX）；
- 同签名但不同 kind（VEX/EVEX）
  允许并存，顺序仍按上一条；
- 新助记符可放在文件末尾的新小节，
  并写明编码事实与来源。

示例：

```text
vpaddb      vzx,vzx,vzx/mvzx EVEX.NDS.66.0F:FC/r.TFV avx512bw
vpsllw      vzx,vzx,imm8 EVEX.NDD.66.0F:71/6+ib avx512bw
extrq       xmm,imm8,imm8  SSE.66.0F:78/0+ib2  sse4a
paddb       mm,mm/m64       SSE.NP.0F:FC/r       mmx
movd        r32/m32,mm      SSE.NP.0F:7E/s       mmx
vextractf64x2 xmm/m128,zmm,imm8 EVEX.L2.W.66.0F3A:19/s+ib.T16 avx512dq
```

### 4.5 重新生成与检查

```sh
python tools/gen_insn_tables.py
python tests/check_insn_tables.py
```

**绝不手改** `src/lang_insn_tables.h`。
检查失败时改 `insns.dat` 或生成器，再重新生成；不得绕过。

### 4.6 GREEN 与全量回归

```sh
"$CTEST" --test-dir build -C Debug -R lang_asm --output-on-failure
"$CTEST" --test-dir build -C Debug --output-on-failure
"$CMAKE" --build build --config Release
"$CTEST" --test-dir build -C Release --output-on-failure
```

只要改了数据行或测试，
Debug 和 Release 都要跑；
不得只跑相关测试。直接运行单元测试二进制可看总检查数：

```sh
./build/tests/unit/Debug/test_lang_asm.exe
```

### 4.7 文档与数字

- [`docs/syntax-v0.1.md`](syntax-v0.1.md) §9.6 指令覆盖、
  §9.7 已知缺口；
- [`docs/design-insn-tables.md`](design-insn-tables.md)
  §5 追加本批实施记录；
- [`docs/development-status.md`](development-status.md) 整体重写；
- [`docs/development-log.md`](development-log.md) 追加本批条目；
- 新增 CTest 用例时：更新 `tests/test-cases.cmake`，
  重新生成 [`docs/test-cases.md`](test-cases.md)
  并运行 `python tests/gen_test_docs.py --check`；
- 运行数字只用
  [`docs/development-status.md`](development-status.md) 维护，
  并且必须由命令实测，不得凭记忆填写。

### 4.8 提交〔Agent〕

仅在获得 [`AGENTS.md`](../AGENTS.md) §9 授权时提交；
项目计划规定“每批一个独立提交”。
提交信息注明批次、
形式/测试数字与核对方式（NASM 与 iced-x86 版本）。

## 5. 编码事实速查

### 5.1 数据行字段

| 字段 | 说明 |
| --- | --- |
| 助记符 | 匹配按声明顺序，第一条完全匹配的形式胜出 |
| 操作数表 | `void` 或逗号分隔的类型词，至多 4 个 |
| 编码规格 | `VEX.`/`EVEX.`/`SSE.`/`FIXED.`/`X87.`/`GPR.`/`BR.` |
| 所需扩展 | `tools/cpus.dat` 中的键，或 `-` |

EVEX 常用组合：

- `EVEX.NDS.<pp>.<map>:<opc>/r.TFV`：三操作数、第二操作数进 vvvv；
- `EVEX.NDD.<pp>.<map>:<opc>/N+ib`：
  立即数移位/旋转，目标进 vvvv；
- `EVEX.L0/L1/L2`：操作数宽度不能唯一确定时强制 LL；
  `EVEX.LIG`：标量形式，LL 被硬件忽略，
  编码时恒 0 且不受 `avx512vl` 门控；`EVEX.BC<N>`：
  该形式只匹配 `{1toN}`（N 相同的行才可达）；
- `EVEX.NM`：该形式不接受任何装饰符；
- `/s`：存储形式，目的在 ModRM.rm，源在 ModRM.reg；
- `.T4/.T8/.T16...`：固定 disp8 比例；`.TFV`：比例随形式宽度。

### 5.2 元组换算（NASM → Tatum）

| NASM 标注 | 含义 | Tatum 写法 |
| --- | --- | --- |
| `fv` | full vector | `TFV` |
| `hv` | half vector | 按 L 逐行写 `T8`/`T16`/`T32` |
| `t1s` | one scalar element | `T4`（dword）或 `T8`（qword） |
| `t2`（extract/insert f64x2） | 128 位元组 | `T16` |
| QV/HV/OV | 固定输出宽度 | 按行写对应字面 `Tn` |

注意：`T2` 在 Tatum 中表示“比例 2”，
不是“128 位元组”；不要把 NASM 的元组类型名直接当比例值。

### 5.3 测试矩阵

| 维度 | 必测内容 |
| --- | --- |
| 正常路径 | 每个新形式至少一个正例 |
| 宽度 | xmm/ymm/zmm；xmm/ymm EVEX 需装饰符 |
| disp8 | `+N`、`+N-1`、`-N`、`-N-1` |
| 装饰符 | `{k}`、`{k}{z}`、`{1toN}`、舍入/SAE（如适用） |
| 错误路径 | 扩展门控、宽度/种类、操作数数量、装饰符位置、广播 N |
| 回归 | 原有 VEX/传统形式仍按原顺序命中 |

## 6. 常见陷阱（B2 实测）

1. **VEX 优先**：xmm/ymm 无装饰符时，
   NASM 与 Tatum 都优先选 VEX；要测 EVEX，必须加 `{k}` 等装饰符。
2. **扩展归属反直觉**：EVEX 的 `vandps/pd`、`vandnps/pd`、
   `vorps/pd`、`vxorps/pd` 属 avx512dq，不是 avx512f。
3. **元素宽度决定扩展**：`vpunpckl/h dq/qdq` 处理 dword/qword，
   属 avx512f；只有 bw/wd 属 avx512bw。
4. **元组名混淆**：extract/insert f64x2 的 NASM `t2` 是 16 字节，
   Tatum 写 `.T16`；`.T2` 是比例 2。
5. **k 目的规则**：k 目的不允许 `{z}`；
   内存目的不允许 `{z}`；
   存储形式的掩码挂在作为目的的 ModRM.rm 上。
6. **广播校验**：
   `N × 元素字节数` 必须等于形式向量宽度；
   没有向量操作数时无法推断宽度，不要强行加广播行。
7. **半宽目的歧义**：
   固定 xmm 目的在 L0/L1 间无法区分内存宽度时，
   不要用多行硬凑；先扩展形式模型，再登记指令。
8. **形式连续性**：同一助记符的形式必须连续，
   且 VEX 在前、EVEX 在后；否则生成器或匹配会出错。
9. **逐形式扩展检查**：同一助记符可混有 VEX/EVEX 等形式，
   扩展要求按形式独立检查，不能只看助记符。
10. **VL 门控**：`vzx` 类型词的 EVEX 行同时覆盖 xmm/ymm/zmm，
    但 xmm/ymm 在硬件上还要 `avx512vl`——行级 `feat` 表达不了，
    由 `enc_insn_db` 统一补检。标量形式（`EVEX.NDS.LIG...`）
    是例外，只属 `avx512f`；
    新增标量 EVEX 行必须写 `LIG` 而不是 `L0`，否则会被误判为需要 VL。
11. **广播数量要进匹配**：
    收窄转换与 `vfpclass` 的同一目的宽度会跨两个 LL，
    `xmm,m64bcst` 的 L0 与 L1 行签名一模一样。
    此时必须给每行加 `BC<N>`，
    否则靠后那行永远选不到（匹配按行序取首个类型匹配者）。写完要验反例：
    `{1to4}` 配 L2 目的必须是干净报错，不能编出错误字节。
12. **广播形式别漏登记**：dword/qword 元素的 pack/unpack
    族（如 `vpackssdw`/`vpackusdw`、
    `vpunpckl/h dq/qdq`）也有广播形式；只写 TFV 行会留下可达性缺口。
13. **VSIB（gather/scatter）的四个反直觉点**：
    - EVEX 版只有**两个**操作数，
      掩码挂在目的上（gather）或内存目的上（scatter），
      没有 AVX2 那个第三向量操作数。
    - 变址 bit4 走 `EVEX.V'`（P2 bit3），
      不是 P1 bit2——P1 bit2 是恒为 1 的固定位。
    - disp8×N 的 N 是**数据元素**字节数（`vgatherdpd` 是 8，
      尽管它的变址是 dword），与变址元素宽度无关。
    - 变址寄存器可以是 4 号（`[rax+xmm4]`），
      "rsp/r12 不能作变址" 只约束 GPR。
      类型词用 `vsibx`/`vsiby`/`vsibz`（变址宽度分别是
      xmm/ymm/zmm）；宽度组合照 SDM 表逐条登记，
      不能凭助记符名字推（`dpd/dq` 变址与目的同宽，
      `qps/qd` 变址比目的宽一档）。
14. **舍入权限是 ER 与 SAE 两类，不能互推**：
    `ER` 接受 `{rn,rd,ru,rz}-sae`，`SAE` 只接受裸 `{sae}`。
    `vaddps/vdivps/vsqrtps/vscalefps/vcvtps2dq` 是 ER，
    `vmaxps/vminps/vgetexpps/ vcvttps2dq/vcvtps2pd` 是 SAE，
    `vrangess/sd`/`vrcp14`/`vfpclass` 两者都不接受。
    不要按"同类指令应当一样"批量标；
    每族都用 NASM 实测（`probe_er.py` 一类的探测脚本）
    确认后再落标记。标记写在编码标志位（`EVEX.NDS.NP.ER.0F:58/r.TFV`），
    写到元组尾部（`.TFV.ER`）会被当成未知标志报错。
15. **打包形式的舍入只有 512 位**：
    LL 位被舍入模式占用，
    128/256 位没有空间（NASM 报 "unsupported mode decorator"）；
    并且源必须是寄存器——EVEX.b 已被舍入占用，
    不能同时广播。这两条由编码期统一校验，
    数据行只需标 `ER`/`SAE`，不要为窄宽度再拆行。
16. **装饰符挂错位置不会"自动忽略"**：
    舍入只允许目的操作数，
    广播只允许 `ModRM.rm` 的内存操作数。
    历史上挂错位置会被静默丢掉（编出无装饰符的字节），
    现在会报错；写新测试时要覆盖这一条，否则回归发现不了。
17. **VEX 行不能照抄成 EVEX 行**，有三处实测差异：
    - `vmovq xmm, xmm` 的 EVEX 形式是 **W1**（`62 e1 fe 08 7e c2`），
      VEX 版 W 被忽略、NASM 编 W0（`c5 fa 7e ca`）。
      同一助记符同一操作数形态，W 位换编码就变，别按 VEX 行抄。
    - `vmovaps/ups/apd/upd` 的 EVEX
      形式**没有广播**（"broadcast not permitted on this operand"），
      别顺手加 `m32bcst` 行。
    - `vmovd`/`vmovq`/`vmovnt*`
      的 EVEX 形式**不接受任何装饰符**，
      标 `NM`；否则会接受 NASM 拒绝的掩码写法。
18. **哪些 VEX-only 助记符该补 EVEX，要一个个问**：
    `temp/gs/vex_only.py` 的做法是把 512 位操作数模板丢给 NASM，
    看首字节是不是 `0x62`。结果是三类——EVEX 存在（补）、不存在（保持，
    如 `vaddsubps`、`vhaddps`、`vpsign*`）、
    换了助记符（`vmovdqa`→`vmovdqa32`、`vpand`→`vpandd/q`、
    `vmaskmov`→掩码传送），后两类都不该照着原名补行。
19. **「同族一致」是最容易踩的推断**：
    `vpsadbw` 的 EVEX 形式**没有掩码**（SDM
    指令列写作 `VPSADBW zmm1, zmm2, zmm3/m512`，
    无 `{k1}{z}`），而同族 `vpmullw`/`vpmaddwd` 有。
    若按同族推断不写 `NM`，就会编出 `EVEX.aaa≠0`、
    硬件不认的字节——而 NASM 会拒绝，对拍才抓得到。**判据只有一个：
    SDM 指令列里目标操作数后面有没有 `{k1}{z}`。**
20. **无广播的形式，内存操作数必须整宽**：BW 类（`vpabsb/w`、
    `vpmaddwd`、`vpmullw/hw/huw`、`vpsadbw`）
    的 EVEX 行只登记 `m512`/`m512bcst`，
    写 `dword [rax+64]` 报 `operand size mismatch`。
    这类助记符不能靠"省字节"给宽度前缀留余地。
21. **「broadcast not permitted」
    可能是参数个数不对**：
    探测 `vshufps zmm1, zmm2, dword [rax]{1to16}`（漏写末位 imm8）
    会得到这条报错，补上 imm8 后同样的广播就合法了。
    判广播有无必须按**真实参数个数**书写，否则整族会被误判成「无广播」。
22. **整向量字节移位没有掩码**：
    `vpslldq`/`vpsrldq` 的 EVEX 形式是 `NDD.NM`（SDM 指令列无 `{k1}{z}`）。
    漏写 `NDD` 更隐蔽——目的会丢掉 vvvv，
    字节变成 `62 f1 7d ..` 而 NASM 是 `62 f1 75 ..`。
23. **广播行在 NDD 形态下是三操作数**：`vzx,m32bcst,imm8`。
    写成 `vzx,vzx,m32bcst,imm8` 不会报错，
    而是因子数不符被静默跳过，表现为「NASM 接受、我们拒绝」。
    NDS 形态（`vshufps`/`vpternlogd`/ `valignd`）
    才是四操作数 `vzx,vzx,m32bcst,imm8`。
24. **元组选错，disp8 压缩整体偏一档**：
    `dword` 广播配 `T4`（`[rax+64]{1to16}` → `10`），
    `qword` 广播配 `T8` +
    `W`（`[rax+64]{1to8}` → `08`）。
    选错时字节数对不上但指令"看着对"，靠对拍逐字节比对才暴露。
25. **源窄于目的时，元组按「源元素宽度」选**：
    `vpmovsxbw`/`vpmovsxwd`/ `vpmovsxdq` 都是 `T8/T16/T32`，
    而 `vpmovsxbd`/`vpmovsxwq` 是 `T4/T8/T16`、
    `vpmovsxbq` 是 `T2/T4/T8`。
    同一个 `[rax+64]` 因此落在 `02`/`04`/`08` 三个不同 disp8 上。
    拿目的宽度算会全错，且「bw 和 wd 目的都是 512 位」
    这种表面相似会让人以为刻度相同。
26. **半宽源形式不会自动推导**：
    `vpmovsxbw zmm1, ymm2` 合法但 `vpmovsxbw zmm1, zmm2` 拒绝，
    因为模式表按字面寄存器宽度匹配。
    登记时必须把三档源宽度逐行写出来（bw/wd/dq 系 xmm/xmm/ymm，
    bd/bq/wq 系 xmm/xmm/xmm），不能指望「目的一半」的规则替生成器算。
27. **ISA 归属也要逐条查 SDM，不能按族推**：
    `vpmovsx`/`vpmovzx` 十二个助记符里只有
    `VPMOVSXBW`/`VPMOVZXBW` 要 `avx512bw`，
    看似"更宽" 的 `VPMOVSXWD`/`VPMOVSXDQ` 反而只要 `avx512f`。
    可用的判据是**目的元素粒度**：
    目的产生 word 才需要 BW 的字级元素支持。
    同族推断在这里会同时错两边（把 F 的标成 BW、把 BW 的漏成 F）。
28. **「无掩码」不等于「不接受任何装饰符」**：
    `vcomiss`/`vucomiss`/ `vcomisd`/`vucomisd`
    的结果写 EFLAGS 所以没有掩码，但 AVX-512 给它们加了 `{sae}`。
    此前的 `NM` 旗标把掩码与舍入合成一个开关，遇到这种「无掩码但可 `{sae}`」
    的组合就无处表达，只能把 `NM` 拆成「只禁掩码与广播」，
    舍入交回 `ER`/`SAE`。判据仍是 SDM 指令列：
    目标操作数后面没有 `{k1}{z}` 就标 `NM`，有 `{sae}` 就标 `SAE`，两者可以并存。
29. **门控断言可以直接写 feature 名**：
    `cpu` 指令走 `cpu_isa_lookup`，
    接受 `avx512f`/`avx512bw` 这类名，
    且掩码是累进的（`avx512bw` 含 `avx512f`）。于是「有 F 无 BW」
    的探针就是 `cpu avx512f`，`cpu avx512bw` 则用来验证累进关系。
    比拿具体 CPU 型号试更精确——型号表里没有「有 F 无 BW」的处理器。
30. **舍入权限不能按族推，要看这一步是否可能丢精度**：
    `vcvt*` 八个助记符里，`vcvtss2sd`（精度保持）
    与 `vcvttss2si`/`vcvttsd2si`（纯截断）
    只收裸 `{sae}`；`vcvtsd2ss`、`vcvtss2si`、
    `vcvtsd2si`、`vcvtsi2ss`、
    `vcvtsi2sd` 只收 `{rn,rd,ru,rz}-sae`。
    同一个前缀的族里 SAE 与 ER 各占一半，且错向是双向的（把 SAE 写成 ER、
    把 ER 写成 SAE 都会静默编出不同字节）。判据：
    结果精度可能下降或需要选择舍入方向 → ER；只抑制异常、舍入方式唯一 → SAE。
31. **对拍用例必须写全操作数、写明内存尺寸**：
    NASM 收 NDS 的两操作数简写（`vcvtss2sd xmm1, xmm2`，
    目的兼作 vvvv 源），
    也允许 `[rax]` 在 m32/m64 双形式下默认取小的；
    Tatum 两者都要求显式（写全三操作数、标 `dword`/`qword`）。
    这类差异表现为「NASM 通过、Tatum 报错」，
    很容易被误判成实现 bug——先看是不是简写或省了尺寸修饰。

32. **独立装饰符组不限最后一段**：
    带立即数的指令 NASM 把 `{sae}` 写在 imm8
    **之前**（`vcmpps k1, zmm2, zmm3, {sae}, 0`），
    若解析器只把「最后一段」当独立装饰符组，
    就会把它当成第五个操作数报 `too many operands`，
    表现为「NASM 通过、Tatum 报错」。
    应按顺序找第一个以 `{` 开头的段，摘下后前移其余操作数；
    同时防住两个独立组并存的写法。测试时三种位置（imm8 前、
    尾部独立、挂目的）都该覆盖，字节必须相同。
33. **同助记符的 VEX 与 EVEX 形式可能靠目的寄存器类区分**：
    `vcmpps` 的 VEX 目的是 xmm/ymm、
    EVEX 目的是掩码寄存器 `k`，
    两种形式共存天然不歧义，不需要 `BC<N>` 那类匹配约束。
    反之若两者目的类型相同（如收窄转换的广播行），
    才必须用 `BC<N>` 指定广播数量。
34. **谓词/掩码类指令先确认「结果写到哪」**：
    `vcmpps/pd`、`vcmpss/sd` 的 EVEX 结果写进掩码寄存器，
    `{k2}` 是**合并掩码**，所以 `{z}` 必须拒绝；
    而谓词依旧是 `imm8`，不是操作码扩展。凭「新形态」
    猜成「谓词换成操作码扩展」
    会写错编码表——换成操作码扩展的是 `VPCMP*`。
    SDM 里 `{sae}` 与广播争夺同一个 EVEX.b，
    因此带 `{sae}` 的形式一律要求寄存器源，广播行不必单独加判据。

35. **混合 VEX/EVEX 助记符的扩展门控必须逐形式做**：
    FMA 的 VEX 行要 `fma`、EVEX 行只要 `avx512f`，
    而 `avx512f` 的能力闭包父级是 `avx2`、
    **不含 `fma`**。两处都曾出错：
    `dispatch_insn` 拿首个形式的 `feat` 做助记符级前置拦截（把同助记符其它形式一并封死）；
    `enc_insn_db` 的形式循环
    `if (!cpu_has(...)) return false;` 立即返回（第一条 VEX 行就断了匹配链）。
    正确做法是记缺口继续试，全部形式试完仍无命中才用最靠前的缺口出诊断。
    **验证手法**：同一族必须在 `fma`、`avx512f`、
    `avx512vl` 三个 cpu 下各测一次，
    只测 `skylake-avx512`（同时含三者的超集）会完全掩盖这类缺陷。
36. **CPU 门控的期望值要看「哪条形式能过」而不是「最宽的形式能过」**：
    `cpu avx512f` 下 `vfmadd132ps xmm1, xmm2, xmm3`
    被拒是**正确**的——VEX 形式要 `fma`（闭包不含）、
    EVEX 形式要 `avx512vl`，两条都走不通。
    同一助记符在 `cpu fma` 与 `cpu avx512f`
    下选中的形式可能不同（前者 VEX `c4 ..`、
    后者 EVEX `62 ..`），单元测试里同一条汇编的期望字节因此**不唯一**，
    写测试时按 cpu 分别取字节，别用一份固定数组。
37. **同构指令族优先用 `$group` 压，但算术替换只有单步**：
    FMA 的 156 个形式压成 62 行（12 个 `$group` 声明 + 30 行模板）。
    `{p}` 支持 `{p+8}`/`{p//8}` 这类单步替换，
    够表达 132/213/231 三序的操作码偏移与 ps/pd 的 `W` 差异；
    但 **ss/sd 是 ps/pd 的操作码
    +1** 且 `addsub`/`subadd` 无标量，
    只能各开一组。生成脚本首轮给标量组沿用了 ps 的操作码，
    对拍 30 条 DIFF 才发现——**别按「同形同码」
    推，逐个用 NASM 核实**。
38. **存储形式（`/s`）的舍入/SAE 装饰符，
    落点与取值位不是同一个**（D2 实测，缺陷已修，
    登记 BUG-010）：`vcvtps2ph` 的目的在 ModRM.rm、
    被转换的源在 ModRM.reg，
    而 NASM 只接受把 `{sae}` 写成 imm8 之前的独立组，
    解析期摘下后落到目的位（ops[0]）；
    编码期若只看 `ops[reg_idx]` 就会把 `EVEX.b`
    **静默丢掉**（`62 f3 7d 48` 应为 `62 f3 7d 18`）。
    现在位置校验与取值都按「被舍入的数据操作数」（`reg` 位优先、
    否则目的位），寄存器源判据也按真实数据操作数取。
    **加这类指令时把「存储 + 舍入」
    的寄存器目的与内存目的两种写法都跑一遍**，只测寄存器目的会漏掉另一半。
39. **本实现没有 `oword`/`yword`/`zword` 尺寸前缀**。
    128/256 位内存操作数直接写 `[rax]`，宽度由命中的形式决定；
    写 `oword [rax]` 会被当成「表达式后跟 `[`」
    报 `unexpected token '[' after expression`。
    写测试与对拍脚本时注意：NASM 侧可以用 `oword`/`yword`，
    但**同一条文本要喂给两侧**时只能用 `[rax]`；
    也因此无法用前缀构造「内存宽度不匹配」
    的负例——那类反例得靠 64 位前缀（`qword`）或源/目的寄存器宽度来造。
40. **转换类的 `hvm` 元组按「窄的一侧」取，不是按向量宽度**：
    F16C 的 `vcvtph2ps` 按**源**宽（T8/T16/T32），
    `vcvtps2ph` 按**目的**宽（同样 T8/T16/T32）。
    于是 `[rax+8]` 与 `[rax+16]` 会在不同宽度下落进同一个 disp8（`01`）。
    判据是「窄的那一侧的元素数 × 元素字节数」，
    与助记符的方向无关，只能用 NASM 的 disp8 反推核对。
41. **一条扩展键可以要求两条分支同时具备**（D3 新增的机制）。
    数据侧两种写法：`cpus.dat` 的 `parent` 列写逗号（`vaes` = `avx,aes`，
    生成器按 DAG 求闭包），
    `insns.dat` 的 `feat` 列写 `a+b`（`vaes+avx512f`，
    生成器按位或输出，`cpu_has` 的
    `(mask & feat) == feat` 即给出位与语义）。
    **别为组合另造新键**：`vaes512` 之类会凭空多出一个用户可见的 cpu 名。
42. **不是所有新助记符都有全部宽度**。
    VAES 的 `vaesimc`/ `vaeskeygenassist` 只有 VEX.128（vvvv 保留、
    无 256/EVEX），加行前先去 iced-x86 的 `Code`
    表核对变体名（`VEX_VAESIMC_XMM_*`），不要按「同族都有三档」推断。
43. **EVEX 前缀不等于可以使用装饰符**。
    VAES 的 EVEX 形式占 4 字节前缀却完全不支持
    `{k}{z}`/广播/SAE（SDM 操作数表无 `{k1}{z}`，
    NASM 与 iced 都拒绝），数据行必须标 `NM`；
    漏标会让 `{k1}` 被静默接受并编出非法编码。
    判据是**SDM 操作数表有没有 `{k1}{z}`**，
    不是「有没有 EVEX 前缀」。同理 intel 型号表的门控不能照抄
    NASM 数据（NASM 把 VEX.128 VAES 标成只要 AVX）。

44. **新角色要同时定义「谁进 vvvv」和「rm 取哪一位」**：
    BMI2 的 `bzhi`/`sarx`/`shlx`/`shrx` 是 `dest, rm源, vvvv源`，
    vvvv 取第三操作数、rm 取第二。
    只把 vvvv 改成 `ops[2]` 而 rm 仍取「最后一个非立即数」，
    会编出 `bzhi eax, ebx, ecx` = `c4 e2 78 f5 c1`（vvvv 为保留值、
    rm=ecx）——不报错、语义全错。为此新增 `NDS3` 角色，并把「恰三操作数、
    无 `/s` 与 `+ib`」写进生成器校验。另记两点：
    NASM 数据里的 `*` 标记才是「进 vvvv」
    的位（`MULX` 标 `vex.ndd` 但 `*` 在第二操作数，
    故 Tatum 侧对应 `NDS`，写 `NDD` 会把 dest1 塞进 vvvv）；
    新角色还要进 `FLAGS` 白名单，否则生成器直接报 `unknown encoding flag`。

45. **末尾立即数的个数由 `+ib`/`+ib2` 声明，
    `ib` 是计数不是布尔**：
    SSE4a 的 `extrq`/`insertq` 在 ModRM 之后连续两个 imm8，
    所以 `InsnForm.ib` 从布尔改成计数（0/1/2），
    发射走 `emit_trailing_imm8` 循环、
    按操作数书写顺序逐字节发出，「最后一个非 imm8 操作数」
    的索引一律写成 `nops-1-ib`。改动时两处容易漏：
    ① 生成器的**输出模板**（原先写 `1 if f.ib else 0`，
    会把 2 压回 1，数据侧看着对、字节只发出一个立即数，报的却是「汇编失败」）；
    ② `insn_imm_selectable` 要逐个检查末尾每个 imm8 的 `strict` 宽度，
    只查最后一个会放过 `strict dword 5, 6`。
    顺序也有语义：两个字节必须按书写顺序发出，写反不报错但语义全错。
46. **同一助记符的形式必须连续，新批次的同名行要「插队」
    不能「追加」**：MMX 与 xmm 重名 55
    个助记符（`movd`/`movq`/`paddb`/…），
    若照惯例把新批次整段追加到 `insns.dat` 末尾，
    生成器会报 `forms of 'movd' must be consecutive`。
    正确做法是把每条 MMX
    行插到该助记符**最后一条既有形式之后**（脚本按「助记符 → 最后一行下标」
    一次插完），只有本批独有的助记符才留在末尾小节。
    别为了省事把既有 xmm 行搬走——形式顺序改变会影响匹配优先级与诊断文案。
47. **宽度 0 的编码域不止掩码寄存器**：
    `mm0`–`mm7` 与 `k0`–`k7` 都是「宽度 0 / 编码 0..7」，
    而原先 `width == 0` 就是 k 的判据（VEX/EVEX 的 `kreg_rm` 检查、
    `OPK_KREG` 匹配、EVEX 目的 `{z}` 检查三处）。
    新增 mm 类时给 `RegDef` 加 `mmx` 标志并在三处补 `!mmx`，
    否则 `kmovb k1, mm0` 会静默编成
    `kmovb k1, k0` —— 又是一类「看着对、语义全错」
    的字节。同理，新增任何宽度 0 的寄存器类都要先问「它会被谁误认成掩码」。
48. **位宽是编码期状态，不是数据行属性**：`bits 16` 让「默认操作数 16 位、
    16 位操作数不发 `0x66`」成立，
    于是所有把前缀烘死在字节串里的 `FIXED` 行都会翻面——`cbw`
    的 `66 98` 在 16 位模式必须变成 `98`。
    遇到「该形式是不是 16 位操作数」的问题，
    用 `FIXED.o16.*` / `FIXED.o32.*` 声明，
    不要按 64 位模式的字节写死。同理，立即数长度随位宽变化的形式（`push imm` 在 16 位是 `68 iw`、
    64 位是 `68 id`）必须分成 `GPR.B16.*` 与
    `GPR.B64.*` 两行——一行两模式必错其一。反过来，**「除 64 位以外都合法」
    的行为用 `FIXED.n64.*`**：
    段寄存器的 `push es`/`pop es`/`push cs` 等七条自 8086 起可用、
    64 位整族取消，`m64` 表达不了这个方向（它是「仅 64 位」），
    `B16` 又会在 `bits 32` 落地后把合法写法拒掉（ADR-0014）。
49. **16 位寻址的 `mod=00,rm=110` 不是 `[bp]`**：
    它表示 disp16 绝对地址，
    因此 `[bp]` 必须编成 `mod=01` + `disp8=0`（`8B 46 00`）。
    但**只有** `[bp]` 单寄存器有这个例外：
    `[bp+si]`/`[bp+di]` 的 `mod=00` 完全合法（`8B 02`/`8B 03`）。
    把「bp 参与就要位移」当成规则会多写两个字节，NASM 对拍能立刻发现。
50. **段寄存器的宽度是 2，但它不是通用寄存器**：
    `es`/`cs`/`ss`/`ds` 与 `ax` 同宽同编号域之外，
    必须靠 `RegDef.sreg` 区分，并在三处连带处理：
    `reg_is_gpr` 排除它（否则 `mov es, ax` 会被当成 GPR 对 GPR）、
    `sreg` 类型词匹配时把共享宽度 `*gw` 置 2（否则
    `mov ax, es` 这种「两边都不提供宽度」
    的形式报 `operand sizerequired`）、
    `slice_index_reg`/`slice_has_reg` 认它（否则 `[es]` 被当符号，
    报 `undefined symbol 'es'` 而不是「地址寄存器非法」）。

## 7. 手动开发检查清单〔人工〕

加指令前：

- [ ] 基线干净且 Debug 全绿
- [ ] 已用 NASM 源码 + 本机 NASM + iced 确认编码、
  W、pp、map、元组、扩展键
- [ ] 已确认同助记符现有形式及其顺序
- [ ] 已判断是 ①/②/③ 哪一层

加指令时：

- [ ] 先写测试，确认 RED
- [ ] 正例字节来自 NASM，不是 Tatum
- [ ] 覆盖三种宽度 + disp8 边界 + 装饰符
- [ ]
  负例覆盖门控/宽度/装饰符/操作数数量/广播 N
- [ ] 数据行连续且 VEX 在前、EVEX 在后
- [ ] 重新生成并 `check_insn_tables.py` 通过

完成后：

- [ ] `test_lang_asm` GREEN
- [ ] Debug/Release 完整 ctest 全绿
- [ ] 无新增编译警告
- [ ] 文档/status/log 已同步
- [ ] 数字实测
- [ ] `git diff` 无无关改动

## 8. AI 协作方式〔Agent〕

用户说“加 XXX 指令”时，按以下顺序协作：

1. 先给出编码事实表与依据（NASM 源码、
   本机 NASM、iced 解码）；
2. 判断改动层级，给出数据行草案；
3. 先生成测试（RED），用户确认后再落数据行；
4. 跑 GREEN、全量回归、文档检查；
5. 输出可提交的 diff 摘要与测试报告。

用户手动开发时，AI 可只做事实核对、
测试生成与 diff 复核，
不替代用户改代码；用户提供 diff 或失败日志后，
按本指南逐项检查。

## 9. 参考

- [`AGENTS.md`](../AGENTS.md) §2–§3（任务前必做与硬约束）、
  §9（提交）
- [`docs/design-insn-tables.md`](design-insn-tables.md)
  §2（三层边界）、§5（批次记录）
- [`docs/testing.md`](testing.md) §7（新增测试要求）
- [`docs/syntax-v0.1.md`](syntax-v0.1.md)
  §9.6/§9.7（指令覆盖与已知缺口）
