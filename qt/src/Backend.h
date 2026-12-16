#pragma once
#include "HdcClient.h"
#include "DeviceMonitor.h"
#include "Report.h"
#include <QElapsedTimer>
#include <QHash>
#include <QSet>
#include <QTimer>
#include <QThreadPool>
#include <QUrl>
#include <functional>

class Backend : public QObject {
  Q_OBJECT
  Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)
  Q_PROPERTY(QVariantList apps READ apps NOTIFY appsChanged)
  Q_PROPERTY(QString selectedBundle READ selectedBundle NOTIFY selectedBundleChanged)
  Q_PROPERTY(QVariantMap deviceInfo READ deviceInfo NOTIFY deviceChanged)
  Q_PROPERTY(QString target READ target NOTIFY deviceChanged)
  Q_PROPERTY(QString hdcPath READ hdcPath NOTIFY settingsChanged)
  Q_PROPERTY(QString sessionsDir READ sessionsDir NOTIFY settingsChanged)
  // Additional report-library directories shown together with the primary
  // output directory (read-only views; capture always writes to sessionsDir).
  Q_PROPERTY(QVariantList extraSessionsDirs READ extraSessionsDirs NOTIFY settingsChanged)
  Q_PROPERTY(QString defaultSessionsDir READ defaultSessionsDir CONSTANT)
  Q_PROPERTY(QVariantMap status READ status NOTIFY statusChanged)
  Q_PROPERTY(bool sampling READ sampling NOTIFY statusChanged)
  // Mode of the current (or most recent) sampling task. Set synchronously when
  // sampling starts so the UI never has to guess while the process lookup runs.
  Q_PROPERTY(bool recording READ recording NOTIFY statusChanged)
  Q_PROPERTY(bool snapshotting READ snapshotting NOTIFY snapshottingChanged)
  Q_PROPERTY(bool discovering READ discovering NOTIFY discoveringChanged)
  Q_PROPERTY(bool loadingApps READ loadingApps NOTIFY loadingAppsChanged)
  Q_PROPERTY(Report *live READ live CONSTANT)
  Q_PROPERTY(QVariantList records READ records NOTIFY recordsChanged)
  // Report count per configured library directory (absolute path -> int),
  // refreshed together with records.
  Q_PROPERTY(QVariantMap reportCounts READ reportCounts NOTIFY recordsChanged)
  // Agent-facing CLI link (~/.local/bin/woody-cli -> bundled woody-cli).
  Q_PROPERTY(QString cliLinkPath READ cliLinkPath CONSTANT)
  Q_PROPERTY(bool cliLinkExists READ cliLinkExists NOTIFY cliLinkChanged)
  Q_PROPERTY(QString profile READ profile CONSTANT)
  Q_PROPERTY(bool totalIncludesSwap READ totalIncludesSwap NOTIFY totalIncludesSwapChanged)
public:
  explicit Backend(QString profile = {}, QObject *parent = nullptr);
  ~Backend() override;
  QVariantList devices() const { return mDevices.toVariantList(); }
  QVariantList apps() const { return mApps.toVariantList(); }
  QString selectedBundle() const { return mSelectedBundle; }
  QVariantMap deviceInfo() const { return mDevice.toVariantMap(); }
  QString target() const { return mTarget; }
  QString hdcPath() const { return mHdc; }
  QString sessionsDir() const { return mSettings["sessionsDir"].toString(); }
  QVariantList extraSessionsDirs() const;
  QString defaultSessionsDir() const;
  QString profile() const { return mProfile; }
  bool totalIncludesSwap() const { return mTotalIncludesSwap; }
  QVariantMap status() const { return mStatus.toVariantMap(); }
  bool sampling() const { return mActive; }
  bool recording() const { return mPersist; }
  bool snapshotting() const { return mSnapshotting; }
  bool discovering() const { return mDiscovering; }
  bool loadingApps() const { return mLoadingApps; }
  Report *live() const { return mLive; }
  QVariantList records() const { return mRecords.toVariantList(); }
  QVariantMap reportCounts() const { return mReportCounts.toVariantMap(); }
  QString cliLinkPath() const;
  bool cliLinkExists() const;

  Q_INVOKABLE void initialize();
  Q_INVOKABLE bool toolPathExists(const QString &path) const;
  Q_INVOKABLE void requestQuit();
  Q_INVOKABLE void requestQuitSaving();
  Q_INVOKABLE void requestInteractiveQuit() { emit quitRequested(); }
  // Headless mode (woody-cli): capture completion never opens report windows.
  Q_INVOKABLE void setHeadless(bool value);
  // Set the hdc binary in memory without persisting or starting discovery.
  Q_INVOKABLE void setHdc(const QString &path);
  // Set only the target device, without the GUI discovery/app refresh work.
  Q_INVOKABLE void setTargetDevice(const QString &target);
  Q_INVOKABLE void cancelSnapshot();
  Q_INVOKABLE void prepareWindow(QObject *window);
  Q_INVOKABLE void showWindowCentered(QObject *window, QObject *screenReference = nullptr);
  Q_INVOKABLE void copyText(const QString &text);
  Q_INVOKABLE void refreshDevices();
  Q_INVOKABLE void selectDevice(const QString &target);
  Q_INVOKABLE void refreshApps();
  Q_INVOKABLE void refreshSelectedAppStatus();
  Q_INVOKABLE void requestAppDebugMode(const QString &bundle);
  Q_INVOKABLE void selectApp(const QString &bundle);
  Q_INVOKABLE void refreshRecords();
  // Synchronous count of reports directly inside one library directory.
  // Used by settings when a directory is added before it is saved.
  Q_INVOKABLE int reportCount(const QString &directory) const;
  // Path of the bundled woody-cli binary next to the running application.
  Q_INVOKABLE QString cliBinaryPath() const;
  // Create/remove ~/.local/bin/woody-cli pointing at the bundled binary.
  // Returns an error message, or empty on success.
  Q_INVOKABLE QString installCliLink();
  Q_INVOKABLE QString removeCliLink();
  // Whether the CLI link directory is already on the login shell's PATH
  // (always true on Windows, where the installer registers PATH).
  Q_INVOKABLE bool cliLinkOnPath() const;
  Q_INVOKABLE void saveHdcPath(const QString &value);
  Q_INVOKABLE void saveSessionsDir(const QString &value);
  // Replace the additional report-library directories with the given list.
  Q_INVOKABLE void saveExtraSessionsDirs(const QStringList &dirs);
  Q_INVOKABLE void setTotalIncludesSwap(bool value);
  Q_INVOKABLE void startSampling(const QVariantMap &config,
                                 const QString &bundle, const QString &label,
                                 bool persist, const QString &taskName);
  Q_INVOKABLE void stopSampling();
  Q_INVOKABLE void stopSamplingAndSave();
  Q_INVOKABLE void takeSnapshot(const QString &bundle, const QString &label,
                                const QString &taskName,
                                const QVariantMap &options);
  Q_INVOKABLE void openReport(const QString &directory);
  Q_INVOKABLE void openCompare(const QStringList &directories);
  Q_INVOKABLE void releaseReport(Report *report);
  Q_INVOKABLE void renameReport(const QString &directory, const QString &name);
  Q_INVOKABLE void deleteReports(const QStringList &directories);
  Q_INVOKABLE void revealPath(const QString &directory);
  Q_INVOKABLE void revealFileDirectory(const QString &filePath);
  Q_INVOKABLE QVariant uiPreference(const QString &key,
                                    const QVariant &fallback = {}) const;
  Q_INVOKABLE void setUiPreference(const QString &key, const QVariant &value);
  Q_INVOKABLE QString comparisonColor(int index) const {
    return Report::comparisonColor(index).name();
  }
  Q_INVOKABLE QString colorOf(const QString &name, int index = 0) const {
    return Report::color(name, index).name();
  }
  Q_INVOKABLE QString fromFileUrl(const QUrl &url) const;
  Q_INVOKABLE QUrl toFileUrl(const QString &file) const;
signals:
  void devicesChanged();
  void discoveringChanged();
  void appsChanged();
  void loadingAppsChanged();
  void selectedBundleChanged();
  void deviceChanged();
  void settingsChanged();
  void recordsChanged();
  void statusChanged();
  void snapshottingChanged();
  void totalIncludesSwapChanged();
  void error(const QString &message);
  void notification(const QString &message);
  void reportOpened(Report *report);
  void compareOpened(const QVariantList &reports);
  void samplingStarted(bool persist);
  void samplingFinished(bool persist, const QString &directory,
                        bool autoStopped);
  void snapshotFinished(const QString &directory, const QString &warning);
  void cliLinkChanged();
  void quitReady();
  void quitRequested();

private:
  using Completion = std::function<void(const QJsonValue &, const QString &)>;
  void run(std::function<QJsonValue()> task, Completion done,
           QThreadPool *pool = nullptr);
  void state(const QString &value, const QString &message = {},
             bool autoStopped = false);
  void shutdown(bool save);
  void requestStop(bool save);
  void collect();
  void finish(bool automatic = false);
  void saveSettings();
  void rememberAppSelection(const QString &bundle);
  void cancelAppStatusQuery();
  void discoverDevices(bool manual);
  void beginDeviceRefresh(int goal);
  void continueDeviceRefresh(const QJsonArray &devices, bool success);
  void clearDevice();
  QString root() const;
  QStringList reportRoots() const;
  HdcClient client() const;
  QString mProfile, mHdc, mTarget, mSelectedBundle;
  QJsonObject mSettings, mPreferences, mDevice, mStatus;
  QJsonArray mDevices, mApps, mRecords;
  QJsonObject mReportCounts;
  Report *mLive;
  bool mTotalIncludesSwap = false;
  QTimer mTimer, mDeviceRetryTimer;
  DeviceMonitor mDeviceMonitor;
  QElapsedTimer mDeviceRetryClock;
  QSet<QString> mDeviceRetryBaseline;
  int mDeviceRetryIndex = 0, mDeviceRetryGoal = 0;
  quint64 mDiscoveryRevision = 0;
  bool mDeviceRetryActive = false, mDiscoveryRequested = false;
  QThreadPool mDiscoveryPool, mAppInfoPool;
  QHash<QString, QJsonObject> mAppDebugCache;
  QSet<QString> mAppDebugPending;
  std::shared_ptr<std::atomic_bool> mDeviceCancel;
  std::shared_ptr<std::atomic_bool> mAppStatusCancel;
  quint64 mAppStatusRevision = 0;
  bool mAppStatusPending = false;
  std::shared_ptr<std::atomic_bool> mQuit;
  std::shared_ptr<std::atomic_bool> mCancel;
  std::shared_ptr<std::atomic_bool> mSnapshotCancel;
  QJsonObject mConfig;
  QString mBundle, mLabel, mDirectory;
  HdcClient mSamplingClient;
  qint64 mPid = 0, mStartedAt = 0, mDisconnectedAt = 0;
  int mFailures = 0;
  quint64 mDeviceGeneration = 0;
  bool mActive = false, mCollecting = false, mStarting = false,
       mStopping = false;
  bool mPersist = false, mSnapshotting = false, mDiscovering = false,
       mLoadingApps = false;
  bool mHeadless = false;
  bool mSaveWatch = false;
  bool mDiscoveryInFlight = false;
  bool mQuitting = false;
};
