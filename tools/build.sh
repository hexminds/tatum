#!/usr/bin/env bash
#
# tatum 统一构建入口。
#
# 为什么存在：本机「改一行数据表要构建近一小时」的主因是构建系统默认**串行**
# 重链接 16 个单测可执行文件与 tatum（每条 1–3 分钟）。实测串行 54 分 51 秒、
# 6 路并行 12 分 29 秒。构建并行度默认 6、ctest 并行度默认 16，与环境清理
# 一起写死在这里，免得每次手敲 export 漏一条就退回到一小时。
# 口径与坑见 docs/09-operations.md §2、§3。
#
# 用法：
#   tools/build.sh                          # Debug 全量（默认）
#   tools/build.sh -c release               # Release 全量
#   tools/build.sh -t test_lang_asm         # 开发期定向构建，收口才全量
#   tools/build.sh -c both --test           # 两配置构建 + 各自全量 ctest
#   tools/build.sh --asan --test            # ASan 树（build-asan）+ 跑 fuzz_smoke
#   tools/build.sh -j 8 -d build-dev        # 覆盖构建并行度与构建目录
#   CTEST_PARALLEL_LEVEL=8 tools/build.sh --test  # 覆盖 ctest 并行度（默认 16）
#
# 选项：
#   -c, --config <debug|release|both>  默认 debug
#   -t, --target <name>                cmake --build 的目标，默认全量
#   -j, --jobs <n>                     cmake --build 并行度，默认 6（CMAKE_BUILD_PARALLEL_LEVEL 覆盖）
#   CTEST_PARALLEL_LEVEL               ctest 并行度，默认 16（2026-12-02 实测两配置各 284/284）
#   -d, --dir <path>                   构建目录，默认 build（--asan 时 build-asan）
#       --asan                         打开 -DTATUM_SANITIZE=address（ADR-0055）；
#                                      目录未配置时自动配置，--test 只跑 fuzz_smoke
#       --test                         构建后跑该配置的 ctest
#   -h, --help
#
# 脚本做的三件事：
#   1. export CMAKE_BUILD_PARALLEL_LEVEL（CMake 转成 MSBuild 的并行度）；
#   2. unset 代理变量与 PYTHONPATH（不清理会得到假的「找不到 C 编译器」和
#      Python 测试假失败，见 §3 前两条）；
#   3. 定位 cmake/ctest——本机没有独立 CMake，回落 VS 安装目录里的那份。

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO_ROOT=$(cd "$SCRIPT_DIR/.." && pwd)

CONFIG=debug
TARGET=""
BUILD_DIR=""
RUN_TEST=0
ASAN=0
JOBS=${CMAKE_BUILD_PARALLEL_LEVEL:-6}
CTEST_JOBS=${CTEST_PARALLEL_LEVEL:-16}

# 构建目录只有一个：`build/`（与 docs/09-operations.md §2 的原始命令一致）。
# 默认生成器是 VS 多配置树，Debug 与 Release 的产物落在同一棵树的
# `bin/<Config>/` 与 `tests/unit/<Config>/` 下，所以两种配置共用一个目录，
# 不需要（也不该）按配置分树——分树只会在 cmake/ctest 命令里多出一层
# 「用哪棵」的记忆负担。`-d` 只用于临时试配置，不是常规路径。
dir_for_config() {
    printf '%s' "${BUILD_DIR:-build}"
}

# 用法直接取文件头注释，避免正文与 --help 两份不同步
usage() {
    awk 'NR > 2 { if ($0 ~ /^set -euo/) exit; sub(/^# ?/, ""); print }' "${BASH_SOURCE[0]}"
}

# 优先用 PATH 里的 cmake；本机没有时回落到 VS 安装目录（vswhere 定位，
# 不硬编码版本号，VS 升级后仍可用）。
find_tool() {
    local name=$1
    if command -v "$name" >/dev/null 2>&1; then
        command -v "$name"
        return 0
    fi

    local vswhere="/c/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe"
    if [ -x "$vswhere" ]; then
        local root
        root=$("$vswhere" -latest -products '*' \
                   -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 \
                   -property installationPath 2>/dev/null | tr -d '\r')
        if [ -z "$root" ]; then
            # 工作负载 ID 因版本而异，退一步只按安装路径找
            root=$("$vswhere" -latest -products '*' \
                       -property installationPath 2>/dev/null | tr -d '\r')
        fi
        if [ -n "$root" ]; then
            if command -v cygpath >/dev/null 2>&1; then
                root=$(cygpath -u "$root")
            else
                root=${root//\\//}
            fi
            local candidate="$root/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/$name.exe"
            if [ -x "$candidate" ]; then
                printf '%s' "$candidate"
                return 0
            fi
        fi
    fi

    printf '找不到 %s：PATH 里没有，VS 安装目录下也没有。\n' "$name" >&2
    printf '见 docs/09-operations.md §3「cmake / ctest 报 command not found」。\n' >&2
    return 1
}

while [ $# -gt 0 ]; do
    case "$1" in
        -c|--config) CONFIG=${2:?}; shift 2 ;;
        -t|--target) TARGET=${2:?}; shift 2 ;;
        -j|--jobs)   JOBS=${2:?};   shift 2 ;;
        -d|--dir)    BUILD_DIR=${2:?}; shift 2 ;;
        --asan)      ASAN=1; shift ;;
        --test)      RUN_TEST=1; shift ;;
        -h|--help)   usage; exit 0 ;;
        *) printf '未知参数：%s\n\n' "$1" >&2; usage >&2; exit 2 ;;
    esac
done

case "$CONFIG" in
    debug)   CONFIGS="Debug" ;;
    release) CONFIGS="Release" ;;
    both)    CONFIGS="Debug Release" ;;
    *) printf '配置只能是 debug / release / both，收到：%s\n' "$CONFIG" >&2; exit 2 ;;
esac

# 单棵树里两种配置可以共存（VS 多配置），所以 `-c both -d <dir>` 是合法的；
# 早先按配置分树时才需要拒绝这个组合。

# ASan 单独一棵树：插桩改变代码生成，与常规 build/ 不能共用（ADR-0055 D2）。
if [ "$ASAN" = 1 ] && [ -z "$BUILD_DIR" ]; then
    BUILD_DIR=build-asan
fi

# 环境清理：不清理会得到「No CMAKE_C_COMPILER could be found」与 Python
# 测试的假失败，两者都在 §3 登记过。
unset http_proxy https_proxy HTTP_PROXY HTTPS_PROXY PYTHONPATH || true
export CMAKE_BUILD_PARALLEL_LEVEL=$JOBS

cd "$REPO_ROOT"

CMAKE=$(find_tool cmake)
CTEST=""
if [ "$RUN_TEST" = 1 ]; then
    CTEST=$(find_tool ctest)
fi

for cfg in $CONFIGS; do
    dir=$(dir_for_config "$cfg")
    if [ ! -f "$dir/CMakeCache.txt" ]; then
        if [ "$ASAN" = 1 ]; then
            printf '==> 配置 ASan 树 %s（-DTATUM_SANITIZE=address）\n' "$dir"
            "$CMAKE" -S "$REPO_ROOT" -B "$dir" -DTATUM_SANITIZE=address
        else
            printf '构建目录 %s 未配置。先按 docs/09-operations.md §2 跑一次 cmake -S . -B %s。\n' \
                "$dir" "$dir" >&2
            exit 1
        fi
    fi

    build_args=(--build "$dir" --config "$cfg")
    if [ -n "$TARGET" ]; then
        build_args+=(--target "$TARGET")
    fi

    printf '==> cmake %s  [parallel=%s]\n' "${build_args[*]}" "$JOBS"
    start=$(date +%s)
    "$CMAKE" "${build_args[@]}"
    printf '<== %s 构建完成，用时 %s 秒\n' "$cfg" "$(( $(date +%s) - start ))"

    if [ "$RUN_TEST" = 1 ]; then
        # stdin 必须重定向：tests/unit_tests.py 会执行 `tatum --no-config -`
        # 读 stdin，后台管道不回 EOF 就整个挂住（§3 最后一行）。
        test_args=(--test-dir "$dir" -C "$cfg" --output-on-failure -j "$CTEST_JOBS")
        if [ "$ASAN" = 1 ]; then
            # ASan 树不跑全套：16 个单测可执行文件在插桩下慢一个数量级，
            # 而它们查的是语义不是内存（ADR-0055 D6）。
            test_args+=(-R fuzz_smoke)
        fi
        printf '==> ctest %s\n' "${test_args[*]}"
        start=$(date +%s)
        "$CTEST" "${test_args[@]}" < /dev/null
        printf '<== %s 测试完成，用时 %s 秒\n' "$cfg" "$(( $(date +%s) - start ))"
    fi
done
