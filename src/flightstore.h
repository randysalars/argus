#pragma once

#include "probe.h"

#include <QHash>
#include <QString>
#include <QVector>

struct sqlite3;

enum class MetricKind {
    Cpu = 0,
    Memory = 1,
    Gpu = 2,
    Disk = 3,
    Network = 4,
    Temp = 5
};

struct TimelinePoint {
    qint64 timestampMs = 0;
    double avgValue = 0.0;
    double peakValue = 0.0;
    double secondaryValue = 0.0;
};

struct HistoricalProcess {
    int pid = 0;
    QString name;
    QString cmdline;
    QString state;
    double cpuPercent = 0.0;
    qint64 rssBytes = 0;
    double ioBytesPerSec = 0.0;
    int threads = 1;
};

struct HistoricalSnapshot {
    bool found = false;
    qint64 timestampMs = 0;
    double cpuPercent = 0.0;
    double cpuPeak = 0.0;
    double memPercent = 0.0;
    double memPeak = 0.0;
    qint64 memUsedBytes = 0;
    qint64 memTotalBytes = 0;
    double gpuPercent = 0.0;
    double gpuPeak = 0.0;
    double diskReadBps = 0.0;
    double diskWriteBps = 0.0;
    double netRxBps = 0.0;
    double netTxBps = 0.0;
    double cpuTempC = -1.0;
    double gpuTempC = -1.0;
    double gpuWatts = -1.0;
    QVector<HistoricalProcess> processes;
};

struct SpikeEvent {
    qint64 timestampMs = 0;
    MetricKind metric = MetricKind::Cpu;
    double peakValue = 0.0;
    QString culpritName;
    QString culpritCmdline;
    int culpritPid = 0;
    double culpritCpuPercent = 0.0;
    qint64 culpritRssBytes = 0;
};

struct TimelineEvent {
    qint64 id = 0;
    qint64 timestampMs = 0;
    QString kind; // "boot", "package", "alert", "oom", "note"
    QString label;
};

struct MultiMetricSparklines {
    QVector<double> series[6];
};

// Local SQLite3 WAL flight recorder storing 30 days of system telemetry and
// top-process blame with tiered avg+peak rollup and single-writer flock() guard.
class FlightStore {
public:
    explicit FlightStore(const QString &dbPath);
    ~FlightStore();

    FlightStore(const FlightStore &) = delete;
    FlightStore &operator=(const FlightStore &) = delete;

    QString databasePath() const { return m_dbPath; }
    bool open(QString *errorOut = nullptr);
    void close();
    bool isOpen() const { return m_db != nullptr; }

    // Coordinates between a background `argus record` daemon and an open GUI
    // window so only one process writes samples to flight.db at a time.
    bool tryAcquireWriterLock();
    void releaseWriterLock();
    bool holdsWriterLock() const { return m_lockFd >= 0; }
    bool isExternalRecorderActive() const;

    bool recordSnapshot(const SystemSnapshot &snapshot, int topProcessLimit = 12);
    bool runMaintenance(qint64 nowMs);

    QVector<TimelinePoint> queryTimeline(qint64 sinceMs, qint64 untilMs, MetricKind metric,
                                         int maxBuckets = 220) const;
    HistoricalSnapshot querySnapshotAt(qint64 targetTsMs, qint64 toleranceMs = 14400000LL) const;
    QVector<SpikeEvent> queryTopSpikes(qint64 sinceMs, qint64 untilMs, MetricKind metric,
                                       int limit = 5) const;
    MultiMetricSparklines queryMiniSparklines(qint64 sinceMs, qint64 untilMs, int buckets = 30) const;
    void queryProcessMemoryBaseline(qint64 targetTsMs, qint64 toleranceMs,
                                    QHash<int, qint64> *byPidOut,
                                    QHash<QString, qint64> *byNameOut) const;

    bool recordEvent(qint64 tsMs, const QString &kind, const QString &label);
    QVector<TimelineEvent> queryEvents(qint64 sinceMs, qint64 untilMs, int limit = 64) const;
    void syncHostSystemEvents(qint64 nowMs, qint64 uptimeSec,
                              const QString &pacmanLogPath = QStringLiteral("/var/log/pacman.log"));

    qint64 sampleCount() const;
    qint64 oldestTimestampMs() const;
    qint64 newestTimestampMs() const;
    qint64 databaseSizeBytes() const;

    static QString defaultDatabasePath();
    static MetricKind metricFromName(const QString &name);
    static QString metricName(MetricKind metric);

private:
    bool execSql(const char *sql, QString *errorOut = nullptr) const;
    qint64 internProgram(const QString &name, const QString &cmdline);
    bool rollupTier(qint64 olderThanMs, qint64 newerThanMs, int targetBucketSec);
    bool compactProcessTier(qint64 olderThanMs, qint64 newerThanMs, int targetBucketSec);

    QString m_dbPath;
    sqlite3 *m_db = nullptr;
    int m_lockFd = -1;
    qint64 m_lastMaintenanceMs = 0;
    QHash<QString, qint64> m_programCache;
};
