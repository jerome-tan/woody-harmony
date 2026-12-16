# 项目规则

- 本仓库是 Woody（HarmonyOS 内存分析工具）。Agent 直接调用 `woody-cli` 完成采集与报告，不要启动 GUI。
- 完整用法见仓库根 `AGENTS.md`；执行前先 `woody-cli schema` / `woody-cli <子命令> --help` 获取当前命令与选项。
- 约束：不要用 `--sessions-dir` 分散报告（默认与 GUI 共用 `~/.woody/reports`）；长采集带 `--timeout-ms`；同一应用不要并发采集。
