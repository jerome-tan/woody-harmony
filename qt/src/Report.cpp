#include "Report.h"
#include <QColor>
#include <QDateTime>
#include <algorithm>
#include <cmath>
#include <limits>

namespace {
const QStringList defaultCategories{
    "Total", "GL", "Graph", "ark ts heap", "native heap",
    "stack", ".so", ".hap", "AnonPage other", "FilePage other",
    "dev", ".db", ".ttf", "guard", "arkts-static heap", "arkweb-pa heap"};
// Selected vivid palette. All sixteen known categories have distinct colors;
// trends, snapshot bars/donuts, legends and tooltips share this mapping.
const QStringList colors{
    "#7839E6", // Total: violet
    "#0067C0", // GL: blue
    "#EF7700", // Graph: orange
    "#D92032", // ArkTS heap: red
    "#00885C", // Native heap: green
    "#009EB8", // Stack: cyan
    "#B89D00", // .so: ochre
    "#B000A4", // .hap: magenta
    "#8E4A26", // AnonPage other: brown
    "#75859A", // FilePage other: slate
    "#76A600", // dev: lime
    "#303E88", // .db: indigo
    "#F2767B", // .ttf: coral
    "#292C35", // guard: charcoal
    "#A483D0", // ArkTS static heap: lavender
    "#56C4A0"  // ArkWeb PA heap: mint
};
const QStringList fallback = colors.mid(1);
} // namespace

QColor Report::color(const QString &category, int index) {
  Q_UNUSED(index);
  const int fixed = defaultCategories.indexOf(category);
  // Unknown categories must also keep their color when chart order changes.
  return QColor(fixed >= 0 ? colors[fixed]
                          : fallback[qHash(category, 0) % fallback.size()]);
}

bool Report::isMeasurement(const QJsonObject &sample) {
  // Old reports may omit pid. Explicit null/zero PID marks a waiting placeholder.
  return sample.contains("total") &&
         (!sample.contains("pid") || sample["pid"].toInteger() > 0);
}

double Report::value(const QJsonObject &sample, const QString &metric,
                     bool totalIncludesSwap) {
  if (metric == "Total") {
    const auto total = sample["total"].toObject();
    const double pss = total["pssTotalKb"].toDouble();
    return totalIncludesSwap
               ? pss
               : std::max(0.0, pss - total["swapPssTotalKb"].toDouble());
  }
  if (metric == "Private Dirty")
    return sample["total"].toObject()["privateDirtyKb"].toDouble();
  if (metric == "Swap Pss")
    return sample["total"].toObject()["swapPssTotalKb"].toDouble();
  if (metric == "Heap Alloc")
    return sample["total"].toObject()["heapAllocKb"].toDouble();
  return sample["categories"]
      .toObject()[metric]
      .toObject()["pssTotalKb"]
      .toDouble();
}

double Report::valueFor(const QJsonObject &sample,
                        const QString &metric) const {
  return value(sample, metric, mTotalIncludesSwap);
}

void Report::setTotalIncludesSwap(bool value) {
  if (mTotalIncludesSwap == value)
    return;
  mTotalIncludesSwap = value;
  mStatsValid = false;
  emit changed();
}

double Report::totalAt(int index) const {
  return index < 0 || index >= samples.size()
             ? 0
             : valueFor(samples[index], "Total");
}

void Report::load(const QJsonObject &data) {
  mCategoriesValid = mStatsValid = false;
  metadata = data["meta"].toObject();
  snapshotData = data["snapshot"].toObject();
  samples.clear();
  for (const auto &value : data["samples"].toArray())
    samples.append(value.toObject());
  emit changed();
}
void Report::append(const QJsonObject &sample) {
  mCategoriesValid = mStatsValid = false;
  samples.append(sample);
  emit changed();
}
void Report::reset() {
  mCategoriesValid = mStatsValid = false;
  metadata = {};
  snapshotData = {};
  samples.clear();
  emit changed();
}

QStringList Report::categories() const {
  if (mCategoriesValid)
    return mCategories;
  QStringList present;
  for (const auto &sample : samples)
    for (const auto &key : sample["categories"].toObject().keys())
      if (!present.contains(key))
        present.append(key);
  if (!snapshotData.isEmpty())
    present = snapshotData["categories"].toObject().keys();
  QStringList result{"Total"};
  for (const auto &name : defaultCategories)
    if (name != "Total" && present.contains(name))
      result.append(name);
  for (const auto &name : present)
    if (!result.contains(name))
      result.append(name);
  mCategories = result;
  mCategoriesValid = true;
  return mCategories;
}

double Report::duration() const {
  if (samples.isEmpty())
    return 0;
  return (samples.last()["timestamp"].toDouble() -
          samples.first()["timestamp"].toDouble()) /
         1000.0;
}

QVariantMap Report::sampleAt(int index) const {
  return index < 0 || index >= samples.size() ? QVariantMap{}
                                              : samples[index].toVariantMap();
}

QVariantMap Report::sampleDetails(int index) const {
  if (index < 0 || index >= samples.size())
    return {};
  const auto &sample = samples[index];
  const auto timestamp = sample["timestamp"].toInteger();
  const auto seconds = (timestamp - samples.first()["timestamp"].toInteger()) / 1000.0;
  const auto heading = QString::number(seconds, 'f', 1) + " s · " +
      QDateTime::fromMSecsSinceEpoch(timestamp).toString("HH:mm:ss.zzz");
  const bool valid = isMeasurement(sample);
  const double total = valueFor(sample, "Total");
  const double swapPss =
      sample["total"].toObject()["swapPssTotalKb"].toDouble();
  QList<QVariantMap> rows;
  const auto names = categories();
  for (int i = 0; i < names.size(); ++i) {
    const auto &name = names[i];
    const double kb = valueFor(sample, name);
    QVariantMap row{{"name", name},
                    {"kb", valid ? QVariant(kb) : QVariant()},
                    {"color", color(name, i).name()},
                    {"percent", valid ? (total > 0 ? kb / total * 100 : 0) : -1}};
    if (name == "Total")
      row["label"] = mTotalIncludesSwap ? QStringLiteral("Total（含 Swap）")
                                        : QStringLiteral("Total（驻留）");
    rows.append(row);
  }
  std::stable_sort(rows.begin(), rows.end(), [](const auto &a, const auto &b) {
    if ((a["name"] == "Total") != (b["name"] == "Total"))
      return a["name"] == "Total";
    return a["kb"].toDouble() > b["kb"].toDouble();
  });
  QVariantList items;
  for (const auto &row : rows)
    items.append(row);
  return {{"heading", heading},
          {"items", items},
          {"valid", valid},
          {"swapPssKb", valid ? swapPss : 0}};
}

int Report::nearest(double seconds) const {
  if (samples.isEmpty())
    return -1;
  const double time = samples.first()["timestamp"].toDouble() + seconds * 1000;
  const auto next = std::lower_bound(
      samples.begin(), samples.end(), time, [](const auto &sample, double t) {
        return sample["timestamp"].toDouble() < t;
      });
  if (next == samples.begin())
    return 0;
  if (next == samples.end())
    return samples.size() - 1;
  const int index = int(next - samples.begin());
  return time - samples[index - 1]["timestamp"].toDouble() <=
                 samples[index]["timestamp"].toDouble() - time
             ? index - 1
             : index;
}

int Report::peakIndex(const QString &metric) const {
  int index = -1;
  double peak = -std::numeric_limits<double>::infinity();
  for (int i = 0; i < samples.size(); ++i) {
    if (!isMeasurement(samples[i]))
      continue;
    const auto v = valueFor(samples[i], metric);
    if (v > peak) {
      peak = v;
      index = i;
    }
  }
  return index;
}

QVariantMap Report::stats() const {
  if (mStatsValid)
    return mStats;
  double sum = 0, peak = 0, minimum = 0, first = 0, last = 0, validDuration = 0;
  int validCount = 0;
  QJsonObject previous;
  for (const auto &sample : samples) {
    if (isMeasurement(sample)) {
      const auto v = valueFor(sample, "Total");
      if (!validCount) {
        first = v;
        minimum = v;
      }
      last = v;
      sum += v;
      peak = std::max(peak, v);
      minimum = std::min(minimum, v);
      ++validCount;
      if (isMeasurement(previous))
        validDuration += std::max(0.0, sample["timestamp"].toDouble() - previous["timestamp"].toDouble());
    }
    previous = sample;
  }
  mStats = {{"peak", peak}, {"min", minimum},
            {"avg", validCount ? std::round(sum / validCount) : 0},
            {"first", first}, {"last", last}, {"growth", last - first},
            {"durationMs", duration() * 1000}, {"validCount", validCount},
            {"validDurationMs", validDuration},
            {"currentValid", !samples.isEmpty() && isMeasurement(samples.last())},
            {"pid", samples.isEmpty() ? QVariant{} : samples.last()["pid"].toVariant()}};
  mStatsValid = true;
  return mStats;
}

QColor Report::comparisonColor(int index) {
  static const QColor colors[]{QColor("#007AFF"), QColor("#F58200"),
                               QColor("#B326D9"), QColor("#00A8A8")};
  return colors[std::clamp(index, 0, 3)];
}
