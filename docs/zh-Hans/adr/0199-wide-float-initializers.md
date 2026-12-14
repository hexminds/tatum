---
title: dt/do 的 80/128 位浮点初值
adr_id: ADR-0199
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-03
source_of_truth: false
---

# ADR-0199 dt/do 的 80/128 位浮点初值

- **状态**：Accepted（2026-12-03 用户要求补上 TC-279 登记的浮点缺口）
- **日期**：2026-12-03
- **影响范围**：`src/lang_wide_float.c`（新增）、`src/lang_asm_data.c`、
  `src/lang_asm_internal.h`、`src/CMakeLists.txt`、`src/diag_codes.def`、
  `docs/syntax-v0.1.md`、`docs/diagnostics.md`（生成）、`tests/`、`docs/`
- **相关**：ADR-0198 D5（登记缺口）、ADR-0074（NASM 方言判据）、
  ADR-0031 D6（节对齐）、INV-01/03/08

## 1. 背景

ADR-0198 D5 把 `dt/do` 的 80/128 位浮点初值登记为缺口，
`dt 1.0` 报 `AS276`。缺口的原因是现有 `eval_float_bits` 只覆盖 1/2/4/8 字节，
而用 `strtod`/`long double` 近似会在 Windows（`long double` 仅 53 位）
与 NASM 产生静默字节差，违反 INV-08。

NASM 3.02 实测（2026-12-03）给出了明确的接受面与字节：

| 源码 | NASM 字节 |
| --- | --- |
| `dt 0.1` | `cd cc cc cc cc cc cc cc fb 3f` |
| `dt 1e-3` | `3b df 4f 8d 97 6e 12 83 f5 3f` |
| `dt 1.0` | `00 … 00 80 ff 3f` |
| `dt 1e4933` | `00 … 00 80 ff 7f`（Inf） |
| `dt 1e-4950` | `03 00 … 00`（舍入到次正规） |
| `do 0.1` | `9a 99 … 99 fb 3f` |
| `do 1e-3` | `62 10 58 39 b4 c8 76 be 9f 1a 2f dd 24 06 f5 3f` |
| `do 1e4933` | `00 … 00 ff 7f`（Inf） |
| `dt/do -0.0` | 保留符号位 |

另发现 NASM 缺陷：对超过最大有限值、按 IEEE 应舍入为 Inf 的十进制字面量（如 `dt 2e4932`、
`do 2e4932`），NASM 3.02 写出 `exp=0x7FFF` 加非规范尾数的 NaN 形状，
而不是 Inf；`dt 1e4933` 又恰好写对。本仓按 IEEE 写 Inf，
登记进 `.ai/nasm-bugs.md`（BUG-052）并在矩阵中标 `diff:`。

## 2. 决策

### D1 新增独立模块做任意精度转换

新增 `src/lang_wide_float.c`，导出：

```c
bool lang_wide_float_bits(const char *text, int width, bool neg,
                          uint64_t *lo, uint64_t *hi);
```

`width` 只接受 10/16；内部用 uint32 limb 的任意精度整数（乘小整数、
×5^E、左移、移位比较/减法、逐位除法），只依赖 C11 标准库。
解析失败返回 false，调用方报既有 `AS254`。

被否决「在 `lang_asm_data.c` 内就地实现」：
与数据伪指令职责混杂，且无法独立测试舍入边界。

### D2 算法：整数精确转换 + round-half-even

1. 解析为 `M × 10^E`（十进制）或 `M × 2^B`（十六进制）。
   十进制 `N = M·5^E, D = 1`（`E≥0`）
   或 `N = M, D = 5^-E`（`E<0`），`B = E`；十六进制 `N = M, D = 1`。
2. `e = floor(log2(N/D)) + B`（位长 + 移位比较）。
3. `e > 16383` → Inf；`e < -16382` 时令 `e = -16382`（次正规）。
4. `p = 64`（80 位）或 `113`（128 位）；`k = B - e + p - 1`；
   `k ≥ 0` 时 `num = N<<k, den = D`，否则 `num = N, den = D<<(-k)`。
5. `Q,R = divmod(num, den)`；`2R > den` 或（`2R == den` 且 `Q` 奇）
   时 `Q++`（round-half-even）；`Q == 2^p` 时 `Q >>= 1, e++`，
   再判 `e > 16383` → Inf。
6. 编码：80 位 `Q < 2^63` 时 exp=0、mant=Q，否则 exp=e+16383、
   mant=Q（显式整数位）；128 位 `Q < 2^112` 时 exp=0、mant=Q，
   否则 exp=e+16383、mant=`Q & (2^112-1)`（隐式整数位）。符号位无条件写出。

### D3 长字面量截断与数量级短路

有效数字只保留前 8192 位，其余位折叠成 sticky（非零即置位）；
截断误差远小于目标格式 1 ulp，只在 `2R == den` 的平局处参与判等。
数量级短路避免病态输入：十进制阶 `E + 有效位数 - 1 > 5000` → Inf、
`< -5200` → 0；十六进制 `e > 17000` → Inf、`e < -17000` → 0。

### D4 诊断口径

- 文本解析失败：沿用 `AS254`（`floating-point constant ... cannot be
  parsed`）。
- `dy/dz` 的浮点：仍报 `AS276`，描述收窄为「没有 256/512 位浮点格式」。
- `dt/do/dy/dz` 的整数：仍报 `AS275`，行为不变。

## 3. 后果

- `dt/do` 的浮点初值逐字节对齐 NASM 3.02；
  `tc279-dt-float` /`tc279-do-float` 从 `gap` 转 `same`。
- 新增一个编译单元；构建只多链接 C11 标准库代码（INV-05 不变）。
- `AS276` 的文案变化属用户可见接口，`docs/diagnostics.md` 重新生成。
- 风险：极端长字面量（> 8192 位有效数字）
  在半单位附近可能因截断而与任意精度的理论值差 1 ulp；用 sticky 覆盖平局，并在此登记。
- 风险：`dt 2e4932` 一类溢出值与 NASM 3.02 字节不同（NASM 写非规范 NaN 形状的缺陷，
  BUG-052）；矩阵按 `diff:` 登记，不追求与缺陷一致。

## 4. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| `strtod` / `long double` 近似 | Windows 的 `long double` 只有 53 位，`dt 0.1` 低位字节与 NASM 不同，违 INV-08 |
| 只支持 double 能精确表示的值 | 拒绝面过大，`dt 0.1` 是常规用法 |
| 模仿 NASM 的 `dt 2e4932` 非规范溢出位模式 | 那是 NASM 缺陷（BUG-052）；按 IEEE 写 Inf 并登记偏离 |
| 引入第三方大数库 | 违反 INV-05（只依赖 C11 标准库）与 INV-08 |
| 在 `lang_asm_data.c` 内就地实现 | 职责混杂、难独立测试 |

## 5. 复审触发条件

- NASM 3.19+ 修正 `dt 2e4932` 的非规范溢出位模式（BUG-052），
  或改变 80/128 位舍入规则；
- 出现需要 > 8192 位有效数字的合法用例（以新增矩阵用例为准）；
- 目标平台不再提供 32 位无符号整数（C11 最低要求）。
