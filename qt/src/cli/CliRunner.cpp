#include "CliRunner.h"
#include "../Backend.h"
#include "../HdcClient.h"
#include "../Report.h"
#include "../ReportStore.h"
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QFuture>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QSet>
#include <QStandardPaths>
#include <QTextStream>
#include <QTimer>
#include <QtConcurrent>
#include <algorithm>
#include <atomic>
#include <functional>
#include <memory>
#include <stdexcept>

#ifndef WOODY_VERSION
#define WOODY_VERSION "0.0.0"
#endif

namespace {

const QString kSchema = QStringLiteral("woody-cli/1");
constexpr int kDefaultTimeoutMs = 120000;

enum ExitCode {
  Ok = 0,
  Usage = 2,
  Target = 3,
  Collect = 4,
  ReportError = 5,
  CancelledCode = 130,
};

// Command failure carrying a stable exit code.
struct CliError : std::runtime_error {
  int code;
  CliError(int code, const QString &message)
      : std::runtime_error(message.toStdString()), code(code) {}
};

[[noreturn]] void fail(int code, const QString &message) {
  throw CliError(code, message);
}

QString utf8(const char *text) { return QString::fromUtf8(text); }

// ---------------------------------------------------------------------------
// Command metadata (single source of truth for --help and `schema`)
// ---------------------------------------------------------------------------

struct OptionSpec {
  QString name;
  QString valueName; // empty => boolean flag
  QString description;
};

struct CommandSpec {
  QString name;
  QString usage;
  QString summary;
  QStringList arguments;
  QList<OptionSpec> options;
};

QList<CommandSpec> commandSpecs() {
  return {
      {"devices", "devices", "列出已连接设备", {}, {}},
      {"apps", "apps", "列出目标设备已安装应用（bundleName/label/pid）", {}, {}},
      {"device-info", "device-info", "显示目标设备型号、系统、API、内存与分辨率",
       {}, {}},
      {"snapshot", "snapshot <bundle>", "拍摄内存快照并保存为报告", {"<bundle>"},
       {{"label", "text", "应用显示名（默认使用包名）"},
        {"task-name", "text", "任务名称"},
        {"ashmem", "", "附加 ashmem 明细"},
        {"dmabuf", "", "附加 DMA 明细"},
        {"gpu", "", "附加 GPU 明细"},
        {"smaps", "", "同时采集 smaps 原文"}}},
      {"record", "record <bundle>", "按间隔采样并录制为趋势报告（应用未启动时等待）",
       {"<bundle>"},
       {{"duration", "seconds", "录制时长（秒，必填）"},
        {"interval-ms", "ms", "采样间隔（默认 1000）"},
        {"label", "text", "应用显示名（默认使用包名）"},
        {"task-name", "text", "任务名称"},
        {"ashmem", "", "附加 ashmem 明细"},
        {"dmabuf", "", "附加 DMA 明细"},
        {"gpu", "", "附加 GPU 明细"}}},
      {"reports", "reports", "列出报告库中的报告", {},
       {{"dir", "directory", "报告库根目录（默认标准报告库）"},
        {"type", "snapshot|recording", "按类型筛选"}}},
      {"report", "report show <directory>", "查看单份报告",
       {"show", "<directory>"},
       {{"samples", "", "包含全部采样点数据"}}},
      {"compare", "compare <dir> <dir> [<dir> <dir>]", "对比 2～4 份同类型报告",
       {"<directory>"},
       {{"align", "start|peak|end", "对齐方式（默认 start）"},
        {"point", "index", "固定采样点索引（默认按对齐方式选择）"}}},
      {"schema", "schema", "输出机器可读的完整命令规范（JSON）", {}, {}},
  };
}

struct GlobalOptions {
  QString hdc;
  QString device;
  QString profile;
  QString sessionsDir;
  int timeoutMs = kDefaultTimeoutMs;
  bool verbose = false;
  bool raw = false;
  QString command;
  QStringList arguments;
  // Per-command option values (parsed from the union parser).
  QString label, taskName, dir, type, align;
  int durationSeconds = 0;
  int intervalMs = 1000;
  int point = -1;
  bool ashmem = false, dmabuf = false, gpu = false, smaps = false,
       samples = false;
};

// ---------------------------------------------------------------------------
// Help text
// ---------------------------------------------------------------------------

QString globalHelp(const QString &version) {
  QString text;
  QTextStream out(&text);
  out << "woody-cli " << version
      << " — HarmonyOS 内存采集与报告工具（Agent 可编程调用）\n\n";
  out << "用法：\n  woody-cli [全局选项] <子命令> [子命令选项]\n\n";
  out << "全局选项：\n"
      << "  -h, --help               显示帮助\n"
      << "  -v, --version            显示版本\n"
      << "  --hdc <path>             指定 hdc 可执行文件路径（默认自动探测）\n"
      << "  --device <target>        目标设备 ID（默认自动选择第一个已连接设备）\n"
      << "  --profile <dir>          隔离设置目录（默认与 GUI 相同的用户级设置）\n"
      << "  --sessions-dir <dir>     报告输出目录（默认标准报告库 ~/.woody/reports；"
         "Agent 一般不要使用）\n"
      << "  --timeout-ms <ms>        整条命令超时（默认 120000；0 表示不限制）\n"
      << "  --verbose                进度/通知输出到 stderr\n"
      << "  --raw                    省略 JSON 信封，直接输出 data\n\n";
  out << "子命令：\n";
  for (const auto &spec : commandSpecs())
    out << "  " << spec.usage.leftJustified(30) << spec.summary << '\n';
  out << "\n提示：woody-cli <子命令> --help 查看子命令选项；"
         "woody-cli schema 输出机器可读规范。\n";
  return text;
}

QString commandHelp(const CommandSpec &spec, const QString &version) {
  QString text;
  QTextStream out(&text);
  out << "woody-cli " << version << " — " << spec.summary << "\n\n";
  out << "用法：\n  woody-cli [全局选项] " << spec.usage
      << " [子命令选项]\n\n";
  if (!spec.options.isEmpty()) {
    out << "选项：\n";
    for (const auto &option : spec.options) {
      const auto label = option.valueName.isEmpty()
                             ? "--" + option.name
                             : "--" + option.name + " <" + option.valueName +
                                   ">";
      out << "  " << label.leftJustified(28) << option.description << '\n';
    }
    out << '\n';
  }
  out << "全局选项见：woody-cli --help；机器可读规范：woody-cli schema\n";
  return text;
}

// ---------------------------------------------------------------------------
// Output helpers
// ---------------------------------------------------------------------------

int emitSuccess(const GlobalOptions &g, QTextStream &out,
                const QString &command, const QJsonValue &data) {
  if (g.raw) {
    if (data.isObject())
      out << QJsonDocument(data.toObject()).toJson(QJsonDocument::Indented);
    else if (data.isArray())
      out << QJsonDocument(data.toArray()).toJson(QJsonDocument::Indented);
    else
      out << data.toVariant().toString() << '\n';
    out.flush();
    return Ok;
  }
  out << QJsonDocument(QJsonObject{{"ok", true},
                                   {"schema", kSchema},
                                   {"command", command},
                                   {"data", data}})
             .toJson(QJsonDocument::Indented);
  out.flush();
  return Ok;
}

int emitFailure(const GlobalOptions &g, QTextStream &out,
                const QString &command, int code, const QString &message,
                const QJsonValue &data = {}) {
  if (g.raw) {
    QTextStream(stderr) << "woody-cli: " << message << '\n';
    return code;
  }
  QJsonObject envelope{{"ok", false},
                       {"schema", kSchema},
                       {"command", command},
                       {"code", code},
                       {"error", message}};
  if (!data.isNull())
    envelope["data"] = data;
  out << QJsonDocument(envelope).toJson(QJsonDocument::Indented);
  out.flush();
  return code;
}

// ---------------------------------------------------------------------------
// Synchronous hdc-backed queries with a global timeout.
// ---------------------------------------------------------------------------

struct SyncOutcome {
  int code = Ok;
  QJsonValue data;
  QString error;
  bool ok() const { return code == Ok; }
};

SyncOutcome runSync(const GlobalOptions &g, const QString &binary,
                    std::function<QJsonValue(HdcClient &)> work) {
  auto cancelled = std::make_shared<std::atomic_bool>(false);
  const auto task = [binary, cancelled, work = std::move(work)]() -> SyncOutcome {
    HdcClient hdc{binary, {}, cancelled};
    try {
      return SyncOutcome{Ok, work(hdc), {}};
    } catch (const CliError &error) {
      return SyncOutcome{error.code, {}, utf8(error.what())};
    } catch (const std::exception &error) {
      return SyncOutcome{Collect, {}, utf8(error.what())};
    }
  };
  QFuture<SyncOutcome> future = QtConcurrent::run(task);
  QFutureWatcher<SyncOutcome> watcher;
  QEventLoop loop;
  QObject::connect(&watcher, &QFutureWatcher<SyncOutcome>::finished, &loop,
                   &QEventLoop::quit);
  watcher.setFuture(future);
  bool timedOut = false;
  QTimer timer;
  if (g.timeoutMs > 0) {
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop, [&] {
      timedOut = true;
      cancelled->store(true);
      loop.quit();
    });
    timer.start(g.timeoutMs);
  }
  loop.exec();
  timer.stop();
  if (timedOut)
    return SyncOutcome{CancelledCode, {}, "命令超时"};
  return future.result();
}

QString resolveBinary(const GlobalOptions &g) {
  if (!g.hdc.isEmpty()) {
    const QFileInfo info(g.hdc);
    if (!info.isFile())
      fail(Collect, QStringLiteral("指定的 hdc 不存在：%1").arg(g.hdc));
    return info.absoluteFilePath();
  }
  return HdcClient::detect();
}

QString resolveTarget(const GlobalOptions &g, const QString &binary) {
  if (!g.device.isEmpty())
    return g.device;
  const auto outcome = runSync(g, binary, [](HdcClient &hdc) -> QJsonValue {
    const auto devices = hdc.devices();
    if (devices.isEmpty())
      fail(Target, "未发现已连接的设备");
    return devices.first().toObject()["targetId"].toString();
  });
  if (!outcome.ok())
    fail(outcome.code, outcome.error);
  return outcome.data.toString();
}

// ---------------------------------------------------------------------------
// Query commands
// ---------------------------------------------------------------------------

int runDevices(const GlobalOptions &g, QTextStream &out) {
  const auto binary = resolveBinary(g);
  const auto outcome = runSync(g, binary, [](HdcClient &hdc) -> QJsonValue {
    const auto devices = hdc.devices();
    if (devices.isEmpty())
      fail(Target, "未发现已连接的设备");
    return devices;
  });
  if (!outcome.ok())
    return emitFailure(g, out, "devices", outcome.code, outcome.error);
  return emitSuccess(g, out, "devices", outcome.data);
}

int runApps(const GlobalOptions &g, QTextStream &out) {
  const auto binary = resolveBinary(g);
  const auto outcome = runSync(g, binary, [device = g.device](HdcClient &hdc) {
    QString target = device;
    if (target.isEmpty()) {
      const auto devices = hdc.devices();
      if (devices.isEmpty())
        fail(Target, "未发现已连接的设备");
      target = devices.first().toObject()["targetId"].toString();
    }
    hdc.target = target;
    return hdc.apps();
  });
  if (!outcome.ok())
    return emitFailure(g, out, "apps", outcome.code, outcome.error);
  return emitSuccess(g, out, "apps", outcome.data);
}

int runDeviceInfo(const GlobalOptions &g, QTextStream &out) {
  const auto binary = resolveBinary(g);
  const auto outcome = runSync(g, binary, [device = g.device](HdcClient &hdc) {
    QString target = device;
    if (target.isEmpty()) {
      const auto devices = hdc.devices();
      if (devices.isEmpty())
        fail(Target, "未发现已连接的设备");
      target = devices.first().toObject()["targetId"].toString();
    }
    hdc.target = target;
    return hdc.deviceInfo();
  });
  if (!outcome.ok())
    return emitFailure(g, out, "device-info", outcome.code, outcome.error);
  return emitSuccess(g, out, "device-info", outcome.data);
}

// ---------------------------------------------------------------------------
// Report commands
// ---------------------------------------------------------------------------

QString reportRoot(const GlobalOptions &g) {
  if (!g.sessionsDir.isEmpty())
    return g.sessionsDir;
  const auto profile = g.profile.isEmpty()
                           ? QStandardPaths::writableLocation(
                                 QStandardPaths::AppDataLocation)
                           : g.profile;
  try {
    const auto settings =
        ReportStore::readObject(profile + "/settings.json");
    const auto dir = settings["sessionsDir"].toString();
    if (!dir.isEmpty())
      return dir;
  } catch (const std::exception &) {
  }
  return QDir::homePath() + "/.woody/reports";
}

// All configured report-library roots: the primary output directory plus any
// additional directories saved in Woody settings (read-only aggregation).
QStringList reportRoots(const GlobalOptions &g) {
  QStringList roots{reportRoot(g)};
  if (!g.sessionsDir.isEmpty())
    return roots;
  const auto profile = g.profile.isEmpty()
                           ? QStandardPaths::writableLocation(
                                 QStandardPaths::AppDataLocation)
                           : g.profile;
  try {
    const auto settings =
        ReportStore::readObject(profile + "/settings.json");
    for (const auto &value : settings["sessionsDirs"].toArray()) {
      const auto dir = value.toString().trimmed();
      if (!dir.isEmpty() && !roots.contains(dir))
        roots.append(dir);
    }
  } catch (const std::exception &) {
  }
  return roots;
}

int runReports(const GlobalOptions &g, QTextStream &out) {
  const auto filter = g.type;
  if (!filter.isEmpty() && filter != "snapshot" && filter != "recording")
    fail(Usage, QStringLiteral("--type 只能是 snapshot 或 recording"));
  QStringList roots;
  if (!g.dir.isEmpty())
    roots = {g.dir};
  else
    roots = reportRoots(g);
  const auto appendFiltered = [&](const QJsonObject &object, QJsonArray &into) {
    const auto type = object.value("type").toString("trend");
    if (filter == "snapshot" && type != "snapshot")
      return;
    if (filter == "recording" && type == "snapshot")
      return;
    into.append(object);
  };
  QJsonArray records;
  if (roots.size() == 1) {
    for (const auto &entry : ReportStore::list(roots.first()))
      appendFiltered(entry.toObject(), records);
  } else {
    for (const auto &entry : ReportStore::listAll(roots))
      appendFiltered(entry.toObject(), records);
  }
  QJsonArray rootsJson;
  for (const auto &root : roots)
    rootsJson.append(QDir(root).absolutePath());
  return emitSuccess(
      g, out, "reports",
      QJsonObject{{"roots", rootsJson}, {"reports", records}});
}

int runReportShow(const GlobalOptions &g, QTextStream &out) {
  if (g.arguments.size() != 2 || g.arguments[0] != "show")
    fail(Usage, "用法：woody-cli report show <directory>");
  const auto directory = g.arguments[1];
  QJsonObject loaded;
  try {
    loaded = ReportStore::load(directory);
  } catch (const std::exception &error) {
    fail(ReportError, utf8(error.what()));
  }
  const auto meta = loaded["meta"].toObject();
  const auto type = meta.value("type").toString("trend");
  Report report;
  report.load(loaded);
  QJsonObject data{{"directory", QDir(directory).absolutePath()},
                   {"type", type},
                   {"meta", meta},
                   {"sampleCount", meta.value("sampleCount").toInt(report.count())},
                   {"durationMs", report.duration() * 1000.0}};
  if (type == "snapshot")
    data["snapshot"] = loaded["snapshot"];
  else
    data["stats"] = QJsonObject::fromVariantMap(report.stats());
  if (g.samples)
    data["samples"] = loaded["samples"];
  return emitSuccess(g, out, "report", data);
}

int runCompare(const GlobalOptions &g, QTextStream &out) {
  if (g.arguments.size() < 2 || g.arguments.size() > 4)
    fail(Usage, "compare 需要 2～4 份报告目录");
  const auto align = g.align.isEmpty() ? QStringLiteral("start") : g.align;
  if (align != "start" && align != "peak" && align != "end")
    fail(Usage, "--align 只能是 start、peak 或 end");
  QList<QJsonObject> loads;
  QString kind;
  for (const auto &directory : g.arguments) {
    QJsonObject loaded;
    try {
      loaded = ReportStore::load(directory);
    } catch (const std::exception &error) {
      fail(ReportError, utf8(error.what()));
    }
    const auto type = loaded["meta"].toObject().value("type").toString("trend");
    if (kind.isEmpty())
      kind = type;
    else if (kind != type)
      fail(ReportError, "内存录制与内存快照不可互相对比");
    if (type == "snapshot" && !loaded["snapshot"].isObject())
      fail(ReportError, "快照文件缺失或损坏");
    loads.append(loaded);
  }
  QList<Report *> reports;
  for (const auto &loaded : loads) {
    auto *report = new Report();
    report->load(loaded);
    reports.append(report);
  }
  // Reference sample per report, chosen by --align (or --point when given).
  QList<int> points;
  for (auto *report : reports) {
    int index = 0;
    if (kind != "snapshot") {
      if (g.point >= 0)
        index = std::clamp(g.point, 0, report->count() - 1);
      else if (align == "peak")
        index = report->peakIndex("Total");
      else if (align == "end")
        index = report->count() - 1;
      if (index < 0)
        index = 0;
    }
    points.append(index);
  }
  QSet<QString> names;
  for (auto *report : reports)
    for (const auto &name : report->categories())
      names.insert(name);
  QList<QJsonObject> metrics;
  for (const auto &name : names) {
    QJsonArray values, deltas, percents;
    double first = 0;
    for (int i = 0; i < reports.size(); ++i) {
      auto *report = reports[i];
      const QJsonObject sample = kind == "snapshot"
                                     ? report->snapshotData
                                     : report->samples.value(points[i]);
      const double value = Report::value(sample, name, false);
      if (i == 0)
        first = value;
      values.append(value);
      deltas.append(value - first);
      percents.append(first > 0 ? (value - first) / first * 100.0 : 0.0);
    }
    metrics.append(QJsonObject{{"name", name},
                               {"values", values},
                               {"deltaFromFirst", deltas},
                               {"percentFromFirst", percents}});
  }
  std::stable_sort(metrics.begin(), metrics.end(), [](const auto &a, const auto &b) {
    if ((a["name"] == "Total") != (b["name"] == "Total"))
      return a["name"] == "Total";
    return a["values"].toArray().first().toDouble() >
           b["values"].toArray().first().toDouble();
  });
  QJsonArray reportsInfo;
  for (int i = 0; i < reports.size(); ++i) {
    auto *report = reports[i];
    reportsInfo.append(
        QJsonObject{{"directory", report->metadata.value("sessionDir").toString()},
                    {"taskName", report->metadata.value("taskName").toString()},
                    {"startedAt", report->metadata.value("startedAt")},
                    {"pointIndex", points[i]},
                    {"count", report->count()},
                    {"stats", QJsonObject::fromVariantMap(report->stats())}});
  }
  for (auto *report : reports)
    delete report;
  QJsonArray metricsJson;
  for (const auto &metric : metrics)
    metricsJson.append(metric);
  return emitSuccess(
      g, out, "compare",
      QJsonObject{{"type", kind},
                  {"align", align},
                  {"reports", reportsInfo},
                  {"metrics", metricsJson}});
}

// ---------------------------------------------------------------------------
// Capture commands (Backend-driven)
// ---------------------------------------------------------------------------

// Shared capture wait loop. `start` begins the capture; the loop exits when
// the backend returns to idle, on timeout, or on synchronous rejection.
// Returns: Ok with data via the result lambda, or an exit code with a message.
struct CaptureResult {
  int code = Ok;
  QString message;
  QString directory;
  bool autoStopped = false;
  QString warning;
};

CaptureResult waitForCapture(const GlobalOptions &g, Backend &backend,
                             std::function<void()> start) {
  QEventLoop loop;
  QString firstError;
  QString directory;
  bool autoStopped = false;
  QString warning;
  bool timedOut = false;
  QObject::connect(&backend, &Backend::error, &loop,
                   [&](const QString &message) {
                     if (firstError.isEmpty())
                       firstError = message;
                   });
  QObject::connect(&backend, &Backend::statusChanged, &loop, [&] {
    if (!backend.sampling() && !backend.snapshotting())
      // Deferred: the emitting lambda still runs (state(), result signals,
      // errors) before exec() returns.
      QTimer::singleShot(0, &loop, &QEventLoop::quit);
  });
  // takeSnapshot only emits snapshottingChanged, never statusChanged.
  QObject::connect(&backend, &Backend::snapshottingChanged, &loop, [&] {
    if (!backend.sampling() && !backend.snapshotting())
      QTimer::singleShot(0, &loop, &QEventLoop::quit);
  });
  QObject::connect(&backend, &Backend::samplingFinished, &loop,
                   [&](bool, const QString &dir, bool autoStop) {
                     directory = dir;
                     autoStopped = autoStop;
                   });
  QObject::connect(&backend, &Backend::snapshotFinished, &loop,
                   [&](const QString &dir, const QString &w) {
                     directory = dir;
                     warning = w;
                   });
  QTimer timer;
  if (g.timeoutMs > 0) {
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop, [&] {
      timedOut = true;
      if (backend.sampling())
        backend.stopSamplingAndSave();
      else if (backend.snapshotting())
        backend.cancelSnapshot();
    });
    timer.start(g.timeoutMs);
  }
  start();
  if (!backend.sampling() && !backend.snapshotting()) {
    timer.stop();
    const auto message = firstError.isEmpty()
                             ? backend.status().value("message").toString()
                             : firstError;
    return {Collect, message.isEmpty() ? "无法开始采集" : message, {}};
  }
  loop.exec();
  timer.stop();
  if (timedOut)
    return {CancelledCode, "命令超时，采集已停止", directory};
  if (!firstError.isEmpty())
    return {Collect, firstError, directory};
  return {Ok, {}, directory, autoStopped, warning};
}

std::unique_ptr<Backend> makeBackend(const GlobalOptions &g,
                                    const QString &binary,
                                    const QString &target) {
  auto backend = std::make_unique<Backend>(g.profile);
  backend->setHeadless(true);
  backend->setHdc(binary);
  if (!g.sessionsDir.isEmpty())
    backend->saveSessionsDir(g.sessionsDir);
  backend->setTargetDevice(target);
  return backend;
}

int runRecord(const GlobalOptions &g, QTextStream &out) {
  if (g.arguments.size() != 1)
    fail(Usage, "record 需要且只需要一个应用包名");
  const auto bundle = g.arguments.first();
  try {
    HdcClient::validateBundle(bundle);
  } catch (const std::exception &error) {
    fail(Usage, utf8(error.what()));
  }
  if (g.durationSeconds <= 0)
    fail(Usage, "record 需要 --duration <秒>（正整数）");
  const auto binary = resolveBinary(g);
  const auto target = resolveTarget(g, binary);
  if (g.verbose)
    QTextStream(stderr) << "woody-cli: 录制 " << bundle << " @" << target
                        << '\n';
  auto backend = makeBackend(g, binary, target);
  const QJsonObject config{
      {"intervalMs", std::max(200, g.intervalMs)},
      {"maxDurationMs", qint64(g.durationSeconds) * 1000},
      {"showAshmem", g.ashmem},
      {"showDmabuf", g.dmabuf},
      {"showGpumem", g.gpu},
  };
  const auto outcome = waitForCapture(
      g, *backend, [&] {
        backend->startSampling(config.toVariantMap(),
                               bundle, g.label.isEmpty() ? bundle : g.label,
                               true, g.taskName);
      });
  if (outcome.code != Ok) {
    QJsonObject data;
    if (!outcome.directory.isEmpty())
      data["directory"] = QDir(outcome.directory).absolutePath();
    return emitFailure(g, out, "record", outcome.code, outcome.message,
                       data.isEmpty() ? QJsonValue() : QJsonValue(data));
  }
  const auto directory = outcome.directory;
  if (directory.isEmpty())
    return emitFailure(g, out, "record", Collect, "录制未产生可用数据");
  QJsonObject loaded;
  try {
    loaded = ReportStore::load(directory);
  } catch (const std::exception &error) {
    return emitFailure(g, out, "record", ReportError, utf8(error.what()));
  }
  Report report;
  report.load(loaded);
  QJsonObject data{{"directory", QDir(directory).absolutePath()},
                   {"meta", loaded["meta"]},
                   {"stats", QJsonObject::fromVariantMap(report.stats())},
                   {"sampleCount", report.count()},
                   {"autoStopped", outcome.autoStopped}};
  return emitSuccess(g, out, "record", data);
}

int runSnapshot(const GlobalOptions &g, QTextStream &out) {
  if (g.arguments.size() != 1)
    fail(Usage, "snapshot 需要且只需要一个应用包名");
  const auto bundle = g.arguments.first();
  try {
    HdcClient::validateBundle(bundle);
  } catch (const std::exception &error) {
    fail(Usage, utf8(error.what()));
  }
  const auto binary = resolveBinary(g);
  const auto target = resolveTarget(g, binary);
  // Pre-check the app is running so a stopped app fails with exit code 3
  // instead of surfacing only inside the capture worker.
  const auto pidOutcome = runSync(g, binary, [target, bundle](HdcClient &hdc) {
    hdc.target = target;
    return hdc.queryPid(bundle, 20000);
  });
  if (!pidOutcome.ok())
    fail(pidOutcome.code, pidOutcome.error);
  if (pidOutcome.data.toInteger() <= 0)
    fail(Target, QStringLiteral("应用 %1 未在运行，无法拍摄快照").arg(bundle));
  if (g.verbose)
    QTextStream(stderr) << "woody-cli: 快照 " << bundle << " @" << target
                        << '\n';
  auto backend = makeBackend(g, binary, target);
  const QJsonObject options{{"showAshmem", g.ashmem},
                            {"showDmabuf", g.dmabuf},
                            {"showGpumem", g.gpu},
                            {"includeSmaps", g.smaps}};
  const auto outcome = waitForCapture(
      g, *backend, [&] {
        backend->takeSnapshot(bundle, g.label.isEmpty() ? bundle : g.label,
                              g.taskName, options.toVariantMap());
      });
  if (outcome.code != Ok) {
    QJsonObject data;
    if (!outcome.directory.isEmpty())
      data["directory"] = QDir(outcome.directory).absolutePath();
    return emitFailure(g, out, "snapshot", outcome.code, outcome.message,
                       data.isEmpty() ? QJsonValue() : QJsonValue(data));
  }
  const auto directory = outcome.directory;
  if (directory.isEmpty())
    return emitFailure(g, out, "snapshot", Collect, "快照未生成报告");
  QJsonObject loaded;
  try {
    loaded = ReportStore::load(directory);
  } catch (const std::exception &error) {
    return emitFailure(g, out, "snapshot", ReportError, utf8(error.what()));
  }
  QJsonObject data{{"directory", QDir(directory).absolutePath()},
                   {"meta", loaded["meta"]},
                   {"snapshot", loaded["snapshot"]},
                   {"sampleCount", 1}};
  if (!outcome.warning.isEmpty())
    data["warning"] = outcome.warning;
  return emitSuccess(g, out, "snapshot", data);
}

// ---------------------------------------------------------------------------
// Schema
// ---------------------------------------------------------------------------

int runSchema(const GlobalOptions &g, QTextStream &out) {
  QJsonArray exitCodes;
  const QList<QPair<int, QString>> codes{
      {0, "成功"},
      {2, "参数或子命令错误"},
      {3, "目标不可用：无设备、目标未连接、应用未安装/未运行"},
      {4, "hdc 执行、解析或采集失败"},
      {5, "报告不存在、目录无效或文件损坏"},
      {130, "超时或收到中断，采集已停止"}};
  for (const auto &entry : codes)
    exitCodes.append(
        QJsonObject{{"code", entry.first}, {"meaning", entry.second}});
  const QList<OptionSpec> globalOptions{
      {"h", "", "显示帮助"},
      {"v", "", "显示版本"},
      {"hdc", "path", "指定 hdc 可执行文件路径（默认自动探测）"},
      {"device", "target", "目标设备 ID（默认自动选择第一个已连接设备）"},
      {"profile", "directory", "隔离设置目录（默认与 GUI 相同的用户级设置）"},
      {"sessions-dir", "directory", "报告输出目录（默认标准报告库）"},
      {"timeout-ms", "ms", "整条命令超时（默认 120000；0 表示不限制）"},
      {"verbose", "", "进度/通知输出到 stderr"},
      {"raw", "", "省略 JSON 信封，直接输出 data"}};
  QJsonArray globalJson;
  for (const auto &option : globalOptions)
    globalJson.append(QJsonObject{
        {"name", option.name},
        {"value", option.valueName.isEmpty()
                      ? QJsonValue(QJsonValue::Null)
                      : QJsonValue(option.valueName)},
        {"description", option.description}});
  QJsonArray commands;
  for (const auto &spec : commandSpecs()) {
    QJsonArray arguments, options;
    for (const auto &arg : spec.arguments)
      arguments.append(arg);
    for (const auto &option : spec.options)
      options.append(QJsonObject{
          {"name", option.name},
          {"value", option.valueName.isEmpty()
                        ? QJsonValue(QJsonValue::Null)
                        : QJsonValue(option.valueName)},
          {"description", option.description}});
    commands.append(QJsonObject{{"name", spec.name},
                                {"usage", spec.usage},
                                {"summary", spec.summary},
                                {"arguments", arguments},
                                {"options", options}});
  }
  return emitSuccess(
      g, out, "schema",
      QJsonObject{{"format", kSchema},
                  {"binary", "woody-cli"},
                  {"version", QStringLiteral(WOODY_VERSION)},
                  {"exitCodes", exitCodes},
                  {"globalOptions", globalJson},
                  {"commands", commands}});
}

} // namespace

int CliRunner::exec(QCoreApplication &app) {
  const QString version = QStringLiteral(WOODY_VERSION);
  QCommandLineParser parser;
  parser.setApplicationDescription(
      "Woody CLI — HarmonyOS 内存采集与报告工具");
  parser.addOption(QCommandLineOption({"h", "help"}, "显示帮助"));
  parser.addOption(QCommandLineOption({"v", "version"}, "显示版本"));
  const QList<QPair<QString, QString>> valueOptions{
      {"hdc", "path"},
      {"device", "target"},
      {"profile", "directory"},
      {"sessions-dir", "directory"},
      {"timeout-ms", "ms"},
      {"label", "text"},
      {"task-name", "text"},
      {"dir", "directory"},
      {"type", "snapshot|recording"},
      {"align", "start|peak|end"},
      {"point", "index"},
      {"duration", "seconds"},
      {"interval-ms", "ms"}};
  for (const auto &option : valueOptions)
    parser.addOption(
        QCommandLineOption(option.first, QString(), option.second));
  for (const QString &flag :
       {"verbose", "raw", "ashmem", "dmabuf", "gpu", "smaps", "samples"})
    parser.addOption(QCommandLineOption(flag, QString()));
  parser.addPositionalArgument("command", "子命令");
  parser.addPositionalArgument("arguments", "子命令参数");
  if (!parser.parse(app.arguments())) {
    QTextStream(stderr) << parser.errorText() << "\n\n"
                        << globalHelp(version);
    return Usage;
  }
  GlobalOptions g;
  g.hdc = parser.value("hdc");
  g.device = parser.value("device");
  g.profile = parser.value("profile");
  g.sessionsDir = parser.value("sessions-dir");
  g.verbose = parser.isSet("verbose");
  g.raw = parser.isSet("raw");
  g.label = parser.value("label");
  g.taskName = parser.value("task-name");
  g.dir = parser.value("dir");
  g.type = parser.value("type");
  g.align = parser.value("align");
  g.ashmem = parser.isSet("ashmem");
  g.dmabuf = parser.isSet("dmabuf");
  g.gpu = parser.isSet("gpu");
  g.smaps = parser.isSet("smaps");
  g.samples = parser.isSet("samples");
  bool valid = true;
  if (parser.isSet("timeout-ms")) {
    g.timeoutMs = parser.value("timeout-ms").toInt(&valid);
    if (g.timeoutMs < 0)
      valid = false;
  }
  if (parser.isSet("duration"))
    g.durationSeconds = parser.value("duration").toInt(&valid);
  if (parser.isSet("interval-ms")) {
    g.intervalMs = parser.value("interval-ms").toInt(&valid);
    if (g.intervalMs < 0)
      valid = false;
  }
  if (parser.isSet("point"))
    g.point = parser.value("point").toInt(&valid);
  if (!valid) {
    QTextStream(stderr) << "选项数值无效（需为非负整数）\n\n"
                        << globalHelp(version);
    return Usage;
  }
  const bool help = parser.isSet("help");
  const bool showVersion = parser.isSet("version");
  const auto positionals = parser.positionalArguments();
  g.command = positionals.value(0);
  g.arguments = positionals.mid(1);
  if (showVersion) {
    QTextStream(stdout) << "woody-cli " << version << '\n';
    return Ok;
  }
  if (help && g.command.isEmpty()) {
    QTextStream(stdout) << globalHelp(version);
    return Ok;
  }
  if (g.command.isEmpty()) {
    QTextStream(stderr) << globalHelp(version);
    return Usage;
  }
  const auto specs = commandSpecs();
  const auto found = std::find_if(
      specs.cbegin(), specs.cend(),
      [&](const CommandSpec &spec) { return spec.name == g.command; });
  if (found == specs.cend()) {
    QTextStream(stderr) << "未知子命令：" << g.command << "\n\n"
                        << globalHelp(version);
    return Usage;
  }
  const CommandSpec &spec = *found;
  if (help) {
    QTextStream(stdout) << commandHelp(spec, version);
    return Ok;
  }
  // Reject options that belong to other subcommands.
  const QSet<QString> globalNames{
      "help", "version", "hdc",  "device", "profile", "sessions-dir",
      "timeout-ms", "verbose", "raw"};
  QSet<QString> allowed = globalNames;
  for (const auto &option : spec.options)
    allowed.insert(option.name);
  for (const auto &name : parser.optionNames()) {
    if (parser.isSet(name) && !allowed.contains(name)) {
      QTextStream(stderr) << "选项 --" << name << " 不适用于子命令 "
                          << g.command << "\n";
      return Usage;
    }
  }
  QTextStream out(stdout);
  try {
    if (spec.name == "devices")
      return runDevices(g, out);
    if (spec.name == "apps")
      return runApps(g, out);
    if (spec.name == "device-info")
      return runDeviceInfo(g, out);
    if (spec.name == "snapshot")
      return runSnapshot(g, out);
    if (spec.name == "record")
      return runRecord(g, out);
    if (spec.name == "reports")
      return runReports(g, out);
    if (spec.name == "report")
      return runReportShow(g, out);
    if (spec.name == "compare")
      return runCompare(g, out);
    if (spec.name == "schema")
      return runSchema(g, out);
  } catch (const CliError &error) {
    return emitFailure(g, out, spec.name, error.code, utf8(error.what()));
  } catch (const std::exception &error) {
    return emitFailure(g, out, spec.name, Collect, utf8(error.what()));
  }
  return Usage;
}
