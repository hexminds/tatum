---
card_id: TC-281
title: 实现 DT/DO 的 80/128 位浮点初值
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-03
confirmed: 2026-12-03
related_adr: ADR-0199（新立；ADR-0198 D5 补记）
related_task: TC-279 后续（ADR-0198 D5 登记的缺口）
related_inv: INV-01, INV-03, INV-08
---

# TC-281 实现 DT/DO 的 80/128 位浮点初值

## 目标

把 TC-279 / ADR-0198 D5 登记的缺口补上：

- `dt <float>` 写出 80 位 x87 扩展位模式（sign 1 + exp 15 + mantissa 64，
  **显式整数位**）；
- `do <float>` 写出 128 位四精度位模式（sign 1 + exp 15 + mantissa 112，
  **隐式整数位**）；
- 逐字节与 NASM 3.02 一致，覆盖十进制/十六进制字面量、round-half-even、
  次正规、溢出（Inf）与下溢（0/次正规）。
- `dy/dz` 仍无 256/512 位浮点格式，继续报 `AS276`；整数仍报 `AS275`。

## 依据（2026-12-03 实测 NASM 3.02，`nasm -f bin`）

| 源码 | 字节（小端） |
| --- | --- |
| `dt 0.0` | `00 00 00 00 00 00 00 00 00 00` |
| `dt -0.0` | `00 00 00 00 00 00 00 00 00 80`（保留符号） |
| `dt 1.0` | `00 00 00 00 00 00 00 80 ff 3f` |
| `dt 0.1` | `cd cc cc cc cc cc cc cc fb 3f` |
| `dt 1.0e-3` | `3b df 4f 8d 97 6e 12 83 f5 3f` |
| `dt 1e4932` | `cd f6 7e 5c a9 b2 2c d7 fe 7f` |
| `dt 1e4933` | `00 00 00 00 00 00 00 80 ff 7f`（Inf） |
| `dt 1e-4932` | `f0 57 93 f2 c8 47 12 26 00 00`（次正规） |
| `dt 1e-4950` | `03 00 00 00 00 00 00 00 00 00`（舍入到 3 个最小次正规单位） |
| `dt 1e-4951` | `00 … 00`（下溢到 0） |
| `dt 0x1.8p+1` | `00 00 00 00 00 00 00 c0 00 40` |
| `dt 1_000.5` | `00 00 00 00 00 00 20 fa 08 40` |
| `do 0.1` | `9a 99 … 99 fb 3f`（16 字节） |
| `do 1.0e-3` | `62 10 58 39 b4 c8 76 be 9f 1a 2f dd 24 06 f5 3f` |
| `do 1e4933` | `00 … 00 ff 7f`（Inf） |
| `do 0x1.8p+1` | `00 … 00 80 00 40` |

已知 NASM 缺陷（BUG-052）：对超过最大有限值、应舍入为 Inf 的十进制
字面量（`dt 2e4932`、`do 2e4932`），NASM 3.02 写 `exp=0x7FFF` 加非规范
尾数的 NaN 形状而不是 Inf（`dt 1e4933` 又写对）。本实现按 IEEE 写 Inf，
矩阵标 `diff:` 登记。`dy/dz` 的浮点、四个宽数据伪指令的整数仍按
NASM 拒绝面报 `AS275`/`AS276`。

## 设计方案

### 1. 改动点与文件

- `src/lang_wide_float.c`（新增）：任意精度十进制/十六进制浮点字面量 →
  80/128 位 IEEE 位模式，导出
  `bool lang_wide_float_bits(const char *text, int width, bool neg,
  uint64_t *lo, uint64_t *hi)`。
- `src/lang_asm_internal.h`：在内部 API 区声明该函数。
- `src/CMakeLists.txt`：把新文件加入 `tatum_core`。
- `src/lang_asm_data.c`：`emit_wide_data_value()` 的 `dt/do` 浮点分支改为
  调用新模块并写 10/16 字节；`dy/dz` 保持 `AS276`；整数保持 `AS275`。
- `src/diag_codes.def`：`AS276` 描述收窄为「dy/dz 没有 256/512 位浮点
  格式」；重新生成 `docs/diagnostics.md` 与 `src/diag_codes_table.h`。
- `docs/syntax-v0.1.md` §9.2：把 `dt/do` 从缺口改为已支持，写清舍入、
  溢出与下溢口径。
- `docs/adr/0199-wide-float-initializers.md`（新立）、`docs/adr/README.md`
  索引、`docs/adr/0198-wide-data-directives.md` D5 补记。
- `tests/unit/test_lang_asm.c`、`tests/compare_nasm/nasm_syntax_matrix.py`。
- `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`。

### 2. 取向

- 不走 `strtod`/`long double`：Windows 的 `long double` 只有 53 位精度，
  `dt 0.1` 的低位字节会与 NASM 不同（违 INV-08）。改用 uint32 limb 的
  任意精度整数自行完成十进制→二进制转换与舍入。
- 算法：
  1. 解析字面量为 `M × 10^E`（十进制）或 `M × 2^B`（十六进制；`0x` 与
     `$` 前缀、可选 `p` 指数、下划线一律剥除）。十进制 `N=M·5^E`、
     `D=1`（`E≥0`）或 `N=M`、`D=5^-E`（`E<0`），二进制指数 `B=E`；
     十六进制 `N=M`、`D=1`。
  2. 用位长与移位比较求 `e = floor(log2(N/D)) + B`。
  3. `e > emax(16383)` → Inf；`e < emin(-16382)` 时令 `e = emin`（次正规）。
  4. 目标精度 `p`（80 位 64、128 位 113）：`k = B - e + p - 1`；
     `num = N<<k, den = D`，或 `num = N, den = D<<(-k)`。
  5. 大整数除法得 `Q,R`；按 `2R` 与 `den` 做 round-half-even（相等时
     `Q` 奇则进位；截断产生的 sticky 视为大于半）；`Q == 2^p` 时
     `Q >>= 1, e++`，再溢出判 Inf。
  6. 编码：80 位在 `Q < 2^63` 时 exp=0、mant=Q（次正规），否则
     exp=e+16383、mant=Q（含显式整数位，Inf 为 `1<<63`）；128 位在
     `Q < 2^112` 时 exp=0、mant=Q，否则 exp=e+16383、
     mant=Q & (2^112-1)。符号位无论是否为零都写出（`-0.0` 保留符号）。
- 有效数字只保留前 8192 位，其余折叠为 sticky；截断误差远小于目标
  格式的 1 ulp，只在恰好半单位时参与判等。数量级短路：十进制阶
  `E + 有效位数 - 1 > 5000` → Inf、`< -5200` → 0；十六进制
  `e > 17000` → Inf、`e < -17000` → 0，避免病态长字面量构造巨型整数。
- 解析失败（非法文本、内存不足）返回 false，调用方沿用 `AS254`。

### 3. 兼容性与影响面

- 语言可见行为变化：`dt/do` 的浮点初值从「报错不产字节」变为「产
  10/16 字节」，属 L2，需 ADR-0199。
- `dt/do` 的字符串、空写法、整数拒绝面不变；`dy/dz` 的浮点仍报
  `AS276`；`db/dw/dd/dq` 的浮点路径（`eval_float_bits`）不动。
- `AS276` 的文案与描述收窄（用户可见诊断），需同步 `diagnostics.md`。
- 不影响既有 Golden 字节；只新增产物。

### 4. 被否决的方案与理由

- **`strtod`/`long double` 近似**：Windows 精度 53 位，`dt 0.1` 低位
  与 NASM 不同；同一份源码跨平台字节不一致（违 INV-08、INV-01）。
- **只支持 double 能精确表示的值，其余报错**：`dt 0.1` 是 NASM 的
  常规用法，拒绝面过大，等于没实现。
- **模仿 NASM 的 `dt 2e4932` 非规范溢出位模式**：那是 NASM 缺陷
  （BUG-052），按 IEEE 写 Inf 并在矩阵中登记为 `diff:`。
- **在 `lang_asm_data.c` 内就地实现大整数**：与数据伪指令职责混杂，
  且难以单独测试；拆成新编译单元。

### 5. 验证方式

- `tests/unit/test_lang_asm.c`：上表向量逐一逐字节断言；另加 `-0.0`、
  `1.5`、十六进制、`1e4932/1e4933/1e-4950/1e-4951`、超长字面量与
  `dt/do` 混合列表。
- `tests/compare_nasm/nasm_syntax_matrix.py`：`tc279-dt-float` /
  `tc279-do-float` 从 `gap:AS276` 改为 `same`；新增 `tc281-*` 边界
  （`1e4933`、`1e-4950`、`0x1.8p+1`、`-0.0`），溢出缺陷值
  `2e4932` 标 `diff:`。
- `python tests/gen_diag_codes.py --check`、`check_docs.py`、
  `gen_test_docs.py --check`、`doc_version.py --check`。
- 完整 Debug / Release ctest。

## 允许改动的文件

- `src/lang_wide_float.c`（新增）、`src/lang_asm_internal.h`、
  `src/lang_asm_data.c`、`src/CMakeLists.txt`、`src/diag_codes.def`、
  `src/diag_codes_table.h`（生成）
- `docs/syntax-v0.1.md` §9.2、`docs/diagnostics.md`（生成）
- `docs/adr/0199-wide-float-initializers.md`（新立）、`docs/adr/README.md`、
  `docs/adr/0198-wide-data-directives.md`
- `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`
- `tests/unit/test_lang_asm.c`、`tests/compare_nasm/nasm_syntax_matrix.py`
- `.ai/task-cards/TC-281-wide-float-initializers.md`

## 明确禁止

- 手改生成物；跳过文档同步。
- 用 `strtod`/`long double`/`float` 近似伪造 80/128 位位模式。
- 改 `db/dw/dd/dq` 的既有浮点路径与 Golden 字节。
- 模仿 NASM `2e4932` 的缺陷溢出位模式。

## 验收

- 上表全部向量与 NASM 3.02 逐字节一致；`-0.0` 保留符号位。
- 溢出写 Inf、下溢写 0/次正规，rc=0，不报错。
- `dy/dz` 浮点仍报 `AS276`；整数仍报 `AS275`。
- ADR-0199 与文档一致；完整 Debug/Release ctest 通过。

## 实际改动 / 偏离项

### 实际改动

| 文件 | 改动 |
| --- | --- |
| `src/lang_wide_float.c` | 新增：任意精度整数转换、round-half-even + sticky、数量级短路 |
| `src/lang_asm_internal.h` / `src/CMakeLists.txt` | 声明与编译单元接入 |
| `src/lang_asm_data.c` | `dt/do` 浮点分支接入；`dy/dz` 保持 `AS276`；整数保持 `AS275` |
| `src/diag_codes.def` | `AS276` 描述收窄为 `dy/dz` |
| `docs/syntax-v0.1.md` | §9.2 口径更新；1.83→1.84 |
| `docs/adr/0199-wide-float-initializers.md` | 新立 Accepted |
| `docs/adr/README.md` | 1.128→1.129，新增索引 |
| `docs/adr/0198...` / `0168...` | D5 / D1 补记 |
| `docs/diagnostics.md`、`src/diag_codes_table.h` | 重新生成（517 码 / 908 调用点） |
| `tests/unit/test_lang_asm.c` | 80/128 位向量、±0、次正规、溢出、十六进制 |
| `tests/compare_nasm/nasm_syntax_matrix.py` | `tc279-*-float` 转 `same`；`tc281-*` 15 条；两条缺陷值 `diff:` |

### 偏离项

1. NASM 3.02 对 `dt/do 2e4932` 写 `exp=0x7FFF` + 非规范尾数（NaN 形状）
   而不是 Inf；本仓按 IEEE 写 Inf，登记 BUG-052，矩阵标 `diff:`。
   实测 `dt 1e4000` 两端一致，此前摘要的「1e4000 缺陷」说法已更正。
2. 超过 8192 位有效数字按截断 + sticky 处理，极端构造值可能差 1 ulp；
   已在 ADR-0199 D3 登记。
3. 未新增独立 CTest 用例名；矩阵与 C 单元测试挂在既有 CTest 下。
4. 未提交：本轮无 Git 授权。
