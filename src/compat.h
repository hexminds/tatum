#ifndef TATUM_COMPAT_H
#define TATUM_COMPAT_H

/* 跨平台兼容层 */
#include <stdio.h>

#ifdef _WIN32
#  include <io.h>
#  include <string.h>
#  define strcasecmp _stricmp
#  define strncasecmp _strnicmp
#else
#  include <strings.h>
#  include <unistd.h>
#endif

/* 流是否连终端。交互式前端（`tatum-dbg`）只用它决定要不要打印提示符：
 * 管道输入时输出必须是纯结果，否则脚本无法逐行比对（ADR-0052 D6）。 */
static inline int tatum_isatty(FILE *f) {
#ifdef _WIN32
    return _isatty(_fileno(f));
#else
    return isatty(fileno(f));
#endif
}

#endif /* TATUM_COMPAT_H */
