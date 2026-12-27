#pragma once

#include "flightstore.h"
#include "probe.h"
#include "settings.h"

#include <QObject>
#include <QThread>
#include <QVariantList>
#include <QVariantMap>
#include <memory>

class BackendWorker;

// Owns Argus's reactive UI state and dispatches all /proc sampling, SQLite
// flight-recorder queries, and systemd service commands onto a worker thread.
class Backend : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool windowActive READ windowActive WRITE setWindowActive NOTIFY windowActiveChanged)
    Q_PROPERTY(QStringList availableHosts READ availableHosts NOTIFY hostsChanged)
    Q_PROPERTY(QString activeHost READ activeHost WRITE setActiveHost NOTIFY activeHostChanged)
    Q_PROPERTY(bool isRemoteHost READ isRemoteHost NOTIFY activeHostChanged)
    Q_PROPERTY(QVariantMap hostCpuMap READ hostCpuMap NOTIFY hostSummariesChanged)
    Q_PROPERTY(int rangeIndex READ rangeIndex WRITE setRangeIndex NOTIFY rangeIndexChanged)
    Q_PROPERTY(int metricIndex READ metricIndex WRITE setMetricIndex NOTIFY metricIndexChanged)
    Q_PROPERTY(int overlayMetricIndex READ overlayMetricIndex WRITE setOverlayMetricIndex NOTIFY overlayMetricChanged)
    Q_PROPERTY(bool timeTravel READ timeTravel NOTIFY stateChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY pausedChanged)

    Q_PROPERTY(qint64 windowStartMs READ windowStartMs NOTIFY stateChanged)
    Q_PROPERTY(qint64 windowEndMs READ windowEndMs NOTIFY stateChanged)
    Q_PROPERTY(qint64 scrubbedTimestampMs READ scrubbedTimestampMs NOTIFY stateChanged)
    Q_PROPERTY(qint64 activeTimestampMs READ activeTimestampMs NOTIFY stateChanged)

    Q_PROPERTY(double cpuPercent READ cpuPercent NOTIFY stateChanged)
    Q_PROPERTY(double cpuPeakPercent READ cpuPeakPercent NOTIFY stateChanged)
    Q_PROPERTY(int logicalCores READ logicalCores NOTIFY stateChanged)
    Q_PROPERTY(QString cpuModel READ cpuModel NOTIFY stateChanged)
    Q_PROPERTY(double loadAvg1 READ loadAvg1 NOTIFY stateChanged)

    Q_PROPERTY(double memPercent READ memPercent NOTIFY stateChanged)
    Q_PROPERTY(qint64 memUsedBytes READ memUsedBytes NOTIFY stateChanged)
    Q_PROPERTY(qint64 memTotalBytes READ memTotalBytes NOTIFY stateChanged)
    Q_PROPERTY(qint64 swapUsedBytes READ swapUsedBytes NOTIFY stateChanged)
    Q_PROPERTY(qint64 swapTotalBytes READ swapTotalBytes NOTIFY stateChanged)

    Q_PROPERTY(bool hasGpu READ hasGpu NOTIFY stateChanged)
    Q_PROPERTY(double gpuPercent READ gpuPercent NOTIFY stateChanged)
    Q_PROPERTY(qint64 gpuVramUsedBytes READ gpuVramUsedBytes NOTIFY stateChanged)
    Q_PROPERTY(qint64 gpuVramTotalBytes READ gpuVramTotalBytes NOTIFY stateChanged)
    Q_PROPERTY(double gpuWatts READ gpuWatts NOTIFY stateChanged)
    Q_PROPERTY(QString gpuModel READ gpuModel NOTIFY stateChanged)

    Q_PROPERTY(double diskReadMbs READ diskReadMbs NOTIFY stateChanged)
    Q_PROPERTY(double diskWriteMbs READ diskWriteMbs NOTIFY stateChanged)
    Q_PROPERTY(double netRxMbs READ netRxMbs NOTIFY stateChanged)
    Q_PROPERTY(double netTxMbs READ netTxMbs NOTIFY stateChanged)

    Q_PROPERTY(double cpuTempC READ cpuTempC NOTIFY stateChanged)
    Q_PROPERTY(double gpuTempC READ gpuTempC NOTIFY stateChanged)
    Q_PROPERTY(double nvmeTempC READ nvmeTempC NOTIFY stateChanged)
    Q_PROPERTY(QString hostname READ hostname NOTIFY stateChanged)
    Q_PROPERTY(qint64 uptimeSec READ uptimeSec NOTIFY stateChanged)

    Q_PROPERTY(QVariantList timelinePoints READ timelinePoints NOTIFY stateChanged)
    Q_PROPERTY(QVariantList overlayTimelinePoints READ overlayTimelinePoints NOTIFY stateChanged)
    Q_PROPERTY(double overlayMaxValue READ overlayMaxValue NOTIFY stateChanged)
    Q_PROPERTY(QString overlayUnitSuffix READ overlayUnitSuffix NOTIFY overlayMetricChanged)
    Q_PROPERTY(QVariantList cardSparklines READ cardSparklines NOTIFY stateChanged)
    Q_PROPERTY(QVariantList timelineEvents READ timelineEvents NOTIFY stateChanged)
    Q_PROPERTY(QVariantList spikeEvents READ spikeEvents NOTIFY stateChanged)
    Q_PROPERTY(QVariantList spikeTimestamps READ spikeTimestamps NOTIFY stateChanged)
    Q_PROPERTY(double chartMaxValue READ chartMaxValue NOTIFY stateChanged)
    Q_PROPERTY(QString chartUnitSuffix READ chartUnitSuffix NOTIFY stateChanged)

    Q_PROPERTY(QVariantList processes READ processes NOTIFY processesChanged)
    Q_PROPERTY(int processCount READ processCount NOTIFY processesChanged)
    Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY filterChanged)
    Q_PROPERTY(int sortColumn READ sortColumn WRITE setSortColumn NOTIFY filterChanged)
    Q_PROPERTY(bool treeMode READ treeMode NOTIFY filterChanged)
    Q_PROPERTY(int processViewMode READ processViewMode WRITE setProcessViewMode NOTIFY filterChanged)
    Q_PROPERTY(int selectedPid READ selectedPid NOTIFY selectedProcessChanged)
    Q_PROPERTY(QVariantMap selectedProcess READ selectedProcess NOTIFY selectedProcessChanged)
    Q_PROPERTY(int inspectorTab READ inspectorTab WRITE setInspectorTab NOTIFY inspectorTabChanged)
    Q_PROPERTY(QString selectedUnitLogs READ selectedUnitLogs NOTIFY unitLogsChanged)
    Q_PROPERTY(bool unitLogsLoading READ unitLogsLoading NOTIFY unitLogsChanged)

    Q_PROPERTY(bool recordingActive READ recordingActive NOTIFY recorderChanged)
    Q_PROPERTY(bool externalRecorderActive READ externalRecorderActive NOTIFY recorderChanged)
    Q_PROPERTY(bool backgroundServiceEnabled READ backgroundServiceEnabled NOTIFY recorderChanged)
    Q_PROPERTY(qint64 recordedSamplesCount READ recordedSamplesCount NOTIFY stateChanged)
    Q_PROPERTY(qint64 databaseSizeBytes READ databaseSizeBytes NOTIFY stateChanged)
    Q_PROPERTY(qint64 oldestSampleMs READ oldestSampleMs NOTIFY stateChanged)

    Q_PROPERTY(QString lockCheckPath READ lockCheckPath NOTIFY fileLocksChanged)
    Q_PROPERTY(QVariantList fileLockHolders READ fileLockHolders NOTIFY fileLocksChanged)

    Q_PROPERTY(QString errorKind READ errorKind NOTIFY errorChanged)
    Q_PROPERTY(QString errorDetail READ errorDetail NOTIFY errorChanged)
    Q_PROPERTY(QString lastLaunchedAgent READ lastLaunchedAgent NOTIFY agentLaunched)
    Q_PROPERTY(QString lastInvestigationPrompt READ lastInvestigationPrompt NOTIFY agentLaunched)

    // Live user-customizable Settings (~/.config/argus/settings.json).
    Q_PROPERTY(int refreshIntervalMs READ refreshIntervalMs WRITE setRefreshIntervalMs NOTIFY settingsChanged)
    Q_PROPERTY(int defaultRangeIndex READ defaultRangeIndex WRITE setDefaultRangeIndex NOTIFY settingsChanged)
    Q_PROPERTY(int chartStyle READ chartStyle WRITE setChartStyle NOTIFY settingsChanged)
    Q_PROPERTY(bool visualEffects READ visualEffects WRITE setVisualEffects NOTIFY settingsChanged)
    Q_PROPERTY(bool showPeakEnvelope READ showPeakEnvelope WRITE setShowPeakEnvelope NOTIFY settingsChanged)
    Q_PROPERTY(int uiScalePercent READ uiScalePercent WRITE setUiScalePercent NOTIFY settingsChanged)
    Q_PROPERTY(int cpuAlertThreshold READ cpuAlertThreshold WRITE setCpuAlertThreshold NOTIFY settingsChanged)
    Q_PROPERTY(bool alertsEnabled READ alertsEnabled WRITE setAlertsEnabled NOTIFY settingsChanged)
    Q_PROPERTY(QString configuredHostsText READ configuredHostsText NOTIFY hostsChanged)

public:
    explicit Backend(const QString &databasePath = {},
                     std::unique_ptr<SystemProbe> customProbe = nullptr,
                     bool demoSeed = false,
                     bool allowSystemdControl = true,
                     QObject *parent = nullptr,
                     const QString &settingsPath = {});
    ~Backend() override;

    bool windowActive() const { return m_windowActive; }
    void setWindowActive(bool active);

    QStringList availableHosts() const { return m_availableHosts; }
    QString activeHost() const { return m_activeHost; }
    bool isRemoteHost() const { return !m_activeHost.isEmpty() && m_activeHost.compare(m_localHostName, Qt::CaseInsensitive) != 0; }
    QVariantMap hostCpuMap() const { return m_hostCpuMap; }
    Q_INVOKABLE void setActiveHost(const QString &host);
    Q_INVOKABLE void cycleHost();

    int rangeIndex() const { return m_rangeIndex; }
    Q_INVOKABLE void setRangeIndex(int index);

    int metricIndex() const { return m_metricIndex; }
    Q_INVOKABLE void setMetricIndex(int index);
    Q_INVOKABLE void cycleMetric();

    int overlayMetricIndex() const { return m_overlayMetricIndex; }
    Q_INVOKABLE void setOverlayMetricIndex(int index);
    Q_INVOKABLE void toggleOverlayMetric(int index);
    Q_INVOKABLE void cycleOverlayMetric();

    bool timeTravel() const { return m_timeTravel; }
    bool paused() const { return m_paused; }

    qint64 windowStartMs() const { return m_windowStartMs; }
    qint64 windowEndMs() const { return m_windowEndMs; }
    qint64 scrubbedTimestampMs() const { return m_scrubbedTimestampMs; }
    qint64 activeTimestampMs() const { return m_timeTravel ? m_scrubbedTimestampMs : m_liveSnapshot.timestampMs; }

    double cpuPercent() const;
    double cpuPeakPercent() const { return m_cpuPeakPercent; }
    int logicalCores() const { return m_liveSnapshot.logicalCores; }
    QString cpuModel() const { return m_liveSnapshot.cpuModel; }
    double loadAvg1() const { return m_liveSnapshot.loadAvg1; }

    double memPercent() const;
    qint64 memUsedBytes() const;
    qint64 memTotalBytes() const;
    qint64 swapUsedBytes() const { return m_liveSnapshot.swapUsedBytes; }
    qint64 swapTotalBytes() const { return m_liveSnapshot.swapTotalBytes; }

    bool hasGpu() const { return m_liveSnapshot.gpuPercent >= 0.0 || m_timeTravel; }
    double gpuPercent() const;
    qint64 gpuVramUsedBytes() const { return m_liveSnapshot.gpuVramUsedBytes; }
    qint64 gpuVramTotalBytes() const { return m_liveSnapshot.gpuVramTotalBytes; }
    double gpuWatts() const;
    QString gpuModel() const { return m_liveSnapshot.gpuModel; }

    double diskReadMbs() const;
    double diskWriteMbs() const;
    double netRxMbs() const;
    double netTxMbs() const;

    double cpuTempC() const;
    double gpuTempC() const;
    double nvmeTempC() const { return m_liveSnapshot.nvmeTempC; }
    QString hostname() const { return m_liveSnapshot.hostname; }
    qint64 uptimeSec() const { return m_liveSnapshot.uptimeSec; }

    QVariantList timelinePoints() const { return m_timelinePoints; }
    QVariantList overlayTimelinePoints() const { return m_overlayTimelinePoints; }
    double overlayMaxValue() const { return m_overlayMaxValue; }
    QString overlayUnitSuffix() const;
    QVariantList cardSparklines() const { return m_cardSparklines; }
    QVariantList timelineEvents() const { return m_timelineEvents; }
    QVariantList spikeEvents() const { return m_spikeEvents; }
    QVariantList spikeTimestamps() const { return m_spikeTimestamps; }
    double chartMaxValue() const { return m_chartMaxValue; }
    QString chartUnitSuffix() const;

    QVariantList processes() const { return m_visibleProcesses; }
    int processCount() const { return static_cast<int>(m_visibleProcesses.size()); }
    QString searchQuery() const { return m_searchQuery; }
    void setSearchQuery(const QString &query);
    int sortColumn() const { return m_sortColumn; }
    Q_INVOKABLE void setSortColumn(int column);
    Q_INVOKABLE void cycleSortColumn();
    bool treeMode() const { return m_processViewMode == 1; }
    int processViewMode() const { return m_processViewMode; }
    Q_INVOKABLE void setProcessViewMode(int mode);
    Q_INVOKABLE void toggleTreeMode();
    Q_INVOKABLE void toggleAppsMode();
    Q_INVOKABLE void drillIntoSelectedGroup();

    int selectedPid() const { return m_selectedPid; }
    QVariantMap selectedProcess() const { return m_selectedProcessMap; }
    Q_INVOKABLE void selectPid(int pid);
    Q_INVOKABLE void moveSelection(int delta);

    int inspectorTab() const { return m_inspectorTab; }
    Q_INVOKABLE void setInspectorTab(int tab);
    QString selectedUnitLogs() const { return m_selectedUnitLogs; }
    bool unitLogsLoading() const { return m_unitLogsLoading; }
    Q_INVOKABLE void requestSelectedUnitLogs();
    Q_INVOKABLE void restartSelectedUserService();

    bool recordingActive() const { return m_recordingActive; }
    bool externalRecorderActive() const { return m_externalRecorderActive; }
    bool backgroundServiceEnabled() const { return m_backgroundServiceEnabled; }
    qint64 recordedSamplesCount() const { return m_recordedSamplesCount; }
    qint64 databaseSizeBytes() const { return m_databaseSizeBytes; }
    qint64 oldestSampleMs() const { return m_oldestSampleMs; }

    QString lockCheckPath() const { return m_lockCheckPath; }
    QVariantList fileLockHolders() const { return m_fileLockHolders; }

    QString errorKind() const { return m_errorKind; }
    QString errorDetail() const { return m_errorDetail; }
    QString lastLaunchedAgent() const { return m_lastLaunchedAgent; }
    QString lastInvestigationPrompt() const { return m_lastInvestigationPrompt; }

    int refreshIntervalMs() const { return m_settings.refreshIntervalMs; }
    void setRefreshIntervalMs(int ms);
    int defaultRangeIndex() const { return m_settings.defaultRangeIndex; }
    void setDefaultRangeIndex(int idx);
    int chartStyle() const { return m_settings.chartStyle; }
    void setChartStyle(int style);
    bool visualEffects() const { return m_settings.visualEffects; }
    void setVisualEffects(bool enabled);
    bool showPeakEnvelope() const { return m_settings.showPeakEnvelope; }
    void setShowPeakEnvelope(bool enabled);
    int uiScalePercent() const { return m_settings.uiScalePercent; }
    void setUiScalePercent(int pct);
    int cpuAlertThreshold() const { return m_settings.cpuAlertThreshold; }
    void setCpuAlertThreshold(int pct);
    bool alertsEnabled() const { return m_settings.alertsEnabled; }
    void setAlertsEnabled(bool enabled);
    QString configuredHostsText() const;

    Q_INVOKABLE void updateConfiguredHosts(const QString &hostsCsv);
    Q_INVOKABLE void resetSettings();
    Q_INVOKABLE void openIncident(const QString &host, qint64 timestampMs);

    Q_INVOKABLE QString buildInvestigationPrompt() const;
    Q_INVOKABLE void investigateWithAgent(const QString &agentId = QString());
    Q_INVOKABLE void copyInvestigationPrompt();
    Q_INVOKABLE void copyToClipboard(const QString &text);

    Q_INVOKABLE void scrubToRatio(double ratio);
    Q_INVOKABLE QVariantMap sampleNearRatio(double ratio) const;
    Q_INVOKABLE QVariantMap eventNearRatio(double ratio, double toleranceRatio = 0.022) const;
    Q_INVOKABLE void addBookmark(const QString &label);
    Q_INVOKABLE void scrubToTimestamp(qint64 timestampMs);
    Q_INVOKABLE void stepTimeTravel(int direction);
    Q_INVOKABLE void returnToLive();
    Q_INVOKABLE void togglePause();
    Q_INVOKABLE void refreshNow();

    Q_INVOKABLE void terminateProcess(int pid, bool forceKill = false);
    Q_INVOKABLE void reniceProcess(int pid, int niceValue);
    Q_INVOKABLE void inspectFileLocks(const QString &pathOrUrl);
    Q_INVOKABLE void toggleBackgroundService();
    Q_INVOKABLE void clearError();

    static qint64 rangeDurationMs(int rangeIndex);

signals:
    void windowActiveChanged();
    void hostsChanged();
    void hostSummariesChanged();
    void activeHostChanged();
    void rangeIndexChanged();
    void metricIndexChanged();
    void overlayMetricChanged();
    void pausedChanged();
    void stateChanged();
    void processesChanged();
    void filterChanged();
    void selectedProcessChanged();
    void inspectorTabChanged();
    void unitLogsChanged();
    void recorderChanged();
    void fileLocksChanged();
    void errorChanged();
    void agentLaunched();
    void settingsChanged();

private:
    void pushWorkerConfig(bool forceImmediate);
    void persistSettings();
    void rebuildProcessView();
    void refreshSelectedPorts();
    void refreshServiceStateAsync();

    QThread m_workerThread;
    BackendWorker *m_worker = nullptr;
    bool m_allowSystemdControl = true;

    bool m_windowActive = true;
    QString m_localHostName;
    QStringList m_availableHosts;
    QString m_activeHost;
    QVariantMap m_hostCpuMap;
    int m_rangeIndex = 1; // Default: 15 minutes
    int m_metricIndex = 0; // Default: CPU
    int m_overlayMetricIndex = -1; // -1 = disabled
    bool m_timeTravel = false;
    bool m_paused = false;

    qint64 m_windowStartMs = 0;
    qint64 m_windowEndMs = 0;
    qint64 m_scrubbedTimestampMs = 0;

    SystemSnapshot m_liveSnapshot;
    HistoricalSnapshot m_historicalSnapshot;
    QHash<int, qint64> m_baselineRssByPid;
    QHash<QString, qint64> m_baselineRssByName;
    double m_cpuPeakPercent = 0.0;

    QVariantList m_timelinePoints;
    QVariantList m_overlayTimelinePoints;
    double m_overlayMaxValue = 100.0;
    QVariantList m_cardSparklines;
    QVariantList m_timelineEvents;
    QVariantList m_spikeEvents;
    QVariantList m_spikeTimestamps;
    double m_chartMaxValue = 100.0;

    QString m_searchQuery;
    int m_sortColumn = 0; // 0=CPU, 1=Memory, 2=Disk I/O, 3=PID, 4=Name
    int m_processViewMode = 0; // 0=List, 1=Tree, 2=Apps
    int m_selectedPid = 0;
    QStringList m_selectedPorts;
    QVariantList m_visibleProcesses;
    QVariantMap m_selectedProcessMap;
    int m_inspectorTab = 0; // 0=Command, 1=Logs
    QString m_selectedUnitForLogs;
    QString m_selectedUnitLogs;
    bool m_unitLogsLoading = false;

    bool m_recordingActive = false;
    bool m_externalRecorderActive = false;
    bool m_backgroundServiceEnabled = false;
    qint64 m_recordedSamplesCount = 0;
    qint64 m_databaseSizeBytes = 0;
    qint64 m_oldestSampleMs = 0;

    QString m_lockCheckPath;
    QVariantList m_fileLockHolders;

    QString m_errorKind;
    QString m_errorDetail;
    QString m_lastLaunchedAgent;
    QString m_lastInvestigationPrompt;

    ArgusSettings m_settings;
    QString m_settingsPath;
    quint64 m_requestGeneration = 0;
    int m_portRefreshCounter = 0;
};
