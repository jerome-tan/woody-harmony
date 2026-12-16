# Woody — Agent 指南

本仓库是 **Woody**：HarmonyOS 开发者内存工具（Qt 6.12 原生，C++20）。它通过 `hdc`
调用 `hidumper`，提供设备/应用发现、内存快照、内存录制与报告对比。

Agent 可以直接用命令行程序 **`woody-cli`** 完成这些采集与报告工作，无需操作 GUI。

## 获取 woody-cli

`woody-cli` 随应用包分发，不单独发布。打包后路径：

| 平台 | 路径 |
| --- | --- |
| macOS | `Woody.app/Contents/MacOS/woody-cli`（如安装在 /Applications：`/Applications/Woody.app/Contents/MacOS/woody-cli`） |
| Windows | `<程序目录>/woody-cli.exe` |

推荐一次性接入 PATH（macOS）：`ln -s /Applications/Woody.app/Contents/MacOS/woody-cli /usr/local/bin/woody-cli`。
应用更新替换 .app 不影响已建立的软链目标路径。

源码构建后在 `dist/qt-build.noindex/qt/woody-cli`。

### 在已安装应用的机器上发现 CLI

用户装好应用后，Agent 按以下顺序即可发现 CLI，无需用户解释：

1. 查 PATH：`which woody-cli`（macOS 或 Windows）；Windows 安装版已自动把程序目录
   加入 PATH，可直接 `where woody-cli`。
2. macOS 未在 PATH 时：按应用标识找安装位置再取 CLI——
   `mdfind "kMDItemCFBundleIdentifier == 'com.woody.harmony'"` →
   `Woody.app/Contents/MacOS/woody-cli`。应用内的「Help → 命令行 (Agent)」会显示
   本机 CLI 路径与发现命令；「设置 → 命令行 (Agent)」可一键创建
   `~/.local/bin/woody-cli` 链接（应用更新后仍有效）。
3. 拿到二进制后先跑 `woody-cli schema` / `woody-cli --help` 自省命令与输出契约。

## 何时使用

- 查设备 / 已安装应用 / 设备信息 → `devices`、`apps`、`device-info`
- 采集目标应用当前内存 → `snapshot <bundle>`
- 按间隔录制一段时间的内存趋势 → `record <bundle> --duration <秒>`
- 查看/对比已保存的报告 → `reports`、`report show <dir>`、`compare <dir1> <dir2>`

## 命令速查

```bash
woody-cli devices                          # 列出设备（无设备时退出码 3）
woody-cli apps --device <target>           # 已安装应用
woody-cli snapshot com.example.app --smaps # 快照 + smaps 原文
woody-cli record com.example.app --duration 60 --interval-ms 1000
woody-cli reports --type snapshot          # 列出报告（聚合设置中的所有报告目录）
woody-cli report show <报告目录>
woody-cli compare <报告A> <报告B> --align peak
woody-cli schema                           # 机器可读的完整命令规范
```

`woody-cli <子命令> --help` 查看每个子命令的选项。

## 输出契约

- stdout 只输出 JSON：成功 `{"ok":true,"schema":"woody-cli/1","command":…,"data":…}`，
  失败 `{"ok":false,"code":…,"error":"…"}`；日志/进度在 stderr（`--verbose`）。
- 退出码：`0` 成功；`2` 参数错误；`3` 目标不可用（无设备/未连接/应用未运行）；
  `4` hdc 或采集失败；`5` 报告无效；`130` 超时/中断（已停止采集）。
- 采集报告落在标准报告库 `~/.woody/reports`（与 GUI 共用，GUI「报告库」可直接查看）。
  **不要使用 `--sessions-dir` 改输出目录**，否则报告分散且 GUI 看不到；仅在明确
  需要导出到独立目录的 CI/脚本场景才设置。

## 关键约束

- 不要启动 GUI（`Woody`）；Agent 一律走 `woody-cli`。
- 同一应用不要并发采集（GUI 与 CLI 或两个 CLI 进程同时录制同一应用不安全）。
- 默认带 `--timeout-ms`（默认 120000）兜底；超时会停止并保存已有数据（退出码 130）。
- 目标应用未运行时可先 `record`（自动等待启动），但 `snapshot` 要求应用正在运行。
- 报告与 GUI 完全互通：CLI 采集的报告可在 GUI 中查看，反之亦然。

## 更多

- 完整设计：`docs/cli.md`
- 最新命令与选项：`woody-cli schema` / `woody-cli --help`
- 构建与开发：见 README「开发」章节（`python3 build.py`，无需 Node.js）
