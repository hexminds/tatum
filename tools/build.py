#!/usr/bin/env python3
"""Cross-platform build and test entry point for tatum (Windows / Linux / macOS).

Uses only the Python 3 standard library (INV-05, INV-08). Replaces the need
to invoke Git Bash / tools/build.sh on Windows while driving the same Ninja
single-config presets defined in CMakePresets.json (`debug` -> `build/debug`,
`release` -> `build/release`).

Examples:
    python tools/build.py                        # Debug full build (default)
    python tools/build.py -c release             # Release full build
    python tools/build.py -t test_lang_asm       # Targeted build
    python tools/build.py -c both --test         # Build both + full ctest
    python tools/build.py --asan --test          # ASan build + fuzz_smoke
    python tools/build.py -j 8 -d build-dev      # Override jobs and directory
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
VSWHERE = Path(
    r"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe"
)
PROXY_VARS = ("http_proxy", "https_proxy", "HTTP_PROXY", "HTTPS_PROXY", "PYTHONPATH")


def _clean_env(jobs: int) -> dict[str, str]:
    env = os.environ.copy()
    for key in PROXY_VARS:
        env.pop(key, None)
    env["CMAKE_BUILD_PARALLEL_LEVEL"] = str(jobs)
    return env


def _get_path(env: dict[str, str]) -> str:
    for key in ("PATH", "Path"):
        if key in env:
            return env[key]
    return ""


def _set_path(env: dict[str, str], value: str) -> None:
    if sys.platform == "win32":
        for key in list(env.keys()):
            if key.lower() == "path" and key != "PATH":
                del env[key]
    env["PATH"] = value


def _vs_install_path() -> Path | None:
    if sys.platform != "win32" or not VSWHERE.is_file():
        return None
    queries = [
        [
            str(VSWHERE),
            "-latest",
            "-products",
            "*",
            "-requires",
            "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
            "-property",
            "installationPath",
        ],
        [
            str(VSWHERE),
            "-latest",
            "-products",
            "*",
            "-property",
            "installationPath",
        ],
    ]
    for cmd in queries:
        try:
            proc = subprocess.run(
                cmd,
                capture_output=True,
                text=True,
                stdin=subprocess.DEVNULL,
                check=False,
            )
        except OSError:
            continue
        out = proc.stdout.strip()
        if out:
            return Path(out.splitlines()[0].strip())
    return None


def _find_tool(name: str, env: dict[str, str]) -> str:
    path = _get_path(env)
    found = shutil.which(name, path=path)
    if found:
        return found

    if sys.platform == "win32":
        vs_root = _vs_install_path()
        if vs_root is not None:
            candidate = (
                vs_root
                / "Common7"
                / "IDE"
                / "CommonExtensions"
                / "Microsoft"
                / "CMake"
                / "CMake"
                / "bin"
                / f"{name}.exe"
            )
            if candidate.is_file():
                return str(candidate)

    print(
        f"Error: '{name}' not found on PATH or inside Visual Studio installation.\n"
        "See docs/operations.md §3 for setup details.",
        file=sys.stderr,
    )
    sys.exit(1)


def _ensure_ninja(env: dict[str, str]) -> None:
    path = _get_path(env)
    if shutil.which("ninja", path=path):
        return

    if sys.platform == "win32":
        vs_root = _vs_install_path()
        if vs_root is not None:
            ninja = (
                vs_root
                / "Common7"
                / "IDE"
                / "CommonExtensions"
                / "Microsoft"
                / "CMake"
                / "Ninja"
                / "ninja.exe"
            )
            if ninja.is_file():
                _set_path(env, f"{ninja.parent}{os.pathsep}{path}")
                return

    print(
        "Error: 'ninja' not found. Ninja single-config presets require ninja on PATH "
        "(or bundled with Visual Studio).",
        file=sys.stderr,
    )
    sys.exit(1)


def _setup_msvc_env(env: dict[str, str]) -> None:
    """Load MSVC + Windows SDK environment on Windows via Launch-VsDevShell.ps1.

    Without this, `cmake --preset` can silently fall back to clang on PATH
    instead of MSVC, breaking `if(MSVC)` branches and linking `-lm`.
    """
    if sys.platform != "win32":
        return
    if shutil.which("cl", path=_get_path(env)):
        return

    vs_root = _vs_install_path()
    if vs_root is None:
        return
    devshell = vs_root / "Common7" / "Tools" / "Launch-VsDevShell.ps1"
    if not devshell.is_file():
        return

    powershell = shutil.which("powershell.exe") or shutil.which("pwsh")
    if not powershell:
        print(
            "Error: cannot find powershell.exe/pwsh to load Launch-VsDevShell.ps1.",
            file=sys.stderr,
        )
        sys.exit(1)

    ps_script = (
        f"& '{devshell}' -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null; "
        "[Console]::OutputEncoding = [System.Text.Encoding]::UTF8; "
        "Get-ChildItem env: | ForEach-Object { [Console]::WriteLine($_.Name + '=' + $_.Value) }"
    )
    proc = subprocess.run(
        [powershell, "-NoProfile", "-ExecutionPolicy", "Bypass", "-Command", ps_script],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        stdin=subprocess.DEVNULL,
        check=False,
    )
    if proc.returncode != 0:
        print(
            f"Error: Launch-VsDevShell.ps1 failed (rc={proc.returncode}).\n{proc.stderr}",
            file=sys.stderr,
        )
        sys.exit(proc.returncode or 1)

    for raw_line in proc.stdout.splitlines():
        if "=" not in raw_line:
            continue
        key, value = raw_line.split("=", 1)
        if not key:
            continue
        if key.lower() == "path":
            _set_path(env, value)
        elif key not in PROXY_VARS:
            env[key] = value

    if not shutil.which("cl", path=_get_path(env)):
        print(
            "Error: 'cl.exe' still not found after running Launch-VsDevShell.ps1.",
            file=sys.stderr,
        )
        sys.exit(1)


def _run(cmd: list[str], env: dict[str, str]) -> None:
    proc = subprocess.run(cmd, cwd=REPO_ROOT, env=env, stdin=subprocess.DEVNULL, check=False)
    if proc.returncode != 0:
        sys.exit(proc.returncode)


def _build_and_test(
    cfg: str,
    args: argparse.Namespace,
    env: dict[str, str],
    cmake: str,
    ctest: str | None,
    ctest_jobs: str,
) -> None:
    build_dir = args.dir or f"build/{cfg}"
    cache = REPO_ROOT / build_dir / "CMakeCache.txt"

    if args.asan:
        if not cache.is_file():
            build_type = cfg.capitalize()
            print(
                f"==> Configuring ASan tree {build_dir} "
                f"(-G Ninja -DCMAKE_BUILD_TYPE={build_type} -DTATUM_SANITIZE=address)"
            )
            _run(
                [
                    cmake,
                    "-S",
                    str(REPO_ROOT),
                    "-B",
                    build_dir,
                    "-G",
                    "Ninja",
                    f"-DCMAKE_BUILD_TYPE={build_type}",
                    "-DTATUM_SANITIZE=address",
                ],
                env,
            )
        build_args = [cmake, "--build", build_dir]
    elif args.dir:
        if not cache.is_file():
            build_type = cfg.capitalize()
            print(
                f"Error: build directory '{build_dir}' is not configured.\n"
                f"Run first: cmake -S . -B {build_dir} -G Ninja -DCMAKE_BUILD_TYPE={build_type}",
                file=sys.stderr,
            )
            sys.exit(1)
        build_args = [cmake, "--build", build_dir]
    else:
        if not cache.is_file():
            print(f"==> Configuring preset {cfg} (cmake --preset {cfg})")
            _run([cmake, "--preset", cfg], env)
        build_args = [cmake, "--build", "--preset", cfg]

    if args.target:
        build_args.extend(["--target", args.target])

    print(f"==> {' '.join(build_args[1:])}  [parallel={args.jobs}]")
    t0 = time.monotonic()
    _run(build_args, env)
    elapsed = int(time.monotonic() - t0)
    print(f"<== {cfg} build finished in {elapsed}s")

    if args.test:
        assert ctest is not None
        test_args = [
            ctest,
            "--test-dir",
            build_dir,
            "--output-on-failure",
            "-j",
            ctest_jobs,
        ]
        if args.asan:
            test_args.extend(["-R", "^fuzz_smoke$"])
        print(f"==> ctest {' '.join(test_args[1:])}")
        t1 = time.monotonic()
        _run(test_args, env)
        test_elapsed = int(time.monotonic() - t1)
        print(f"<== {cfg} tests finished in {test_elapsed}s")


def main(argv: list[str] | None = None) -> int:
    default_jobs = int(os.environ.get("CMAKE_BUILD_PARALLEL_LEVEL", "6"))
    ctest_jobs = os.environ.get("CTEST_PARALLEL_LEVEL", "16")

    parser = argparse.ArgumentParser(
        description="Cross-platform build and test entry point for tatum (Ninja single-config presets).",
    )
    parser.add_argument(
        "-c",
        "--config",
        choices=("debug", "release", "both"),
        default="debug",
        help="Build configuration preset (default: debug).",
    )
    parser.add_argument(
        "-t",
        "--target",
        default="",
        help="CMake build target name (default: all).",
    )
    parser.add_argument(
        "-j",
        "--jobs",
        type=int,
        default=default_jobs,
        help="CMake build parallelism (default: CMAKE_BUILD_PARALLEL_LEVEL or 6).",
    )
    parser.add_argument(
        "-d",
        "--dir",
        default="",
        help="Override build directory (default: build/<config>, or build-asan with --asan).",
    )
    parser.add_argument(
        "--asan",
        action="store_true",
        help="Configure/build with -DTATUM_SANITIZE=address; --test runs only fuzz_smoke.",
    )
    parser.add_argument(
        "--test",
        action="store_true",
        help="Run ctest after building each configuration.",
    )
    args = parser.parse_args(argv)

    if args.dir and args.config == "both":
        print(
            "Error: '-c both' cannot be combined with '-d' under Ninja single-config.",
            file=sys.stderr,
        )
        return 2

    if args.asan:
        if args.config == "both":
            print(
                "Error: '--asan' does not support '-c both' under Ninja single-config.",
                file=sys.stderr,
            )
            return 2
        if not args.dir:
            args.dir = "build-asan"

    configs = ("debug", "release") if args.config == "both" else (args.config,)
    env = _clean_env(args.jobs)
    _ensure_ninja(env)
    _setup_msvc_env(env)
    cmake = _find_tool("cmake", env)
    ctest = _find_tool("ctest", env) if args.test else None

    for cfg in configs:
        _build_and_test(cfg, args, env, cmake, ctest, ctest_jobs)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
