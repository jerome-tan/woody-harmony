#pragma once
#include "Report.h"
#include <QElapsedTimer>
#include <QImage>
#include <QPointer>
#include <QQuickPaintedItem>

// A native, dependency-free plot. Samples remain exact; no downsampling changes
// peaks or tooltips.
class MemoryPlot : public QQuickPaintedItem {
  Q_OBJECT
  Q_PROPERTY(
      QVariantList reports READ reports WRITE setReports NOTIFY optionsChanged)
  Q_PROPERTY(QString metric MEMBER mMetric NOTIFY optionsChanged)
  Q_PROPERTY(QString alignment MEMBER mAlignment NOTIFY optionsChanged)
  Q_PROPERTY(QStringList hiddenCategories MEMBER mHidden NOTIFY optionsChanged)
  Q_PROPERTY(
      QStringList hiddenReports MEMBER mHiddenReports NOTIFY optionsChanged)
  Q_PROPERTY(QString highlight MEMBER mHighlight NOTIFY optionsChanged)
  Q_PROPERTY(bool smooth MEMBER mSmooth NOTIFY optionsChanged)
  Q_PROPERTY(bool points MEMBER mPoints NOTIFY optionsChanged)
  Q_PROPERTY(bool live MEMBER mLive NOTIFY optionsChanged)
  Q_PROPERTY(bool compact MEMBER mCompact NOTIFY optionsChanged)
  Q_PROPERTY(bool wheelEnabled MEMBER mWheelEnabled NOTIFY optionsChanged)
  Q_PROPERTY(bool comparison MEMBER mComparison NOTIFY optionsChanged)
  Q_PROPERTY(int selectedIndex MEMBER mSelected NOTIFY optionsChanged)
  Q_PROPERTY(bool following READ following NOTIFY rangeChanged)
  Q_PROPERTY(double rangeStart READ rangeStart NOTIFY rangeChanged)
  Q_PROPERTY(double rangeEnd READ rangeEnd NOTIFY rangeChanged)
  Q_PROPERTY(double totalSpan READ totalSpan NOTIFY rangeChanged)
  Q_PROPERTY(QVariantMap tooltip READ tooltip NOTIFY tooltipChanged)
  Q_PROPERTY(double hoverX READ hoverX NOTIFY tooltipChanged)
public:
  explicit MemoryPlot(QQuickItem *parent = nullptr);
  QVariantList reports() const;
  void setReports(const QVariantList &value);
  bool following() const { return mFollowing; }
  double rangeStart() const { return mStart; }
  double rangeEnd() const { return mEnd; }
  double totalSpan() const { return mSpan; }
  QVariantMap tooltip() const { return mTooltip; }
  double hoverX() const;
  Q_INVOKABLE void resetView();
  Q_INVOKABLE void followLatest();
  Q_INVOKABLE void setRange(double start, double end);
  Q_INVOKABLE void toggleTooltipDetails();
  Q_INVOKABLE void unpinTooltip();
  Q_INVOKABLE void noteOutsideDismiss();
  void paint(QPainter *painter) override;
  // Paint the same chart directly into a full-content export, independent of a window.
  void renderContent(QPainter *painter) { draw(*painter); }
signals:
  void optionsChanged();
  void rangeChanged();
  void tooltipChanged();
  void tooltipUnpinned();
  void pointSelected(int index);

protected:
  void hoverMoveEvent(QHoverEvent *event) override;
  void hoverLeaveEvent(QHoverEvent *event) override;
  void wheelEvent(QWheelEvent *event) override;
  void mousePressEvent(QMouseEvent *event) override;
  void mouseMoveEvent(QMouseEvent *event) override;
  void mouseReleaseEvent(QMouseEvent *event) override;
  void geometryChange(const QRectF &next, const QRectF &old) override;

private:
  struct Series {
    QString label, metric;
    QColor color;
    QPointer<Report> report;
    QVector<QPointF> points;
    int peak = -1;
    double offset = 0;
  };
  void rebuild();
  void invalidate();
  void hoverAt(const QPointF &position);
  void draw(QPainter &painter);
  QRectF plotRect() const;
  QRectF overviewRect() const;
  QList<QPointer<Report>> mReports;
  QList<Series> mSeries;
  QString mMetric = "Total", mAlignment = "start", mHighlight;
  QStringList mHidden, mHiddenReports;
  bool mWheelEnabled = true;
  bool mSmooth = false, mPoints = true, mLive = false, mCompact = false,
       mFollowing = true, mComparison = false;
  int mSelected = -1, mDrag = 0;
  double mStart = 0, mEnd = 2, mSpan = 2, mHoverTime = -1;
  // Width the user chose by zooming/resizing; 0 means the live default (30 s).
  // Following keeps this width instead of snapping back to the default span.
  double mFollowSpan = 0;
  // The category tooltip is trimmed to the top contributors; the user can keep
  // it expanded across hovers until collapsing it again.
  bool mTooltipExpanded = false;
  QPointF mLastHover{-1, -1};
  // A click pins the tooltip to the sample under the cursor so its inline
  // controls become reachable; hovering no longer moves or updates it.
  bool mTooltipPinned = false;
  QPointF mPinnedPos{-1, -1};
  // Ignore the hover generated right after closing a pinned tooltip: without
  // this the cursor (still over the chart) instantly opens a new hover tip.
  QElapsedTimer mHoverLock;
  // An outside press that dismissed the pinned tooltip must not immediately
  // re-pin it on the release of the same click.
  QElapsedTimer mOutsideUnpin;
  bool mSkipPinThisClick = false;
  // Whether the reports contain any valid sample, independent of category or
  // report visibility. Hiding every series must not look like missing data.
  bool mHasData = false;
  QPointF mPressed;
  double mDragStart = 0, mDragEnd = 0;
  QVariantMap mTooltip;
  QImage mCache;
  bool mDirty = true;
};
