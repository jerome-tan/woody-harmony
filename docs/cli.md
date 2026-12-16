# Woody CLI 设计（Agent 直接调用）

> 状态：已实施（v1.3.0；M1–M6 完成，M7 MCP 暂缓）
> 目标读者：开发者、Agent 使用者
> 关联代码：`qt/src/`（woody_core、woody_cli）、`qt/CMakeLists.txt`、`qt/scripts/package.py`、`qt/tests/`

## 1. 背景与目标

Woody 目前是纯 GUI 工具（Qt Quick）。内存快照、内存录制、报告对比等能力全部封装在
`woody_core` 静态库中，但只有 `Woody`（QML 应用）这一个入口。Agent 无法在无人值守的
场景下使用这些能力。

本次改动目标：

1. 提供独立命令行程序 `woody-cli`，Agent 可通过一条命令完成设备/应用发现、内存快照、
   内存录制、报告查询与对比。
2. 输出机器可读的 JSON，确定性退出码，无交互、无 GUI、无网络更新请求。
3. 完整复用 `woody_core` 的采集与解析逻辑，保证 CLI 与 GUI 的报告格式 100% 互通
   （CLI 采集的报告可直接在 GUI 中打开查看）。
4. 不改变现有 GUI 启动路径与数据结构；改动保持在“新增 + 小增强”，不重构核心。
5. 可被 CTest / CI 用现有 `woody_fake_hdc` 完整覆盖。

## 2. 现状盘点（可复用资产）

| 资产 | 位置 | 说明 |
| --- | --- | --- |
| `Backend` | `qt/src/Backend.h/.cpp` | 设备/应用发现、采样循环（含 PID 追踪、失败重试、等待应用启动）、快照、报告保存/加载/对比；通过 `Q_INVOKABLE` 暴露，**不依赖 QML** |
| `HdcClient` | `qt/src/HdcClient.cpp` | hdc 探测（`HDC_PATH`/常见 SDK 目录/PATH）、`devices/apps/deviceInfo/pid`、`hidumper` 调用、超时与取消 |
| `MemoryParser` | `qt/src/MemoryParser.cpp` | hidumper 输出 → 结构化 JSON（total/categories/ashmem/dmabuf/gpu/smaps） |
| `ReportStore` | `qt/src/ReportStore.cpp` | 报告目录读写（`meta.json`/`samples.jsonl`/`snapshot.json`）、列表、改名、删除 |
| `Report` | `qt/src/Report.cpp` | 统计（峰值/均值/增长）、分类取值、采样点对齐、对比颜色 |
| `woody_fake_hdc` | `qt/tests/FakeHdc.cpp` | 可编程假 hdc（`WOODY_FAKE_STATE` 驱动），`BackendTest` 已在无 GUI 下验证 Backend |
| GUI 启动参数 | `qt/src/main.cpp` | 已有 `--profile/--offline/--report/--compare/--metrics`，可作为 CLI 选项命名参考 |

关键事实：`Backend::initialize()` 只在 `qobject_cast<QGuiApplication*>` 成功时才启动
设备事件监听（`Backend.cpp:276`），`BackendTest` 用纯 `QCoreApplication` 驱动
Backend 完成全部采集流程。**Backend 天然支持无头运行**，这是本方案成立的基础。

## 3. 方案选型

| 方案 | 说明 | 结论 |
| --- | --- | --- |
| A. 独立可执行文件 `woody-cli`（推荐） | 新增 `woody_cli` 目标，链接 `woody_core`，仅依赖 Qt Core/Concurrent/Network；`QCoreApplication` 事件循环 | 启动快、无 GUI/QML 依赖、Windows 可用控制台子系统输出 stdout |
| B. 复用 `Woody` 二进制加 `--cli` 子命令 | 同一 app 内分支 | macOS 上 `.app` 内可执行文件路径别扭；Windows 上 `WIN32` 子系统无 stdout，需 `AttachConsole`；还拖入 Quick 运行时。不推荐 |
| C. Python/脚本封装 | 包一层 hdc 命令 | 重新实现解析/采集/报告逻辑，与 GUI 双轨维护，报告格式易漂移。不推荐 |

**采用方案 A。** 形态上与现有 `woody_updater` 一致（独立 console 可执行文件，随包分发）。

CLI 内部采用两种执行模式：

- **同步查询类**（`devices` / `apps` / `device-info` / `reports` / `report show` /
  `compare`）：直接同步调用 `HdcClient` / `ReportStore` / `Report`，毫秒级返回，
  不需要事件循环。
- **异步采集类**（`snapshot` / `record`）：驱动 `Backend`（获得与 GUI 完全一致的
  持久化格式、PID 追踪、失败重试），用 `QCoreApplication` + `QEventLoop` 挂起等待
  完成信号。

## 4. 整体架构

```
                    ┌────────────────────────────────────┐
                    │            woody-cli               │
                    │  src/Cli.cpp  (QCoreApplication)   │
                    │  src/cli/CliRunner.{h,cpp}         │
                    │  - 子命令解析（QCommandLineParser） │
                    │  - 输出/退出码（JSON 规范）          │
                    └───┬──────────────┬─────────────────┘
       同步查询           │              │ 异步采集
        (直接调用)        │              │ (Backend + 信号)
                    ┌────▼─────┐   ┌────▼─────────────────┐
                    │HdcClient │   │       Backend        │
                    │ReportStore│  │  (headless 增强)      │
                    │ Report    │   └──────┬──────────────┘
                    └───────────┘          │
                              ┌────────────▼────────────┐
                              │ HdcClient / MemoryParser │
                              │ ReportStore / Report     │
                              └───────────────────────────┘
                            全部来自 woody_core，与 GUI 共享
```

新增文件：

| 文件 | 内容 |
| --- | --- |
| `qt/src/Cli.cpp` | CLI 入口 `main()`：`QCoreApplication`、全局选项解析、子命令路由 |
| `qt/src/cli/CliRunner.h/.cpp` | 子命令实现：参数校验、同步查询、采集事件循环、JSON 输出与退出码 |

对 `woody_core` 的改动保持最小（见第 6 节），不新增源文件（`Cli.cpp` 直接链接现有库）。

## 5. 命令与输出规范

### 5.1 全局选项

```
woody-cli [全局选项] <子命令> [子命令选项]

--hdc <path>        指定 hdc 可执行文件（默认走 HdcClient::detect 探测链）
--device <target>   目标设备 ID（默认自动选择第一个已连接设备）
--profile <dir>     隔离设置目录（hdcPath 等；默认与 GUI 相同的用户级设置）
--sessions-dir <dir>报告输出目录（默认 ~/.woody/reports，即标准报告库；Agent 一般不要使用此选项，见 6）
--timeout-ms <ms>   整条命令超时（默认 120000；0 表示不限制）
--verbose           进度/通知输出到 stderr
--version / --help
```

### 5.2 子命令

| 子命令 | 说明 | 主要选项 |
| --- | --- | --- |
| `devices` | 列出设备 `[{targetId,status}]` | — |
| `apps` | 列出目标设备已安装应用 `[{bundleName,label,pid}]` | `--device` |
| `device-info` | 设备型号/系统/API/内存/分辨率 | `--device` |
| `snapshot <bundle>` | 拍摄内存快照并落盘报告 | `--label`、`--task-name`、`--ashmem`、`--dmabuf`、`--gpu`、`--smaps` |
| `record <bundle>` | 按间隔采样并录制为报告（应用未启动时等待启动） | `--duration <sec>`（必填）、`--interval-ms`、`--label`、`--task-name`、`--ashmem`、`--dmabuf`、`--gpu` |
| `reports` | 列出报告 `[{id,type,bundleName,taskName,startedAt,sampleCount,sessionDir}]`；聚合设置中配置的全部报告目录（`roots`） | `--dir`、`--type snapshot\|recording` |
| `report show <dir>` | 单份报告详情（meta + 统计 + 可选样本/快照分类） | `--stats`（默认）、`--samples`、`--raw` |
| `compare <dir1> <dir2> [<dir3> <dir4>]` | 2～4 份报告对比（趋势对齐 + 分类差值） | `--align peak\|start\|end`、`--point <index>` |

设计要点：

- `record --duration` 映射到现有 `mConfig["maxDurationMs"]`，`finish(true)` 自动结束
  路径已被 GUI 验证，CLI 无需新写停止逻辑。
- `snapshot` 的 `--smaps` 映射 `includeSmaps`，`--ashmem/--dmabuf/--gpu` 映射
  `showAshmem/showDmabuf/showGpumem`，即 `Backend::takeSnapshot` 现有 `options`。
- `record` 在目标应用未运行时进入等待状态，与 GUI 行为一致（对“启动后再采集”的
  Agent 流程友好）；`--duration` 是硬性上界，防止 Agent 挂死。
- `compare` 直接复用 `Report` 的 `value()`/`peakIndex()`/`nearest()`，输出对齐后的
  各分类序列与差值，不依赖任何图表组件。

### 5.3 输出规范（JSON 契约）

- **stdout 只输出结果 JSON**；日志、进度、`notification` 一律走 stderr（`--verbose`）。
- 统一信封，便于 Agent 判断：

```json
{ "ok": true, "schema": "woody-cli/1", "command": "snapshot",
  "data": { "directory": "…", "sampleCount": 1, "pid": 2411, "stats": {…} } }

{ "ok": false, "schema": "woody-cli/1", "command": "snapshot",
  "code": 4, "error": "hdc … 执行失败：…" }
```

- `--raw`：省略信封，直接输出 `data`（`data` 为对象或数组时）。
- 大结果（`--samples`）保持一行一个 JSONL 与 GUI 文件格式一致，不做二次格式化。

### 5.4 退出码

| 码 | 含义 |
| --- | --- |
| 0 | 成功 |
| 2 | 参数/子命令错误（`QCommandLineParser` 已覆盖） |
| 3 | 目标不可用：无设备、目标设备未连接、应用未安装/未运行 |
| 4 | hdc 执行失败、解析失败、采样失败（含连续失败自动结束） |
| 5 | 报告不存在、目录无效或文件损坏 |
| 130 | 超时（`--timeout-ms`）或收到 SIGINT/SIGTERM 被取消 |

错误同时以 JSON 信封写入 stdout（`ok:false`），退出码供 shell 判断，两者互补。

## 6. 对 woody_core 的最小改动

1. **`Backend::setHeadless(bool)`**（新 Q_INVOKABLE + 成员 `mHeadless`）：
   - `finish()` 完成回调、`takeSnapshot()` 完成回调中，`mHeadless` 时**不调用
     `openReport(...)`**（当前在 `Backend.cpp:977`、`1094`）。
   - `initialize()` 的设备监听已在无 `QGuiApplication` 时跳过，无需改动。
   - 其余信号（`error`/`notification`/`samplingFinished`）保持不变，CLI 监听并映射
     到 stderr / 退出码。
2. **新增信号 `snapshotFinished(const QString &directory, const QString &warning)`**：
   - 在 `takeSnapshot()` 完成回调中发出（该处已有 `result["directory"]` 与 warning），
     CLI 据此拿到结果目录；GUI 也可顺手改用此信号，行为不变。
3. **新增信号 `devicesRefreshed(bool success)`**（可选）：若 CLI 需要等待
   `refreshDevices()` 完成则使用；查询类命令走同步 `HdcClient` 时不依赖。
4. 其余不动：`startSampling`/`collect`/`finish` 的异步流程、报告格式、`ReportStore`
   接口全部原样复用。

> 边界约定：CLI 与 GUI 共享 `~/.woody/reports` 时，报告目录由 `uniqueDirectory`
> 保证不重名；但**不应在 GUI 正在录制同一应用时并发采集**（`samples.jsonl` 追加写
> 并发不安全）。文档中明确此约束。`--sessions-dir` 选项保留，但 **Agent 不应使用**：
> CLI 默认与 GUI 共用标准报告库 `~/.woody/reports`，采集的报告在 GUI「报告库」中
> 立即可见；改到别的目录会让报告分散、GUI 报告库看不到。仅限明确需要导出到独立
> 目录的 CI/脚本场景才设置——若报告出现在其他目录，用户可在 Woody「设置 → 报告存储」
> 添加「其他报告目录」，报告库与 `woody-cli reports` 都会聚合显示。

## 7. 构建、打包与 CI

### 7.1 CMake（`qt/CMakeLists.txt`）

```cmake
add_executable(woody_cli src/Cli.cpp src/cli/CliRunner.cpp src/cli/CliRunner.h)
target_link_libraries(woody_cli PRIVATE woody_core Qt6::Core Qt6::Concurrent Qt6::Network)
if(WIN32)
    set_target_properties(woody_cli PROPERTIES WIN32_EXECUTABLE FALSE) # 控制台输出
endif()
```

### 7.2 打包（`qt/scripts/package.py`）

- macOS：`shutil.copy2(build/qt/woody_cli, app/'Contents/MacOS/woody_cli')`，
  与 `woody_updater` 并列；macdeployqt 已覆盖 Qt 依赖。
- Windows：`shutil.copy2(..., folder/'woody_cli.exe')`，windeployqt 以 Woody.exe
  部署即可（同一目录共享 DLL）。`.woody-files` 清单由 package.py 自动重算。
- **不单独发布 CLI**：CLI 只随现有 DMG/ZIP/EXE 分发，不新增独立安装包或压缩包。
- `build.py` 无需改动（已编译全部 CMake 目标并调用 package.py）。

#### Agent 的调用入口（打包后）

CLI 不单独发布，Agent 从应用包中获取：

| 平台 | 打包后的路径 |
| --- | --- |
| macOS | `Woody.app/Contents/MacOS/woody-cli`（随应用更新自动更新） |
| Windows | `<程序目录>/woody-cli.exe`（ZIP 版为解压目录内，安装版为安装目录内） |

文档在 README「命令行（Agent 调用）」小节提供一次性接入 PATH 的推荐做法
（macOS：`ln -s /Applications/Woody.app/Contents/MacOS/woody-cli /usr/local/bin/woody-cli`；
Windows：把程序目录加入 PATH 或创建快捷方式），便于 Agent 用固定命令名调用；
也允许直接按上表路径调用。应用更新替换整个 `Woody.app` 时，已建立的软链/副本指向的
目标路径不变，无需重新接入。

### 7.3 CI（`.github/workflows/qt.yml`）

- CTest 自动执行新增的 `woody_cli_test`，无需改 workflow。
- 可选增加一步冒烟：在打包后运行 `woody-cli devices`（无设备时预期退出码 3），
  验证打包产物内 CLI 可执行且依赖完整。

## 8. 测试策略

新增 `qt/tests/CliTest.cpp`（QTest + `woody_fake_hdc`，复用 `BackendTest` 的
`WOODY_FAKE_STATE` 夹具模式）：

| 用例 | 验证点 |
| --- | --- |
| `devices` / `apps` / `device-info` | JSON schema、字段、空设备时退出码 3 |
| `snapshot` | 生成报告目录、`snapshot.json`/`meta.json`/raw 文件；`--smaps` 触发 smaps 命令 |
| `record` | `maxDurationMs` 自动结束、`samples.jsonl` 行数、`meta.json` 的 sampleCount、stats |
| `reports` / `report show` | 列表排序、类型过滤、损坏报告退出码 5 |
| `compare` | 2/3/4 份报告对齐与分类差值、非法目录退出码 5 |
| 错误路径 | 非法 bundle、目标设备未连接、应用未运行（快照）、hdc 缺失 → 对应退出码 |
| 超时 | `--timeout-ms` 触发 130 |

CMake 注册：

```cmake
qt_add_executable(woody_cli_test tests/CliTest.cpp)
target_link_libraries(woody_cli_test PRIVATE woody_core Qt6::Test)
add_dependencies(woody_cli_test woody_fake_hdc)
add_test(NAME woody_cli COMMAND woody_cli_test -v1 -o cli-test.txt,txt -o -,txt)
```

## 9. Agent 调用示例

以下示例假设 `woody-cli` 已按 7.2 接入 PATH（或用打包路径 `Woody.app/Contents/MacOS/woody-cli` / `<程序目录>/woody-cli.exe` 代替）：

```bash
# 探测设备并查看目标应用 PID
woody-cli devices
woody-cli apps --device 192.168.1.10:5555

# 一次性快照（含 smaps 与 ashmem 明细）。
# 报告默认保存在标准报告库 ~/.woody/reports，GUI「报告库」可直接查看；
# 不要随意使用 --sessions-dir 改输出目录。
woody-cli --hdc "$HOME/Library/Huawei/Sdk/toolchains/hdc" \
  snapshot com.example.app --smaps --ashmem

# 录制 60 秒（应用未启动时自动等待），结束后打印报告目录与峰值
woody-cli record com.example.app --duration 60 \
  --interval-ms 1000 --task-name "Agent 回归基线"

# 报告查询与对比（默认聚合设置中的所有报告目录）
woody-cli reports --type recording
woody-cli compare ~/.woody/reports/com.example.app-20261216-153000 \
  ~/.woody/reports/com.example.app-20261216-154000 --align peak
```

返回值均为 JSON 信封 + 退出码，Agent 用 `ok`/`code` 分支处理即可。

## 10. 实施里程碑

| 阶段 | 内容 | 验收 |
| --- | --- | --- |
| M1 | `Backend::setHeadless` + `snapshotFinished` 信号；`woody_cli` 骨架与全局选项 | GUI 回归测试全绿；`woody-cli --help` 正常 |
| M2 | 同步查询类：`devices`/`apps`/`device-info`/`reports`/`report show`/`compare` | CliTest 覆盖 schema 与退出码 |
| M3 | 异步采集类：`snapshot`/`record`（事件循环 + 超时/取消） | fake-hdc 端到端用例通过 |
| M4 | CMake/打包集成（macOS + Windows）+ README 文档 | package.py 产物内含可执行 CLI |
| M5 | 文档 `docs/cli.md` 定稿、README 新增「命令行（Agent 调用）」小节 | 按示例可独立复现 |
| M6 | Agent 集成：`woody-cli schema` + 仓库根 `AGENTS.md` + 各 Agent 薄适配（SKILL.md 等指针） | Codex/Claude Code/Cursor/Trae/Gemini 任一 Agent 按文档即可驱动 CLI |
| M7（可选） | `woody-cli mcp`（stdio MCP server） | MCP 客户端可 `tools/list` 并调用采集工具 |

预计新增约 1 个源文件（700～900 行）+ 1 个测试文件（400 行左右），woody_core 增量约
20 行；Agent 集成层为纯文档 + 少量生成逻辑（`schema` 命令），风险集中在异步采集的
事件循环接线（有 `BackendTest` 可对照，风险低）。

## 11. 风险与对策

| 风险 | 对策 |
| --- | --- |
| Backend 异步 API 需要事件循环 | CLI 用 `QCoreApplication` + `QEventLoop` 等待 `samplingFinished`/`snapshotFinished`/`error`，`BackendTest` 已验证无头驱动可行 |
| 输出 schema 漂移 | 信封带 `schema: woody-cli/1` 版本；子命令结果字段与 `meta.json`/`snapshot.json` 字段一一对应 |
| 与 GUI 并发写同一报告目录 | `uniqueDirectory` 防重名；文档明确“同一应用不要并发采集”；CLI 默认与 GUI 共用标准报告库，不鼓励 `--sessions-dir` 分散报告 |
| hdc 探测结果与 GUI 不一致 | 复用 `HdcClient::detect` 同一探测链，`--hdc` 可显式覆盖 |
| Windows stdout 捕获 | `woody_cli` 设 `WIN32_EXECUTABLE FALSE`，与 `woody_updater` 相同处理 |
| 长录制被 Agent 中断 | `record` 默认 120 s 超时；SIGINT/SIGTERM → 正常停止并保存已有数据（复用 `requestStop(true)` 语义，退出码 130） |

## 12. 兼容性与发布

- CLI 采集的报告即标准 Woody 报告目录，GUI「报告库」可直接加载；GUI 产生的报告
  CLI 也可查询/对比。`schema` 版本只增不改。
- 发布流程不变（`VERSION` + tag）。CLI 随 `-qt-` 产物一同发布（macOS 在
  `Woody.app/Contents/MacOS/`，Windows 在程序目录），**不单独发布 CLI 安装包**。
- 本设计不引入新依赖、不改报告格式、不改 GUI 行为（headless 为纯增量开关）。

## 13. Agent 集成（skill / 规则 / MCP，跨 Agent 生态）

### 13.1 结论

需要，但**不能只做 DSH skill**。Codex、Trae、Claude Code、Cursor、Gemini CLI 等
各有一套规则/技能机制，维护多份会漂移。正确做法是分层：

- **L0 底座——CLI 机器自描述**（任何 Agent 都能用，不依赖任何 skill 机制）；
- **L1 跨 Agent 标准——仓库根 `AGENTS.md`**（Codex、Cursor、Gemini CLI、Copilot、
  VS Code、Zed、Aider、Windsurf、Trae 等 30+ 工具原生读取，由 Agentic AI Foundation
  托管）；
- **L2 各 Agent 薄适配——`SKILL.md`（Agent Skills 开放标准）与各类规则文件**，
  全部是指向 AGENTS.md / `woody-cli schema` 的指针，正文只维护一份；
- **L3（可选，推荐后续）——`woody-cli mcp`**：在 stdio 上实现 MCP server，
  把子命令暴露为 tools，任何支持 MCP 的 Agent（Codex/Claude Code/Cursor/Trae/DSH 等）
  零配置接入，彻底绕开各家的 skill 机制差异。

> 依据：Agent Skills 规范（agentskills.io，Anthropic 2025-12 发布并捐赠给
> Agentic AI Foundation）已被 70+ 平台集成，含 Codex（`.codex/skills/`）、Claude Code
> （`.claude/skills/`）、Cursor、Copilot、VS Code；AGENTS.md 为跨工具标准，仅
> Claude Code 例外（读 CLAUDE.md，用首行 `@AGENTS.md` 导入）；Trae 读
> `.trae/rules/project_rules.md` 且兼容 AGENTS.md。

### 13.2 L0：CLI 机器自描述（新增）

- `woody-cli --help`、`woody-cli <子命令> --help`、`--version`（已有设计）；
- **新增 `woody-cli schema`**：输出机器可读 JSON——全部子命令、参数、选项、退出码、
  输出信封 schema。任何 Agent 无需读文档即可自省最新接口；
- 单一事实来源：C++ 中一张「命令表」（CommandTable）同时驱动 `--help` 与 `schema`
  输出，杜绝文档漂移。测试里校验 schema 快照与示例一致。

### 13.3 L1：仓库根 AGENTS.md（正文唯一）

`AGENTS.md` 是自包含的精简操作手册（Agent 视角，不是开发设计文档）：

- 一句话定位：Woody = HarmonyOS 内存采集/报告工具，Agent 通过 `woody-cli` 直接调用；
- 核心命令速查（devices/apps/snapshot/record/reports/compare）、JSON 信封与退出码表；
- 关键约束：采集期间不要并发操作同一应用；报告默认保存在标准报告库
  `~/.woody/reports`（与 GUI 共用，可直接在 GUI「报告库」查看），**不要随意设置
  `--sessions-dir`**，否则报告分散；`--timeout-ms` 兜底；不要启动 GUI；
- 指向 `woody-cli schema` / `--help`（运行时真相）与 `docs/cli.md`（完整设计）。

### 13.4 L2：各 Agent 薄适配（全部为指针）

| 文件 | 目标 Agent | 内容 |
| --- | --- | --- |
| `CLAUDE.md` | Claude Code | 首行 `@AGENTS.md`（Claude Code 不读 AGENTS.md） |
| `GEMINI.md` | Gemini CLI | 首行 `@AGENTS.md` |
| `.codex/skills/woody-cli/SKILL.md` | Codex CLI/IDE | Agent Skills 格式（name/description 触发元数据 + 指向 AGENTS.md） |
| `.claude/skills/woody-cli/SKILL.md` | Claude Code | 同上，仓库内即被识别 |
| `.cursor/rules/woody-cli.mdc` | Cursor | 规则指针 |
| `.trae/rules/project_rules.md` | Trae | 规则指针（Trae 也兼容 AGENTS.md，可省略） |
| `.github/copilot-instructions.md` | GitHub Copilot | 指针 |
| DSH | DeepSeek Harness | 同 SKILL.md 格式，README 说明装入 profile skills 目录或作为 bundle 分发（与 `deveco-cli` 同一机制）；仓库保留 `.dsh/skills/woody-cli/SKILL.md` 供安装 |

SKILL.md 的 instructions 不复制命令文档，而是「先读仓库根 AGENTS.md，再 `woody-cli
schema`/`--help` 自省」，保证与 CLI 同步。仓库级 SKILL.md 可保持精简；若做用户级
安装（`~/.codex/skills/` 等），可发布时从同一来源生成自包含副本。

### 13.5 L3（可选）：`woody-cli mcp`

- 子命令 `woody-cli mcp`：在 stdio 上实现 JSON-RPC 2.0（initialize / tools/list /
  tools/call），把 `devices/apps/snapshot/record/reports/compare` 映射为 MCP tools，
  复用同一命令表，返回同样的 JSON 数据；
- 引入方式：官方 mcp-cpp-sdk 或手写精简 stdio server（约 200～300 行）；
- 收益：Claude Code / Codex / Cursor / Trae / DSH 等所有支持 MCP 的 Agent
  「配置一行 MCP server 地址」即可接入，不再依赖各家 skill 目录位置；
- 定位：后续里程碑，不与 CLI 首版绑定。

### 13.6 一致性维护与发布

- 命令表单一来源：`--help` / `schema` 同源；CI 可选提交 `schema` 快照，CLI 变更时校验；
- `AGENTS.md`/`SKILL.md` 不复制命令细节，只给定位、约束与自省入口，漂移风险最小；
- 这些文件是**仓库内容**，不随应用包打包；运行时给 Agent 的接口是 `woody-cli`
  本身（随包发布，见 7.2）。skill/规则文件随仓库提交即可跨机器生效；DSH profile
  安装步骤写进 README。skill 不与 CLI 单独发布。


## 14. 实施记录（v1.3.0）

| 里程碑 | 落地内容 | 位置 |
| --- | --- | --- |
| M1 | `Backend::setHeadless`/`setHdc`/`setTargetDevice`、信号 `snapshotFinished` | `qt/src/Backend.h/.cpp` |
| M2–M3 | `woody-cli`：devices/apps/device-info/reports/report show/compare/snapshot/record/schema | `qt/src/Cli.cpp`、`qt/src/cli/CliRunner.{h,cpp}` |
| M4 | `woody_cli`/`woody_cli_test` CMake 目标；package.py 随包分发（macOS `Contents/MacOS/woody-cli`、Windows 程序目录 `woody-cli.exe`） | `qt/CMakeLists.txt`、`qt/scripts/package.py` |
| M4 | 测试：`CliTest` 通过 fake hdc 覆盖全部命令、退出码、错误路径与超时 | `qt/tests/CliTest.cpp` |
| M5 | README「命令行（Agent 调用）」小节；本文档定稿 | `README.md`、`docs/cli.md` |
| M6 | `woody-cli schema`（与 `--help` 同源命令表）；仓库根 `AGENTS.md` 及 Codex/Claude Code/Cursor/Trae/Copilot/Gemini/DSH 薄适配 | `AGENTS.md`、`CLAUDE.md`、`GEMINI.md`、`.codex/`、`.claude/`、`.cursor/`、`.trae/`、`.github/`、`.dsh/` |

行为约定（实施时统一）：

- 报告默认写入标准报告库 `~/.woody/reports`（与 GUI 共用）；`--sessions-dir` 保留但
  Agent 不使用，避免报告分散。
- 报告可能出现在其他目录时，可在 GUI「设置 → 报告存储」添加「其他报告目录」（只读
  汇总）；GUI 报告库与 `woody-cli reports` 均通过 `ReportStore::listAll` 聚合这些目录
  （按目录去重、按 startedAt 倒序），`reports` 输出含 `roots` 字段。
- `RecordStore::list` 对趋势报告补充默认 `type: "trend"` 字段，方便 GUI 与 CLI 消费。
- 采集等待采用延迟退出（`QTimer::singleShot(0, …, quit)`），保证完成回调中的结果
  信号（`samplingFinished`/`snapshotFinished`）先于事件循环返回被捕获。
