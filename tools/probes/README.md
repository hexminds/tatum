# 取证探针（tools/probes）

本目录收的是**已经发表过的对比结论背后的取证脚本**，不是产品代码、不进
CTest。它们存在的唯一理由：让 `docs/comparison/` 里的数字和判定可以被人
重跑一遍，而不是只能相信文字。

| 脚本 | 支撑的结论 | 对应文档 |
| --- | --- | --- |
| `masm_probe.py` | MASM 什么时候拒收、什么时候自己猜宽度（读 COFF `.text$mn` 原始字节） | `docs/comparison/masm-matching-model-2026-11.md` |
| `threeway_insn.py` | MASM / NASM / tatum 在同一批语句上的字节差异 | 同上 §5 |
| `insn_overlap_dryrun.py` | **被否证**的静态交集模型（632 / 379 对那两个数字的来源） | `docs/adr/0054-match-select-encode-layering.md` §9 |
| `hw/sreg_mem_width.{asm,c}` | `8C` 的内存目的**恒写 2 字节**（`66`/`REX.W` 只改寄存器侧）——推翻了 ADR-0018 §1.2 的旧判断 | `docs/adr/0018-mov-sreg-operand-width.md` §1.4 |
| `nasm_passes/run.py` | NASM 每个源都是 5 遍（`1+2+2`），`-Ox` 遇可优化前向跳转可跑到 2004 遍；「重复展开」占全量耗时 5%–73% 取决于 pp 轻重，物化（`-E`+`-a`）只在 pp 贵时（1.8–2.5×）划算 | `docs/comparison/nasm-architecture-analysis.md` §3.1 |
| `nasm_passes/pass_model.py` | 遍数下限是 4 遍（`-f bin` 5 遍）而不是「固定 2 趟」；`-Ox` 级联每遍只吃一级收缩（n 组 → `1+(n+1)+2`）；`%assign`/`%if` 的 `$` 与 `__?PASS?__` 证明展开结果不是源的纯函数，故不能物化复用 | 同上 §3.1.1、§3.1.2 |
| `audit_insn_coverage.py` | NASM 3.02 手册 Appendix F 候选全集的覆盖审计；`--check` 与归档报告逐字节比对 | `docs/comparison/nasm-insn-coverage-audit-2026-11.md`、ADR-0115 |
| `insn_census.py` | 以 NASM 3.02 `x86/insns.dat` 的助记符为全集，在 bits 16/32/64 下逐字节对拍；能发现「未知无操作数助记符被当标签、输出 0 字节」 | `docs/comparison/insn-coverage-census-2026-12.md`、TC-273…TC-279 |

`hw/` 与其它脚本不同：它不是查第三方工具，而是**执行硬件**（`ml64` 发原始
字节 + C 侧填 `0xFF` 读回）。行为事实类的问题（写几个字节、置不置高位）
优先用它，见 ADR-0054 §9 的 0.5 条判据层级。重跑方式见 `hw/README.md`。

## 约定

- **只读仓库内的数据**（`tools/insns.dat`、`tools/gen_insn_tables.py`），
  写只写 `temp/probes/`（已被 `.gitignore` 忽略）。
- **不参与构建与门禁**。探针里出现的判定若要长期生效，必须按
  ADR-0008 开卡、落进 `tests/`，不能靠「跑一下探针」当回归。
- `insn_overlap_dryrun.py` 是**反例留档**：它算出的「可合一对」在实测下
  既误报又漏报，**不要**据此实现生成器校验。

## 依赖

- `ml64.exe`（VS 2026 自带，默认 `VC/Tools/MSVC/14.51.36231/bin/Hostx64/x64/`），
  可用环境变量 `MASM_ML64` 覆盖。
- NASM 3.02（默认 `~/AppData/Local/Programs/NASM/nasm.exe`），`NASM_EXE` 覆盖。
- 已构建的 `tatum`（默认 `build/bin/Release/tatum.exe`），`TATUM` 覆盖。

Windows 上用 Git Bash 手敲 `ml64` 时必须 `MSYS2_ARG_CONV_EXCL='*'`，否则
`/c` 会被 MSYS 改写成 `C:/`，报 `fatal error A1000:cannot open file : C:/`；
脚本走 `subprocess` 传参，不受这条影响。
