---
title: 环境与首次构建
doc_id: ONBOARDING-ENV
version: 0.6
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-22
source_of_truth: false
---

# 环境与首次构建

> 适用：已获书面授权、可以克隆/构建/运行 Tatum 的人。外部读者先读 [`README.md`](./README.md) §0 的许可边界；未获授权只阅读，不执行构建。构建与环境的权威细节是 [`../operations.md`](../operations.md)；本文给新人最短路径与排错入口。

## 1. 你要准备什么

| 工具 | 版本 | 用途 | 是否必需 |
| --- | --- | --- | --- |
| Git | 任意近版 | 克隆、提交、钩子 | 必需 |
| C 编译器 | MSVC 2019+ / GCC 9+ / Clang 10+ | 编译 C11 | 必需 |
| CMake | ≥ 3.23 | 构建 | 必需 |
| Python | 3.9+ | 生成器与检查脚本，只用标准库 | 必需 |
| NASM | 3.02 左右 | `tests/compare_nasm/`、语料对拍 | 可选；缺失时相关用例 SKIP 77 |
| iced-x86 | Python 包 | 反汇编核对 | 可选；缺失时相关用例 SKIP 77 |
| Node.js | 22+ | 文档中心、词法差分、演示器无头冒烟 | 可选 |

不要安装 `technology-selection.md` §5 的「暂不引入」依赖；不要为了跑通而关闭警告或改编译器选项。

## 2. 十分钟检查环境

在仓库根目录打开终端，逐条执行并确认能输出版本：

```sh
git --version
cmake --version
python --version
```

Windows（PowerShell）检查编译器：

```powershell
cl
```

如果 `cl` 不是内部或外部命令，打开「Developer PowerShell for VS 2026」再试。Linux/macOS：

```sh
cc --version
```

可选工具：

```sh
nasm -v
python -c "import iced_x86; print(iced_x86.__version__)"
node --version
```

**Windows 找不到 `cmake` 是常见情况**：VS 自带一份，但不在 PATH。用 `vswhere` 找到它：

```powershell
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$root = & $vswhere -latest -products * -property installationPath
$cmake = Join-Path $root "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
& $cmake --version
```

后面凡是写 `cmake`/`ctest` 的地方，都可以用 `& $cmake` / `& $ctest` 替代。

## 3. 获取代码与启用钩子

```sh
git clone https://github.com/hexminds/tatum.git
cd tatum
git config core.hooksPath .githooks
git status
```

预期：`git status` 显示 `On branch master` 且工作区干净。钩子只需配置一次；它会在提交前跑 `check_docs.py`、`gen_test_docs.py --check`、`doc_version.py --check`，并对暂存的 C/H 文件跑 `tools/format.py --check --staged`。

## 4. 第一次构建

### 4.1 推荐：统一入口（Git Bash / Linux / macOS）

```sh
tools/build.sh
```

它做三件事：清理会干扰构建的代理变量与 `PYTHONPATH`、设置并行度、构建 Debug 全量。预期退出码 0，产物在：

```text
build/bin/Debug/tatum        # Linux / macOS
build/bin/Debug/tatum.exe    # Windows
build/bin/Debug/tatum-dbg
build/bin/Debug/tatum-link
build/bin/Debug/tatum-ar
```

只想编译某个测试目标（开发期更快）：

```sh
tools/build.sh -t test_lang_asm
```

Release 构建：

```sh
tools/build.sh -c release
```

两配置 + 各自全量测试（收口用，耗时长）：

```sh
tools/build.sh -c both --test
```

### 4.2 等价的手工 CMake（Windows PowerShell）

```powershell
& $cmake -S . -B build -G "Visual Studio 18 2026"
& $cmake --build build --config Debug --parallel 6
```

### 4.3 等价的手工 CMake（Linux / macOS）

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel 6
```

**第一次构建会比较慢**：`lang_asm.c` 单次编译约数分钟，多个测试目标链接也会串行。判断是否在推进，看产物时间戳，不要因为几分钟没输出就杀进程。更多耗时解释见 [`../operations.md`](../operations.md) §3。

## 5. 第一次运行

新建 `hi.asm`（下面命令以 bash/Git Bash 为例；Windows PowerShell 用编辑器创建文件，运行路径改为 `.\build\bin\Debug\tatum.exe`）：

```asm
// hi.asm
// 默认方言中 ; 是同行语句分隔符，行注释用 // 或 /* */；
// 使用 --syntax nasm 时 ; 才按 NASM 习惯作为行注释。
bits 16
db "Hi"
```

运行：

```sh
build/bin/Debug/tatum hi.asm
```

Windows PowerShell：

```powershell
.\build\bin\Debug\tatum.exe hi.asm
```

预期生成 `hi.bin`，内容两字节 `48 69`：

```sh
od -An -tx1 hi.bin
```

Windows 没有 `od` 时：

```powershell
Format-Hex hi.bin
```

再试三个入口：

```sh
# 只做宏展开
printf '%%define GREETING "Hi"\ndb GREETING\n' > macro.asm
build/bin/Debug/tatum -E macro.asm

# 生成 ELF64 目标文件 + 清单
cat > hello.asm <<'EOF'
bits 64
global _start
section .text
_start:
        mov eax, 60
        ret
EOF
build/bin/Debug/tatum -f elf64 -g -l hello.lst -o hello.o hello.asm

# 反汇编 flat binary
build/bin/Debug/tatum --disasm --disasm-bits 64 hi.bin
```

`tatum --help` 是选项的权威列表；`-E` 是取展开文本的唯一入口。

## 6. 第一次测试

完整 Debug 测试：

```sh
ctest --test-dir build -C Debug --output-on-failure
```

只跑某一类：

```sh
ctest --test-dir build -C Debug -R test_lang_asm --output-on-failure
ctest --test-dir build -C Debug -R golden --output-on-failure
ctest --test-dir build -C Debug -R nasm_diff --output-on-failure
```

Python 黑盒测试：

```sh
python tests/unit_tests.py
python tests/unit_tests.py -k aranges
```

文档门禁：

```sh
python tests/check_docs.py
python tests/gen_test_docs.py --check
python tests/doc_version.py --check
```

预期：CTest 全绿；缺 NASM 或 iced-x86 时，相关对拍用例显示 `SKIP 77` 而不是失败；三条文档门禁都打印 OK。

## 7. 常见环境坑

| 现象 | 原因 | 处理 |
| --- | --- | --- |
| `cmake` / `ctest` 找不到 | 只装了 VS 自带 CMake，不在 PATH | 用 §2 的完整路径，或 Developer PowerShell |
| `No CMAKE_C_COMPILER could be found`，但 `cl.exe` 存在 | 同时注入 `HTTPS_PROXY` 与 `https_proxy`，MSBuild 大小写不敏感冲突 | 构建前 `unset https_proxy http_proxy`；`tools/build.sh` 已处理 |
| `unit_python` 报 `SystemExit: 1` 或 `safe-delete` | 注入的 `PYTHONPATH` 指向 safe-delete shim | 跑 Python 测试前 `unset PYTHONPATH`；用普通终端或 CI |
| 后台跑 CTest 挂住 | 单元测试执行 `tatum --no-config -` 读 stdin，后台不回 EOF | 重定向：`ctest ... < /dev/null`；交互终端通常无此问题 |
| 测试残留 `tests/golden/_temp_*.tmp` | 上次被拦截的清理 | 手动删除，确认 `git status` 干净 |
| 改一行数据表也构建很久 | MSBuild 串行链接多个测试目标 | 用 `tools/build.sh` 的并行度与 `-t` 定向目标 |
| `nasm_diff` / `iced_check` 显示 SKIP | 本机缺 NASM 或 iced-x86 | 装上再跑；CI 会装 |
| `LNK1209`、`C1090`、`MSB6003` | 杀软/索引器瞬时锁住 PDB/tlog | 重跑同一目标；`LNK1209` 先删该目标 `.pdb` 与 tlog，不要删整棵构建树 |

完整排错表见 [`../operations.md`](../operations.md) §3。

## 8. IDE 建议

- VS Code：装 C/C++ 与 CMake Tools，选择 `build/CMakeCache.txt` 所在目录；需要 clangd 时在配置阶段加 `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`。
- Visual Studio：直接打开仓库根目录，选择 `build/` 下已有配置；不要另建一套 `.sln` 覆盖项目配置。
- 调试 CLI：先跑 `tatum --help` 与 `-E`，再进 `tatum-dbg`；命令参考见 [`../reference/tatum-dbg.md`](../reference/tatum-dbg.md)。

## 9. 本页完成标准

- [ ] `git config core.hooksPath .githooks` 已执行；
- [ ] Debug 与 Release 至少各构建成功一次；
- [ ] 全量 Debug CTest 跑过一次，知道 SKIP 77 的含义；
- [ ] `hi.asm` 产出 `48 69`；
- [ ] 三条文档门禁跑过；
- [ ] 遇到构建错误时，能先查 §7 与 `operations.md` §3，而不是改编译器选项或跳过测试。

下一步：[`workflow.md`](./workflow.md)。
