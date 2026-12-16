---
name: woody-cli
description: 使用 Woody 的 woody-cli 完成 HarmonyOS 内存快照、内存录制与报告对比（hdc/hidumper）。在仓库内或目标设备采集场景使用。完整指南见仓库根 AGENTS.md。
---

# woody-cli

Woody 是 HarmonyOS 内存分析工具，`woody-cli` 是其命令行接口（Agent 直接调用，无需 GUI）。

先读取仓库根 `AGENTS.md`（获取路径、命令速查、JSON 输出契约、退出码与约束）。

实际执行前运行 `woody-cli schema` 与 `woody-cli <子命令> --help` 获取当前版本的
命令与选项，不要依赖本文档之外的记忆。

关键约束：不要启动 GUI；不要用 `--sessions-dir` 分散报告（默认标准报告库
`~/.woody/reports` 与 GUI 共用）；长采集务必带 `--timeout-ms`；同一应用不要并发采集。
