---
card_id: TC-266
title: 抽取 config/theme 共享的扁平 JSONC 扫描器
level: L1
status: Confirmed
owner: funnyddq
created: 2026-12-02
confirmed: 2026-12-02
related_adr: []
related_task: [P22 可维护性]
related_inv: [INV-01, INV-05, INV-08]
---

# TC-266 抽取 `config`/`theme` 共享的扁平 JSONC 扫描器

## 目标

`src/config.c` 的 `Cursor/skip_ws/parse_string/match_word` 与 `src/theme.c`
的 `TCursor/tskip/tstring` 是同一套扁平 JSONC 底层扫描的两份实现。抽出
一份 `src/jsonc.c/.h` 供两者复用，消除重复；解析结果、错误码、错误消息
与行号定位保持不变。

## 依据

- 规范：`docs/05-high-level-design.md` §1（`config`、`theme` 职责）。
- 不变量：INV-01、INV-05、INV-08。
- 级别：L1（内部去重，不改配置/主题的公开接口与诊断契约）。

## 设计方案

### 1. 改动点与文件

- `src/jsonc.h`（新增）：`JsoncCursor { const char *p; int line; }` 与
  `jsonc_init/skip_ws/parse_string/match_word/parse_int/parse_bool/
  expect_char`；错误经调用方回调上报（行号 + 消息），不拥有错误结构。
- `src/jsonc.c`（新增）：从 `config.c` 提取的底层扫描实现；主题解析
  需要的「无数组/嵌套」子集由同一实现自然覆盖。
- `src/config.c`：`Cursor` 改为持有 `JsoncCursor`；`skip_ws`/`parse_string`/
  `match_word` 等改为薄封装，保留原有错误消息、行号与返回值。
- `src/theme.c`：`TCursor` 同上替换；删除重复的 `tskip/tstring` 实现。
- `src/CMakeLists.txt`、`docs/05-high-level-design.md` §1、
  `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`。

### 2. 取向

- 只提取**语义完全一致**的底层原语；凡两处错误文案或可接受语法不同的
  地方，保留各自的薄封装，不在共享层做统一。
- 共享层不感知 `TatumConfig`/`TatumTheme`，不含键名与业务校验。
- 行号推进规则以 `config.c` 现有实现为准，逐行比对 `theme.c` 的差异。

### 3. 兼容性与影响面

- 公共头 `src/config.h`、`src/theme.h` 不变。
- 配置/主题文件的成功解析结果、失败行号与消息必须逐字节一致。
- 不触碰 CLI 选项、生成物、Golden、CTest 登记。

### 4. 被否决的方案

- **把两套解析器强行合并成一个通用 JSON 库**：会改变可接受语法与错误
  文案，超出 L1，否决。
- **theme.c 直接 include config.c**：造成模块反向依赖，否决。
- **复制第三份扫描器**：与目标相反，否决。

### 5. 验证方式

- 基线：拆分前 Debug/Release 全量 CTest 全绿（286/286）。
- 拆分后：`test_config`、`test_theme`、`golden_cli_*`（含
  `--show-config`）、`unit_python` 与全量 CTest 全绿；配置/主题错误用例
  的消息与行号逐字节一致；文档与生成物检查同上。

## 允许改动的文件（白名单）

- `src/jsonc.h`
- `src/jsonc.c`
- `src/config.c`
- `src/theme.c`
- `src/CMakeLists.txt`
- `docs/05-high-level-design.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/` 本轮交接记录
- `.ai/task-cards/TC-266-jsonc-shared-scanner.md`

## 明确禁止

- 不得改 `src/config.h`、`src/theme.h`、CLI 选项、配置默认值、诊断码、
  Golden、`tests/test-cases.cmake`。
- 不得放宽或收紧两处现有可接受的 JSONC 语法。

## 验收

- [x] 拆分后 Debug/Release 全量 CTest 全绿且用例数不变
- [x] 配置/主题成功与失败用例的输出、行号、消息逐字节一致
- [x] 相关检查脚本通过，无新增编译警告
- [x] 受控文档已升版，提交信息含 `TC-266`

## 实际改动 / 偏离项（完成后填写）

- 实际新增：`src/jsonc.h`（`JsoncStatus`、`jsonc_skip_ws`、
  `jsonc_match_word`、`jsonc_is_alnum`）与 `src/jsonc.c`；
  `config.c` 的 `skip_ws`、`theme.c` 的 `tskip` 改为薄封装，
  `is_alnum`/`match_word` 的本地实现删除。
- 偏离 1（API 形态）：采用「`const char **p` + `int *line`」而非卡内
  写的 `JsoncCursor` 结构体。`Cursor`/`TCursor` 各自还带错误结构，
  内嵌会迫使全文 `c->p` → `c->c.p` 的大面积改动；指针形式同样只有
  一份实现，且风险更低。
- 偏离 2：未抽 `parse_string`/`parse_int`/`parse_bool`。两处字符串
  解析在转义与超长策略上语义不同，整数/布尔解析只存在于 config，
  按卡内「只提取语义完全一致的原语」保留各自实现。
- 偏离 3（白名单外）：`tests/unit/CMakeLists.txt` 给 `test_config`
  的源列表补 `jsonc.c`——它直接编译 `config.c`、不链 `tatum_core`；
  仅为构建接线，无测试内容变化。
- 验证：Debug/Release 全量 CTest 各 286/286；`test_config`、
  `test_theme`、`unit_python` 与全部 CLI golden 全绿；
  `check_insn_tables.py`、`gen_test_docs.py --check`、
  `gen_diag_codes.py --check`（902/902）、`check_docs.py`、
  `doc_version.py --check` 均通过，无新增警告。
