#!/usr/bin/env python

# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

"""tatum 的黑盒单元测试入口（TC-423）。

本文件是薄入口：全部实现已迁入 tests/unit_tests/ 包，这里只负责把命令行
转交给包内的 main()，从而保持 `unit_python` 的 CTest 调用语义
（--no-color --quiet --tatum ...）与拆分前完全一致。

用法与拆分前相同：

    python tests/unit_tests.py --tatum build/bin/tatum.exe
    python tests/unit_tests.py -t build/tatum -v
    python tests/unit_tests.py -t build/tatum -k "macro|rep"
    python tests/unit_tests.py -t build/tatum -q
"""

import sys

from unit_tests import main

if __name__ == "__main__":
    sys.exit(main())
