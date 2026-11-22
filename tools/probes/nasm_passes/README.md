# NASM 遍数与展开代价探针（`tools/probes/nasm_passes`）

回答三个问题：

1. **NASM 一个源要跑几遍？** 遍数是否随源码规模变化？
2. **「每遍重跑预处理器」要付多少代价？** 物化展开文本（`-E` + `-a`）到底划不划算？
3. **为什么不能只展开一次？** 遍数下限由什么决定，展开结果为什么不是源的纯函数？

前两问由 `run.py` 取证，第三问由 `pass_model.py` 取证。支撑的结论在
`docs/comparison/nasm-architecture-analysis.md` §3.1 / §3.1.1 / §3.1.2。这里是它的
取证脚本，**不进构建、不进 CTest**（见上级 README 的约定）。

## 文件

| 文件 | 作用 |
| --- | --- |
| `run.py` | 主程序：解析 `-Ov` 的遍数、量 `-E` / `-O0` / `-Ox` / `-a` 耗时，输出 markdown 表 |
| `pass_model.py` | 拆状态机：格式/档位对照、级联标度、三组「展开物不等价」实验，输出 markdown 表 |
| `gen.py` | 生成大体积源（`plain.asm` 4.5 MB / `mac.asm` 573 KB / `jumps.asm` 88 KB），只写 `temp/probes/nasm_passes/` |
| `tiny.asm` | 2 行裸指令——证明「小文件也要 5 遍」 |
| `rep.asm` | `%rep 300000`——源 43 字节、展开 3.9 MB |
| `heavy.asm` | `%rep` + `%if` + `%assign`——pp 最重的一档，全量耗时 73% 在重复展开 |

手写源是判据本身，生成源只留生成器；仓库不存 4.5 MB 的 `mov`。

## 重跑

```bash
python tools/probes/nasm_passes/run.py                 # 全部，每项 3 次取最小
python tools/probes/nasm_passes/run.py --reps 5        # 更稳，耗时约 2 分钟
python tools/probes/nasm_passes/run.py --only heavy.asm jumps.asm
python tools/probes/nasm_passes/pass_model.py          # 状态机与语义实验，秒级
python tools/probes/nasm_passes/pass_model.py --scale 1 2 4 8 16 32 64
```

`nasm.exe` 默认取 `~/AppData/Local/Programs/NASM/nasm.exe`，可用 `--nasm`
或环境变量 `NASM_EXE` 覆盖。输出里的 `-a` 消费的展开文本由脚本先用 `-E` 落盘。

## 结果（2026-11-22，NASM 3.02，Windows，min of 3）

| 源 | 源行 | 展开行 | 遍数 `-O0` | 遍数 `-Ox` | 全量 `-O0` | 全量 `-Ox` | `-E` | `-a` |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `tiny.asm` | 2 | 3 | 5 | 5 | 0.01 s | 0.01 s | 0.01 s | 0.01 s |
| `rep.asm` | 4 | 300004 | 5 | 5 | 1.50 s | 1.53 s | 0.16 s | 1.72 s |
| `heavy.asm` | 10 | 300004 | 5 | 5 | 5.1–6.9 s | 5.1–6.9 s | 0.88 s | 1.88 s |
| `plain.asm` | 300001 | 300002 | 5 | 5 | 1.80 s | 1.84 s | 0.22 s | 1.71 s |
| `mac.asm` | 60007 | 300002 | 5 | 5 | 1.64 s | 1.63 s | 0.30 s | 2.22 s |
| `jumps.asm` | 6001 | 6002 | 5 | **2004** | 0.07 s | **33.38 s** | 0.02 s | 0.06 s |

## 怎么看这几个数

- **遍数是常量**：`-O0` 下六份源一律 5 遍（`1+2+2`），两行的文件和 30 万行的
  文件没差别。`-Ov` 打印的就是这个公式，`asm/nasm.c` 的 `pass_count()` 反算。
- **`-Ox` 的重复次数可以爆掉**：`jumps.asm`（2000 组「前向 `jmp` + 130 字节填充」）
  触发 2004 遍、33.38 s；`plain.asm` / `mac.asm` / `rep.asm` / `heavy.asm`
  在 `-Ox` 下仍是 5 遍——只有存在可优化前向跳转时 `PASS_OPT` 才反复跑。
  这一档是**最坏情况**，不代表日常源，但它说明「遍数 × 重跑 pp」没有上界。
- **重复展开的占比取决于 pp 有多重**：`heavy.asm` 全量 5.1–6.9 s 对跳过展开的
  1.88 s，63%–73% 花在把同一次展开算 5 遍；`plain.asm` 只有 5%。
- **物化不普遍加速**：`-E` + `-a` 对 `heavy.asm` 是 1.8–2.5×，对 `mac.asm` 是 0.65×、
  `rep.asm` 0.80×、`plain.asm` 0.94×——`-a` 要重读一份更大的展开文本
  （`rep.asm`：43 字节 → 3.9 MB）。收益来自「少算一遍 pp」，不是「少做 I/O」。

## 遍数模型与语义实验（`pass_model.py`）

`-Ov` 打印的 `1+A+B` 可以拆开看：首位 `1` 是 `print_final_report()` 写死的字面量，
`A` 是 `PASS_OPT` 的重复次数，`B` 恒为 `STAB+FINAL`。**下限是 4 遍，不是 2 遍**
（`asm/nasm.c:1817-1832`：`PASS_FIRST → PASS_OPT` 无条件推进，只有 `PASS_OPT`
才检查 `global_offset_changed`）：

| 两行源 | `-O0` | `-Ox` |
| --- | --- | --- |
| `-f bin` | `1+2+2` = 5 | `1+2+2` = 5 |
| `-f elf64` / `win64` / `macho64` | `1+1+2` = 4 | `1+1+2` = 4 |

`-f bin` 多一遍来自 `output/outbin.c:1191`（只在非首遍定义段起始标签）。`-O` 档位
只改 `PASS_OPT` 次数：16 组「前向 jmp + 130 字节填充」上 `-O0`/`-O1` 是 5 遍
（两档都关掉 `jmp` 松弛），`-O2`/`-Ox` 是 20 遍；级联标度为 n = 1/2/4/8/16/32 →
5/6/8/12/20/36，即 `1+(n+1)+2`。

三组「展开物不是源的纯函数」的实验（真汇编 vs `-E`）：

| 源 | 真汇编 | `-E` |
| --- | --- | --- |
| `%assign off $-$$` + `db off` | `90 01` | `error: '$' not supported in preprocess-only mode` |
| `%if (here - $$) == 5` | `00 00 00 00 00 11` | `error: symbol references not supported in preprocess-only mode` |
| `%if __?PASS?__ == 2` | `AA` | `rc=0`，展开成 `db 0xBB` |

## 注意

- 计时是本机结果，`heavy.asm` 的全量耗时**跨进程**波动可达 5.1–6.9 s（同一进程内
  重复 5 次是稳的），其余各项约 ±0.05 s；小文件（`tiny.asm`）的数只用来证明
  「遍数为常量」，不要拿来比快慢。
- `run.py` 的遍数表**全部是 `-f bin`**，所以那一列是 5 遍；ELF/COFF/Mach-O 的下限是
  4 遍，别把 5 当成 NASM 的通用下限。
- 缓存的可行性由 `pass_model.py` 第 4 节判，结论与机制见文档 §3.1.2。
- 这批数字**只约束 NASM**，不要当成 tatum 的性能结论；tatum 侧的吞吐在
  `docs/design-disassembler.md` 与 `tools/bench_*.py`。
