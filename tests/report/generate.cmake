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

    set(body "<header class=\"hero\">
  <h1>${name_html}<span class=\"badge\">${status_text}</span></h1>
  <p class=\"meta\">类型：${type_html} · 耗时：${time_html} · <a class=\"back\" href=\"../index.html\">返回测试报告</a></p>
</header>
<main class=\"wrap\">
${cmd_panel}  <section class=\"panel\">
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

# ---------------- 渲染 HTML ----------------

set(template [=[
<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>tatum 测试报告</title>
<style>
  :root {
    --bg: #f5f6f8;
    --panel: #ffffff;
    --text: #1d2129;
    --muted: #6b7280;
    --line: #e5e7eb;
    --pass: #16a34a;
    --pass-bg: #e8f7ee;
    --fail: #dc2626;
    --fail-bg: #fdecec;
    --skip: #6b7280;
    --skip-bg: #eef1f5;
  }
  * { box-sizing: border-box; }
  body {
    margin: 0;
    background: var(--bg);
    color: var(--text);
    font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", "Microsoft YaHei", sans-serif;
  }
  .hero {
    padding: 28px 32px 22px;
    background: linear-gradient(135deg, #1e3a8a, #2563eb);
    color: #fff;
  }
  .hero h1 { margin: 0 0 8px; font-size: 22px; font-weight: 600; letter-spacing: .5px; }
  .hero .meta { margin: 0; font-size: 13px; opacity: .88; }
  .hero .badge {
    display: inline-block;
    margin-left: 10px;
    padding: 2px 10px;
    border-radius: 999px;
    font-size: 12px;
    background: rgba(255, 255, 255, .18);
  }
  .wrap { max-width: 960px; margin: 0 auto; padding: 24px 20px 40px; }
  .cards {
    display: grid;
    grid-template-columns: repeat(4, 1fr);
    gap: 14px;
    margin-bottom: 20px;
  }
  .card {
    background: var(--panel);
    border: 1px solid var(--line);
    border-radius: 10px;
    padding: 16px 18px;
  }
  .card .label { font-size: 12px; color: var(--muted); margin-bottom: 6px; }
  .card .value { font-size: 26px; font-weight: 700; font-variant-numeric: tabular-nums; }
  .card .value.ok { color: var(--pass); }
  .card .value.bad { color: var(--fail); }
  button.card {
    font: inherit;
    color: inherit;
    text-align: left;
    cursor: pointer;
  }
  button.card:hover { border-color: #c7d2fe; box-shadow: 0 2px 10px rgba(29, 78, 216, .08); }
  button.card.active { border-color: #1d4ed8; box-shadow: inset 0 0 0 1px #1d4ed8; }
  .rate {
    background: var(--panel);
    border: 1px solid var(--line);
    border-radius: 10px;
    padding: 14px 18px;
    margin-bottom: 20px;
  }
  .rate .top {
    display: flex;
    justify-content: space-between;
    font-size: 13px;
    margin-bottom: 8px;
    color: var(--muted);
  }
  .bar { height: 8px; background: #eef1f5; border-radius: 999px; overflow: hidden; }
  .bar > span {
    display: block;
    height: 100%;
    background: linear-gradient(90deg, #22c55e, #16a34a);
  }
  section.panel {
    background: var(--panel);
    border: 1px solid var(--line);
    border-radius: 10px;
    overflow: hidden;
    margin-bottom: 20px;
  }
  section.panel > h2 {
    margin: 0;
    padding: 14px 18px;
    font-size: 14px;
    font-weight: 600;
    border-bottom: 1px solid var(--line);
  }
  table { width: 100%; border-collapse: collapse; font-size: 13px; }
  th {
    text-align: left;
    padding: 10px 18px;
    color: var(--muted);
    font-weight: 500;
    background: #fafbfc;
    border-bottom: 1px solid var(--line);
  }
  td { padding: 10px 18px; border-bottom: 1px solid var(--line); }
  tr:last-child td { border-bottom: none; }
  td.name { font-family: "Cascadia Mono", Consolas, monospace; }
  td.num {
    text-align: right;
    color: var(--muted);
    font-variant-numeric: tabular-nums;
  }
  .pill {
    display: inline-block;
    padding: 2px 9px;
    border-radius: 999px;
    font-size: 12px;
    font-weight: 600;
  }
  .pill.pass { color: var(--pass); background: var(--pass-bg); }
  .pill.fail { color: var(--fail); background: var(--fail-bg); }
  .pill.skip { color: var(--skip); background: var(--skip-bg); }
  tr.fail td { background: #fffafa; }
  tr.fail td[colspan] { padding-top: 0; }
  details { margin: 0; }
  summary { cursor: pointer; color: var(--fail); font-size: 12px; }
  .fname {
    margin: 10px 0 4px;
    font-size: 12px;
    color: var(--muted);
    font-family: "Cascadia Mono", Consolas, monospace;
  }
  pre.code { margin: 0 0 10px; white-space: pre; }
  pre.code.reason { color: var(--muted); }
  .diff {
    display: grid;
    grid-template-columns: 1fr 1fr;
    gap: 14px;
    margin-top: 10px;
  }
  .col { min-width: 0; }
  .colhead { font-size: 12px; color: var(--muted); margin-bottom: 6px; }
  @media (max-width: 760px) { .diff { grid-template-columns: 1fr; } }
  tbody.case-group[hidden] { display: none; }
  .type {
    display: inline-block;
    padding: 2px 9px;
    border-radius: 999px;
    font-size: 12px;
    white-space: nowrap;
    cursor: pointer;
    color: var(--muted);
    background: var(--skip-bg);
  }
  .type.active { color: #1d4ed8; background: #e0ecff; }
  .filterbar {
    display: flex;
    align-items: center;
    gap: 10px;
    background: var(--panel);
    border: 1px solid var(--line);
    border-radius: 10px;
    padding: 10px 16px;
    margin-bottom: 16px;
    font-size: 13px;
    color: var(--muted);
  }
  .filterbar[hidden] { display: none; }
  .filterbar strong { color: var(--text); }
  .filterbar button {
    margin-left: auto;
    padding: 4px 12px;
    border: 1px solid var(--line);
    background: #fff;
    border-radius: 6px;
    cursor: pointer;
    font-size: 12px;
  }
  .pager {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 12px;
    padding: 10px 18px;
    border-top: 1px solid var(--line);
    font-size: 12px;
    color: var(--muted);
  }
  .pager button {
    padding: 4px 12px;
    border: 1px solid var(--line);
    background: #fff;
    border-radius: 6px;
    cursor: pointer;
    font-size: 12px;
  }
  .pager button:disabled { opacity: .45; cursor: default; }
  .empty-hint {
    padding: 28px 18px;
    text-align: center;
    font-size: 13px;
    color: var(--muted);
  }
  .empty-hint[hidden] { display: none; }
  .empty-hint button {
    margin-left: 8px;
    padding: 4px 12px;
    border: 1px solid var(--line);
    background: #fff;
    border-radius: 6px;
    cursor: pointer;
    font-size: 12px;
  }
  a.case-link { color: #1d4ed8; text-decoration: none; }
  a.case-link:hover { text-decoration: underline; }
  tbody.case-group tr { cursor: pointer; }
  .detail-body { padding: 14px 18px; }
  .hero .meta a.back { color: #fff; }
  .typebar {
    background: var(--panel);
    border: 1px solid var(--line);
    border-radius: 12px;
    padding: 16px 18px;
    margin-bottom: 16px;
  }
  .typebar-head {
    display: flex;
    justify-content: space-between;
    font-size: 12px;
    color: var(--muted);
    margin-bottom: 10px;
  }
  .typebar-track {
    display: flex;
    height: 14px;
    border-radius: 999px;
    overflow: hidden;
    background: #eef2f7;
  }
  .seg.unit { background: #3b82f6; }
  .seg.golden { background: #10b981; }
  .seg.fail { background: #ef4444; }
  .seg.macro { background: #f59e0b; }
  .typebar-legend {
    display: flex;
    flex-wrap: wrap;
    gap: 18px;
    margin-top: 12px;
    font-size: 12px;
    color: var(--muted);
  }
  .typebar-legend b { color: var(--text); }
  .dot {
    display: inline-block;
    width: 8px;
    height: 8px;
    border-radius: 50%;
    margin-right: 6px;
  }
  .dot.unit { background: #3b82f6; }
  .dot.golden { background: #10b981; }
  .dot.fail { background: #ef4444; }
  .dot.macro { background: #f59e0b; }
  .seg[data-type], .typebar-legend .item[data-type] { cursor: pointer; }
  .typebar-legend .item:hover { color: var(--text); }
  .seg.active { outline: 2px solid #1d4ed8; outline-offset: -2px; }
  .typebar-legend .item.active { color: var(--text); font-weight: 600; }
  .typetabs {
    display: flex;
    flex-wrap: wrap;
    gap: 10px;
    background: var(--panel);
    border: 1px solid var(--line);
    border-radius: 12px;
    padding: 14px 18px;
    margin-bottom: 16px;
  }
  .tab {
    font: inherit;
    font-size: 13px;
    padding: 7px 14px;
    border: 1px solid var(--line);
    border-radius: 999px;
    background: var(--panel);
    color: var(--muted);
    cursor: pointer;
  }
  .tab b { color: var(--text); }
  .tab:hover { border-color: #c7d2fe; }
  .tab.active {
    background: #1d4ed8;
    border-color: #1d4ed8;
    color: #fff;
  }
  .tab.active b { color: #fff; }
  pre {
    margin: 8px 0 12px;
    padding: 10px 12px;
    background: #f8fafc;
    border: 1px solid var(--line);
    border-radius: 6px;
    overflow-x: auto;
    font-size: 12px;
    white-space: pre-wrap;
  }
  .empty { color: var(--muted); }
  pre.code.cmd { margin-bottom: 4px; }
  .cmdrow { margin-bottom: 12px; }
  .cmdrow:last-child { margin-bottom: 0; }
  .cmdbtns { display: flex; gap: 8px; margin-top: 4px; }
  .cmdbtn {
    padding: 4px 12px;
    border: 1px solid var(--line);
    background: #fff;
    border-radius: 6px;
    cursor: pointer;
    font-size: 12px;
    color: var(--text);
  }
  .cmdbtn:hover { border-color: #c7d2fe; color: #1d4ed8; }
  footer { text-align: center; font-size: 12px; color: var(--muted); }
</style>
</head>
<body>
<header class="hero">
  <h1>tatum 测试报告<span class="badge">@result_text@</span></h1>
  <p class="meta">构建配置：@CONFIG@ · 生成时间：@generated@</p>
</header>
<main class="wrap">
  <div class="cards">
    <button class="card" type="button" data-action="all" title="显示全部用例"><div class="label">测试总数</div><div class="value">@total@</div></button>
    <button class="card" type="button" data-action="pass" title="仅显示通过的用例"><div class="label">通过</div><div class="value ok">@passed@</div></button>
    <button class="card" type="button" data-action="fail" title="仅显示失败的用例"><div class="label">失败</div><div class="value bad">@failed@</div></button>
    <div class="card"><div class="label">总耗时</div><div class="value">@duration_html@</div></div>
  </div>
  <div class="typebar">
    <div class="typebar-head"><span>测试类型分布</span><span>共 @total@ 个用例 · @type_kinds@ 类</span></div>
    <div class="typebar-track">
@type_segments@    </div>
    <div class="typebar-legend">
@type_legend@    </div>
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
@type_tabs@  </div>
  <section class="panel">
    <table class="cases">
      <thead>
        <tr><th style="width:90px">状态</th><th style="width:130px">类型</th><th>测试</th><th style="width:110px;text-align:right">耗时</th></tr>
      </thead>
<!--ROWS_ALL-->
    </table>
    <div class="empty-hint" hidden>没有匹配的用例：当前筛选条件下共 0 个用例。<button class="filter-clear" type="button">显示全部</button></div>
    <div class="pager">
      <button class="pg-prev" type="button">上一页</button>
      <span class="pg-info">第 1 / 1 页</span>
      <button class="pg-next" type="button">下一页</button>
    </div>
  </section>
  <footer>由 tests/report/generate.cmake 生成</footer>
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
