---
card_id: TC-030
title: 性能基线脚本与寄存器查找二分
level: L2
status: Done
owner: funnyddq
created: 2026-11-19
related_adr: [ADR-0029]
related_task: [P8]
related_inv: [INV-01, INV-03]
---

# TC-030 性能基线脚本与寄存器查找二分

> **定为 L2 的依据**（`change-control.md` §1）：①「生成物契约」——
> `lang_cpu_tables.h` 多出一张索引表，`gen_cpu_tables.py` 与所有
> `--check` 门禁都受影响；②「公共数据结构」——`reg_lookup` 的查找
> 语义从线性扫描改为二分，若比较器与索引序不一致会**静默误判**；
> ③「新增工具」——`tools/bench_assemble.py` 入库并写进操作文档。
> 不改产物字节、不改数据文件、不改助记符表。

## 目标

按 ADR-0029 收口 P8 的 F 组：

1. `tools/bench_assemble.py`：可复现的端到端耗时基线（不入 CTest）。
2. `reg_lookup` 改为在生成期排序的 `REG_NAME_ORDER[]` 上二分。
3. F2 按实测数据**不做**，结论写进路线图。

## 不变式

1. **产物零字节变化**：`-f bin` / `-f elf64` 输出逐字节不变，
   `nasm_diff_8086` 306 例与 `iced_check_8086` 276 例零 mismatch。
2. **查找结果等价**：对 `regs.dat` 全体名字（含大小写混写）与
   `st`/`st(i)` 之外的任意标识符，`reg_lookup` 返回的 `RegDef*`
   与线性扫描版**同一指针**。
3. **索引序与比较器一致**：`REG_NAME_ORDER` 升序由生成器保证，
   比较器 `reg_name_cmp` 做 ASCII 折叠；两者不一致即生成失败或
   测试失败，不允许静默乱序。
4. **`REGS[]` 声明序不变**：索引是额外一层，不改表本身的顺序。
5. **无运行期全局可变状态**：不引入「首次调用 qsort 再缓存」。
6. **数据文件仍是唯一出处**：新增寄存器只改 `regs.dat`。

## 改动清单

- `tools/gen_cpu_tables.py`：在 `REGS[]` 之后生成 `REG_NAME_ORDER[]`
  （`uint16_t`，按名字升序的下标），并断言名字集无大小写折叠后的
  重名（既有 `seen` 已覆盖小写唯一性）。
- `src/lang_cpu_tables.h`：重新生成（AUTOGEN）。
- `src/lang_asm.c`：新增 `reg_name_cmp`；`reg_lookup` 改二分。
- `tools/bench_assemble.py`：新建。
- `tests/unit/test_lang_asm.c`：新增「寄存器查找等价性」用例——
  `regs.dat` 里的名字全部能查到、大小写混写等价、非寄存器标识符
  返回假（`xchg al, bl` 一类既有用例已覆盖正向路径）。
- 文档：ADR-0029 与索引、`09-operations.md`（测量口径）、NFR-07、
  `07-traceability`、`development-status`、`development-log`、
  `plan/roadmap`（F 组收口）。

## 验收

- [x] `int` 200k 中位耗时改善 ≥ 15%（实测 −23.7%）。
- [x] `vec` 200k 改善同幅或更好（实测 −33.4%）。
- [x] `nasm_diff_8086` / `iced_check_8086` 零 mismatch，`golden_*` 不变。
- [x] `test_lang_asm` 全过（7980 → 7987）、Debug/Release ctest 各 232/232。
- [x] 五道文档门禁全绿（71 docs / 1103 id refs / 29 ADRs）。

## 验证记录

| 项 | 结果 |
| --- | --- |
| 基线（Release `int` 200k） | 0.744s / 0.752s |
| 改动后（Release `int` 200k） | 0.569s / 0.574s（−23.7%） |
| 基线（Release `vec` 200k） | 0.888s / 0.894s |
| 改动后（Release `vec` 200k） | 0.594s / 0.595s（−33.4%） |
| 基线 / 改动后（Release `int` 20k） | 0.087s → 0.067s（−23.0%） |
| `reg_iters`（插桩对照） | 134,250,612 → 9,750,024 |
| `test_lang_asm` | 7980 → **7987** |
| `nasm_diff_8086` / `iced_check_8086` | 306 / 276 例零 mismatch |
| Debug / Release ctest | 各 232/232 |
| 数据表 | 零改动（`insns.dat` 未动） |
| 文档门禁 | `check_docs` 71 docs / 1103 id refs / 29 ADRs；其余四道全绿 |

## 偏离与已知限制

1. 计时结论仅代表 Windows/MSVC 本机，未在 Linux/macOS 复核
   （与 NFR-01 的既有缺口同源）。
2. 基线脚本的负载是合成的，不代表真实工程的指令分布；结论只用来看
   **相对改善**，不用来宣称绝对吞吐。
3. `lang_symtab_find` 等其它查找路径未纳入本次测量。
