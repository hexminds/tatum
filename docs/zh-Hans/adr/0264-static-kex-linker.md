---
title: "为 tatum-link 添加静态 KEX 输出"
adr_id: ADR-0264
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-25
category: decision
source_of_truth: false
---

# ADR-0264 为 tatum-link 添加静态 KEX 输出

## 背景

Matum ADR-0044 请求为 Atalanta 提供静态用户可执行文件。已接受的 Atalanta KEX 规范在第 2、4、7 节定义了磁盘格式。该请求记录在 `.ai/inbox/20261225-matum-static-kex.md`。

## 提议决策

添加 `tatum-link --target=kex --image-base=<address> -e <entry> -o <file> <object>...`。要求 AMD64 COFF 可重定位输入、一个明确的按页对齐的用户虚拟基址与入口符号。使用 4 KiB 页。发出带有 STATIC、NO_EXEC_STACK 与 ABI_CUSTOM 标志的 KEX v2 EXEC。将 `preferred_base` 设为所提供的基址，将 `entry_vaddr` 设为绝对入口地址。不设置 PIE。按照 Atalanta 的规范写出 72 字节头部、48 字节加载段记录、无目录，以及对校验和字段清零后的头部计算 CRC-32/IEEE。

将已分配的节分组为 RX、R 与 RW 加载段，文件偏移与虚拟地址均按页对齐。内存大小包含零填充的 BSS。布局完成后解析受支持的 COFF 相对重定位。拒绝未解析符号、动态库、可写可执行节、不支持的重定位，以及需要加载时修正的绝对地址重定位。拒绝不兼容的输出选项。保留现有链接器模式。不发出加载器重定位表。

## 备选方案

复用 flat binary 输出会遗漏 KEX 头部与权限边界。生成可重定位映像需要一个加载器重定位机制，而 Atalanta 当前的静态子集不包含该机制。

## 验证

用独立的 Python 读取器检查头部字段、CRC、段权限与对齐。链接多个 COFF 对象，包含跨对象调用与 RIP 相对数据引用。逐字节比较重复输出，并覆盖拒绝路径。在 Linux 可用时运行 Linux 构建与链接测试，然后通过其 inbox 把回执发送给 Matum。Atalanta 加载器执行仍是跨仓库的验收步骤。
