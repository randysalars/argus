#pragma once

#include <QByteArray>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

class FlightStore;

struct ProcessRecord {
    int pid = 0;
    int ppid = 0;
    quint32 uid = 0;
    QString user;
    QString name;
    QString cmdline;
    QString state;
    double cpuPercent = 0.0;
    double coreCpuPercent = 0.0;
    qint64 rssBytes = 0;
    qint64 pssBytes = 0;
    double ioBytesPerSec = 0.0;
    int threads = 1;
    int niceValue = 0;
    quint64 startTimeTicks = 0;
    QString systemdUnit;
    bool isUserUnit = false;

    qint64 effectiveMemoryBytes() const { return pssBytes > 0 ? pssBytes : rssBytes; }
};

struct SystemSnapshot {
    qint64 timestampMs = 0;
    double cpuPercent = 0.0;
    QVector<double> corePercents;
    double loadAvg1 = 0.0;
    double loadAvg5 = 0.0;
    double loadAvg15 = 0.0;
    qint64 uptimeSec = 0;

    qint64 memUsedBytes = 0;
    qint64 memTotalBytes = 0;
    double memPercent = 0.0;
    qint64 swapUsedBytes = 0;
    qint64 swapTotalBytes = 0;

    double gpuPercent = -1.0;
    qint64 gpuVramUsedBytes = 0;
    qint64 gpuVramTotalBytes = 0;
    double gpuTempC = -1.0;
    double gpuWatts = -1.0;

    double cpuTempC = -1.0;
    double nvmeTempC = -1.0;

    double diskReadBps = 0.0;
    double diskWriteBps = 0.0;
    double netRxBps = 0.0;
    double netTxBps = 0.0;

    int logicalCores = 1;
    QString cpuModel;
    QString gpuModel;
    QString hostname;

    QVector<ProcessRecord> processes;
};

struct FileLockHolder {
    int pid = 0;
    QString name;
    QString user;
    QString targetPath;
    QString mode;
};

struct ParsedPidStat {
    int pid = 0;
    QString comm;
    QString state;
    int ppid = 0;
    quint64 utimeTicks = 0;
    quint64 stimeTicks = 0;
    int niceValue = 0;
    int threads = 1;
    quint64 startTimeTicks = 0;
    qint64 rssPages = 0;
};

// Abstract boundary around operating-system telemetry and process control so
// tests and demo mode never touch real host processes.
class SystemProbe {
public:
    virtual ~SystemProbe() = default;

    virtual SystemSnapshot sample() = 0;
    virtual QStringList listeningPortsForPid(int pid) = 0;
    virtual QVector<FileLockHolder> findFileLocks(const QString &path) = 0;
    virtual bool sendSignalToProcess(int pid, int signalNumber, QString *errorOut) = 0;
    virtual bool setProcessNice(int pid, int niceValue, QString *errorOut) = 0;
    virtual QString queryUnitLogs(const QString &unit, bool userUnit, int lines = 25) = 0;
    virtual bool restartUserService(const QString &unit, QString *errorOut) = 0;
};

class LinuxSystemProbe : public SystemProbe {
public:
    LinuxSystemProbe();

    SystemSnapshot sample() override;
    QStringList listeningPortsForPid(int pid) override;
    QVector<FileLockHolder> findFileLocks(const QString &path) override;
    bool sendSignalToProcess(int pid, int signalNumber, QString *errorOut) override;
    bool setProcessNice(int pid, int niceValue, QString *errorOut) override;
    QString queryUnitLogs(const QString &unit, bool userUnit, int lines = 25) override;
    bool restartUserService(const QString &unit, QString *errorOut) override;

    // Exposed for unit testing against tricky comm names, cgroups, and smaps_rollup.
    static bool parseProcPidStat(const QByteArray &line, ParsedPidStat *out);
    static bool parseProcCgroup(const QByteArray &raw, QString *unitOut, bool *isUserUnitOut);
    static qint64 parseSmapsRollupPssBytes(const QByteArray &raw);
    static QString deriveAppGroupName(const QString &procName, const QString &systemdUnit);
    static bool isSafeSystemdUnitName(const QString &unit);

private:
    struct CpuCounters {
        quint64 active = 0;
        quint64 total = 0;
    };

    struct ProcPrevState {
        quint64 startTimeTicks = 0;
        quint64 cpuTicks = 0;
        quint64 ioBytes = 0;
        qint64 sampleMs = 0;
        qint64 pssBytes = 0;
        qint64 pssSampleMs = 0;
        QString cmdline;
        QString systemdUnit;
        bool isUserUnit = false;
        quint32 uid = 0;
        bool uidKnown = false;
    };

    void discoverStaticHardware();
    SystemSnapshot collectOnce(qint64 nowMs);
    QString resolveUsername(quint32 uid);

    bool m_initialized = false;
    qint64 m_lastSampleMs = 0;
    long m_pageSize = 4096;
    long m_clkTck = 100;
    int m_logicalCores = 1;

    QString m_cpuModel;
    QString m_gpuModel;
    QString m_hostname;

    QString m_cpuTempPath;
    QString m_nvmeTempPath;
    QString m_gpuBusyPath;
    QString m_gpuVramUsedPath;
    QString m_gpuVramTotalPath;
    QString m_gpuTempPath;
    QString m_gpuPowerPath;
    QSet<QString> m_wholeBlockDevices;

    CpuCounters m_prevTotalCpu;
    QVector<CpuCounters> m_prevCoreCpus;
    quint64 m_prevDiskReadBytes = 0;
    quint64 m_prevDiskWriteBytes = 0;
    quint64 m_prevNetRxBytes = 0;
    quint64 m_prevNetTxBytes = 0;

    QHash<int, ProcPrevState> m_prevProcs;
    QHash<quint32, QString> m_userCache;
};

// Deterministic synthetic probe for --demo screenshots and UI verification
// without exposing personal usernames, file paths, or transient host load.
class DemoSystemProbe : public SystemProbe {
public:
    explicit DemoSystemProbe(qint64 baseTimestampMs = 0, bool secondNode = false);

    SystemSnapshot sample() override;
    QStringList listeningPortsForPid(int pid) override;
    QVector<FileLockHolder> findFileLocks(const QString &path) override;
    bool sendSignalToProcess(int pid, int signalNumber, QString *errorOut) override;
    bool setProcessNice(int pid, int niceValue, QString *errorOut) override;
    QString queryUnitLogs(const QString &unit, bool userUnit, int lines = 25) override;
    bool restartUserService(const QString &unit, QString *errorOut) override;

    static void seedHistory(FlightStore &store, qint64 nowMs, bool secondNode = false);

private:
    qint64 m_tick = 0;
    qint64 m_baseMs = 0;
    bool m_secondNode = false;
    QSet<int> m_endedPids;
    QHash<int, int> m_niceOverrides;
};
