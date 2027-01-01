# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

import argparse
import os
from collections import Counter

IGNORED_NAMES = {
    ".git",
    ".vs",
    ".idea",
    ".vscode",
    "build",
    "out",
    "log",
    "temp",
    "tmp",
    "__pycache__",
    ".venv",
    "venv",
}

IGNORED_PREFIXES = ("cmake-build-",)


def iter_files(project_root):
    for root, dirs, files in os.walk(project_root):
        dirs[:] = sorted(
            name
            for name in dirs
            if name not in IGNORED_NAMES and not name.startswith(IGNORED_PREFIXES)
        )
        for name in sorted(files):
            yield os.path.join(root, name)


def list_no_extension(project_root):
    paths = [path for path in iter_files(project_root) if not os.path.splitext(path)[1]]
    for path in paths:
        print(os.path.relpath(path, project_root))
    print(f"\nTotal: {len(paths)} files without extension")


def list_extensions(project_root):
    extensions = Counter()
    for path in iter_files(project_root):
        extension = os.path.splitext(path)[1].lower()
        extensions[extension if extension else "(no extension)"] += 1

    for extension in sorted(extensions):
        print(f"{extension:16} {extensions[extension]}")

    print(f"\nTotal: {sum(extensions.values())} files")


def main():
    parser = argparse.ArgumentParser(description="列出项目文件的扩展名")
    parser.add_argument(
        "--no-extension",
        action="store_true",
        help="列出所有没有扩展名的文件",
    )
    args = parser.parse_args()

    project_root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

    if args.no_extension:
        list_no_extension(project_root)
    else:
        list_extensions(project_root)


if __name__ == "__main__":
    main()
