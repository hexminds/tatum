#!/usr/bin/env node
/* Node CLI：读 stdin，用 lexer-dfa.js 的 δ 解释器模拟词法，输出与
 * tatum --frontend=lang --dump-tokens 同格式的转储（stdout）。
 * 词法错误时 stderr 打印同格式诊断并退出 1。
 * 供 tests/lexer_diff/diff_lexer_dfa.py 差分测试使用。 */
'use strict';

var fs = require('fs');
var dfa = require('./lexer-dfa.js');

var buf = fs.readFileSync(0, 'utf8');
var res = dfa.simulate(buf, {});
process.stdout.write(dfa.dump(res.tokens));
if (res.error) {
  process.stderr.write('<stdin>:' + res.error.line + ':' + res.error.col +
                       ': error: ' + res.error.msg + '\n');
  process.exit(1);
}
