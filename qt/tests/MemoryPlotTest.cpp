#include "MemoryPlot.h"
#include "Report.h"
#include <QtTest>

namespace {
QJsonObject reading(int second, int kb) {
  return {{"timestamp", second * 1000},
          {"pid", 42},
          {"total", QJsonObject{{"pssTotalKb", kb}}}};
}
void appendReadings(Report &report, int from, int to) {
  for (int second = from; second <= to; ++second)
    report.append(reading(second, 100000 + second));
}
} // namespace

class MemoryPlotTest : public QObject {
  Q_OBJECT
private slots:
  void narrowedLiveWindowKeepsFollowingWidth();
  void narrowedLiveWindowStaysPutAwayFromLatest();
  void followLatestKeepsChosenWindowWidth();
  void resetViewRestoresDefaultLiveWindow();
};

void MemoryPlotTest::narrowedLiveWindowKeepsFollowingWidth() {
  Report report;
  appendReadings(report, 0, 39);
  MemoryPlot plot;
  plot.setProperty("live", true);
  plot.setReports({QVariant::fromValue(&report)});
  QVERIFY(plot.following());
  QCOMPARE(plot.rangeEnd(), 39.0);
  QCOMPARE(plot.rangeEnd() - plot.rangeStart(), 30.0);

  // Shrink the window while its right edge stays on the newest sample.
  plot.setRange(30, 39);
  QVERIFY(plot.following());
  QCOMPARE(plot.rangeEnd() - plot.rangeStart(), 9.0);

  appendReadings(report, 40, 42);
  QVERIFY(plot.following());
  QCOMPARE(plot.rangeEnd(), 42.0);
  QCOMPARE(plot.rangeStart(), 33.0);
}

void MemoryPlotTest::narrowedLiveWindowStaysPutAwayFromLatest() {
  Report report;
  appendReadings(report, 0, 39);
  MemoryPlot plot;
  plot.setProperty("live", true);
  plot.setReports({QVariant::fromValue(&report)});
  plot.setRange(10, 19);
  QVERIFY(!plot.following());

  appendReadings(report, 40, 42);
  QVERIFY(!plot.following());
  QCOMPARE(plot.rangeStart(), 10.0);
  QCOMPARE(plot.rangeEnd(), 19.0);
}

void MemoryPlotTest::followLatestKeepsChosenWindowWidth() {
  Report report;
  appendReadings(report, 0, 39);
  MemoryPlot plot;
  plot.setProperty("live", true);
  plot.setReports({QVariant::fromValue(&report)});
  plot.setRange(10, 19);
  QVERIFY(!plot.following());

  // Re-attach to the newest sample without throwing away the chosen width.
  plot.followLatest();
  QVERIFY(plot.following());
  QCOMPARE(plot.rangeStart(), 30.0);
  QCOMPARE(plot.rangeEnd(), 39.0);

  appendReadings(report, 40, 40);
  QVERIFY(plot.following());
  QCOMPARE(plot.rangeStart(), 31.0);
  QCOMPARE(plot.rangeEnd(), 40.0);
}

void MemoryPlotTest::resetViewRestoresDefaultLiveWindow() {
  Report report;
  appendReadings(report, 0, 39);
  MemoryPlot plot;
  plot.setProperty("live", true);
  plot.setReports({QVariant::fromValue(&report)});
  plot.setRange(30, 39);
  plot.resetView();
  QVERIFY(plot.following());
  QCOMPARE(plot.rangeStart(), 9.0);
  QCOMPARE(plot.rangeEnd(), 39.0);
}
QTEST_MAIN(MemoryPlotTest)
#include "MemoryPlotTest.moc"
