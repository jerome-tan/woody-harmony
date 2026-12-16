#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QtTest>
#include <cstdio>

// End-to-end tests for the woody-cli binary. The CLI runs as a child process
// against woody_fake_hdc, so these exercise the same command surface an agent
// sees (JSON on stdout + exit codes) rather than internal C++ APIs.
class CliTest : public QObject {
  Q_OBJECT
private:
  QTemporaryDir directory;
  QString statePath, profile, reports;
  int testInstance = 0;

  struct Result {
    int exitCode = -1;
    QJsonObject json;
    QString stdoutText;
    QString stderrText;
    bool timedOut = false;
  };

  static QString binary(const char *name) {
    return QCoreApplication::applicationDirPath() + '/' + name
#ifdef Q_OS_WIN
        + ".exe"
#endif
        ;
  }

  QString fakeHdc() const { return binary("woody_fake_hdc"); }
  QString cli() const { return binary("woody-cli"); }

  void state(const QJsonObject &value) {
    QFile file(statePath);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(QJsonDocument(value).toJson(QJsonDocument::Compact));
  }

  QStringList base() const {
    return {"--hdc", fakeHdc(), "--profile", profile,
            "--sessions-dir", reports};
  }

  Result run(const QStringList &arguments, int timeoutMs = 60000) {
    Result result;
    QProcess process;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("WOODY_FAKE_STATE", statePath);
    process.setProcessEnvironment(env);
    process.setProcessChannelMode(QProcess::SeparateChannels);
    process.start(cli(), arguments);
    if (!process.waitForStarted(10000)) {
      result.stderrText = "无法启动 " + cli();
      return result;
    }
    if (!process.waitForFinished(timeoutMs)) {
      result.timedOut = true;
      process.kill();
      process.waitForFinished(2000);
      return result;
    }
    result.exitCode = process.exitCode();
    result.stdoutText = QString::fromUtf8(process.readAllStandardOutput());
    result.stderrText = QString::fromUtf8(process.readAllStandardError());
    QJsonParseError error;
    const auto document =
        QJsonDocument::fromJson(result.stdoutText.toUtf8(), &error);
    if (error.error == QJsonParseError::NoError && document.isObject())
      result.json = document.object();
    return result;
  }

  QJsonArray reportsArray(const Result &result) {
    return result.json["data"].toObject()["reports"].toArray();
  }

private slots:
  void init() {
    QVERIFY(directory.isValid());
    const auto testPath =
        directory.path() + "/case-" + QString::number(++testInstance);
    statePath = testPath + "/state.json";
    reports = testPath + "/reports";
    profile = testPath + "/profile";
    QDir().mkpath(QFileInfo(statePath).absolutePath());
    QDir().mkpath(reports);
    QDir().mkpath(profile);
    state({{"pid", 2411}});
    QFile settings(profile + "/settings.json");
    QVERIFY(settings.open(QIODevice::WriteOnly));
    settings.write(QJsonDocument(
                       QJsonObject{{"hdcPath", fakeHdc()},
                                   {"sessionsDir", reports}})
                       .toJson());
  }

  void versionAndHelp() {
    const auto version = run({"--version"});
    QCOMPARE(version.exitCode, 0);
    QVERIFY(version.stdoutText.contains("woody-cli"));

    const auto help = run({"--help"});
    QCOMPARE(help.exitCode, 0);
    QVERIFY(help.stdoutText.contains("snapshot"));
    QVERIFY(help.stdoutText.contains("compare"));

    const auto commandHelp = run({"snapshot", "--help"});
    QCOMPARE(commandHelp.exitCode, 0);
    QVERIFY(commandHelp.stdoutText.contains("--smaps"));
  }

  void devices() {
    const auto result = run(base() + QStringList{"devices"});
    QCOMPARE(result.exitCode, 0);
    QVERIFY(result.json["ok"].toBool());
    QCOMPARE(result.json["schema"].toString(), QString("woody-cli/1"));
    const auto data = result.json["data"].toArray();
    QCOMPARE(data.size(), 1);
    QCOMPARE(data.first().toObject()["targetId"].toString(),
             QString("WOODY-QA-001"));
  }

  void apps() {
    const auto result = run(base() + QStringList{"apps"});
    QCOMPARE(result.exitCode, 0);
    const auto data = result.json["data"].toArray();
    QVERIFY(!data.isEmpty());
    // Running apps come first (stable_sort by pid presence).
    QCOMPARE(data.first().toObject()["bundleName"].toString(),
             QString("com.example.woodyqa"));
    QCOMPARE(data.first().toObject()["pid"].toInteger(), qint64(2411));
    QCOMPARE(data.last().toObject()["label"].toString(),
             QString("已停止应用"));
  }

  void deviceInfo() {
    const auto result = run(base() + QStringList{"device-info"});
    QCOMPARE(result.exitCode, 0);
    const auto data = result.json["data"].toObject();
    QCOMPARE(data["targetId"].toString(), QString("WOODY-QA-001"));
    QCOMPARE(data["apiVersion"].toString(), QString("18"));
  }

  void snapshot() {
    const auto result =
        run(base() + QStringList{"snapshot", "com.example.woodyqa"});
    QCOMPARE(result.exitCode, 0);
    const auto data = result.json["data"].toObject();
    const auto directory = data["directory"].toString();
    QVERIFY(QFileInfo::exists(directory + "/meta.json"));
    QVERIFY(QFileInfo::exists(directory + "/snapshot.json"));
    QVERIFY(data["snapshot"].toObject().contains("total"));
    QCOMPARE(data["meta"].toObject()["bundleName"].toString(),
             QString("com.example.woodyqa"));
  }

  void snapshotAppNotRunning() {
    const auto result =
        run(base() + QStringList{"snapshot", "com.example.stopped"});
    QCOMPARE(result.exitCode, 3);
    QVERIFY(!result.json["ok"].toBool());
    QVERIFY(result.json["error"].toString().contains("未在运行"));
  }

  void record() {
    const auto result = run(base() + QStringList{
        "record", "com.example.woodyqa", "--duration", "2",
        "--interval-ms", "200"});
    QCOMPARE(result.exitCode, 0);
    const auto data = result.json["data"].toObject();
    QVERIFY(data["sampleCount"].toInt() > 0);
    QVERIFY(data["autoStopped"].toBool());
    const auto directory = data["directory"].toString();
    QVERIFY(QFileInfo::exists(directory + "/samples.jsonl"));
    QVERIFY(QFileInfo::exists(directory + "/meta.json"));
  }

  void reportsAndShow() {
    QCOMPARE(run(base() + QStringList{"snapshot", "com.example.woodyqa"})
                 .exitCode,
             0);
    const auto list = run(base() + QStringList{"reports"});
    QCOMPARE(list.exitCode, 0);
    const auto records = reportsArray(list);
    QCOMPARE(records.size(), 1);
    const auto directory =
        records.first().toObject()["sessionDir"].toString();
    const auto show =
        run(base() + QStringList{"report", "show", directory});
    QCOMPARE(show.exitCode, 0);
    const auto data = show.json["data"].toObject();
    QVERIFY(data["snapshot"].isObject());
    QCOMPARE(data["type"].toString(), QString("snapshot"));
  }

  void compare() {
    QCOMPARE(run(base() + QStringList{"snapshot", "com.example.woodyqa"})
                 .exitCode,
             0);
    QCOMPARE(run(base() + QStringList{"snapshot", "com.example.woodyqa"})
                 .exitCode,
             0);
    const auto records = reportsArray(run(base() + QStringList{"reports"}));
    QCOMPARE(records.size(), 2);
    const auto a = records[0].toObject()["sessionDir"].toString();
    const auto b = records[1].toObject()["sessionDir"].toString();
    const auto result = run(base() + QStringList{"compare", a, b});
    QCOMPARE(result.exitCode, 0);
    const auto data = result.json["data"].toObject();
    QCOMPARE(data["type"].toString(), QString("snapshot"));
    const auto metrics = data["metrics"].toArray();
    QVERIFY(!metrics.isEmpty());
    QCOMPARE(metrics.first().toObject()["name"].toString(), QString("Total"));
  }

  void reportsAcrossDirectories() {
    const auto extra = directory.path() + "/case-" + QString::number(testInstance) + "/extra";
    QDir().mkpath(extra);
    // Configure the primary library plus one additional report directory.
    QFile settings(profile + "/settings.json");
    QVERIFY(settings.open(QIODevice::WriteOnly | QIODevice::Truncate));
    settings.write(QJsonDocument(QJsonObject{
                       {"hdcPath", fakeHdc()},
                       {"sessionsDir", reports},
                       {"sessionsDirs", QJsonArray{extra}}})
                       .toJson());
    settings.close();
    // One report in the primary directory, one manual report in the extra one.
    QCOMPARE(run(base() + QStringList{"snapshot", "com.example.woodyqa"})
                 .exitCode,
             0);
    const auto extraReport = extra + "/manual-trend";
    QDir().mkpath(extraReport);
    QFile meta(extraReport + "/meta.json");
    QVERIFY(meta.open(QIODevice::WriteOnly));
    meta.write(QJsonDocument(QJsonObject{{"id", "manual-trend"},
                                         {"startedAt", 4102444800000.0},
                                         {"bundleName", "com.example.manual"},
                                         {"sampleCount", 0}})
                   .toJson());
    meta.close();
    // reports without --sessions-dir aggregates every configured library root.
    const auto result =
        run({"--hdc", fakeHdc(), "--profile", profile, "reports"});
    QCOMPARE(result.exitCode, 0);
    const auto data = result.json["data"].toObject();
    const auto roots = data["roots"].toArray();
    const auto records = data["reports"].toArray();
    QCOMPARE(roots.size(), 2);
    QCOMPARE(records.size(), 2);
    QVERIFY(records.first().toObject()["id"].toString() ==
                QString("manual-trend"));
  }

  void schema() {
    const auto result = run(base() + QStringList{"schema"});
    QCOMPARE(result.exitCode, 0);
    const auto data = result.json["data"].toObject();
    QCOMPARE(data["format"].toString(), QString("woody-cli/1"));
    QVERIFY(data["commands"].toArray().size() >= 8);
    QVERIFY(!data["exitCodes"].toArray().isEmpty());
  }

  void errorPaths() {
    QCOMPARE(run(base() + QStringList{"bogus"}).exitCode, 2);
    QCOMPARE(run(base() + QStringList{"snapshot", "bad bundle"}).exitCode, 2);
    QCOMPARE(run(base() + QStringList{"report", "show",
                                      "/nonexistent/woody-dir"})
                 .exitCode,
             5);
    QCOMPARE(run(base() + QStringList{"compare", reports}).exitCode, 2);

    state({{"pid", 2411}, {"targets", QJsonArray{}}});
    const auto noDevice = run(base() + QStringList{"devices"});
    QCOMPARE(noDevice.exitCode, 3);
    QVERIFY(!noDevice.json["ok"].toBool());

    state({{"hdcFailure", "[Fail] transport broken"},
           {"failEnumeration", true}});
    QCOMPARE(run(base() + QStringList{"devices"}).exitCode, 4);
  }

  void timeout() {
    state({{"pid", 2411}, {"delayMs", 5000}});
    const auto result = run(base() + QStringList{
        "record", "com.example.woodyqa", "--duration", "60",
        "--timeout-ms", "800"});
    QCOMPARE(result.exitCode, 130);
    QVERIFY(!result.json["ok"].toBool());
  }
};

int main(int argc, char **argv) {
  // Keep the last test name and exception diagnostics if the process crashes.
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  std::setvbuf(stderr, nullptr, _IONBF, 0);
  QCoreApplication app(argc, argv);
  CliTest test;
  return QTest::qExec(&test, argc, argv);
}
#include "CliTest.moc"
