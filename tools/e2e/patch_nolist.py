#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""把语料副本里 `%macro` / `%imacro` 参数个数后的 `.nolist` 去掉。

只做这一件事，用来把「已知语法缺口」与「其它语义差异」分开测量：
缺口在 [docs/comparison/libjpeg-turbo-corpus-2026-11.md](../../docs/comparison/libjpeg-turbo-corpus-2026-11.md)
§5.1 记录。缺口修掉之后就不需要这个脚本了。

用法: python tools/e2e/patch_nolist.py <语料根>
"""
import os
import re
import sys

PAT = re.compile(r'(?m)^(\s*%i?macro\s+\S+\s+[\w\-*]+)\.nolist\b')


def main():
    if len(sys.argv) != 2:
        print(__doc__.strip().splitlines()[-1])
        return 2
    root = sys.argv[1]
    hits = 0
    for base, _, files in os.walk(root):
        for name in files:
            if not name.endswith(('.inc', '.asm')):
                continue
            path = os.path.join(base, name)
            with open(path, encoding='utf-8', newline='') as f:
                text = f.read()
            new, n = PAT.subn(r'\1', text)
            if n:
                with open(path, 'w', encoding='utf-8', newline='') as f:
                    f.write(new)
                hits += n
                print('%s: %d' % (path, n))
    print('去掉 %d 处 .nolist' % hits)
    return 0 if hits else 1


if __name__ == '__main__':
    sys.exit(main())
