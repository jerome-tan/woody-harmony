#include "MemoryParser.h"
#include "Report.h"
#include "ReportStore.h"
#include <QTemporaryDir>
#include <QtTest>
#include <stdexcept>

class CoreTest : public QObject {
  Q_OBJECT
private slots:
  void selectedSampleDetails() {
    Report report;
    auto first = MemoryParser::processMemory(
        "Total 100 0 0 0 0 0 0 0 0 0\nGL 25 0 0 0 0 0 0 0 0 0\nGraph 50 0 0 0 0 0 0 0 0 0\n");
    first["timestamp"] = 1000;
    first["pid"] = 42;
    report.append(first);
    auto second = first;
    second["timestamp"] = 2000;
    second["total"] = QJsonObject{{"pssTotalKb", 200}};
    report.append(second);
    const auto details = report.sampleDetails(0);
    const auto rows = details["items"].toList();
    QVERIFY(details["valid"].toBool());
    QVERIFY(details["heading"].toString().startsWith("0.0 s"));
    QCOMPARE(rows[0].toMap()["name"].toString(), QString("Total"));
    QCOMPARE(rows[0].toMap()["kb"].toDouble(), 100.0);
    QCOMPARE(rows[1].toMap()["name"].toString(), QString("Graph"));
    QCOMPARE(rows[1].toMap()["percent"].toDouble(), 50.0);
    QCOMPARE(rows[1].toMap()["color"].toString(), Report::color("Graph").name());
    QCOMPARE(report.sampleDetails(1)["items"].toList()[0].toMap()["kb"].toDouble(), 200.0);
    second["pid"] = QJsonValue::Null;
    report.append(second);
    const auto missing = report.sampleDetails(2);
    QVERIFY(!missing["valid"].toBool());
    QVERIFY(missing["items"].toList()[0].toMap()["kb"].isNull());
    QVERIFY(report.sampleDetails(-1).isEmpty());
    QVERIFY(report.sampleDetails(3).isEmpty());
  }
  void memoryRows() {
    const auto parsed =
        MemoryParser::processMemory("Total 120 1 2 3 4 5 6 7 8 9\r\n"
                                    "ark ts heap 45 0 0 0 0 0 0 0 0 0\n"
                                    "jemalloc meta 3 0 0 0 0 0 0 0 0 0\n"
                                    "PurgSum: 77 kB\nTotal Ashmem:8 kB\n");
    QCOMPARE(parsed["total"].toObject()["pssTotalKb"].toInt(), 120);
    QCOMPARE(parsed["categories"].toObject().size(), 1);
    QCOMPARE(parsed["nativeHeapDetail"].toObject().size(), 1);
    QCOMPARE(parsed["purgSumKb"].toInt(), 77);
    QCOMPARE(parsed["ashmemTotalKb"].toInt(), 8);
    QCOMPARE(MemoryParser::processMemory("")["total"].toObject(),
             MemoryParser::zeroValues());
  }
  void detailSections() {
    const auto details = MemoryParser::details(
        "DMA:\napp  22  3  4096  100  RenderXComponent\n"
        "Ashmem:\napp\t22\t4\t0\t22\tdev/ashmem/Create "
        "PixelMap\t8192\t2048\t0\n"
        "GPU:\nChannel:GL (Total memory: 1024)\nTotal used memory: 4096\nTotal "
        "allocated memory: 8192\n");
    QCOMPARE(
        details["dmabuf"].toArray().first().toObject()["sizeBytes"].toInt(),
        4096);
    QCOMPARE(details["ashmem"].toArray().first().toObject()["name"].toString(),
             QString("Create PixelMap"));
    QCOMPARE(details["gpu"].toObject()["totalAllocatedBytes"].toInt(), 8192);
  }
  void reportCompatibility() {
    QTemporaryDir root;
    const auto dir = root.path() + "/report 中文";
    ReportStore::writeObject(
        dir + "/meta.json",
        {{"id", "one"}, {"startedAt", 1000}, {"sessionDir", "/old/path"}});
    ReportStore::writeText(dir + "/samples.jsonl",
                           "{\"timestamp\":1000,\"pid\":null}\n");
    const auto report = ReportStore::load(dir);
    QCOMPARE(report["meta"].toObject()["sessionDir"].toString(), dir);
    QCOMPARE(report["samples"].toArray().size(), 1);
    ReportStore::rename(dir, " Task 测试 ");
    QCOMPARE(ReportStore::list(root.path())
                 .first()
                 .toObject()["taskName"]
                 .toString(),
             QString("Task 测试"));
    QVERIFY_THROWS_EXCEPTION(std::runtime_error, ReportStore::remove(dir, dir));
    ReportStore::remove(dir, "");
    QVERIFY(!QDir(dir).exists());
  }
  void aggregatedReportList() {
    QTemporaryDir root;
    const auto rootA = root.path() + "/lib-a", rootB = root.path() + "/lib-b";
    // Each library root holds report subdirectories with meta.json.
    ReportStore::writeObject(rootA + "/report-a/meta.json",
                             {{"id", "a"}, {"startedAt", 1000}, {"type", "snapshot"}});
    ReportStore::writeObject(rootB + "/report-b/meta.json",
                             {{"id", "b"}, {"startedAt", 2000}});
    // Same root listed twice must appear once; records sort by startedAt
    // descending and recordings gain the normalized "trend" type.
    QJsonObject counts;
    const auto all = ReportStore::listAll({rootA, rootB, rootA}, &counts);
    QCOMPARE(all.size(), 2);
    QCOMPARE(all.first().toObject()["id"].toString(), QString("b"));
    QCOMPARE(all.last().toObject()["type"].toString(), QString("snapshot"));
    QCOMPARE(all.first().toObject()["type"].toString(), QString("trend"));
    QCOMPARE(counts.size(), 2);
    QCOMPARE(counts.value(QDir(rootA).absolutePath()).toInt(), 1);
    QCOMPARE(counts.value(QDir(rootB).absolutePath()).toInt(), 1);
    QCOMPARE(counts.value(QDir(root.path() + "/missing").absolutePath()).toInt(), 0);
  }
  void totalCanExcludeSwapPss() {
    Report report;
    const auto sample = [](int time, int pss, int swapPss) {
      return QJsonObject{
          {"timestamp", time},
          {"pid", 42},
          {"total", QJsonObject{{"pssTotalKb", pss},
                                {"swapPssTotalKb", swapPss},
                                {"privateDirtyKb", 10}}},
          {"categories",
           QJsonObject{{"native heap",
                        QJsonObject{{"pssTotalKb", pss - swapPss}}}}}};
    };
    report.append(sample(1000, 1000, 300));
    report.append(sample(2000, 2000, 600));
    QVERIFY(!report.totalIncludesSwap());
    QCOMPARE(report.stats()["peak"].toInt(), 1400);
    QCOMPARE(report.stats()["min"].toInt(), 700);
    QCOMPARE(report.stats()["growth"].toInt(), 700);
    QCOMPARE(report.totalAt(1), 1400.0);
    QCOMPARE(report.peakIndex(), 1);
    QCOMPARE(Report::value(report.samples[1], "Total", false), 1400.0);
    QCOMPARE(Report::value(report.samples[1], "Total", true), 2000.0);
    auto details = report.sampleDetails(1);
    auto rows = details["items"].toList();
    QCOMPARE(details["swapPssKb"].toInt(), 600);
    QCOMPARE(rows[0].toMap()["name"].toString(), QString("Total"));
    QCOMPARE(rows[0].toMap()["kb"].toDouble(), 1400.0);
    QCOMPARE(rows[0].toMap()["label"].toString(), QString("Total（驻留）"));
    QCOMPARE(rows[0].toMap()["percent"].toDouble(), 100.0);
    QCOMPARE(rows[1].toMap()["percent"].toDouble(), 100.0);

    report.setTotalIncludesSwap(true);
    QVERIFY(report.totalIncludesSwap());
    QCOMPARE(report.stats()["peak"].toInt(), 2000);
    QCOMPARE(report.stats()["min"].toInt(), 1000);
    QCOMPARE(report.totalAt(1), 2000.0);
    details = report.sampleDetails(1);
    rows = details["items"].toList();
    QCOMPARE(rows[0].toMap()["label"].toString(), QString("Total（含 Swap）"));
    QCOMPARE(rows[0].toMap()["percent"].toDouble(), 100.0);
    QCOMPARE(rows[1].toMap()["percent"].toDouble(), 70.0);

    report.setTotalIncludesSwap(false);
    QCOMPARE(report.stats()["peak"].toInt(), 1400);
    QCOMPARE(report.stats()["min"].toInt(), 700);
  }
  void waitingSamplesAreNotMeasurements() {
    Report report;
    const auto sample = [](int time, QJsonValue pid, int value) {
      return QJsonObject{{"timestamp", time}, {"pid", pid},
                         {"total", QJsonObject{{"pssTotalKb", value}}}};
    };
    report.append(sample(1000, QJsonValue::Null, 0));
    QCOMPARE(report.stats()["validCount"].toInt(), 0);
    QVERIFY(!report.stats()["currentValid"].toBool());
    QCOMPARE(report.peakIndex(), -1);
    report.append(sample(2000, 42, 100));
    report.append(sample(3000, 42, 200));
    report.append(sample(4000, QJsonValue::Null, 0));
    QCOMPARE(report.stats()["avg"].toInt(), 150);
    QCOMPARE(report.stats()["min"].toInt(), 100);
    QCOMPARE(report.stats()["validCount"].toInt(), 2);
    QCOMPARE(report.stats()["validDurationMs"].toInt(), 1000);
    QCOMPARE(report.stats()["last"].toInt(), 200);
    QVERIFY(!report.stats()["currentValid"].toBool());
    QCOMPARE(report.peakIndex(), 2);
    auto legacy = sample(5000, 42, 0);
    legacy.remove("pid");
    QVERIFY(Report::isMeasurement(legacy));
    report.append(legacy);
    QCOMPARE(report.stats()["validCount"].toInt(), 3);
    QCOMPARE(report.stats()["last"].toInt(), 0);
    QCOMPARE(report.stats()["min"].toInt(), 0);
    QVERIFY(report.stats()["currentValid"].toBool());
  }
  void procMeminfo() {
    const auto info = MemoryParser::procMeminfo(
        "MemTotal: 8192 kB\nMemFree: 1024 kB\nCached: 2048 kB\n");
    QCOMPARE(info["ramUsedKb"].toInt(), 5120);
  }
};
QTEST_GUILESS_MAIN(CoreTest)
#include "CoreTest.moc"
