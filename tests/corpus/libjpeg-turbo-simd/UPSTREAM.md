# 语料来源：libjpeg-turbo SIMD 汇编

本目录是**上游第三方代码的原样副本**，仅用于「真实语料验收」，不是本项目
的源码。改这里的任何字节都会让
[`../../docs/comparison/libjpeg-turbo-corpus-2026-11.md`](../../docs/comparison/libjpeg-turbo-corpus-2026-11.md)
的数字失去可比性——要改就改上游、重新取，并在下表更新版本。

## 版本

| 项 | 值 |
| --- | --- |
| 上游仓库 | <https://github.com/libjpeg-turbo/libjpeg-turbo> |
| 提交 | `ab2cb1a978682036a203e8d0745db39747e15eca` |
| 提交日期 | 2026-11-16T17:28:00-05:00 |
| 许可 | **zlib License**（SIMD 汇编部分，见 [`LICENSE.md`](./LICENSE.md) §Component Licenses） |
| 文件数 / 字节 | 98 / 1,449,400（含 `LICENSE.md`） |
| 内容树 sha256 | `d659aeaacdcd4c957eb45eec3d8cb342e9424254862b65a3d8c4beb2254a3bd2` |

内容树 sha256 的计算方式：按相对路径字典序，逐个喂
`path` + `\0` + `sha256(内容)` 后取总 sha256。复核：

```bash
cd tests/corpus/libjpeg-turbo-simd && python - <<'PY'
import hashlib, pathlib
h = hashlib.sha256()
for p in sorted(x for x in pathlib.Path('.').rglob('*')
                if x.is_file() and x.name != 'UPSTREAM.md'):
    h.update(p.as_posix().encode()); h.update(b'\0')
    h.update(hashlib.sha256(p.read_bytes()).digest())
print(h.hexdigest())
PY
```

## 取用范围

上游 `simd/` 目录下只取与 x86 NASM 相关的四个子目录，**一字未改**：

| 目录 | 文件 | 行 | 说明 |
| --- | --- | --- | --- |
| `simd/i386/` | 56 | 22,989 | 32 位实现；44 个可独立汇编，12 个是只作 `%include` 的 `*ext*.asm` 片段 |
| `simd/x86_64/` | 35 | 13,892 | 64 位实现；27 个可独立汇编，8 个同上 |
| `simd/nasm/` | 5 | 937 | 共用宏层（`jsimdext.inc`、`jsimdcfg.inc` 等） |
| `simd/common/` | 1 | 28 | `jcsample.h`，被汇编以 `%include` 引用 |

**排除**：`simd/arm/`（NEON 与 C 源码，与 x86 NASM 无关）、上游的 C 源、
构建脚本（`CMakeLists.txt`、`cmakescripts/`）、文档。

## 为什么选它

- 文件头明确要求 *should be assembled with NASM or Yasm*，是编译器级工具的
  真实目标，不是教学示例。
- 同一套算法有 32 位与 64 位两份独立实现（`i386` / `x86_64`），正好覆盖
  `elf32` 与 `elf64` 两条产出路径，且宏层（`simd/nasm/`）共用——能同时压测
  预处理与编码器。
- 规模 36,881 行源码（展开后 94,287 行），跨过「1 万行」的量级门槛。

## 更新方式

```bash
git clone --depth 1 https://github.com/libjpeg-turbo/libjpeg-turbo.git /tmp/ljt
git -C /tmp/ljt checkout <新提交>
rm -rf tests/corpus/libjpeg-turbo-simd/simd
mkdir -p tests/corpus/libjpeg-turbo-simd/simd
for d in i386 x86_64 nasm common; do
    cp -r /tmp/ljt/simd/$d tests/corpus/libjpeg-turbo-simd/simd/
done
cp /tmp/ljt/LICENSE.md tests/corpus/libjpeg-turbo-simd/LICENSE.md
```

然后更新本文件的版本表与内容树 sha256，再用
[`../../tools/corpus/`](../../tools/corpus/README.md) 的脚本重跑，把新数字写回
报告。**换版本必须同时更新报告里的数字**，否则两者会互相矛盾。

## 相关

- 报告：[`../../docs/comparison/libjpeg-turbo-corpus-2026-11.md`](../../docs/comparison/libjpeg-turbo-corpus-2026-11.md)
- 驱动脚本：[`../../tools/corpus/`](../../tools/corpus/README.md)（不进 CTest）
- 决策：[`../../docs/adr/0040-preproc-nasm-parity.md`](../../docs/adr/0040-preproc-nasm-parity.md)
