/* 本文件由 tools/gen_lexer_dfa.py 从 tools/lexer-dfa.json 生成，勿手改。 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) { module.exports = factory(); }
  else { root.TATUM_LEXER_DFA = factory(); }
})(typeof self !== 'undefined' ? self : this, function () {
  'use strict';

  var DATA = {
  "description": "tatum lang 前端（src/lang_lexer.c）词法分析器的形式化 DFA 数据源。由 tools/gen_lexer_dfa.py 生成 docs/syntax-v0.1.md §2.5 转移表、docs/web/js/lexer-dfa.js（数据+解释器）、tests/lexer_diff/corpus.json（差分语料）与 docs/img/lexer-dfa.svg。转移语义逐条对应 lang_lexer.c 的 scan_source/scan_number/scan_string/scan_line_comment/scan_block_comment；转移数组顺序即分派优先级。见证（witness）不得包含 \\r（C 文件输入为文本模式，CRLF 会被 CRT 翻译；CRLF 行为由 C 单元测试覆盖）。见证仅用 ASCII 与 BOM（\\uFEFF），保证 JS 码元列号与 C 字节列号一致。",
  "meta_prefix": "#",
  "extra_witnesses": [
    "﻿abc",
    "",
    "\\",
    "0x1.5",
    "/**/",
    "1_000",
    "12ab",
    "1.5e",
    "'a\nb'",
    "(1,\n2)",
    "{ a\nb }",
    "\"a\\",
    "`a\\nb`",
    "`a\\`b`"
  ],
  "states": [
    {
      "id": "START",
      "name": "主分派",
      "group": "main",
      "x": 380,
      "y": 330,
      "desc": "按优先级分派：换行→空白→注释→标识符→数字→字符串→元前缀→分号→...→双字符→单字符标点→错误"
    },
    {
      "id": "SLASH",
      "name": "斜杠后",
      "group": "main",
      "x": 150,
      "y": 150,
      "desc": "已消费 '/'，判定 // 注释、/* 注释或单字符标点"
    },
    {
      "id": "LCOMM",
      "name": "行注释",
      "group": "comment",
      "x": 60,
      "y": 60,
      "desc": "吞字符直到换行或 EOF（不消费换行），不产生记号"
    },
    {
      "id": "BCOMM",
      "name": "块注释",
      "group": "comment",
      "x": 170,
      "y": 60,
      "desc": "吞字符直到 */（不嵌套）；内部换行推进行号、不产生语句边界"
    },
    {
      "id": "BCOMM_STAR",
      "name": "块注释星号",
      "group": "comment",
      "x": 280,
      "y": 60,
      "desc": "块注释内已见 '*'，等待 '/' 闭合"
    },
    {
      "id": "IDENT",
      "name": "标识符",
      "group": "main",
      "x": 150,
      "y": 500,
      "desc": "[A-Za-z_][A-Za-z0-9_]*，仅 ASCII"
    },
    {
      "id": "STR",
      "name": "字符串",
      "group": "string",
      "x": 60,
      "y": 220,
      "desc": "'...' 或 \"...\"；原文保留（含引号），不处理转义，不可跨行"
    },
    {
      "id": "STR_BT",
      "name": "反引号串",
      "group": "string",
      "x": 60,
      "y": 300,
      "desc": "`...`；反斜杠转义对（NASM 全集），不可跨行"
    },
    {
      "id": "STR_ESC",
      "name": "反引号串转义",
      "group": "string",
      "x": 180,
      "y": 300,
      "desc": "反引号串内已见反斜杠：跳过下一字符；下一字符为行尾或 EOF 时报未闭合"
    },
    {
      "id": "ZERO",
      "name": "前导 0",
      "group": "number",
      "x": 500,
      "y": 170,
      "desc": "数字记号以 '0' 开头：按次字符分派 0x/0b/0o 或十进制"
    },
    {
      "id": "DIGITS",
      "name": "十进制整数",
      "group": "number",
      "x": 500,
      "y": 330,
      "desc": "十进制整数位；可接 1toN 广播段、小数段或指数段"
    },
    {
      "id": "D_T",
      "name": "广播 t",
      "group": "number",
      "x": 600,
      "y": 330,
      "desc": "整数后已见 t/T：必须接 o/O，否则非法数字字面量"
    },
    {
      "id": "D_TO",
      "name": "广播 to",
      "group": "number",
      "x": 700,
      "y": 330,
      "desc": "已见 t/T o/O：必须接数字，否则非法数字字面量"
    },
    {
      "id": "D_BROAD",
      "name": "广播数字",
      "group": "number",
      "x": 800,
      "y": 330,
      "desc": "1toN 广播段数字（整体并入 NUMBER 记号，供 {1to16} 装饰符）；其后仍可接小数/指数段"
    },
    {
      "id": "D_DOT",
      "name": "小数点",
      "group": "number",
      "x": 600,
      "y": 430,
      "desc": "已消费 '.'（前瞻保证次字符为数字）：进入小数段"
    },
    {
      "id": "D_FRAC",
      "name": "小数部分",
      "group": "number",
      "x": 700,
      "y": 430,
      "desc": "小数位；记号升级为 FLOAT；其后可接指数段"
    },
    {
      "id": "D_EXP",
      "name": "指数 e",
      "group": "number",
      "x": 600,
      "y": 530,
      "desc": "已消费 e/E：必须接数字或符号+数字，否则非法数字字面量"
    },
    {
      "id": "D_EXP_SIGN",
      "name": "指数符号",
      "group": "number",
      "x": 700,
      "y": 530,
      "desc": "指数符号后必须接数字，否则非法数字字面量"
    },
    {
      "id": "D_EXP_D",
      "name": "指数数字",
      "group": "number",
      "x": 800,
      "y": 530,
      "desc": "指数位；记号升级为 FLOAT"
    },
    {
      "id": "HEX0",
      "name": "0x 后",
      "group": "number",
      "x": 600,
      "y": 120,
      "desc": "已消费 0x/0X：至少一位十六进制数字，否则非法数字字面量"
    },
    {
      "id": "HEX",
      "name": "十六进制",
      "group": "number",
      "x": 700,
      "y": 120,
      "desc": "十六进制数字；尾随标识符字符（如 0x1G）报非法数字字面量"
    },
    {
      "id": "BIN0",
      "name": "0b 后",
      "group": "number",
      "x": 600,
      "y": 180,
      "desc": "已消费 0b/0B：至少一位二进制数字，否则非法数字字面量"
    },
    {
      "id": "BIN",
      "name": "二进制",
      "group": "number",
      "x": 700,
      "y": 180,
      "desc": "二进制数字；尾随标识符字符（如 0b12）报非法数字字面量"
    },
    {
      "id": "OCT0",
      "name": "0o 后",
      "group": "number",
      "x": 600,
      "y": 240,
      "desc": "已消费 0o/0O：至少一位八进制数字，否则非法数字字面量"
    },
    {
      "id": "OCT",
      "name": "八进制",
      "group": "number",
      "x": 700,
      "y": 240,
      "desc": "八进制数字；尾随标识符字符（如 0o8）报非法数字字面量"
    },
    {
      "id": "DOT1",
      "name": "点",
      "group": "op",
      "x": 350,
      "y": 60,
      "desc": "已消费 '.'：再一个 '.' 为区间 ..，否则单字符标点"
    },
    {
      "id": "DOT2",
      "name": "双点",
      "group": "op",
      "x": 450,
      "y": 60,
      "desc": "已消费 '..'：第三个 '.' 为变参后缀 ...（优先于 ..），否则区间运算符"
    },
    {
      "id": "COLON",
      "name": "冒号后",
      "group": "op",
      "x": 300,
      "y": 600,
      "desc": "已消费一个 ':'：次字符为 ':' 合成 SCOPE 记号，否则回退为单字符 PUNCT"
    },
    {
      "id": "LT",
      "name": "<",
      "group": "op",
      "x": 560,
      "y": 60,
      "desc": "已消费 '<'：<< 或 <= 或单字符"
    },
    {
      "id": "GT",
      "name": ">",
      "group": "op",
      "x": 660,
      "y": 60,
      "desc": "已消费 '>'：>> 或 >= 或单字符"
    },
    {
      "id": "EQ",
      "name": "=",
      "group": "op",
      "x": 760,
      "y": 60,
      "desc": "已消费 '='：== 或单字符"
    },
    {
      "id": "BANG",
      "name": "!",
      "group": "op",
      "x": 860,
      "y": 60,
      "desc": "已消费 '!'：!= 或单字符"
    },
    {
      "id": "AMP",
      "name": "&",
      "group": "op",
      "x": 960,
      "y": 60,
      "desc": "已消费 '&'：&& 或单字符"
    },
    {
      "id": "PIPE",
      "name": "|",
      "group": "op",
      "x": 1060,
      "y": 60,
      "desc": "已消费 '|'：|| 或单字符"
    },
    {
      "id": "ERR",
      "name": "错误",
      "group": "error",
      "x": 1080,
      "y": 500,
      "desc": "错误汇（图示用）：发出诊断、终止扫描，已扫记号保留"
    }
  ],
  "transitions": [
    {
      "from": "START",
      "to": "START",
      "on": "newline",
      "depth": "0",
      "action": {
        "emit": "NEWLINE"
      },
      "record": true,
      "witness": "\n"
    },
    {
      "from": "START",
      "to": "START",
      "on": "newline",
      "depth": ">0",
      "action": {},
      "witness": "(\n)"
    },
    {
      "from": "START",
      "to": "START",
      "on": "ws",
      "action": {},
      "witness": "a b"
    },
    {
      "from": "START",
      "to": "SLASH",
      "on": "slash",
      "action": {},
      "record": true,
      "witness": "/"
    },
    {
      "from": "START",
      "to": "IDENT",
      "on": "id_start",
      "action": {},
      "record": true,
      "witness": "abc"
    },
    {
      "from": "START",
      "to": "ZERO",
      "on": "digit0",
      "action": {},
      "record": true,
      "witness": "0"
    },
    {
      "from": "START",
      "to": "DIGITS",
      "on": "digit_nonzero",
      "action": {},
      "record": true,
      "witness": "9"
    },
    {
      "from": "START",
      "to": "STR",
      "on": "quote",
      "action": {},
      "record": true,
      "witness": "\"a\""
    },
    {
      "from": "START",
      "to": "STR_BT",
      "on": "backtick",
      "action": {},
      "record": true,
      "witness": "`a`"
    },
    {
      "from": "START",
      "to": "START",
      "on": "meta",
      "action": {
        "emit": "META"
      },
      "record": true,
      "witness": "#x"
    },
    {
      "from": "START",
      "to": "START",
      "on": "semi",
      "action": {
        "emit": "SEMI"
      },
      "record": true,
      "witness": ";"
    },
    {
      "from": "START",
      "to": "DOT1",
      "on": "dot",
      "action": {},
      "record": true,
      "witness": "."
    },
    {
      "from": "START",
      "to": "LT",
      "on": "lt",
      "action": {},
      "record": true,
      "witness": "<"
    },
    {
      "from": "START",
      "to": "GT",
      "on": "gt",
      "action": {},
      "record": true,
      "witness": ">"
    },
    {
      "from": "START",
      "to": "EQ",
      "on": "eq",
      "action": {},
      "record": true,
      "witness": "="
    },
    {
      "from": "START",
      "to": "BANG",
      "on": "bang",
      "action": {},
      "record": true,
      "witness": "!"
    },
    {
      "from": "START",
      "to": "AMP",
      "on": "amp",
      "action": {},
      "record": true,
      "witness": "&"
    },
    {
      "from": "START",
      "to": "PIPE",
      "on": "pipe",
      "action": {},
      "record": true,
      "witness": "|"
    },
    {
      "from": "START",
      "to": "COLON",
      "on": "colon",
      "action": {},
      "record": true,
      "witness": "::"
    },
    {
      "from": "COLON",
      "to": "START",
      "on": "colon",
      "action": {
        "emit": "SCOPE"
      },
      "witness": "::"
    },
    {
      "from": "COLON",
      "to": "START",
      "on": "else",
      "action": {
        "emit": "PUNCT"
      },
      "peek": true,
      "witness": ":"
    },
    {
      "from": "START",
      "to": "START",
      "on": "punct_open",
      "action": {
        "emit": "PUNCT",
        "counter": "+1"
      },
      "record": true,
      "witness": "("
    },
    {
      "from": "START",
      "to": "START",
      "on": "punct_close",
      "depth": ">0",
      "action": {
        "emit": "PUNCT",
        "counter": "-1"
      },
      "record": true,
      "witness": "(]"
    },
    {
      "from": "START",
      "to": "START",
      "on": "punct_close",
      "depth": "0",
      "action": {
        "emit": "PUNCT"
      },
      "record": true,
      "witness": ")"
    },
    {
      "from": "START",
      "to": "START",
      "on": "punct",
      "action": {
        "emit": "PUNCT"
      },
      "record": true,
      "witness": "$"
    },
    {
      "from": "START",
      "to": "ERR",
      "on": "other",
      "action": {
        "error": "unexpected character '%c'",
        "at": "here"
      },
      "witness": "@"
    },
    {
      "from": "SLASH",
      "to": "LCOMM",
      "on": "slash",
      "action": {},
      "witness": "//x\n"
    },
    {
      "from": "SLASH",
      "to": "BCOMM",
      "on": "star",
      "action": {},
      "witness": "/*x*/"
    },
    {
      "from": "SLASH",
      "to": "START",
      "on": "else",
      "action": {
        "emit": "PUNCT"
      },
      "peek": true,
      "witness": "/"
    },
    {
      "from": "LCOMM",
      "to": "START",
      "on": "newline",
      "action": {},
      "peek": true,
      "witness": "//x\n"
    },
    {
      "from": "LCOMM",
      "to": "START",
      "on": "eof",
      "action": {},
      "peek": true,
      "witness": "//x"
    },
    {
      "from": "LCOMM",
      "to": "LCOMM",
      "on": "any",
      "action": {},
      "witness": "//x\n"
    },
    {
      "from": "BCOMM",
      "to": "BCOMM_STAR",
      "on": "star",
      "action": {},
      "witness": "/*x*/"
    },
    {
      "from": "BCOMM",
      "to": "BCOMM",
      "on": "newline",
      "action": {},
      "witness": "/*\n*/"
    },
    {
      "from": "BCOMM",
      "to": "ERR",
      "on": "eof",
      "action": {
        "error": "unterminated block comment",
        "at": "start"
      },
      "witness": "/*x"
    },
    {
      "from": "BCOMM",
      "to": "BCOMM",
      "on": "any",
      "action": {},
      "witness": "/*x*/"
    },
    {
      "from": "BCOMM_STAR",
      "to": "START",
      "on": "slash",
      "action": {},
      "witness": "/*x*/"
    },
    {
      "from": "BCOMM_STAR",
      "to": "BCOMM",
      "on": "newline",
      "action": {},
      "witness": "/*x*\ny*/"
    },
    {
      "from": "BCOMM_STAR",
      "to": "ERR",
      "on": "eof",
      "action": {
        "error": "unterminated block comment",
        "at": "start"
      },
      "witness": "/*x*"
    },
    {
      "from": "BCOMM_STAR",
      "to": "BCOMM",
      "on": "any",
      "action": {},
      "peek": true,
      "witness": "/*x*y*/"
    },
    {
      "from": "IDENT",
      "to": "IDENT",
      "on": "id_char",
      "action": {},
      "witness": "ab"
    },
    {
      "from": "IDENT",
      "to": "START",
      "on": "else",
      "action": {
        "emit": "IDENT"
      },
      "peek": true,
      "witness": "ab"
    },
    {
      "from": "STR",
      "to": "START",
      "on": "quote",
      "action": {
        "emit": "STRING"
      },
      "witness": "\"a\""
    },
    {
      "from": "STR",
      "to": "ERR",
      "on": "newline",
      "action": {
        "error": "unterminated string literal",
        "at": "start"
      },
      "witness": "\"ab\n"
    },
    {
      "from": "STR",
      "to": "ERR",
      "on": "eof",
      "action": {
        "error": "unterminated string literal",
        "at": "start"
      },
      "witness": "\"ab"
    },
    {
      "from": "STR",
      "to": "STR",
      "on": "any",
      "action": {},
      "witness": "\"ab\""
    },
    {
      "from": "STR_BT",
      "to": "START",
      "on": "backtick",
      "action": {
        "emit": "STRING"
      },
      "witness": "`a`"
    },
    {
      "from": "STR_BT",
      "to": "STR_ESC",
      "on": "backslash",
      "action": {},
      "witness": "`a\\nb`"
    },
    {
      "from": "STR_BT",
      "to": "ERR",
      "on": "newline",
      "action": {
        "error": "unterminated string literal",
        "at": "start"
      },
      "witness": "`ab\n"
    },
    {
      "from": "STR_BT",
      "to": "ERR",
      "on": "eof",
      "action": {
        "error": "unterminated string literal",
        "at": "start"
      },
      "witness": "`ab"
    },
    {
      "from": "STR_BT",
      "to": "STR_BT",
      "on": "any",
      "action": {},
      "witness": "`ab`"
    },
    {
      "from": "STR_ESC",
      "to": "ERR",
      "on": "newline",
      "action": {
        "error": "unterminated string literal",
        "at": "start"
      },
      "witness": "\"a\\\n"
    },
    {
      "from": "STR_ESC",
      "to": "ERR",
      "on": "eof",
      "action": {
        "error": "unterminated string literal",
        "at": "start"
      },
      "witness": "\"a\\"
    },
    {
      "from": "STR_ESC",
      "to": "STR_BT",
      "on": "any",
      "action": {},
      "witness": "`a\\nb`"
    },
    {
      "from": "ZERO",
      "to": "HEX0",
      "on": "xX",
      "action": {},
      "witness": "0x1"
    },
    {
      "from": "ZERO",
      "to": "BIN0",
      "on": "bB",
      "action": {},
      "witness": "0b1"
    },
    {
      "from": "ZERO",
      "to": "OCT0",
      "on": "oO",
      "action": {},
      "witness": "0o1"
    },
    {
      "from": "ZERO",
      "to": "DIGITS",
      "on": "digit",
      "action": {},
      "witness": "05"
    },
    {
      "from": "ZERO",
      "to": "D_T",
      "on": "tT",
      "action": {},
      "witness": "0t2"
    },
    {
      "from": "ZERO",
      "to": "D_DOT",
      "on": "dot",
      "next": [
        "digit"
      ],
      "action": {},
      "witness": "0.5"
    },
    {
      "from": "ZERO",
      "to": "START",
      "on": "dot",
      "action": {
        "emit": "NUMBER"
      },
      "peek": true,
      "witness": "0."
    },
    {
      "from": "ZERO",
      "to": "D_EXP",
      "on": "eE",
      "action": {},
      "witness": "0e3"
    },
    {
      "from": "ZERO",
      "to": "ERR",
      "on": "id_char",
      "action": {
        "error": "invalid numeric literal",
        "at": "start"
      },
      "witness": "0a"
    },
    {
      "from": "ZERO",
      "to": "START",
      "on": "else",
      "action": {
        "emit": "NUMBER"
      },
      "peek": true,
      "witness": "0"
    },
    {
      "from": "DIGITS",
      "to": "DIGITS",
      "on": "digit",
      "action": {},
      "witness": "12"
    },
    {
      "from": "DIGITS",
      "to": "D_T",
      "on": "tT",
      "action": {},
      "witness": "1t"
    },
    {
      "from": "DIGITS",
      "to": "D_DOT",
      "on": "dot",
      "next": [
        "digit"
      ],
      "action": {},
      "witness": "1.5"
    },
    {
      "from": "DIGITS",
      "to": "START",
      "on": "dot",
      "action": {
        "emit": "NUMBER"
      },
      "peek": true,
      "witness": "1.."
    },
    {
      "from": "DIGITS",
      "to": "D_EXP",
      "on": "eE",
      "action": {},
      "witness": "1e3"
    },
    {
      "from": "DIGITS",
      "to": "ERR",
      "on": "id_char",
      "action": {
        "error": "invalid numeric literal",
        "at": "start"
      },
      "witness": "1a"
    },
    {
      "from": "DIGITS",
      "to": "START",
      "on": "else",
      "action": {
        "emit": "NUMBER"
      },
      "peek": true,
      "witness": "1"
    },
    {
      "from": "D_T",
      "to": "D_TO",
      "on": "oO",
      "action": {},
      "witness": "1to2"
    },
    {
      "from": "D_T",
      "to": "ERR",
      "on": "else",
      "action": {
        "error": "invalid numeric literal",
        "at": "start"
      },
      "witness": "1t2"
    },
    {
      "from": "D_TO",
      "to": "D_BROAD",
      "on": "digit",
      "action": {},
      "witness": "1to2"
    },
    {
      "from": "D_TO",
      "to": "ERR",
      "on": "else",
      "action": {
        "error": "invalid numeric literal",
        "at": "start"
      },
      "witness": "1to"
    },
    {
      "from": "D_BROAD",
      "to": "D_BROAD",
      "on": "digit",
      "action": {},
      "witness": "1to23"
    },
    {
      "from": "D_BROAD",
      "to": "D_DOT",
      "on": "dot",
      "next": [
        "digit"
      ],
      "action": {},
      "witness": "1to16.5"
    },
    {
      "from": "D_BROAD",
      "to": "START",
      "on": "dot",
      "action": {
        "emit": "NUMBER"
      },
      "peek": true,
      "witness": "1to2."
    },
    {
      "from": "D_BROAD",
      "to": "D_EXP",
      "on": "eE",
      "action": {},
      "witness": "1to2e3"
    },
    {
      "from": "D_BROAD",
      "to": "ERR",
      "on": "id_char",
      "action": {
        "error": "invalid numeric literal",
        "at": "start"
      },
      "witness": "1to2x"
    },
    {
      "from": "D_BROAD",
      "to": "START",
      "on": "else",
      "action": {
        "emit": "NUMBER"
      },
      "peek": true,
      "witness": "1to2"
    },
    {
      "from": "D_DOT",
      "to": "D_FRAC",
      "on": "digit",
      "action": {},
      "witness": "1.5"
    },
    {
      "from": "D_FRAC",
      "to": "D_FRAC",
      "on": "digit",
      "action": {},
      "witness": "1.55"
    },
    {
      "from": "D_FRAC",
      "to": "D_EXP",
      "on": "eE",
      "action": {},
      "witness": "1.5e2"
    },
    {
      "from": "D_FRAC",
      "to": "ERR",
      "on": "id_char",
      "action": {
        "error": "invalid numeric literal",
        "at": "start"
      },
      "witness": "1.5x"
    },
    {
      "from": "D_FRAC",
      "to": "START",
      "on": "else",
      "action": {
        "emit": "FLOAT"
      },
      "peek": true,
      "witness": "1.5"
    },
    {
      "from": "D_EXP",
      "to": "D_EXP_D",
      "on": "digit",
      "action": {},
      "witness": "1e5"
    },
    {
      "from": "D_EXP",
      "to": "D_EXP_SIGN",
      "on": "plusminus",
      "action": {},
      "witness": "1e-5"
    },
    {
      "from": "D_EXP",
      "to": "ERR",
      "on": "else",
      "action": {
        "error": "invalid numeric literal",
        "at": "start"
      },
      "witness": "1e"
    },
    {
      "from": "D_EXP_SIGN",
      "to": "D_EXP_D",
      "on": "digit",
      "action": {},
      "witness": "1e-5"
    },
    {
      "from": "D_EXP_SIGN",
      "to": "ERR",
      "on": "else",
      "action": {
        "error": "invalid numeric literal",
        "at": "start"
      },
      "witness": "1e+"
    },
    {
      "from": "D_EXP_D",
      "to": "D_EXP_D",
      "on": "digit",
      "action": {},
      "witness": "1e55"
    },
    {
      "from": "D_EXP_D",
      "to": "ERR",
      "on": "id_char",
      "action": {
        "error": "invalid numeric literal",
        "at": "start"
      },
      "witness": "1e5e"
    },
    {
      "from": "D_EXP_D",
      "to": "START",
      "on": "else",
      "action": {
        "emit": "FLOAT"
      },
      "peek": true,
      "witness": "1e5"
    },
    {
      "from": "HEX0",
      "to": "HEX",
      "on": "hexdig",
      "action": {},
      "witness": "0x1"
    },
    {
      "from": "HEX0",
      "to": "ERR",
      "on": "else",
      "action": {
        "error": "invalid numeric literal",
        "at": "start"
      },
      "witness": "0x"
    },
    {
      "from": "HEX",
      "to": "HEX",
      "on": "hexdig",
      "action": {},
      "witness": "0x1F"
    },
    {
      "from": "HEX",
      "to": "ERR",
      "on": "id_char",
      "action": {
        "error": "invalid numeric literal",
        "at": "start"
      },
      "witness": "0x1G"
    },
    {
      "from": "HEX",
      "to": "START",
      "on": "else",
      "action": {
        "emit": "NUMBER"
      },
      "peek": true,
      "witness": "0x1"
    },
    {
      "from": "BIN0",
      "to": "BIN",
      "on": "bindig",
      "action": {},
      "witness": "0b1"
    },
    {
      "from": "BIN0",
      "to": "ERR",
      "on": "else",
      "action": {
        "error": "invalid numeric literal",
        "at": "start"
      },
      "witness": "0b2"
    },
    {
      "from": "BIN",
      "to": "BIN",
      "on": "bindig",
      "action": {},
      "witness": "0b10"
    },
    {
      "from": "BIN",
      "to": "ERR",
      "on": "id_char",
      "action": {
        "error": "invalid numeric literal",
        "at": "start"
      },
      "witness": "0b12"
    },
    {
      "from": "BIN",
      "to": "START",
      "on": "else",
      "action": {
        "emit": "NUMBER"
      },
      "peek": true,
      "witness": "0b1"
    },
    {
      "from": "OCT0",
      "to": "OCT",
      "on": "octdig",
      "action": {},
      "witness": "0o1"
    },
    {
      "from": "OCT0",
      "to": "ERR",
      "on": "else",
      "action": {
        "error": "invalid numeric literal",
        "at": "start"
      },
      "witness": "0o8"
    },
    {
      "from": "OCT",
      "to": "OCT",
      "on": "octdig",
      "action": {},
      "witness": "0o17"
    },
    {
      "from": "OCT",
      "to": "ERR",
      "on": "id_char",
      "action": {
        "error": "invalid numeric literal",
        "at": "start"
      },
      "witness": "0o18"
    },
    {
      "from": "OCT",
      "to": "START",
      "on": "else",
      "action": {
        "emit": "NUMBER"
      },
      "peek": true,
      "witness": "0o1"
    },
    {
      "from": "DOT1",
      "to": "DOT2",
      "on": "dot",
      "action": {},
      "witness": ".."
    },
    {
      "from": "DOT1",
      "to": "START",
      "on": "else",
      "action": {
        "emit": "PUNCT"
      },
      "peek": true,
      "witness": "."
    },
    {
      "from": "DOT2",
      "to": "START",
      "on": "dot",
      "action": {
        "emit": "PUNCT"
      },
      "witness": "..."
    },
    {
      "from": "DOT2",
      "to": "START",
      "on": "else",
      "action": {
        "emit": "PUNCT"
      },
      "peek": true,
      "witness": ".."
    },
    {
      "from": "LT",
      "to": "START",
      "on": "lt",
      "action": {
        "emit": "PUNCT"
      },
      "witness": "<<"
    },
    {
      "from": "LT",
      "to": "START",
      "on": "eq",
      "action": {
        "emit": "PUNCT"
      },
      "witness": "<="
    },
    {
      "from": "LT",
      "to": "START",
      "on": "else",
      "action": {
        "emit": "PUNCT"
      },
      "peek": true,
      "witness": "<"
    },
    {
      "from": "GT",
      "to": "START",
      "on": "gt",
      "action": {
        "emit": "PUNCT"
      },
      "witness": ">>"
    },
    {
      "from": "GT",
      "to": "START",
      "on": "eq",
      "action": {
        "emit": "PUNCT"
      },
      "witness": ">="
    },
    {
      "from": "GT",
      "to": "START",
      "on": "else",
      "action": {
        "emit": "PUNCT"
      },
      "peek": true,
      "witness": ">"
    },
    {
      "from": "EQ",
      "to": "START",
      "on": "eq",
      "action": {
        "emit": "PUNCT"
      },
      "witness": "=="
    },
    {
      "from": "EQ",
      "to": "START",
      "on": "else",
      "action": {
        "emit": "PUNCT"
      },
      "peek": true,
      "witness": "="
    },
    {
      "from": "BANG",
      "to": "START",
      "on": "eq",
      "action": {
        "emit": "PUNCT"
      },
      "witness": "!="
    },
    {
      "from": "BANG",
      "to": "START",
      "on": "else",
      "action": {
        "emit": "PUNCT"
      },
      "peek": true,
      "witness": "!"
    },
    {
      "from": "AMP",
      "to": "START",
      "on": "amp",
      "action": {
        "emit": "PUNCT"
      },
      "witness": "&&"
    },
    {
      "from": "AMP",
      "to": "START",
      "on": "else",
      "action": {
        "emit": "PUNCT"
      },
      "peek": true,
      "witness": "&"
    },
    {
      "from": "PIPE",
      "to": "START",
      "on": "pipe",
      "action": {
        "emit": "PUNCT"
      },
      "witness": "||"
    },
    {
      "from": "PIPE",
      "to": "START",
      "on": "else",
      "action": {
        "emit": "PUNCT"
      },
      "peek": true,
      "witness": "|"
    }
  ]
};

  /* 注意：不含 backslash —— 反斜杠不属于任何具体字符类（不在 is_punct
   * 中），必须落进 other 由 START 报 unexpected character。
   * colon 独立成类：`::` 合成 SCOPE，单个 `:` 回退为 PUNCT。 */
  var SPECIFIC = ['newline', 'ws', 'slash', 'star', 'quote', 'backtick',
                  'semi', 'meta', 'dot', 'colon', 'lt', 'gt', 'eq', 'bang',
                  'amp', 'pipe', 'punct', 'id_start', 'digit'];

  function isIdStart(ch) {
    var c = ch.charCodeAt(0);
    return (c >= 65 && c <= 90) || (c >= 97 && c <= 122) || ch === '_';
  }

  /* 字符类判定。quote 类在 STR 态匹配存储的开引号字符，其余态匹配引号。 */
  function matchCls(cls, ch, stateId, quote) {
    if (cls === 'eof') { return ch === null; }
    if (cls === 'any') { return ch !== null; }
    if (cls === 'else') { return true; }
    if (cls === 'other') {
      if (ch === null) { return false; }
      for (var i = 0; i < SPECIFIC.length; i++) {
        if (matchCls(SPECIFIC[i], ch, stateId, quote)) { return false; }
      }
      return true;
    }
    if (ch === null) { return false; }
    var c = ch.charCodeAt(0);
    switch (cls) {
      case 'newline': return ch === '\n' || ch === '\r';
      case 'ws': return ch === ' ' || ch === '\t';
      case 'slash': return ch === '/';
      case 'star': return ch === '*';
      case 'backslash': return ch === '\\';
      case 'quote':
        if (stateId === 'STR') { return ch === quote; }
        return ch === '\'' || ch === '"';
      case 'backtick': return ch === '`';
      case 'semi': return ch === ';';
      case 'meta': return ch === DATA.meta_prefix;
      case 'dot': return ch === '.';
      case 'colon': return ch === ':';
      case 'lt': return ch === '<';
      case 'gt': return ch === '>';
      case 'eq': return ch === '=';
      case 'bang': return ch === '!';
      case 'amp': return ch === '&';
      case 'pipe': return ch === '|';
      case 'punct_open': return ch === '(' || ch === '[';
      case 'punct_close': return ch === ')' || ch === ']';
      case 'punct': return '+-*/%&|^~!<>=?,{}()[]$'.indexOf(ch) !== -1;
      case 'id_start': return isIdStart(ch);
      case 'id_char': return isIdStart(ch) || (c >= 48 && c <= 57);
      case 'digit': return c >= 48 && c <= 57;
      case 'digit_nonzero': return c >= 49 && c <= 57;
      case 'digit0': return ch === '0';
      case 'hexdig': return (c >= 48 && c <= 57) || (c >= 97 && c <= 102) ||
                            (c >= 65 && c <= 70);
      case 'bindig': return ch === '0' || ch === '1';
      case 'octdig': return c >= 48 && c <= 55;
      case 'xX': return ch === 'x' || ch === 'X';
      case 'bB': return ch === 'b' || ch === 'B';
      case 'oO': return ch === 'o' || ch === 'O';
      case 'tT': return ch === 't' || ch === 'T';
      case 'eE': return ch === 'e' || ch === 'E';
      case 'plusminus': return ch === '+' || ch === '-';
      default: return false;
    }
  }

  /* 按 JSON 转移表驱动（转移数组顺序即分派优先级）。
   * 输入为字符串（列号按 UTF-16 码元计，与 C 的字节列号在 ASCII 输入上
   * 一致）。返回 { tokens, error, steps }：error 为 {line,col,msg} 或 null；
   * trace 为真时 steps 记录每一步（供交互演示）。 */
  function simulate(input, opts) {
    var trace = !!(opts && opts.trace);
    var byFrom = {};
    DATA.transitions.forEach(function (t) {
      (byFrom[t.from] = byFrom[t.from] || []).push(t);
    });
    var p = 0, line = 1, lineStart = 0, depth = 0;
    if (input.length > 0 && input.charCodeAt(0) === 0xFEFF) { p = 1; lineStart = 1; }
    var tokStart = { off: 0, line: 1, col: 1 };
    var quote = '';
    var tokens = [];
    var steps = [];
    var state = 'START';

    function at() { return p < input.length ? input.charAt(p) : null; }
    function nextAt() { return p + 1 < input.length ? input.charAt(p + 1) : null; }
    function curCol() { return p - lineStart + 1; }

    function pick() {
      var list = byFrom[state] || [];
      for (var i = 0; i < list.length; i++) {
        var t = list[i];
        if (!matchCls(t.on, at(), state, quote)) { continue; }
        if (t.depth === '0' && depth !== 0) { continue; }
        if (t.depth === '>0' && depth <= 0) { continue; }
        if (t.next) {
          var nx = nextAt();
          if (nx === null) { continue; }
          var hit = false;
          for (var k = 0; k < t.next.length; k++) {
            if (matchCls(t.next[k], nx, state, quote)) { hit = true; break; }
          }
          if (!hit) { continue; }
        }
        return t;
      }
      return null;
    }

    for (var guard = 0; guard < 1000000; guard++) {
      if (state === 'START' && at() === null) { break; }
      var t = pick();
      if (!t) { throw new Error('lexer-dfa: no transition from ' + state +
                                ' at offset ' + p); }
      if (t.record) { tokStart = { off: p, line: line, col: curCol() }; }
      if (trace) { steps.push({ pos: p, line: line, col: curCol(), state: state,
                                trans: t, depth: depth, ntok: tokens.length }); }
      var act = t.action || {};
      if (act.error) {
        var msg = act.error.indexOf('%c') !== -1
          ? act.error.replace('%c', at())
          : act.error;
        var epos = act.at === 'here'
          ? { line: line, col: curCol() }
          : { line: tokStart.line, col: tokStart.col };
        return { tokens: tokens, error: { line: epos.line, col: epos.col,
                                          msg: msg }, steps: steps };
      }
      if (act.counter === '+1') { depth++; }
      if (act.counter === '-1') { depth--; }
      var consume = 1;
      if (t.on === 'newline' && at() === '\r' && nextAt() === '\n') { consume = 2; }
      if (!t.peek) {
        if (t.on === 'newline') { p += consume; line++; lineStart = p; }
        else { p += 1; }
      }
      if (act.emit) {
        var text = act.emit === 'NEWLINE' ? '\n' : input.slice(tokStart.off, p);
        tokens.push({ kind: act.emit, text: text, line: tokStart.line,
                      col: tokStart.col });
      }
      state = t.to;
      if (t.to === 'STR') { quote = input.charAt(tokStart.off); }
    }
    tokens.push({ kind: 'EOF', text: '', line: line, col: p - lineStart + 1 });
    return { tokens: tokens, error: null, steps: steps };
  }

  /* 与 C 端 lang_lex_dump_tokens 逐字节一致的序列化。 */
  function dump(tokens) {
    var out = [];
    for (var i = 0; i < tokens.length; i++) {
      var t = tokens[i];
      var esc = t.text
        .replace(/\\/g, '\\\\')
        .replace(/"/g, '\\"')
        .replace(/\n/g, '\\n')
        .replace(/\r/g, '\\r')
        .replace(/\t/g, '\\t');
      out.push(t.line + ':' + t.col + ' ' + t.kind + ' "' + esc + '"');
    }
    return out.length ? out.join('\n') + '\n' : '';
  }

  return { data: DATA, simulate: simulate, dump: dump };
});

