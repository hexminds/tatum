#ifndef TATUM_OUTFILE_H
#define TATUM_OUTFILE_H

/* 输出文件的共享工具：同文件判定、同目录临时路径、原子替换与整段写入。
 * 供 % 前缀预处理器与新语言前端共用，避免重复实现平台相关逻辑。 */

#include <stdbool.h>
#include <stddef.h>

/* 判断两个路径是否指向同一文件；无法判断时返回 false。 */
bool outfile_same(const char *a, const char *b);

/* 同目录临时输出路径：<output>.tmp；调用方负责 free。 */
char *outfile_temp_path(const char *output);

/* 用临时文件替换目标文件。Windows 使用 MoveFileExW 原子替换；POSIX 的
 * rename 本身即为原子替换。失败时不删除目标文件。 */
bool outfile_commit(const char *temp, const char *output);

/* 将 data[0..len) 写入 output；output 为 NULL 时写标准输出。
 * 失败时经 diag 上报并返回 false；成功后才替换已有目标文件。 */
bool outfile_write_text(const char *output, const char *data, size_t len);

/* 与 outfile_write_text 相同，但按二进制写出：文件以 "wb" 打开，
 * Windows 下标准输出先切换为二进制模式，避免换行转换破坏内容。 */
bool outfile_write_binary(const char *output, const void *data, size_t len);

#endif /* TATUM_OUTFILE_H */
