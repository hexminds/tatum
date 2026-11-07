#ifndef TATUM_COMPAT_H
#define TATUM_COMPAT_H

/* 跨平台兼容层 */
#ifdef _WIN32
#  include <string.h>
#  define strcasecmp _stricmp
#else
#  include <strings.h>
#endif

#endif /* TATUM_COMPAT_H */
