# 运行 CTest 并生成自包含的 HTML 测试报告。
#
# 用法（由 tests/CMakeLists.txt 的 test-report 目标调用）：
#   cmake -DCTEST=<ctest> -DBUILD_DIR=<构建目录> -DCONFIG=Debug
#         -DJUNIT=<junit.xml> -DREPORT=<index.html> -P generate.cmake
#
# 即使存在失败的测试，仍会生成报告（构建目标不因测试失败而中断）。

cmake_minimum_required(VERSION 3.21)

foreach(var CTEST BUILD_DIR CONFIG JUNIT REPORT TESTS_DIR)
    if(NOT DEFINED ${var})
        message(FATAL_ERROR "缺少参数 -D${var}=...")
    endif()
endforeach()

get_filename_component(project_dir "${TESTS_DIR}" DIRECTORY)

get_filename_component(junit_dir "${JUNIT}" DIRECTORY)
file(MAKE_DIRECTORY "${junit_dir}")
get_filename_component(report_dir "${REPORT}" DIRECTORY)
file(MAKE_DIRECTORY "${report_dir}")
file(MAKE_DIRECTORY "${report_dir}/cases")

# ---------------- 运行测试 ----------------

# 单配置生成器（Makefile/Ninja）下 $<CONFIG> 可能为空，此时不传 -C
set(ctest_cmd "${CTEST}" --test-dir "${BUILD_DIR}")
if(NOT CONFIG STREQUAL "")
    list(APPEND ctest_cmd -C "${CONFIG}")
endif()
list(APPEND ctest_cmd --output-junit "${JUNIT}")

execute_process(
    COMMAND ${ctest_cmd}
    RESULT_VARIABLE test_rc)

if(NOT EXISTS "${JUNIT}")
    message(FATAL_ERROR "测试未生成 JUnit 结果：${JUNIT}")
endif()

# ---------------- 文本处理工具 ----------------

function(xml_unescape input out_var)
    string(REPLACE "&lt;" "<" s "${input}")
    string(REPLACE "&gt;" ">" s "${s}")
    string(REPLACE "&quot;" "\"" s "${s}")
    string(REPLACE "&apos;" "'" s "${s}")
    string(REPLACE "&amp;" "&" s "${s}")
    set(${out_var} "${s}" PARENT_SCOPE)
endfunction()

function(html_escape input out_var)
    string(REPLACE "&" "&amp;" s "${input}")
    string(REPLACE "<" "&lt;" s "${s}")
    string(REPLACE ">" "&gt;" s "${s}")
    string(REPLACE "\"" "&quot;" s "${s}")
    set(${out_var} "${s}" PARENT_SCOPE)
endfunction()

# 秒（字符串，如 "0.0104357"）→ 毫秒整数
function(seconds_to_ms sec out_var)
    set(ms 0)
    if(sec MATCHES "^([0-9]+)(\\.([0-9]+))?")
        set(whole "${CMAKE_MATCH_1}")
        set(frac "${CMAKE_MATCH_3}")
        if(frac STREQUAL "")
            set(frac "0")
        endif()
        string(SUBSTRING "${frac}000" 0 3 frac3)
        string(REGEX REPLACE "^0+" "" frac3 "${frac3}")
        if(frac3 STREQUAL "")
            set(frac3 "0")
        endif()
        math(EXPR ms "${whole} * 1000 + ${frac3}")
    endif()
    set(${out_var} "${ms}" PARENT_SCOPE)
endfunction()

function(format_ms ms out_var)
    if(ms GREATER_EQUAL 1000)
        math(EXPR whole "${ms} / 1000")
        math(EXPR frac "${ms} % 1000")
        set(frac_str "${frac}")
        string(LENGTH "${frac_str}" frac_len)
        if(frac_len EQUAL 1)
            set(frac_str "00${frac_str}")
        elseif(frac_len EQUAL 2)
            set(frac_str "0${frac_str}")
        endif()
        set(${out_var} "${whole}.${frac_str} s" PARENT_SCOPE)
    else()
        set(${out_var} "${ms} ms" PARENT_SCOPE)
    endif()
endfunction()

# 在 haystack 中从 offset 位置开始查找 needle，结果写入 out_var（未找到为 -1）
function(find_from haystack offset needle out_var)
    string(LENGTH "${haystack}" hlen)
    if(offset GREATER_EQUAL hlen)
        set(${out_var} -1 PARENT_SCOPE)
        return()
    endif()
    math(EXPR remain "${hlen} - ${offset}")
    string(SUBSTRING "${haystack}" "${offset}" "${remain}" tail)
    string(FIND "${tail}" "${needle}" rel)
    if(rel EQUAL -1)
        set(${out_var} -1 PARENT_SCOPE)
    else()
        math(EXPR abs "${offset} + ${rel}")
        set(${out_var} "${abs}" PARENT_SCOPE)
    endif()
endfunction()

# 从 golden 测试定义中提取错误用例的期望匹配模式（形如 fail_xxx:pattern）
set(golden_cmake "${TESTS_DIR}/golden/CMakeLists.txt")
if(EXISTS "${golden_cmake}")
    file(READ "${golden_cmake}" golden_cmake_text)
    string(REGEX MATCHALL "fail_[A-Za-z0-9_]+:[^\"]*" fail_specs "${golden_cmake_text}")
    foreach(spec ${fail_specs})
        string(FIND "${spec}" ":" colon_pos)
        if(colon_pos GREATER -1)
            string(SUBSTRING "${spec}" 0 "${colon_pos}" fail_case)
            math(EXPR pattern_start "${colon_pos} + 1")
            string(LENGTH "${spec}" spec_len)
            math(EXPR pattern_len "${spec_len} - ${pattern_start}")
            string(SUBSTRING "${spec}" "${pattern_start}" "${pattern_len}" fail_pattern)
            set("fail_pattern_${fail_case}" "${fail_pattern}")
        endif()
    endforeach()
endif()

# 用例说明数据（tests/test-cases.cmake）：每个 CTest 用例一条
# tatum_case_descr，写入 GLOBAL 属性 tcd:<name>:<field>，由
# description_html() 渲染到用例详情页。
include("${TESTS_DIR}/test-cases.cmake")

# 用例说明面板（数据缺失时输出空串，不影响报告其余部分）
function(description_html name out_var)
    get_property(p GLOBAL PROPERTY "tcd:${name}:purpose")
    if(p STREQUAL "")
        set(${out_var} "" PARENT_SCOPE)
        return()
    endif()
    get_property(g GLOBAL PROPERTY "tcd:${name}:group")
    get_property(c GLOBAL PROPERTY "tcd:${name}:conditions")
    get_property(r GLOBAL PROPERTY "tcd:${name}:results")
    html_escape("${p}" p)
    html_escape("${c}" c)
    html_escape("${r}" r)
    set(panel "  <section class=\"panel\">\n    <h2>用例说明</h2>\n    <div class=\"detail-body\">\n")
    string(APPEND panel "      <p class=\"desc\"><strong>测试目的：</strong>${p}</p>\n")
    string(APPEND panel "      <p class=\"desc\"><strong>测试条件：</strong>${c}</p>\n")
    string(APPEND panel "      <p class=\"desc\"><strong>可能出现的测试结果：</strong>${r}</p>\n")
    string(APPEND panel "    </div>\n  </section>\n")
    set(${out_var} "${panel}" PARENT_SCOPE)
endfunction()

# 读取文件并转成带标题的代码块；文件不存在时输出空串
function(code_block path out_var)
    if(NOT EXISTS "${path}")
        set(${out_var} "" PARENT_SCOPE)
        return()
    endif()
    file(RELATIVE_PATH rel "${project_dir}" "${path}")
    file(READ "${path}" content)
    html_escape("${content}" content_html)
    set(${out_var}
        "<div class=\"fname\">${rel}</div>\n<pre class=\"code\">${content_html}</pre>\n"
        PARENT_SCOPE)
endfunction()

# 按用例名收集输入文件内容（单元测试取 .c，golden 取 .tasm）
function(case_files name out_var)
    set(blocks "")
    if(name MATCHES "^golden_(.+)$")
        set(case_name "${CMAKE_MATCH_1}")
        set(paths
            "${TESTS_DIR}/golden/cases/${case_name}.tasm"
            "${TESTS_DIR}/golden/fail_cases/${case_name}.tasm")
        foreach(path ${paths})
            if(EXISTS "${path}")
                code_block("${path}" block)
                string(APPEND blocks "${block}")
            endif()
        endforeach()
    elseif(name MATCHES "^test_")
        code_block("${TESTS_DIR}/unit/${name}.c" block)
        string(APPEND blocks "${block}")
    elseif(name MATCHES "^macro_(.+)$")
        code_block("${TESTS_DIR}/unit/nasm_macros/test_${CMAKE_MATCH_1}.c"
                   block)
        string(APPEND blocks "${block}")
    endif()
    set(${out_var} "${blocks}" PARENT_SCOPE)
endfunction()

# 期望结果列：golden 正常用例取 expected 文件，错误用例取期望的报错匹配模式
function(expected_html name out_var)
    set(html "")
    if(name MATCHES "^golden_(.+)$")
        set(case_name "${CMAKE_MATCH_1}")
        set(exp_file "${TESTS_DIR}/golden/expected/${case_name}.asm")
        if(EXISTS "${exp_file}")
            file(READ "${exp_file}" content)
            html_escape("${content}" content_html)
            set(html "<pre class=\"code\">${content_html}</pre>\n")
        elseif(DEFINED "fail_pattern_${case_name}")
            html_escape("应非零退出，且 stderr 匹配：${fail_pattern_${case_name}}"
                        reason)
            set(html "<pre class=\"code reason\">${reason}</pre>\n")
        endif()
    elseif(name MATCHES "^test_" OR name MATCHES "^macro_")
        set(html "<pre class=\"code reason\">单元测试内部断言，期望全部检查通过</pre>\n")
    endif()
    set(${out_var} "${html}" PARENT_SCOPE)
endfunction()

# 实际输出列：golden 正常用例取构建目录下的 .out，其余用例取 ctest 捕获的输出
function(actual_html name stdout out_var)
    set(html "")
    if(name MATCHES "^golden_(.+)$")
        set(case_name "${CMAKE_MATCH_1}")
        set(out_file "${BUILD_DIR}/tests/golden/${case_name}.out")
        if(EXISTS "${out_file}")
            file(READ "${out_file}" content)
            html_escape("${content}" content_html)
            set(html "<pre class=\"code\">${content_html}</pre>\n")
        endif()
    endif()
    if(html STREQUAL "" AND NOT stdout STREQUAL "")
        html_escape("${stdout}" stdout_html)
        set(html "<pre class=\"code\">${stdout_html}</pre>\n")
    endif()
    if(html STREQUAL "")
        set(html "<pre class=\"code reason\">（无输出）</pre>\n")
    endif()
    set(${out_var} "${html}" PARENT_SCOPE)
endfunction()

# 用例类型（用于类型列与筛选）
function(case_type name out_var)
    if(name MATCHES "^macro_")
        set(${out_var} "宏" PARENT_SCOPE)
    elseif(name MATCHES "^golden_fail_")
        set(${out_var} "Golden 错误" PARENT_SCOPE)
    elseif(name MATCHES "^golden_")
        set(${out_var} "Golden 正常" PARENT_SCOPE)
    elseif(name MATCHES "^test_")
        set(${out_var} "单元" PARENT_SCOPE)
    else()
        set(${out_var} "其他" PARENT_SCOPE)
    endif()
endfunction()

# 单个用例的独立详情页正文（点击用例后在新标签页打开）
function(case_page_body out_var name status tsec detail stdout ctest_cmd run_cmd)
    html_escape("${name}" name_html)
    seconds_to_ms("${tsec}" ms)
    format_ms("${ms}" time_html)

    case_type("${name}" type_label)
    html_escape("${type_label}" type_html)

    case_files("${name}" input_html)
    expected_html("${name}" expect_html)
    actual_html("${name}" "${stdout}" actual_out_html)
    description_html("${name}" desc_panel)

    set(status_text "通过")
    if(status STREQUAL "skip")
        set(status_text "跳过")
    elseif(NOT status STREQUAL "pass")
        set(status_text "失败")
    endif()

    # 测试命令面板：ctest 重跑命令 + 实际执行的命令
    set(cmd_rows "")
    if(NOT ctest_cmd STREQUAL "")
        html_escape("${ctest_cmd}" cmd_html)
        string(APPEND cmd_rows
            "      <div class=\"fname\">重新运行本用例（ctest）</div>\n"
            "      <div class=\"cmdrow\">\n"
            "        <pre class=\"code cmd\" id=\"cmd-ctest\">${cmd_html}</pre>\n"
            "        <div class=\"cmdbtns\">\n"
            "          <button type=\"button\" class=\"cmdbtn\" data-cmd=\"cmd-ctest\">复制命令</button>\n"
            "        </div>\n"
            "      </div>\n")
    endif()
    if(NOT run_cmd STREQUAL "")
        html_escape("${run_cmd}" cmd_html)
        string(APPEND cmd_rows
            "      <div class=\"fname\">实际执行的命令</div>\n"
            "      <div class=\"cmdrow\">\n"
            "        <pre class=\"code cmd\" id=\"cmd-run\">${cmd_html}</pre>\n"
            "        <div class=\"cmdbtns\">\n"
            "          <button type=\"button\" class=\"cmdbtn\" data-cmd=\"cmd-run\">复制命令</button>\n"
            "        </div>\n"
            "      </div>\n")
    endif()
    set(cmd_panel "")
    if(NOT cmd_rows STREQUAL "")
        set(cmd_panel
            "  <section class=\"panel\">\n    <h2>测试命令</h2>\n    <div class=\"detail-body\">\n${cmd_rows}    </div>\n  </section>\n")
    endif()

    set(fail_panel "")
    if(NOT status STREQUAL "pass")
        if(detail STREQUAL "")
            set(detail "（无输出）")
        endif()
        html_escape("${detail}" detail_html)
        set(fail_panel "  <section class=\"panel\">\n    <h2>失败信息</h2>\n    <div class=\"detail-body\">\n<pre>${detail_html}</pre>    </div>\n  </section>\n")
    endif()

    set(status_cls "")
    if(NOT status STREQUAL "pass" AND NOT status STREQUAL "skip")
        set(status_cls " bad")
    endif()

    set(body "<main class=\"wrap\">
<header class=\"hero\">
  <h1>${name_html}<span class=\"badge${status_cls}\">${status_text}</span></h1>
  <p class=\"meta\">类型：${type_html} · 耗时：${time_html} · <a class=\"back\" href=\"../index.html\">返回测试报告</a></p>
</header>
${desc_panel}${cmd_panel}  <section class=\"panel\">
    <h2>输入文件</h2>
    <div class=\"detail-body\">
${input_html}    </div>
  </section>
  <section class=\"panel\">
    <h2>期望结果 / 实际输出</h2>
    <div class=\"detail-body\">
      <div class=\"diff\">
        <div class=\"col\"><div class=\"colhead\">期望结果</div>
${expect_html}        </div>
        <div class=\"col\"><div class=\"colhead\">实际输出</div>
${actual_out_html}        </div>
      </div>
    </div>
  </section>
${fail_panel}</main>
")
    set(${out_var} "${body}" PARENT_SCOPE)
endfunction()

# 生成一行，用例名链接到独立详情页（新标签页打开）
function(build_row out_var name status tsec detail)
    html_escape("${name}" name_html)
    seconds_to_ms("${tsec}" ms)
    format_ms("${ms}" time_html)

    case_type("${name}" type_label)
    html_escape("${type_label}" type_html)
    set(type_cell "<span class=\"type\" data-type=\"${type_html}\" title=\"点击仅显示该类型\">${type_html}</span>")
    set(name_cell "<a class=\"case-link\" href=\"cases/${name}.html\" target=\"_blank\" rel=\"noopener\">${name_html}</a>")

    if(status STREQUAL "pass")
        set(row "<tr>\n  <td><span class=\"pill pass\">通过</span></td>\n  <td>${type_cell}</td>\n  <td class=\"name\">${name_cell}</td>\n  <td class=\"num\">${time_html}</td>\n</tr>\n")
    elseif(status STREQUAL "skip")
        set(row "<tr>\n  <td><span class=\"pill skip\">跳过</span></td>\n  <td>${type_cell}</td>\n  <td class=\"name\">${name_cell}</td>\n  <td class=\"num\">${time_html}</td>\n</tr>\n")
    else()
        if(detail STREQUAL "")
            set(detail "（无输出）")
        endif()
        html_escape("${detail}" detail_html)
        set(row "<tr class=\"fail\">\n  <td><span class=\"pill fail\">失败</span></td>\n  <td>${type_cell}</td>\n  <td class=\"name\">${name_cell}</td>\n  <td class=\"num\">${time_html}</td>\n</tr>\n<tr class=\"fail\"><td colspan=\"4\"><details><summary>查看失败输出</summary><pre>${detail_html}</pre></details></td></tr>\n")
    endif()
    # 每个用例包在一个 tbody 中，便于分页、类型/状态筛选与耗时排序
    set(${out_var}
        "<tbody class=\"case-group\" data-type=\"${type_html}\" data-status=\"${status}\" data-ms=\"${ms}\">\n${row}</tbody>\n"
        PARENT_SCOPE)
endfunction()

# ---------------- 每个用例的命令行 ----------------

# 经 ctest --show-only=json-v1 取得每个测试展开生成器表达式后的完整
# 命令行，供详情页展示「重新运行」与「实际执行的命令」。获取失败时
# 仅不展示命令面板，不影响报告其余部分。
set(show_args --test-dir "${BUILD_DIR}")
if(NOT CONFIG STREQUAL "")
    list(APPEND show_args -C "${CONFIG}")
endif()
execute_process(
    COMMAND "${CTEST}" ${show_args} --show-only=json-v1
    RESULT_VARIABLE show_rc
    OUTPUT_VARIABLE show_json
    ERROR_QUIET)

set(have_commands 0)
if(show_rc EQUAL 0 AND NOT show_json STREQUAL "")
    string(JSON test_count ERROR_VARIABLE json_err LENGTH "${show_json}" tests)
    if(NOT json_err AND test_count GREATER 0)
        set(have_commands 1)
    endif()
endif()

if(have_commands)
    math(EXPR last_test "${test_count} - 1")
    foreach(ti RANGE 0 ${last_test})
        string(JSON show_name GET "${show_json}" tests ${ti} name)
        string(JSON show_cmd_len LENGTH "${show_json}" tests ${ti} command)
        set("cmdc_${show_name}" "${show_cmd_len}")
        if(show_cmd_len GREATER 0)
            math(EXPR last_arg "${show_cmd_len} - 1")
            foreach(ai RANGE 0 ${last_arg})
                string(JSON show_arg GET "${show_json}" tests ${ti} command ${ai})
                set("cmd_${show_name}_${ai}" "${show_arg}")
            endforeach()
        endif()
    endforeach()
endif()

# 命令行参数加引号：为空或含空白、引号、shell 特殊字符时加双引号
function(shell_quote arg out_var)
    if(arg STREQUAL "" OR arg MATCHES "[ \"&|<>^]")
        string(REPLACE "\"" "\\\"" s "${arg}")
        set(${out_var} "\"${s}\"" PARENT_SCOPE)
    else()
        set(${out_var} "${arg}" PARENT_SCOPE)
    endif()
endfunction()

# 把 ctest 命令数组拼成单行命令字符串
function(join_command name out_var)
    set(line "")
    set(n "${cmdc_${name}}")
    if(n GREATER 0)
        math(EXPR last "${n} - 1")
        foreach(i RANGE 0 ${last})
            shell_quote("${cmd_${name}_${i}}" q)
            string(APPEND line " ${q}")
        endforeach()
        string(STRIP "${line}" line)
    endif()
    set(${out_var} "${line}" PARENT_SCOPE)
endfunction()

# 重跑单个用例的 ctest 命令
function(ctest_command name out_var)
    shell_quote("${CTEST}" q)
    set(line "${q} --test-dir")
    shell_quote("${BUILD_DIR}" q)
    string(APPEND line " ${q}")
    if(NOT CONFIG STREQUAL "")
        string(APPEND line " -C ${CONFIG}")
    endif()
    string(APPEND line " -R \"^${name}$\" --output-on-failure")
    set(${out_var} "${line}" PARENT_SCOPE)
endfunction()

# 从 ctest 命令数组推导详情页展示的「实际执行的命令」
function(run_command name out_var)
    if(NOT DEFINED cmdc_${name})
        set(${out_var} "" PARENT_SCOPE)
        return()
    endif()
    set(n "${cmdc_${name}}")
    math(EXPR last "${n} - 1")

    # 驱动脚本（run_case/run_fail/run_deps）经 -P 给出
    set(script "")
    foreach(i RANGE 0 ${last})
        if("${cmd_${name}_${i}}" STREQUAL "-P")
            math(EXPR j "${i} + 1")
            if(j LESS n)
                get_filename_component(script "${cmd_${name}_${j}}" NAME)
            endif()
        endif()
    endforeach()

    if(script STREQUAL "")
        # 直接运行可执行文件（单元/宏测试、直接调 tatum 的 CLI 用例）
        join_command("${name}" line)
        set(${out_var} "${line}" PARENT_SCOPE)
        return()
    endif()

    # 收集 -DKEY=VALUE 形式的驱动参数
    foreach(i RANGE 0 ${last})
        if("${cmd_${name}_${i}}" MATCHES "^-D([A-Za-z_][A-Za-z0-9_]*)=(.*)$")
            set("drv_${CMAKE_MATCH_1}" "${CMAKE_MATCH_2}")
        endif()
    endforeach()

    # 环境变量与工作目录前缀（仅部分 golden 用例使用）
    set(prefix "")
    if(DEFINED drv_ENV_NAME AND NOT "${drv_ENV_NAME}" STREQUAL "")
        if(WIN32)
            set(prefix "set \"${drv_ENV_NAME}=${drv_ENV_VALUE}\" && ")
        else()
            set(prefix "${drv_ENV_NAME}=${drv_ENV_VALUE} ")
        endif()
    endif()
    if(DEFINED drv_WORKING_DIR AND NOT "${drv_WORKING_DIR}" STREQUAL "")
        if(WIN32)
            string(APPEND prefix "cd /d \"${drv_WORKING_DIR}\" && ")
        else()
            string(APPEND prefix "cd \"${drv_WORKING_DIR}\" && ")
        endif()
    endif()

    set(line "")
    if(script STREQUAL "run_case.cmake" OR script STREQUAL "run_fail.cmake")
        set(case "${drv_CASE}")
        if(DEFINED drv_COPY_CASE AND NOT "${drv_COPY_CASE}" STREQUAL "")
            set(case "${drv_COPY_CASE}")
        endif()
        shell_quote("${drv_EXE}" line)
        foreach(a IN LISTS drv_ARGS)
            shell_quote("${a}" q)
            string(APPEND line " ${q}")
        endforeach()
        if(script STREQUAL "run_case.cmake")
            string(APPEND line " -o")
            shell_quote("${drv_OUT}" q)
            string(APPEND line " ${q}")
        endif()
        if(DEFINED drv_USE_STDIN AND NOT "${drv_USE_STDIN}" STREQUAL "")
            string(APPEND line " -")
            shell_quote("${case}" q)
            string(APPEND line " < ${q}")
        else()
            shell_quote("${case}" q)
            string(APPEND line " ${q}")
        endif()
        if(script STREQUAL "run_case.cmake")
            foreach(a IN LISTS drv_ARGS_POST)
                shell_quote("${a}" q)
                string(APPEND line " ${q}")
            endforeach()
        endif()
    elseif(script STREQUAL "run_deps.cmake")
        shell_quote("${drv_EXE}" line)
        string(APPEND line " -M")
        foreach(a IN LISTS drv_ARGS)
            shell_quote("${a}" q)
            string(APPEND line " ${q}")
        endforeach()
        if(DEFINED drv_DEPS_OUT AND NOT "${drv_DEPS_OUT}" STREQUAL "")
            string(APPEND line " -o")
            shell_quote("${drv_DEPS_OUT}" q)
            string(APPEND line " ${q}")
        endif()
        shell_quote("${drv_CASE}" q)
        string(APPEND line " ${q}")
    else()
        join_command("${name}" line)
    endif()
    set(${out_var} "${prefix}${line}" PARENT_SCOPE)
endfunction()

# ---------------- 解析 JUnit XML ----------------

file(READ "${JUNIT}" xml)
string(REPLACE "\r\n" "\n" xml "${xml}")

set(total 0)
set(failed 0)
set(skipped 0)
set(total_ms 0)
set(all_rows "")
set(case_names "")
set(count_unit 0)
set(count_golden_ok 0)
set(count_golden_fail 0)
set(count_macro 0)
set(pos 0)

while(TRUE)
    find_from("${xml}" "${pos}" "<testcase " start)
    if(start EQUAL -1)
        break()
    endif()
    math(EXPR attr_start "${start} + 10")
    find_from("${xml}" "${attr_start}" ">" gt)
    if(gt EQUAL -1)
        break()
    endif()
    math(EXPR attr_len "${gt} - ${attr_start}")
    string(SUBSTRING "${xml}" "${attr_start}" "${attr_len}" attrs)

    set(body "")
    if(attrs MATCHES "/$")
        # 自闭合标签：无内容
        math(EXPR pos "${gt} + 1")
    else()
        find_from("${xml}" "${gt}" "</testcase>" body_end)
        if(body_end EQUAL -1)
            break()
        endif()
        math(EXPR body_len "${body_end} - ${gt} - 1")
        string(SUBSTRING "${xml}" "${gt}" "${body_len}" body)
        math(EXPR pos "${body_end} + 11")
    endif()

    string(REGEX MATCH "name=\"([^\"]*)\"" _name "${attrs}")
    set(tname "${CMAKE_MATCH_1}")
    if(tname STREQUAL "")
        set(tname "unknown")
    endif()

    set(tsec "0")
    if(attrs MATCHES "time=\"([0-9.]+)\"")
        set(tsec "${CMAKE_MATCH_1}")
    endif()

    seconds_to_ms("${tsec}" case_ms)
    math(EXPR total_ms "${total_ms} + ${case_ms}")

    set(stdout "")
    if(body MATCHES "<system-out>([^<]*)")
        xml_unescape("${CMAKE_MATCH_1}" stdout)
        string(STRIP "${stdout}" stdout)
    endif()

    set(detail "")
    set(status "pass")
    if(body MATCHES "<failure")
        set(status "fail")
        string(REGEX MATCH "<failure[^>]*>" ftag "${body}")
        string(REGEX MATCH "message=\"([^\"]*)\"" _fmsg "${ftag}")
        if(NOT CMAKE_MATCH_1 STREQUAL "")
            xml_unescape("${CMAKE_MATCH_1}" fmsg)
            set(detail "${fmsg}")
        endif()
        if(body MATCHES "<failure[^>]*>([^<]*)")
            xml_unescape("${CMAKE_MATCH_1}" fout)
            string(STRIP "${fout}" fout)
            if(NOT fout STREQUAL "")
                if(NOT detail STREQUAL "")
                    string(APPEND detail "\n")
                endif()
                string(APPEND detail "${fout}")
            endif()
        endif()
    elseif(body MATCHES "<skipped")
        set(status "skip")
    endif()

    math(EXPR total "${total} + 1")
    if(status STREQUAL "fail")
        math(EXPR failed "${failed} + 1")
    elseif(status STREQUAL "skip")
        math(EXPR skipped "${skipped} + 1")
    endif()

    case_type("${tname}" type_label)
    if(type_label STREQUAL "单元")
        math(EXPR count_unit "${count_unit} + 1")
    elseif(type_label STREQUAL "宏")
        math(EXPR count_macro "${count_macro} + 1")
    elseif(type_label STREQUAL "Golden 正常")
        math(EXPR count_golden_ok "${count_golden_ok} + 1")
    elseif(type_label STREQUAL "Golden 错误")
        math(EXPR count_golden_fail "${count_golden_fail} + 1")
    endif()

    ctest_command("${tname}" ctest_cmd)
    run_command("${tname}" run_cmd)
    case_page_body(case_body "${tname}" "${status}" "${tsec}" "${detail}"
                   "${stdout}" "${ctest_cmd}" "${run_cmd}")
    set("casebody_${tname}" "${case_body}")
    list(APPEND case_names "${tname}")

    build_row(row "${tname}" "${status}" "${tsec}" "${detail}")
    string(APPEND all_rows "${row}")
endwhile()

if(all_rows STREQUAL "")
    set(all_rows "<tbody class=\"empty-group\"><tr><td colspan=\"4\" class=\"empty\">无</td></tr></tbody>\n")
endif()

# 类型分布栏：横向堆叠条 + 图例
set(type_segments "")
set(type_legend "")
set(type_tabs "")
set(type_kinds 0)
set(type_items
    "单元|unit|${count_unit}"
    "宏|macro|${count_macro}"
    "Golden 正常|golden|${count_golden_ok}"
    "Golden 错误|fail|${count_golden_fail}")
foreach(item ${type_items})
    string(REPLACE "|" ";" parts "${item}")
    list(GET parts 0 label)
    list(GET parts 1 cls)
    list(GET parts 2 cnt)
    if(cnt GREATER 0 AND total GREATER 0)
        math(EXPR tenths "(${cnt} * 1000 + ${total} / 2) / ${total}")
        math(EXPR whole "${tenths} / 10")
        math(EXPR frac "${tenths} % 10")
        set(pct "${whole}.${frac}")
        math(EXPR type_kinds "${type_kinds} + 1")
        string(APPEND type_segments "<span class=\"seg ${cls}\" data-type=\"${label}\" style=\"width: ${pct}%\" title=\"${label}：${cnt} 个（${pct}%）\"></span>\n")
        string(APPEND type_legend "<span class=\"item\" data-type=\"${label}\"><i class=\"dot ${cls}\"></i>${label} <b>${cnt}</b>（${pct}%）</span>\n")
        string(APPEND type_tabs "<button class=\"tab\" type=\"button\" role=\"tab\" data-type=\"${label}\">${label} <b>${cnt}</b></button>\n")
    endif()
endforeach()
set(type_tabs "<button class=\"tab active\" type=\"button\" role=\"tab\" data-type=\"\">全部 <b>${total}</b></button>\n${type_tabs}")

math(EXPR passed "${total} - ${failed} - ${skipped}")
if(total GREATER 0)
    math(EXPR rate "${passed} * 100 / ${total}")
else()
    set(rate 0)
endif()

format_ms("${total_ms}" duration_html)
string(TIMESTAMP generated "%Y-%m-%d %H:%M:%S")

if(test_rc EQUAL 0)
    set(result_text "全部通过")
else()
    set(result_text "存在失败")
endif()

if(failed GREATER 0)
    set(badge_cls " bad")
    set(fail_cls " bad")
else()
    set(badge_cls "")
    set(fail_cls "")
endif()

# ---------------- 渲染 HTML ----------------

set(template [=[
<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>tatum 测试报告</title>
<link rel="preconnect" href="https://fonts.googleapis.com">
<link rel="preconnect" href="https://fonts.gstatic.com" crossorigin>
<link href="https://fonts.googleapis.com/css2?family=IBM+Plex+Mono:wght@400;500;600&family=Inter:wght@400;500;600;700&family=Newsreader:ital,opsz,wght@0,6..72,400;0,6..72,500;0,6..72,600;0,6..72,700;1,6..72,400&display=swap" rel="stylesheet">
<style>
  :root {
    --bg: #f6f3ec;
    --bg-elev: #fbf9f4;
    --surface: #fbf9f4;
    --surface-2: #ede8dc;
    --border: #e6e0d3;
    --border-strong: #d8d1c1;
    --text: #1c1f1b;
    --text-dim: #4f534a;
    --text-faint: #676b60;
    --cyan: #2f4a3a;
    --ok: #2f4a3a;
    --amber: #7c5715;
    --bad: #a3432f;
    --unit: #4a6889;
    --grad: linear-gradient(120deg, #2f4a3a 0%, #3f6250 60%, #9a6b1f 100%);
    --mono: "IBM Plex Mono", ui-monospace, "SFMono-Regular", "Cascadia Code", "Consolas", "Liberation Mono", monospace;
    --sans: "Inter", "Segoe UI", system-ui, -apple-system, "PingFang SC", "Microsoft YaHei", sans-serif;
    --serif: "Newsreader", Georgia, "Times New Roman", "Songti SC", "SimSun", serif;
    --radius: 14px;
    --radius-sm: 9px;
  }
  * { box-sizing: border-box; margin: 0; padding: 0; }
  body {
    font-family: var(--sans);
    background: var(--bg);
    color: var(--text);
    line-height: 1.75;
    -webkit-font-smoothing: antialiased;
    overflow-x: hidden;
  }
  body::before {
    content: "";
    position: fixed;
    inset: 0;
    z-index: -1;
    background:
      radial-gradient(900px 480px at 12% -6%, rgba(47, 74, 58, 0.08), transparent 60%),
      radial-gradient(900px 560px at 88% 4%, rgba(154, 107, 31, 0.07), transparent 60%),
      radial-gradient(1000px 700px at 50% 110%, rgba(47, 74, 58, 0.05), transparent 55%);
  }
  a { color: inherit; text-decoration: none; }

  /* ---------- 顶部导航 ---------- */
  .topbar {
    position: sticky;
    top: 0;
    z-index: 50;
    display: flex;
    align-items: center;
    gap: 18px;
    padding: 0 28px;
    height: 62px;
    background: rgba(246, 243, 236, 0.85);
    backdrop-filter: blur(14px) saturate(140%);
    border-bottom: 1px solid var(--border);
  }
  .logo {
    display: flex;
    align-items: center;
    gap: 11px;
    font-weight: 700;
    font-size: 18px;
    letter-spacing: 0.2px;
  }
  .logo .mark {
    width: 30px;
    height: 30px;
    border-radius: 8px;
    background: var(--grad);
    display: grid;
    place-items: center;
    color: #f6f3ec;
    font-family: var(--mono);
    font-weight: 600;
    font-size: 15px;
  }
  .logo small {
    font-weight: 500;
    color: var(--text-faint);
    font-size: 12px;
    margin-left: 2px;
  }
  .topnav { margin-left: auto; display: flex; gap: 4px; }
  .topnav a {
    font-size: 13px;
    color: var(--text-dim);
    padding: 6px 11px;
    border-radius: 8px;
    transition: color .15s, background .15s;
    white-space: nowrap;
  }
  .topnav a:hover { color: var(--text); background: rgba(47, 74, 58, 0.08); }

  /* ---------- 报告主区 ---------- */
  .report { max-width: 1100px; margin: 0 auto; padding: 40px 28px 80px; }

  /* ---------- Hero ---------- */
  .hero {
    padding: 26px 4px 34px;
    border-bottom: 1px solid var(--border);
    margin-bottom: 30px;
  }
  .kicker {
    display: inline-flex;
    align-items: center;
    gap: 8px;
    font-family: var(--mono);
    font-size: 12px;
    font-weight: 600;
    letter-spacing: 1.4px;
    text-transform: uppercase;
    color: var(--cyan);
    margin-bottom: 12px;
  }
  .kicker .dot {
    width: 7px;
    height: 7px;
    border-radius: 50%;
    background: var(--grad);
    box-shadow: 0 0 10px rgba(47, 74, 58, 0.35);
  }
  .hero h1 {
    font-family: var(--serif);
    font-size: 42px;
    line-height: 1.1;
    font-weight: 600;
    letter-spacing: -0.6px;
    margin-bottom: 10px;
  }
  .hero .badge {
    display: inline-block;
    vertical-align: middle;
    margin-left: 12px;
    font-family: var(--sans);
    font-size: 13px;
    font-weight: 600;
    color: #f6f3ec;
    background: var(--ok);
    padding: 3px 12px;
    border-radius: 999px;
    letter-spacing: 0;
  }
  .hero .badge.bad { background: var(--bad); }
  .hero .meta {
    font-family: var(--mono);
    font-size: 12.5px;
    color: var(--text-faint);
  }
  .hero .meta a.back { color: var(--cyan); }
  .hero .meta a.back:hover { text-decoration: underline; }

  /* ---------- 概要卡片 ---------- */
  .cards {
    display: grid;
    grid-template-columns: repeat(4, 1fr);
    gap: 14px;
    margin-bottom: 20px;
  }
  .card {
    font: inherit;
    text-align: left;
    background: var(--surface);
    border: 1px solid var(--border);
    border-radius: var(--radius);
    padding: 18px 20px;
    transition: border-color .15s, transform .15s, box-shadow .15s;
  }
  .card:hover {
    border-color: var(--border-strong);
    transform: translateY(-2px);
    box-shadow: 0 10px 26px rgba(47, 74, 58, 0.08);
  }
  .card.active {
    border-color: var(--cyan);
    box-shadow: inset 0 0 0 1px var(--cyan);
  }
  button.card { cursor: pointer; }
  .card .label { display: block; font-size: 12px; color: var(--text-faint); margin-bottom: 6px; }
  .card .value {
    font-family: var(--mono);
    font-size: 26px;
    font-weight: 600;
    font-variant-numeric: tabular-nums;
    color: var(--text);
  }
  .card .value.ok { color: var(--ok); }
  .card .value.bad { color: var(--bad); }

  /* ---------- 面板 ---------- */
  .typebar, .rate, .typetabs, section.panel, .filterbar {
    background: var(--surface);
    border: 1px solid var(--border);
    border-radius: var(--radius);
  }
  .typebar { padding: 18px 22px; margin-bottom: 16px; }
  .typebar-head {
    display: flex;
    justify-content: space-between;
    font-family: var(--mono);
    font-size: 12px;
    color: var(--text-faint);
    margin-bottom: 12px;
  }
  .typebar-track {
    display: flex;
    height: 16px;
    border-radius: 999px;
    overflow: hidden;
    background: var(--surface-2);
  }
  .seg { display: block; height: 100%; cursor: pointer; }
  .seg.unit { background: var(--unit); }
  .seg.golden { background: var(--ok); }
  .seg.fail { background: var(--bad); }
  .seg.macro { background: var(--amber); }
  .seg.active { outline: 2px solid var(--cyan); outline-offset: -2px; }
  .typebar-legend {
    display: flex;
    flex-wrap: wrap;
    gap: 20px;
    margin-top: 14px;
    font-size: 12.5px;
    color: var(--text-dim);
  }
  .typebar-legend .item {
    display: inline-flex;
    align-items: center;
    gap: 7px;
    cursor: pointer;
  }
  .typebar-legend .item:hover, .typebar-legend .item.active { color: var(--text); }
  .typebar-legend .item.active { font-weight: 600; }
  .typebar-legend b { color: var(--text); font-weight: 600; }
  .dot {
    display: inline-block;
    width: 9px;
    height: 9px;
    border-radius: 50%;
  }
  .dot.unit { background: var(--unit); }
  .dot.golden { background: var(--ok); }
  .dot.fail { background: var(--bad); }
  .dot.macro { background: var(--amber); }

  .rate { padding: 16px 22px; margin-bottom: 16px; }
  .rate .top {
    display: flex;
    justify-content: space-between;
    font-size: 13px;
    color: var(--text-dim);
    margin-bottom: 8px;
  }
  .bar { height: 10px; background: var(--surface-2); border-radius: 999px; overflow: hidden; }
  .bar > span { display: block; height: 100%; background: var(--grad); transition: width .3s; }

  .filterbar {
    display: flex;
    align-items: center;
    gap: 10px;
    padding: 12px 18px;
    margin-bottom: 16px;
    font-size: 13px;
    color: var(--text-dim);
  }
  .filterbar[hidden] { display: none; }
  .filterbar strong { color: var(--text); }
  .filterbar button, .pager button {
    font: inherit;
    font-size: 12px;
    padding: 4px 14px;
    border: 1px solid var(--border-strong);
    background: var(--bg-elev);
    border-radius: 8px;
    cursor: pointer;
    color: var(--text-dim);
  }
  .filterbar button { margin-left: auto; }
  .filterbar button:hover, .pager button:hover { color: var(--cyan); border-color: var(--cyan); }
  .card:focus-visible, .tab:focus-visible, .filterbar button:focus-visible,
  .pager button:focus-visible, .cmdbtn:focus-visible, .type:focus-visible,
  .seg:focus-visible, .typebar-legend .item:focus-visible,
  .empty-hint button:focus-visible, .topnav a:focus-visible,
  a.case-link:focus-visible {
    outline: 2px solid var(--cyan);
    outline-offset: 2px;
  }

  .typetabs {
    display: flex;
    flex-wrap: wrap;
    gap: 8px;
    padding: 14px 18px;
    margin-bottom: 16px;
  }
  .tab {
    font: inherit;
    font-size: 13px;
    padding: 6px 14px;
    border: 1px solid var(--border);
    border-radius: 999px;
    background: var(--bg-elev);
    color: var(--text-dim);
    cursor: pointer;
    transition: all .15s;
  }
  .tab b { color: var(--text); font-weight: 600; }
  .tab:hover { border-color: var(--border-strong); color: var(--text); }
  .tab.active { background: var(--cyan); border-color: var(--cyan); color: #f6f3ec; }
  .tab.active b { color: #f6f3ec; }

  /* ---------- 表格 ---------- */
  section.panel { overflow: hidden; margin-bottom: 20px; }
  .tbl-wrap { overflow-x: auto; }
  table { width: 100%; border-collapse: collapse; font-size: 13.5px; min-width: 560px; }
  thead th {
    text-align: left;
    font-weight: 600;
    color: var(--text-dim);
    background: var(--surface-2);
    padding: 10px 14px;
    border-bottom: 1px solid var(--border-strong);
    font-size: 12.5px;
    white-space: nowrap;
  }
  td { padding: 9px 14px; border-bottom: 1px solid var(--border); }
  tbody tr:last-child td { border-bottom: none; }
  tbody tr:hover td { background: rgba(47, 74, 58, 0.04); }
  tbody.case-group[hidden] { display: none; }
  tbody.case-group tr { cursor: pointer; }
  td.name { font-family: var(--mono); font-size: 13px; color: var(--text); }
  td.num {
    text-align: right;
    font-variant-numeric: tabular-nums;
    color: var(--text-faint);
    font-family: var(--mono);
    font-size: 12.5px;
  }
  a.case-link { color: var(--cyan); }
  a.case-link:hover { text-decoration: underline; }
  tr.fail td { background: rgba(163, 67, 47, 0.04); }
  tr.fail td[colspan] { padding-top: 0; }
  details { margin: 0; }
  summary { cursor: pointer; color: var(--bad); font-size: 12px; }

  .pill {
    display: inline-block;
    padding: 2px 10px;
    border-radius: 999px;
    font-size: 12px;
    font-weight: 600;
  }
  .pill.pass { color: var(--ok); background: rgba(47, 74, 58, 0.10); }
  .pill.fail { color: var(--bad); background: rgba(163, 67, 47, 0.10); }
  .pill.skip { color: var(--text-faint); background: rgba(139, 143, 131, 0.12); }
  .type {
    display: inline-block;
    padding: 2px 9px;
    border-radius: 6px;
    font-size: 12px;
    white-space: nowrap;
    cursor: pointer;
  }
  .type[data-type="单元"] { color: var(--unit); background: rgba(92, 122, 153, 0.10); }
  .type[data-type="宏"] { color: var(--amber); background: rgba(154, 107, 31, 0.10); }
  .type[data-type="Golden 正常"] { color: var(--ok); background: rgba(47, 74, 58, 0.10); }
  .type[data-type="Golden 错误"] { color: var(--bad); background: rgba(163, 67, 47, 0.10); }
  .type.active { outline: 1px solid var(--cyan); outline-offset: 1px; }

  .pager {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 12px;
    padding: 10px 14px;
    border-top: 1px solid var(--border);
    font-size: 12px;
    color: var(--text-faint);
  }
  .pager button:disabled { opacity: .45; cursor: default; }
  .empty-hint {
    padding: 28px 18px;
    text-align: center;
    font-size: 13px;
    color: var(--text-faint);
  }
  .empty-hint[hidden] { display: none; }
  .empty-hint button {
    margin-left: 8px;
    padding: 4px 12px;
    border: 1px solid var(--border-strong);
    background: var(--bg-elev);
    border-radius: 6px;
    cursor: pointer;
    font-size: 12px;
    color: var(--text-dim);
  }
  .empty-hint button:hover { color: var(--cyan); border-color: var(--cyan); }
  .empty { color: var(--text-faint); }

  /* ---------- 代码块 ---------- */
  pre {
    margin: 10px 0 14px;
    background: #1c1f1b;
    border: 1px solid var(--border-strong);
    border-radius: var(--radius-sm);
    padding: 14px 16px;
    overflow-x: auto;
    font-family: var(--mono);
    font-size: 12.5px;
    line-height: 1.65;
    color: #ece9df;
    white-space: pre-wrap;
  }
  pre::-webkit-scrollbar { height: 6px; }
  pre::-webkit-scrollbar-thumb { background: rgba(236, 233, 223, 0.20); border-radius: 4px; }
  pre.code.reason { color: var(--text-faint); background: var(--bg-elev); border-color: var(--border); }
  pre.code.cmd { margin-bottom: 4px; }
  .fname {
    margin: 14px 0 6px;
    font-family: var(--mono);
    font-size: 12px;
    color: var(--text-faint);
  }
  .cmdrow { margin-bottom: 14px; }
  .cmdrow:last-child { margin-bottom: 0; }
  .cmdbtns { display: flex; gap: 8px; margin-top: 6px; }
  .cmdbtn {
    font: inherit;
    font-size: 12px;
    padding: 4px 14px;
    border: 1px solid var(--border-strong);
    background: var(--bg-elev);
    border-radius: 8px;
    cursor: pointer;
    color: var(--text-dim);
  }
  .cmdbtn:hover { border-color: var(--cyan); color: var(--cyan); }

  /* ---------- 详情页 ---------- */
  .wrap { max-width: 960px; margin: 0 auto; padding: 30px 28px 70px; }
  section.panel > h2 {
    margin: 0;
    padding: 14px 18px;
    font-family: var(--serif);
    font-size: 18px;
    font-weight: 600;
    border-bottom: 1px solid var(--border);
  }
  .detail-body { padding: 14px 18px; }
  .diff {
    display: grid;
    grid-template-columns: 1fr 1fr;
    gap: 14px;
    margin-top: 8px;
  }
  .col { min-width: 0; }
  .colhead { font-size: 12px; color: var(--text-faint); margin-bottom: 6px; }
  @media (max-width: 760px) {
    .cards { grid-template-columns: repeat(2, 1fr); }
    .diff { grid-template-columns: 1fr; }
    .hero h1 { font-size: 32px; }
  }

  @media (prefers-reduced-motion: reduce) {
    *, *::before, *::after {
      transition: none !important;
      animation: none !important;
      scroll-behavior: auto !important;
    }
  }

  footer { text-align: center; font-size: 12.5px; color: var(--text-faint); padding: 26px 0 10px; }
  footer code { color: var(--text-dim); }
</style>
</head>
<body>
<header class="topbar">
  <div class="logo">
    <span class="mark">t</span>
    tatum
    <small>test report</small>
  </div>
  <nav class="topnav">
    <a href="../../docs/web/index.html">← 返回文档</a>
  </nav>
</header>
<main class="report">
<header class="hero">
  <span class="kicker"><span class="dot"></span>Test Report</span>
  <h1>测试报告<span class="badge@badge_cls@">@result_text@</span></h1>
  <p class="meta">构建配置：@CONFIG@ · 生成时间：@generated@ · 由 tests/report/generate.cmake 生成</p>
</header>
<div class="cards">
  <button class="card" type="button" data-action="all" title="显示全部用例"><span class="label">测试总数</span><span class="value">@total@</span></button>
  <button class="card" type="button" data-action="pass" title="仅显示通过的用例"><span class="label">通过</span><span class="value ok">@passed@</span></button>
  <button class="card" type="button" data-action="fail" title="仅显示失败的用例"><span class="label">失败</span><span class="value@fail_cls@">@failed@</span></button>
  <div class="card"><span class="label">总耗时</span><span class="value">@duration_html@</span></div>
</div>
<div class="typebar">
  <div class="typebar-head"><span>测试类型分布</span><span>共 @total@ 个用例 · @type_kinds@ 类</span></div>
  <div class="typebar-track">
@type_segments@  </div>
  <div class="typebar-legend">
@type_legend@  </div>
</div>
<div class="rate">
  <div class="top"><span>通过率</span><span>@rate@%</span></div>
  <div class="bar"><span style="width: @rate@%"></span></div>
</div>
<div class="filterbar" id="filterbar" hidden>
  <span>筛选：<strong id="filter-name"></strong></span>
  <button class="filter-clear" type="button">显示全部</button>
</div>
<div class="typetabs" role="tablist" aria-label="按测试类型查看">
@type_tabs@</div>
<section class="panel">
  <div class="tbl-wrap">
  <table class="cases">
    <thead>
      <tr><th style="width:90px">状态</th><th style="width:130px">类型</th><th>测试</th><th style="width:110px;text-align:right">耗时</th></tr>
    </thead>
<!--ROWS_ALL-->
  </table>
  </div>
  <div class="empty-hint" hidden>没有匹配的用例：当前筛选条件下共 0 个用例。<button class="filter-clear" type="button">显示全部</button></div>
  <div class="pager">
    <button class="pg-prev" type="button">上一页</button>
    <span class="pg-info">第 1 / 1 页</span>
    <button class="pg-next" type="button">下一页</button>
  </div>
</section>
<footer>tatum · 测试报告 —— 数据源自 CTest JUnit 结果，随构建生成</footer>
</main>
<script>
(function () {
  var PAGE_SIZE = 20;
  var activeType = null;
  var activeStatus = null;

  function allTables() {
    return Array.prototype.slice.call(document.querySelectorAll('table.cases'));
  }

  function allGroups(table) {
    return Array.prototype.slice.call(table.querySelectorAll('tbody.case-group'));
  }

  function currentPage(table) {
    var page = parseInt(table.dataset.page || '1', 10);
    return isNaN(page) || page < 1 ? 1 : page;
  }

  // 记录初始顺序，取消排序时恢复
  allTables().forEach(function (table) {
    allGroups(table).forEach(function (g, i) {
      g.dataset.idx = String(i);
    });
  });

  function matches(group) {
    if (activeType && group.dataset.type !== activeType) {
      return false;
    }
    if (activeStatus && group.dataset.status !== activeStatus) {
      return false;
    }
    return true;
  }

  function render() {
    allTables().forEach(function (table) {
      var groups = allGroups(table);
      var visible = groups.filter(matches);
      var totalPages = Math.max(1, Math.ceil(visible.length / PAGE_SIZE));
      var page = Math.min(currentPage(table), totalPages);
      table.dataset.page = String(page);
      var shown = visible.slice((page - 1) * PAGE_SIZE, page * PAGE_SIZE);
      groups.forEach(function (g) {
        g.hidden = shown.indexOf(g) < 0;
      });

      var panel = table.closest('section');
      panel.querySelector('.pg-info').textContent =
        '第 ' + page + ' / ' + totalPages + ' 页（共 ' + visible.length + ' 个用例）';
      panel.querySelector('.pg-prev').disabled = page <= 1;
      panel.querySelector('.pg-next').disabled = page >= totalPages;
      /* 筛选结果为 0 时给出空状态提示，避免表格区空白看起来像渲染失败 */
      panel.querySelector('.empty-hint').hidden = visible.length > 0;
    });

    var bar = document.getElementById('filterbar');
    var parts = [];
    if (activeType) {
      parts.push('类型：' + activeType);
    }
    if (activeStatus) {
      parts.push('状态：' + (activeStatus === 'pass' ? '通过' : '失败'));
    }
    document.getElementById('filter-name').textContent = parts.join(' · ');
    bar.hidden = parts.length === 0;

    // 类型标签、分布色段、图例高亮
    Array.prototype.forEach.call(
      document.querySelectorAll('.type, .seg[data-type], .typebar-legend .item[data-type]'),
      function (el) {
        el.classList.toggle('active', el.dataset.type === activeType);
      });

    Array.prototype.forEach.call(document.querySelectorAll('.tab'), function (el) {
      el.classList.toggle('active', (el.dataset.type || null) === activeType);
    });
    Array.prototype.forEach.call(document.querySelectorAll('.card'), function (el) {
      var action = el.dataset.action;
      var active = false;
      if (action === 'all') {
        active = !activeType && !activeStatus;
      } else if (action === 'pass' || action === 'fail') {
        active = activeStatus === action;
      }
      el.classList.toggle('active', active);
    });
  }

  function setFilter(type, status) {
    activeType = type;
    activeStatus = status;
    allTables().forEach(function (t) {
      t.dataset.page = '1';
    });
  }

  function resetAll() {
    setFilter(null, null);
  }

  function turnPage(btn, delta) {
    var table = btn.closest('section').querySelector('table.cases');
    table.dataset.page = String(currentPage(table) + delta);
    render();
  }

  document.addEventListener('click', function (ev) {
    var card = ev.target.closest('.card');
    if (card) {
      var action = card.dataset.action;
      if (action === 'all') {
        resetAll();
      } else if (action === 'pass' || action === 'fail') {
        /* 状态筛选与类型筛选是两个独立维度，切换状态时保留类型；
         * 单选语义：重复点击同一状态保持不变，清除筛选用
         * 「测试总数」卡片或「显示全部」按钮 */
        setFilter(activeType, action);
      }
      render();
      return;
    }

    var tab = ev.target.closest('.tab');
    if (tab) {
      /* 切换类型标签时保留状态筛选（与类型列、类型条的行为一致） */
      setFilter(tab.dataset.type || null, activeStatus);
      render();
      return;
    }

    var typeEl = ev.target.closest('.type');
    if (typeEl) {
      /* 单选语义：重复点击同一类型保持不变，清除类型筛选用「全部」标签 */
      setFilter(typeEl.dataset.type, activeStatus);
      render();
      return;
    }

    var typeSeg = ev.target.closest('.seg[data-type], .typebar-legend .item[data-type]');
    if (typeSeg) {
      setFilter(typeSeg.dataset.type, activeStatus);
      render();
      return;
    }

    if (ev.target.closest('.filter-clear')) {
      resetAll();
      render();
      return;
    }
    var prev = ev.target.closest('.pg-prev');
    if (prev) {
      turnPage(prev, -1);
      return;
    }
    var next = ev.target.closest('.pg-next');
    if (next) {
      turnPage(next, 1);
      return;
    }
    // 点击整行也可打开该用例的详情页
    var row = ev.target.closest('tbody.case-group tr');
    if (row && !ev.target.closest('a') && !ev.target.closest('button') &&
        !ev.target.closest('details')) {
      var link = row.querySelector('a.case-link');
      if (link) {
        window.open(link.href, '_blank');
      }
    }
  });

  render();
})();
</script>
</body>
</html>

]=])

string(CONFIGURE "${template}" html @ONLY)
# 行内容含源文件，放在 CONFIGURE 之后替换，避免其内容被 @VAR@ 规则处理
string(REPLACE "<!--ROWS_ALL-->" "${all_rows}" html "${html}")
file(WRITE "${REPORT}" "${html}")

# 复用主报告的内联样式，为每个用例生成独立详情页
string(REGEX MATCH "<style>[^<]*</style>" style_block "${html}")
file(GLOB stale_pages "${report_dir}/cases/*.html")
if(stale_pages)
    file(REMOVE ${stale_pages})
endif()
foreach(n ${case_names})
    set(page_body "${casebody_${n}}")
    file(WRITE "${report_dir}/cases/${n}.html"
"<!DOCTYPE html>
<html lang=\"zh-CN\">
<head>
<meta charset=\"utf-8\">
<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">
<title>${n} - tatum 测试详情</title>
${style_block}
</head>
<body>
<header class="topbar">
  <div class="logo">
    <span class="mark">t</span>
    tatum
    <small>test report</small>
  </div>
  <nav class="topnav">
    <a href="../index.html">← 返回测试报告</a>
  </nav>
</header>
${page_body}<script>
(function () {
  function mark(btn) {
    if (btn.dataset.busy) { return; }
    btn.dataset.busy = '1';
    var old = btn.textContent;
    btn.textContent = '已复制';
    setTimeout(function () {
      btn.textContent = old;
      delete btn.dataset.busy;
    }, 1500);
  }
  function legacyCopy(text) {
    var ta = document.createElement('textarea');
    ta.value = text;
    ta.style.position = 'fixed';
    ta.style.opacity = '0';
    document.body.appendChild(ta);
    ta.select();
    try { document.execCommand('copy'); } catch (e) { /* 无可用剪贴板 API 时忽略 */ }
    document.body.removeChild(ta);
  }
  function copyText(text) {
    if (navigator.clipboard && navigator.clipboard.writeText) {
      navigator.clipboard.writeText(text).catch(function () { legacyCopy(text); });
    } else {
      legacyCopy(text);
    }
  }
  document.addEventListener('click', function (ev) {
    var btn = ev.target.closest('.cmdbtn');
    if (!btn) { return; }
    var pre = document.getElementById(btn.dataset.cmd);
    if (!pre) { return; }
    copyText(pre.textContent);
    mark(btn);
  });
})();
</script>
</body>
</html>
")
endforeach()

message(STATUS "HTML 测试报告已生成：${REPORT}")
if(NOT test_rc EQUAL 0)
    message(STATUS "注意：存在失败的测试（ctest 退出码 ${test_rc}），详见报告。")
endif()
