/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* 控制台文本编码（TC-147 / ADR-0252）：让 Windows 控制台正确显示我们写的
 * UTF-8 字节，并让从控制台读到的字节是 UTF-8。
 *
 * 为什么需要：程序内部的一切文本（源码回显、清单注解、诊断附注）都是
 * UTF-8 字节。中文 Windows 的控制台代码页默认是 936（GBK），写出去按 GBK
 * 解释就是乱码，读进来按 GBK 换字节就丢了 UTF-8 语义。
 *
 * 做法（输出/输入分而治之）：
 *   - 输出：只对真正挂在控制台上的 stdout/stderr 切 UCRT 的 `_O_U8TEXT`
 *     流模式，让 CRT 在**写边界**转码——控制台句柄把 UTF-8 窄字节转 UTF-16
 *     走 `WriteConsoleW`（与代码页无关），重定向/管道句柄不设模式、原样
 *     输出 UTF-8 字节。因此不改输出代码页，也没有全局副作用。
 *   - 输入：raw 模式走 `ReadConsoleInputW`（UTF-16，与代码页无关），但 VT
 *     字节路径 `ReadFile` 与行模式 `fgets` 回退按输入代码页换字节，仍需要
 *     `SetConsoleCP(65001)`——这确实是控制台全局状态，故记录原值并在退出
 *     时恢复。
 *
 * 三条纪律，改这个模块前先读：
 *   1. **输出只改流的模式，不碰输出代码页**。输出代码页是跨进程共享的，
 *      改它（`SetConsoleOutputCP(65001)`）会污染调用方 shell 且崩溃时无法
 *      恢复；`_O_U8TEXT` 用 `WriteConsoleW` 绕开了这一点。
 *   2. **只对控制台句柄设 `_O_U8TEXT`**。重定向到文件/管道的流保持原样
 *      （本就是 UTF-8 字节流），且旧版 UCRT 的 `_O_U8TEXT` 写入路径对非
 *      控制台句柄会崩溃。
 *   3. **输入侧切 65001 是必要的既有行为**，退出时经 `atexit` 恢复；进程
 *      被强杀时残留的输入代码页与旧实现同属已知局限。
 *
 * `_O_U8TEXT` 只在 UCRT（MSVC 2015+ / clang-cl）生效；旧 msvcrt（MinGW
 * 默认）下 `_setmode` 失败，静默退回原行为。POSIX 上是空实现：终端就是字节
 * 流，编码由 locale 决定，不归本程序管。 */

#ifndef TATUM_CONSOLE_H
#define TATUM_CONSOLE_H

#include <stdbool.h>

/* 对齐控制台编码（Windows 下见上；POSIX 下空操作）。返回值为「是否生效」
 * 的提示：Windows 恒为 true（尽力而为），POSIX 恒为 false。 */
bool tatum_console_utf8(void);

#endif /* TATUM_CONSOLE_H */
