/* 控制台文本编码（TC-147）：让 Windows 控制台按 UTF-8 解释我们写的字节。
 *
 * 为什么需要：程序内部的一切文本（源码回显、清单注解、诊断附注）都是
 * UTF-8 字节。中文 Windows 的控制台代码页默认是 936（GBK），字节照 GBK
 * 解释就成了乱码。切到 65001 之后，字节与解释方式一致。
 *
 * 三条纪律，改这个模块前先读：
 *   1. **只碰真控制台**。重定向到文件或管道的流一个字节都不动——那些流
 *      本来就是字节流，由调用方按 UTF-8 解码。判据是 `GetConsoleMode()`
 *      成功（与 `theme.c` 的 `vt_status()` 同一口径）。
 *   2. **进程启动时调一次，早于任何输出**。返回值是「**本次**是否改动了
 *      代码页」，重复调用恒为 `false`。
 *   3. **退出必须恢复**。代码页是控制台的状态，跨进程共享；不恢复会让
 *      调用方的 shell 在本次运行之后一直按 UTF-8 解释 GBK 输出。恢复挂在
 *      `atexit` 上，进程被强杀时不生效（已记入 `docs/09-operations.md`）。
 *
 * POSIX 上是空实现：终端就是字节流，编码由 locale 决定，不归本程序管。 */

#ifndef TATUM_CONSOLE_H
#define TATUM_CONSOLE_H

#include <stdbool.h>

/* 把控制台的输出（以及输入，若 `stdin` 是控制台）代码页切到 UTF-8。
 * 返回 true 表示本次调用改动了至少一个代码页。 */
bool tatum_console_utf8(void);

#endif /* TATUM_CONSOLE_H */
