#include "flightstore.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>
#include <fcntl.h>
#include <sqlite3.h>
#include <sys/file.h>
#include <unistd.h>

namespace {

class Stmt {
public:
    Stmt(sqlite3 *db, const char *sql) {
        if (db)
            sqlite3_prepare_v2(db, sql, -1, &m_stmt, nullptr);
    }
    ~Stmt() {
        if (m_stmt)
            sqlite3_finalize(m_stmt);
    }
    Stmt(const Stmt &) = delete;
    Stmt &operator=(const Stmt &) = delete;

    sqlite3_stmt *get() const { return m_stmt; }
    explicit operator bool() const { return m_stmt != nullptr; }

private:
    sqlite3_stmt *m_stmt = nullptr;
};

QString colText(sqlite3_stmt *s, int idx) {
    const unsigned char *txt = sqlite3_column_text(s, idx);
    return txt ? QString::fromUtf8(reinterpret_cast<const char *>(txt)) : QString();
}

} // namespace

FlightStore::FlightStore(const QString &dbPath)
    : m_dbPath(dbPath.isEmpty() ? defaultDatabasePath() : dbPath) {}

FlightStore::~FlightStore() {
    releaseWriterLock();
    close();
}

QString FlightStore::defaultDatabasePath() {
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + QStringLiteral("/argus");
    return dataDir + QStringLiteral("/flight.db");
}

MetricKind FlightStore::metricFromName(const QString &name) {
    const QString n = name.trimmed().toLower();
    if (n == "mem" || n == "memory" || n == "ram")
        return MetricKind::Memory;
    if (n == "gpu")
        return MetricKind::Gpu;
    if (n == "disk" || n == "io")
        return MetricKind::Disk;
    if (n == "net" || n == "network")
        return MetricKind::Network;
    if (n == "temp" || n == "temperature" || n == "thermal")
        return MetricKind::Temp;
    return MetricKind::Cpu;
}

QString FlightStore::metricName(MetricKind metric) {
    switch (metric) {
    case MetricKind::Cpu:
        return QStringLiteral("cpu");
    case MetricKind::Memory:
        return QStringLiteral("memory");
    case MetricKind::Gpu:
        return QStringLiteral("gpu");
    case MetricKind::Disk:
        return QStringLiteral("disk");
    case MetricKind::Network:
        return QStringLiteral("network");
    case MetricKind::Temp:
        return QStringLiteral("temp");
    }
    return QStringLiteral("cpu");
}

bool FlightStore::open(QString *errorOut) {
    if (m_db)
        return true;

    const QFileInfo info(m_dbPath);
    if (!QDir().mkpath(info.absolutePath())) {
        if (errorOut)
            *errorOut = QStringLiteral("Failed to create directory: %1").arg(info.absolutePath());
        return false;
    }

    const QByteArray utf8Path = m_dbPath.toUtf8();
    if (sqlite3_open_v2(utf8Path.constData(), &m_db,
                        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr)
        != SQLITE_OK) {
        if (errorOut)
            *errorOut = m_db ? QString::fromUtf8(sqlite3_errmsg(m_db)) : QStringLiteral("sqlite3_open_v2 failed");
        close();
        return false;
    }

    sqlite3_busy_timeout(m_db, 3000);

    static const char *kSchemaSql =
        "PRAGMA journal_mode = WAL;"
        "PRAGMA synchronous = NORMAL;"
        "PRAGMA temp_store = MEMORY;"
        "PRAGMA foreign_keys = ON;"
        "CREATE TABLE IF NOT EXISTS programs ("
        "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  name TEXT NOT NULL,"
        "  cmd TEXT NOT NULL,"
        "  UNIQUE(name, cmd)"
        ");"
        "CREATE TABLE IF NOT EXISTS system_samples ("
        "  ts_ms INTEGER PRIMARY KEY,"
        "  bucket_sec INTEGER NOT NULL,"
        "  cpu_avg REAL NOT NULL,"
        "  cpu_peak REAL NOT NULL,"
        "  mem_avg REAL NOT NULL,"
        "  mem_peak REAL NOT NULL,"
        "  mem_used_bytes INTEGER NOT NULL,"
        "  mem_total_bytes INTEGER NOT NULL,"
        "  gpu_avg REAL NOT NULL,"
        "  gpu_peak REAL NOT NULL,"
        "  disk_read_bps REAL NOT NULL,"
        "  disk_write_bps REAL NOT NULL,"
        "  net_rx_bps REAL NOT NULL,"
        "  net_tx_bps REAL NOT NULL,"
        "  cpu_temp_c REAL NOT NULL,"
        "  gpu_temp_c REAL NOT NULL,"
        "  gpu_watts REAL NOT NULL"
        ");"
        "CREATE TABLE IF NOT EXISTS process_samples ("
        "  ts_ms INTEGER NOT NULL,"
        "  pid INTEGER NOT NULL,"
        "  program_id INTEGER NOT NULL,"
        "  cpu_pct REAL NOT NULL,"
        "  rss_bytes INTEGER NOT NULL,"
        "  io_bps REAL NOT NULL,"
        "  threads INTEGER NOT NULL,"
        "  state TEXT NOT NULL,"
        "  PRIMARY KEY(ts_ms, pid)"
        ");"
        "CREATE INDEX IF NOT EXISTS idx_proc_samples_ts ON process_samples(ts_ms);"
        "CREATE TABLE IF NOT EXISTS system_events ("
        "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  ts_ms INTEGER NOT NULL,"
        "  kind TEXT NOT NULL,"
        "  label TEXT NOT NULL,"
        "  UNIQUE(ts_ms, kind, label)"
        ");"
        "CREATE INDEX IF NOT EXISTS idx_system_events_ts ON system_events(ts_ms);";

    if (!execSql(kSchemaSql, errorOut)) {
        close();
        return false;
    }
    return true;
}

void FlightStore::close() {
    if (m_db) {
        sqlite3_close(m_db);
        m_db = nullptr;
    }
    m_programCache.clear();
}

bool FlightStore::execSql(const char *sql, QString *errorOut) const {
    if (!m_db)
        return false;
    char *errMsg = nullptr;
    const int rc = sqlite3_exec(m_db, sql, nullptr, nullptr, &errMsg);
    if (rc != SQLITE_OK) {
        if (errorOut && errMsg)
            *errorOut = QString::fromUtf8(errMsg);
        if (errMsg)
            sqlite3_free(errMsg);
        return false;
    }
    return true;
}

bool FlightStore::tryAcquireWriterLock() {
    if (m_lockFd >= 0)
        return true;
    const QFileInfo info(m_dbPath);
    QDir().mkpath(info.absolutePath());
    const QByteArray lockPath = (m_dbPath + QStringLiteral(".lock")).toUtf8();
    const int fd = ::open(lockPath.constData(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (fd < 0)
        return false;
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
        ::close(fd);
        return false;
    }
    m_lockFd = fd;
    return true;
}

void FlightStore::releaseWriterLock() {
    if (m_lockFd >= 0) {
        ::flock(m_lockFd, LOCK_UN);
        ::close(m_lockFd);
        m_lockFd = -1;
    }
}

bool FlightStore::isExternalRecorderActive() const {
    if (m_lockFd >= 0)
        return false;
    const QByteArray lockPath = (m_dbPath + QStringLiteral(".lock")).toUtf8();
    const int fd = ::open(lockPath.constData(), O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return false;
    const bool lockedByOther = (::flock(fd, LOCK_EX | LOCK_NB) != 0);
    if (!lockedByOther)
        ::flock(fd, LOCK_UN);
    ::close(fd);
    return lockedByOther;
}

qint64 FlightStore::internProgram(const QString &name, const QString &cmdline) {
    const QString compactCmd = cmdline.left(240);
    const QString cacheKey = name + QChar('\x1f') + compactCmd;
    auto it = m_programCache.constFind(cacheKey);
    if (it != m_programCache.cend())
        return it.value();

    const QByteArray nameUtf8 = name.toUtf8();
    const QByteArray cmdUtf8 = compactCmd.toUtf8();

    {
        Stmt ins(m_db, "INSERT OR IGNORE INTO programs(name, cmd) VALUES (?1, ?2);");
        if (ins) {
            sqlite3_bind_text(ins.get(), 1, nameUtf8.constData(), nameUtf8.size(), SQLITE_STATIC);
            sqlite3_bind_text(ins.get(), 2, cmdUtf8.constData(), cmdUtf8.size(), SQLITE_STATIC);
            sqlite3_step(ins.get());
        }
    }

    qint64 progId = 0;
    Stmt sel(m_db, "SELECT id FROM programs WHERE name = ?1 AND cmd = ?2 LIMIT 1;");
    if (sel) {
        sqlite3_bind_text(sel.get(), 1, nameUtf8.constData(), nameUtf8.size(), SQLITE_STATIC);
        sqlite3_bind_text(sel.get(), 2, cmdUtf8.constData(), cmdUtf8.size(), SQLITE_STATIC);
        if (sqlite3_step(sel.get()) == SQLITE_ROW)
            progId = sqlite3_column_int64(sel.get(), 0);
    }

    if (progId > 0) {
        if (m_programCache.size() > 8192)
            m_programCache.clear();
        m_programCache.insert(cacheKey, progId);
    }
    return progId;
}

bool FlightStore::recordSnapshot(const SystemSnapshot &snapshot, int topProcessLimit) {
    if (!m_db || snapshot.timestampMs <= 0)
        return false;

    if (!execSql("BEGIN IMMEDIATE;"))
        return false;

    const double gpuVal = snapshot.gpuPercent >= 0.0 ? snapshot.gpuPercent : 0.0;
    {
        Stmt sysStmt(m_db,
                     "INSERT OR REPLACE INTO system_samples("
                     "  ts_ms, bucket_sec, cpu_avg, cpu_peak, mem_avg, mem_peak, mem_used_bytes, mem_total_bytes,"
                     "  gpu_avg, gpu_peak, disk_read_bps, disk_write_bps, net_rx_bps, net_tx_bps,"
                     "  cpu_temp_c, gpu_temp_c, gpu_watts"
                     ") VALUES (?1, 2, ?2, ?2, ?3, ?3, ?4, ?5, ?6, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13);");
        if (!sysStmt) {
            execSql("ROLLBACK;");
            return false;
        }
        sqlite3_bind_int64(sysStmt.get(), 1, snapshot.timestampMs);
        sqlite3_bind_double(sysStmt.get(), 2, snapshot.cpuPercent);
        sqlite3_bind_double(sysStmt.get(), 3, snapshot.memPercent);
        sqlite3_bind_int64(sysStmt.get(), 4, snapshot.memUsedBytes);
        sqlite3_bind_int64(sysStmt.get(), 5, snapshot.memTotalBytes);
        sqlite3_bind_double(sysStmt.get(), 6, gpuVal);
        sqlite3_bind_double(sysStmt.get(), 7, snapshot.diskReadBps);
        sqlite3_bind_double(sysStmt.get(), 8, snapshot.diskWriteBps);
        sqlite3_bind_double(sysStmt.get(), 9, snapshot.netRxBps);
        sqlite3_bind_double(sysStmt.get(), 10, snapshot.netTxBps);
        sqlite3_bind_double(sysStmt.get(), 11, snapshot.cpuTempC);
        sqlite3_bind_double(sysStmt.get(), 12, snapshot.gpuTempC);
        sqlite3_bind_double(sysStmt.get(), 13, snapshot.gpuWatts);
        if (sqlite3_step(sysStmt.get()) != SQLITE_DONE) {
            execSql("ROLLBACK;");
            return false;
        }
    }

    // Rank processes so top CPU, top RSS, and top I/O culprits are all preserved.
    QVector<const ProcessRecord *> ranked;
    ranked.reserve(snapshot.processes.size());
    for (const ProcessRecord &proc : snapshot.processes)
        ranked.append(&proc);

    auto score = [](const ProcessRecord *p) {
        return p->cpuPercent * 12.0
            + (static_cast<double>(p->rssBytes) / (1024.0 * 1024.0 * 256.0))
            + (p->ioBytesPerSec / (1024.0 * 1024.0 * 2.0));
    };
    const int keep = std::min(static_cast<int>(ranked.size()), std::max(1, topProcessLimit));
    std::partial_sort(ranked.begin(), ranked.begin() + keep, ranked.end(),
                      [&](const ProcessRecord *a, const ProcessRecord *b) { return score(a) > score(b); });

    Stmt procStmt(m_db,
                  "INSERT OR REPLACE INTO process_samples("
                  "  ts_ms, pid, program_id, cpu_pct, rss_bytes, io_bps, threads, state"
                  ") VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8);");
    if (procStmt) {
        for (int i = 0; i < keep; ++i) {
            const ProcessRecord *p = ranked[i];
            if (p->cpuPercent < 0.05 && p->rssBytes < 20LL * 1024 * 1024 && i >= 5)
                continue;
            const qint64 progId = internProgram(p->name, p->cmdline);
            if (progId <= 0)
                continue;
            const QByteArray stateUtf8 = p->state.toUtf8();
            sqlite3_reset(procStmt.get());
            sqlite3_bind_int64(procStmt.get(), 1, snapshot.timestampMs);
            sqlite3_bind_int(procStmt.get(), 2, p->pid);
            sqlite3_bind_int64(procStmt.get(), 3, progId);
            sqlite3_bind_double(procStmt.get(), 4, p->cpuPercent);
            sqlite3_bind_int64(procStmt.get(), 5, p->rssBytes);
            sqlite3_bind_double(procStmt.get(), 6, p->ioBytesPerSec);
            sqlite3_bind_int(procStmt.get(), 7, p->threads);
            sqlite3_bind_text(procStmt.get(), 8, stateUtf8.constData(), stateUtf8.size(), SQLITE_TRANSIENT);
            sqlite3_step(procStmt.get());
        }
    }

    if (!execSql("COMMIT;")) {
        execSql("ROLLBACK;");
        return false;
    }

    if (m_lastMaintenanceMs == 0 || snapshot.timestampMs - m_lastMaintenanceMs >= 5 * 60 * 1000LL) {
        const bool firstPass = (m_lastMaintenanceMs == 0);
        m_lastMaintenanceMs = snapshot.timestampMs;
        if (!firstPass)
            runMaintenance(snapshot.timestampMs);
        if (snapshot.uptimeSec > 0)
            syncHostSystemEvents(snapshot.timestampMs, snapshot.uptimeSec);
    }
    return true;
}

bool FlightStore::rollupTier(qint64 olderThanMs, qint64 newerThanMs, int targetBucketSec) {
    const qint64 bucketMs = static_cast<qint64>(targetBucketSec) * 1000LL;
    Stmt rollup(m_db,
                "INSERT OR REPLACE INTO system_samples("
                "  ts_ms, bucket_sec, cpu_avg, cpu_peak, mem_avg, mem_peak, mem_used_bytes, mem_total_bytes,"
                "  gpu_avg, gpu_peak, disk_read_bps, disk_write_bps, net_rx_bps, net_tx_bps,"
                "  cpu_temp_c, gpu_temp_c, gpu_watts"
                ") "
                "SELECT (ts_ms / ?1) * ?1 AS b_ts, ?2,"
                "  AVG(cpu_avg), MAX(cpu_peak), AVG(mem_avg), MAX(mem_peak),"
                "  CAST(MAX(mem_used_bytes) AS INTEGER), MAX(mem_total_bytes),"
                "  AVG(gpu_avg), MAX(gpu_peak), MAX(disk_read_bps), MAX(disk_write_bps),"
                "  MAX(net_rx_bps), MAX(net_tx_bps), MAX(cpu_temp_c), MAX(gpu_temp_c), MAX(gpu_watts) "
                "FROM system_samples "
                "WHERE ts_ms >= ?3 AND ts_ms < ?4 AND bucket_sec < ?2 "
                "GROUP BY b_ts;");
    if (!rollup)
        return false;
    sqlite3_bind_int64(rollup.get(), 1, bucketMs);
    sqlite3_bind_int(rollup.get(), 2, targetBucketSec);
    sqlite3_bind_int64(rollup.get(), 3, newerThanMs);
    sqlite3_bind_int64(rollup.get(), 4, olderThanMs);
    if (sqlite3_step(rollup.get()) != SQLITE_DONE)
        return false;

    Stmt cleanup(m_db,
                 "DELETE FROM system_samples WHERE ts_ms >= ?1 AND ts_ms < ?2 AND bucket_sec < ?3;");
    if (!cleanup)
        return false;
    sqlite3_bind_int64(cleanup.get(), 1, newerThanMs);
    sqlite3_bind_int64(cleanup.get(), 2, olderThanMs);
    sqlite3_bind_int(cleanup.get(), 3, targetBucketSec);
    return sqlite3_step(cleanup.get()) == SQLITE_DONE;
}

bool FlightStore::compactProcessTier(qint64 olderThanMs, qint64 newerThanMs, int targetBucketSec) {
    // Keep the single highest composite-load (CPU + RAM + Disk I/O) snapshot timestamp inside each coarse bucket.
    const qint64 bucketMs = static_cast<qint64>(targetBucketSec) * 1000LL;
    Stmt del(m_db,
             "DELETE FROM process_samples "
             "WHERE ts_ms >= ?1 AND ts_ms < ?2 "
             "  AND ts_ms NOT IN ("
             "    SELECT keep_ts FROM ("
             "      SELECT b_id, ts_ms AS keep_ts, MAX(SCORE) "
             "      FROM ("
             "        SELECT (ts_ms / ?3) AS b_id, ts_ms, "
             "               SUM(cpu_pct * 10.0 + (rss_bytes / 268435456.0) + (io_bps / 2097152.0)) AS SCORE "
             "        FROM process_samples "
             "        WHERE ts_ms >= ?1 AND ts_ms < ?2 "
             "        GROUP BY ts_ms"
             "      ) GROUP BY b_id"
             "    )"
             "  );");
    if (!del)
        return false;
    sqlite3_bind_int64(del.get(), 1, newerThanMs);
    sqlite3_bind_int64(del.get(), 2, olderThanMs);
    sqlite3_bind_int64(del.get(), 3, bucketMs);
    return sqlite3_step(del.get()) == SQLITE_DONE;
}

bool FlightStore::runMaintenance(qint64 nowMs) {
    if (!m_db)
        return false;

    const qint64 thirtyDaysAgo = nowMs - 30LL * 24 * 3600 * 1000;
    const qint64 sevenDaysAgo = nowMs - 7LL * 24 * 3600 * 1000;
    const qint64 oneDayAgo = nowMs - 24LL * 3600 * 1000;
    const qint64 sixHoursAgo = nowMs - 6LL * 3600 * 1000;

    if (!execSql("BEGIN IMMEDIATE;"))
        return false;

    {
        Stmt pruneSys(m_db, "DELETE FROM system_samples WHERE ts_ms < ?1;");
        if (pruneSys) {
            sqlite3_bind_int64(pruneSys.get(), 1, thirtyDaysAgo);
            sqlite3_step(pruneSys.get());
        }
        Stmt pruneProc(m_db, "DELETE FROM process_samples WHERE ts_ms < ?1;");
        if (pruneProc) {
            sqlite3_bind_int64(pruneProc.get(), 1, thirtyDaysAgo);
            sqlite3_step(pruneProc.get());
        }
        Stmt pruneEv(m_db, "DELETE FROM system_events WHERE ts_ms < ?1;");
        if (pruneEv) {
            sqlite3_bind_int64(pruneEv.get(), 1, thirtyDaysAgo);
            sqlite3_step(pruneEv.get());
        }
    }

    rollupTier(oneDayAgo, sevenDaysAgo, 30);
    rollupTier(sevenDaysAgo, thirtyDaysAgo, 120);
    compactProcessTier(sixHoursAgo, sevenDaysAgo, 60);
    compactProcessTier(sevenDaysAgo, thirtyDaysAgo, 300);

    // Garbage-collect interned program commands no longer referenced by any retained process sample.
    {
        Stmt pruneOrphanPrograms(
            m_db,
            "DELETE FROM programs WHERE id NOT IN (SELECT DISTINCT program_id FROM process_samples);");
        if (pruneOrphanPrograms)
            sqlite3_step(pruneOrphanPrograms.get());
    }
    m_programCache.clear();

    if (!execSql("COMMIT;")) {
        execSql("ROLLBACK;");
        return false;
    }
    return true;
}

QVector<TimelinePoint> FlightStore::queryTimeline(qint64 sinceMs, qint64 untilMs, MetricKind metric,
                                                  int maxBuckets) const {
    QVector<TimelinePoint> points;
    if (!m_db || untilMs <= sinceMs)
        return points;

    const qint64 bucketWidthMs = std::max<qint64>(1000, (untilMs - sinceMs) / std::max(10, maxBuckets));

    const char *avgExpr = "AVG(cpu_avg)";
    const char *peakExpr = "MAX(cpu_peak)";
    const char *secExpr = "0.0";
    switch (metric) {
    case MetricKind::Cpu:
        avgExpr = "AVG(cpu_avg)";
        peakExpr = "MAX(cpu_peak)";
        secExpr = "0.0";
        break;
    case MetricKind::Memory:
        avgExpr = "AVG(mem_avg)";
        peakExpr = "MAX(mem_peak)";
        secExpr = "0.0";
        break;
    case MetricKind::Gpu:
        avgExpr = "AVG(gpu_avg)";
        peakExpr = "MAX(gpu_peak)";
        secExpr = "MAX(gpu_watts)";
        break;
    case MetricKind::Disk:
        // Convert B/s to MB/s for clean plotting.
        avgExpr = "AVG((disk_read_bps + disk_write_bps) / 1048576.0)";
        peakExpr = "MAX((disk_read_bps + disk_write_bps) / 1048576.0)";
        secExpr = "AVG(disk_write_bps / 1048576.0)";
        break;
    case MetricKind::Network:
        avgExpr = "AVG((net_rx_bps + net_tx_bps) / 1048576.0)";
        peakExpr = "MAX((net_rx_bps + net_tx_bps) / 1048576.0)";
        secExpr = "AVG(net_tx_bps / 1048576.0)";
        break;
    case MetricKind::Temp:
        avgExpr = "AVG(CASE WHEN cpu_temp_c > 0 THEN cpu_temp_c ELSE 0 END)";
        peakExpr = "MAX(CASE WHEN cpu_temp_c > 0 THEN cpu_temp_c ELSE 0 END)";
        secExpr = "MAX(CASE WHEN gpu_temp_c > 0 THEN gpu_temp_c ELSE 0 END)";
        break;
    }

    const QByteArray sql = QString(
                               "SELECT ((ts_ms - ?1) / ?3) AS b_idx, MAX(ts_ms), %1, %2, %3 "
                               "FROM system_samples "
                               "WHERE ts_ms >= ?1 AND ts_ms <= ?2 "
                               "GROUP BY b_idx "
                               "ORDER BY b_idx ASC;")
                               .arg(QLatin1String(avgExpr), QLatin1String(peakExpr), QLatin1String(secExpr))
                               .toUtf8();

    Stmt stmt(m_db, sql.constData());
    if (!stmt)
        return points;
    sqlite3_bind_int64(stmt.get(), 1, sinceMs);
    sqlite3_bind_int64(stmt.get(), 2, untilMs);
    sqlite3_bind_int64(stmt.get(), 3, bucketWidthMs);

    while (sqlite3_step(stmt.get()) == SQLITE_ROW) {
        TimelinePoint pt;
        pt.timestampMs = sqlite3_column_int64(stmt.get(), 1);
        pt.avgValue = sqlite3_column_double(stmt.get(), 2);
        pt.peakValue = std::max(pt.avgValue, sqlite3_column_double(stmt.get(), 3));
        pt.secondaryValue = sqlite3_column_double(stmt.get(), 4);
        points.append(pt);
    }
    return points;
}

HistoricalSnapshot FlightStore::querySnapshotAt(qint64 targetTsMs, qint64 toleranceMs) const {
    HistoricalSnapshot out;
    if (!m_db)
        return out;

    // Nearest system sample by searching both sides of targetTsMs using the primary key index.
    Stmt sysStmt(m_db,
                 "SELECT ts_ms, cpu_avg, cpu_peak, mem_avg, mem_peak, mem_used_bytes, mem_total_bytes,"
                 "       gpu_avg, gpu_peak, disk_read_bps, disk_write_bps, net_rx_bps, net_tx_bps,"
                 "       cpu_temp_c, gpu_temp_c, gpu_watts "
                 "FROM ("
                 "  SELECT * FROM ("
                 "    SELECT * FROM system_samples WHERE ts_ms <= ?1 ORDER BY ts_ms DESC LIMIT 1"
                 "  )"
                 "  UNION ALL "
                 "  SELECT * FROM ("
                 "    SELECT * FROM system_samples WHERE ts_ms > ?1 ORDER BY ts_ms ASC LIMIT 1"
                 "  )"
                 ") "
                 "WHERE ABS(ts_ms - ?1) <= ?2 "
                 "ORDER BY ABS(ts_ms - ?1) ASC LIMIT 1;");
    if (!sysStmt)
        return out;
    sqlite3_bind_int64(sysStmt.get(), 1, targetTsMs);
    sqlite3_bind_int64(sysStmt.get(), 2, toleranceMs);

    if (sqlite3_step(sysStmt.get()) != SQLITE_ROW)
        return out;

    out.found = true;
    out.timestampMs = sqlite3_column_int64(sysStmt.get(), 0);
    out.cpuPercent = sqlite3_column_double(sysStmt.get(), 1);
    out.cpuPeak = sqlite3_column_double(sysStmt.get(), 2);
    out.memPercent = sqlite3_column_double(sysStmt.get(), 3);
    out.memPeak = sqlite3_column_double(sysStmt.get(), 4);
    out.memUsedBytes = sqlite3_column_int64(sysStmt.get(), 5);
    out.memTotalBytes = sqlite3_column_int64(sysStmt.get(), 6);
    out.gpuPercent = sqlite3_column_double(sysStmt.get(), 7);
    out.gpuPeak = sqlite3_column_double(sysStmt.get(), 8);
    out.diskReadBps = sqlite3_column_double(sysStmt.get(), 9);
    out.diskWriteBps = sqlite3_column_double(sysStmt.get(), 10);
    out.netRxBps = sqlite3_column_double(sysStmt.get(), 11);
    out.netTxBps = sqlite3_column_double(sysStmt.get(), 12);
    out.cpuTempC = sqlite3_column_double(sysStmt.get(), 13);
    out.gpuTempC = sqlite3_column_double(sysStmt.get(), 14);
    out.gpuWatts = sqlite3_column_double(sysStmt.get(), 15);

    // Nearest recorded process snapshot timestamp to targetTsMs.
    qint64 procTs = 0;
    {
        Stmt nearProc(m_db,
                      "SELECT ts_ms FROM ("
                      "  SELECT ts_ms FROM ("
                      "    SELECT DISTINCT ts_ms FROM process_samples WHERE ts_ms <= ?1 ORDER BY ts_ms DESC LIMIT 1"
                      "  )"
                      "  UNION ALL "
                      "  SELECT ts_ms FROM ("
                      "    SELECT DISTINCT ts_ms FROM process_samples WHERE ts_ms > ?1 ORDER BY ts_ms ASC LIMIT 1"
                      "  )"
                      ") "
                      "WHERE ABS(ts_ms - ?1) <= ?2 "
                      "ORDER BY ABS(ts_ms - ?1) ASC LIMIT 1;");
        if (nearProc) {
            sqlite3_bind_int64(nearProc.get(), 1, out.timestampMs);
            sqlite3_bind_int64(nearProc.get(), 2, std::max<qint64>(300000, toleranceMs));
            if (sqlite3_step(nearProc.get()) == SQLITE_ROW)
                procTs = sqlite3_column_int64(nearProc.get(), 0);
        }
    }

    if (procTs > 0) {
        Stmt procStmt(m_db,
                      "SELECT ps.pid, pr.name, pr.cmd, ps.state, ps.cpu_pct, ps.rss_bytes, ps.io_bps, ps.threads "
                      "FROM process_samples ps "
                      "JOIN programs pr ON pr.id = ps.program_id "
                      "WHERE ps.ts_ms = ?1 "
                      "ORDER BY ps.cpu_pct DESC, ps.rss_bytes DESC;");
        if (procStmt) {
            sqlite3_bind_int64(procStmt.get(), 1, procTs);
            while (sqlite3_step(procStmt.get()) == SQLITE_ROW) {
                HistoricalProcess hp;
                hp.pid = sqlite3_column_int(procStmt.get(), 0);
                hp.name = colText(procStmt.get(), 1);
                hp.cmdline = colText(procStmt.get(), 2);
                hp.state = colText(procStmt.get(), 3);
                hp.cpuPercent = sqlite3_column_double(procStmt.get(), 4);
                hp.rssBytes = sqlite3_column_int64(procStmt.get(), 5);
                hp.ioBytesPerSec = sqlite3_column_double(procStmt.get(), 6);
                hp.threads = sqlite3_column_int(procStmt.get(), 7);
                out.processes.append(hp);
            }
        }
    }

    return out;
}

QVector<SpikeEvent> FlightStore::queryTopSpikes(qint64 sinceMs, qint64 untilMs, MetricKind metric,
                                                int limit) const {
    QVector<SpikeEvent> results;
    if (!m_db || untilMs <= sinceMs || limit <= 0)
        return results;

    const char *colExpr = "cpu_peak";
    switch (metric) {
    case MetricKind::Cpu:
        colExpr = "cpu_peak";
        break;
    case MetricKind::Memory:
        colExpr = "mem_peak";
        break;
    case MetricKind::Gpu:
        colExpr = "gpu_peak";
        break;
    case MetricKind::Disk:
        colExpr = "(disk_read_bps + disk_write_bps) / 1048576.0";
        break;
    case MetricKind::Network:
        colExpr = "(net_rx_bps + net_tx_bps) / 1048576.0";
        break;
    case MetricKind::Temp:
        colExpr = "CASE WHEN cpu_temp_c > gpu_temp_c THEN cpu_temp_c ELSE gpu_temp_c END";
        break;
    }

    double baselineAvg = 0.0;
    {
        const QByteArray avgSql = QString("SELECT AVG(%1) FROM system_samples WHERE ts_ms >= ?1 AND ts_ms <= ?2;")
                                      .arg(QLatin1String(colExpr))
                                      .toUtf8();
        Stmt avgStmt(m_db, avgSql.constData());
        if (avgStmt) {
            sqlite3_bind_int64(avgStmt.get(), 1, sinceMs);
            sqlite3_bind_int64(avgStmt.get(), 2, untilMs);
            if (sqlite3_step(avgStmt.get()) == SQLITE_ROW)
                baselineAvg = sqlite3_column_double(avgStmt.get(), 0);
        }
    }
    const double spikeFloor = std::max(0.5, baselineAvg * 1.28);

    const QByteArray sql = QString(
                               "SELECT ts_ms, (%1) AS val "
                               "FROM system_samples "
                               "WHERE ts_ms >= ?1 AND ts_ms <= ?2 "
                               "ORDER BY val DESC LIMIT 120;")
                               .arg(QLatin1String(colExpr))
                               .toUtf8();

    Stmt stmt(m_db, sql.constData());
    if (!stmt)
        return results;
    sqlite3_bind_int64(stmt.get(), 1, sinceMs);
    sqlite3_bind_int64(stmt.get(), 2, untilMs);

    const qint64 minSeparationMs = std::max<qint64>(20000, (untilMs - sinceMs) / 12);
    while (sqlite3_step(stmt.get()) == SQLITE_ROW && results.size() < limit) {
        const qint64 ts = sqlite3_column_int64(stmt.get(), 0);
        const double val = sqlite3_column_double(stmt.get(), 1);
        if (val < spikeFloor && !results.isEmpty())
            break;
        if (val <= 0.1)
            break;

        bool tooClose = false;
        for (const SpikeEvent &existing : results) {
            if (std::abs(existing.timestampMs - ts) < minSeparationMs) {
                tooClose = true;
                break;
            }
        }
        if (tooClose)
            continue;

        SpikeEvent ev;
        ev.timestampMs = ts;
        ev.metric = metric;
        ev.peakValue = val;

        const HistoricalSnapshot snap = querySnapshotAt(ts, std::max<qint64>(300000, minSeparationMs));
        if (!snap.processes.isEmpty()) {
            const HistoricalProcess *culprit = &snap.processes.first();
            if (metric == MetricKind::Memory) {
                for (const HistoricalProcess &hp : snap.processes)
                    if (hp.rssBytes > culprit->rssBytes)
                        culprit = &hp;
            } else if (metric == MetricKind::Disk) {
                for (const HistoricalProcess &hp : snap.processes)
                    if (hp.ioBytesPerSec > culprit->ioBytesPerSec)
                        culprit = &hp;
            }
            ev.culpritName = culprit->name;
            ev.culpritCmdline = culprit->cmdline;
            ev.culpritPid = culprit->pid;
            ev.culpritCpuPercent = culprit->cpuPercent;
            ev.culpritRssBytes = culprit->rssBytes;
        }
        results.append(ev);
    }

    std::sort(results.begin(), results.end(),
              [](const SpikeEvent &a, const SpikeEvent &b) { return a.peakValue > b.peakValue; });
    return results;
}

MultiMetricSparklines FlightStore::queryMiniSparklines(qint64 sinceMs, qint64 untilMs, int buckets) const {
    MultiMetricSparklines out;
    if (!m_db || untilMs <= sinceMs)
        return out;

    const qint64 bucketWidthMs = std::max<qint64>(1000, (untilMs - sinceMs) / std::max(8, buckets));
    Stmt stmt(m_db,
              "SELECT ((ts_ms - ?1) / ?3) AS b_idx,"
              "       AVG(cpu_avg),"
              "       AVG(mem_avg),"
              "       AVG(gpu_avg),"
              "       AVG((disk_read_bps + disk_write_bps) / 1048576.0),"
              "       AVG((net_rx_bps + net_tx_bps) / 1048576.0),"
              "       MAX(CASE WHEN cpu_temp_c > 0 THEN cpu_temp_c ELSE 0 END) "
              "FROM system_samples "
              "WHERE ts_ms >= ?1 AND ts_ms <= ?2 "
              "GROUP BY b_idx "
              "ORDER BY b_idx ASC;");
    if (!stmt)
        return out;
    sqlite3_bind_int64(stmt.get(), 1, sinceMs);
    sqlite3_bind_int64(stmt.get(), 2, untilMs);
    sqlite3_bind_int64(stmt.get(), 3, bucketWidthMs);

    while (sqlite3_step(stmt.get()) == SQLITE_ROW) {
        for (int m = 0; m < 6; ++m)
            out.series[m].append(sqlite3_column_double(stmt.get(), m + 1));
    }
    return out;
}

void FlightStore::queryProcessMemoryBaseline(qint64 targetTsMs, qint64 toleranceMs,
                                             QHash<int, qint64> *byPidOut,
                                             QHash<QString, qint64> *byNameOut) const {
    if (byPidOut)
        byPidOut->clear();
    if (byNameOut)
        byNameOut->clear();
    if (!m_db || targetTsMs <= 0)
        return;

    qint64 procTs = 0;
    {
        Stmt nearProc(m_db,
                      "SELECT ts_ms FROM ("
                      "  SELECT ts_ms FROM ("
                      "    SELECT DISTINCT ts_ms FROM process_samples WHERE ts_ms <= ?1 ORDER BY ts_ms DESC LIMIT 1"
                      "  )"
                      "  UNION ALL "
                      "  SELECT ts_ms FROM ("
                      "    SELECT DISTINCT ts_ms FROM process_samples WHERE ts_ms > ?1 ORDER BY ts_ms ASC LIMIT 1"
                      "  )"
                      ") "
                      "WHERE ABS(ts_ms - ?1) <= ?2 "
                      "ORDER BY ABS(ts_ms - ?1) ASC LIMIT 1;");
        if (nearProc) {
            sqlite3_bind_int64(nearProc.get(), 1, targetTsMs);
            sqlite3_bind_int64(nearProc.get(), 2, std::max<qint64>(60000, toleranceMs));
            if (sqlite3_step(nearProc.get()) == SQLITE_ROW)
                procTs = sqlite3_column_int64(nearProc.get(), 0);
        }
    }
    if (procTs <= 0)
        return;

    Stmt stmt(m_db,
              "SELECT ps.pid, pr.name, ps.rss_bytes "
              "FROM process_samples ps "
              "JOIN programs pr ON pr.id = ps.program_id "
              "WHERE ps.ts_ms = ?1;");
    if (!stmt)
        return;
    sqlite3_bind_int64(stmt.get(), 1, procTs);
    while (sqlite3_step(stmt.get()) == SQLITE_ROW) {
        const int pid = sqlite3_column_int(stmt.get(), 0);
        const QString name = colText(stmt.get(), 1);
        const qint64 rss = sqlite3_column_int64(stmt.get(), 2);
        if (byPidOut)
            byPidOut->insert(pid, rss);
        if (byNameOut && !name.isEmpty())
            (*byNameOut)[name] += rss;
    }
}

bool FlightStore::recordEvent(qint64 tsMs, const QString &kind, const QString &label) {
    if (!m_db || tsMs <= 0 || kind.trimmed().isEmpty() || label.trimmed().isEmpty())
        return false;
    const QByteArray kindUtf8 = kind.trimmed().left(32).toUtf8();
    const QByteArray lblUtf8 = label.trimmed().left(160).toUtf8();
    Stmt ins(m_db, "INSERT OR IGNORE INTO system_events(ts_ms, kind, label) VALUES (?1, ?2, ?3);");
    if (!ins)
        return false;
    sqlite3_bind_int64(ins.get(), 1, tsMs);
    sqlite3_bind_text(ins.get(), 2, kindUtf8.constData(), kindUtf8.size(), SQLITE_STATIC);
    sqlite3_bind_text(ins.get(), 3, lblUtf8.constData(), lblUtf8.size(), SQLITE_STATIC);
    return sqlite3_step(ins.get()) == SQLITE_DONE;
}

QVector<TimelineEvent> FlightStore::queryEvents(qint64 sinceMs, qint64 untilMs, int limit) const {
    QVector<TimelineEvent> out;
    if (!m_db || untilMs <= sinceMs || limit <= 0)
        return out;
    Stmt stmt(m_db,
              "SELECT id, ts_ms, kind, label "
              "FROM system_events "
              "WHERE ts_ms >= ?1 AND ts_ms <= ?2 "
              "ORDER BY ts_ms ASC LIMIT ?3;");
    if (!stmt)
        return out;
    sqlite3_bind_int64(stmt.get(), 1, sinceMs);
    sqlite3_bind_int64(stmt.get(), 2, untilMs);
    sqlite3_bind_int(stmt.get(), 3, limit);
    while (sqlite3_step(stmt.get()) == SQLITE_ROW) {
        TimelineEvent ev;
        ev.id = sqlite3_column_int64(stmt.get(), 0);
        ev.timestampMs = sqlite3_column_int64(stmt.get(), 1);
        ev.kind = colText(stmt.get(), 2);
        ev.label = colText(stmt.get(), 3);
        out.append(ev);
    }
    return out;
}

void FlightStore::syncHostSystemEvents(qint64 nowMs, qint64 uptimeSec, const QString &pacmanLogPath) {
    if (!m_db || nowMs <= 0)
        return;

    // 1. Current boot timestamp (rounded to 60s and deduplicated within ±3 minutes).
    if (uptimeSec > 0 && nowMs > uptimeSec * 1000LL) {
        const qint64 bootTs = ((nowMs - uptimeSec * 1000LL) / 60000LL) * 60000LL;
        Stmt chk(m_db,
                 "SELECT 1 FROM system_events WHERE kind = 'boot' AND ABS(ts_ms - ?1) <= 180000 LIMIT 1;");
        bool exists = false;
        if (chk) {
            sqlite3_bind_int64(chk.get(), 1, bootTs);
            exists = (sqlite3_step(chk.get()) == SQLITE_ROW);
        }
        if (!exists)
            recordEvent(bootTs, QStringLiteral("boot"), QStringLiteral("System boot"));
    }

    // 2. Recent pacman package transactions (tail last 64 KiB of /var/log/pacman.log).
    QFile logFile(pacmanLogPath);
    if (!logFile.open(QIODevice::ReadOnly))
        return;
    const qint64 size = logFile.size();
    if (size > 65536)
        logFile.seek(size - 65536);
    const QList<QByteArray> lines = logFile.readAll().split('\n');

    static const QRegularExpression kAlpmRe(
        QStringLiteral("^\\[([^\\]]+)\\]\\s+\\[ALPM\\]\\s+(upgraded|installed)\\s+([A-Za-z0-9._+-]+)"));
    const qint64 thirtyDaysAgo = nowMs - 30LL * 24 * 3600 * 1000;

    qint64 batchTs = 0;
    QStringList batchPkgs;
    auto flushBatch = [&]() {
        if (batchTs <= 0 || batchPkgs.isEmpty())
            return;
        Stmt chk(m_db,
                 "SELECT 1 FROM system_events WHERE kind = 'package' AND ABS(ts_ms - ?1) <= 300000 LIMIT 1;");
        bool exists = false;
        if (chk) {
            sqlite3_bind_int64(chk.get(), 1, batchTs);
            exists = (sqlite3_step(chk.get()) == SQLITE_ROW);
        }
        if (!exists) {
            QString lbl;
            if (batchPkgs.size() == 1) {
                lbl = QStringLiteral("Package update: %1").arg(batchPkgs.first());
            } else {
                const QString preview = batchPkgs.mid(0, 2).join(QStringLiteral(", "));
                lbl = (batchPkgs.size() > 2)
                    ? QStringLiteral("Updated %1 packages (%2, +%3)")
                          .arg(batchPkgs.size())
                          .arg(preview)
                          .arg(batchPkgs.size() - 2)
                    : QStringLiteral("Updated %1 packages (%2)").arg(batchPkgs.size()).arg(preview);
            }
            recordEvent(batchTs, QStringLiteral("package"), lbl);
        }
        batchTs = 0;
        batchPkgs.clear();
    };

    for (const QByteArray &rawLine : lines) {
        const QRegularExpressionMatch m = kAlpmRe.match(QString::fromUtf8(rawLine));
        if (!m.hasMatch())
            continue;
        const QDateTime dt = QDateTime::fromString(m.captured(1), Qt::ISODate);
        if (!dt.isValid())
            continue;
        const qint64 ts = (dt.toMSecsSinceEpoch() / 60000LL) * 60000LL;
        if (ts < thirtyDaysAgo || ts > nowMs + 60000)
            continue;
        const QString pkg = m.captured(3);
        if (batchTs > 0 && std::abs(ts - batchTs) > 300000)
            flushBatch();
        if (batchTs == 0)
            batchTs = ts;
        if (!batchPkgs.contains(pkg))
            batchPkgs.append(pkg);
    }
    flushBatch();
}

qint64 FlightStore::sampleCount() const {
    if (!m_db)
        return 0;
    Stmt stmt(m_db, "SELECT COUNT(*) FROM system_samples;");
    if (stmt && sqlite3_step(stmt.get()) == SQLITE_ROW)
        return sqlite3_column_int64(stmt.get(), 0);
    return 0;
}

qint64 FlightStore::oldestTimestampMs() const {
    if (!m_db)
        return 0;
    Stmt stmt(m_db, "SELECT MIN(ts_ms) FROM system_samples;");
    if (stmt && sqlite3_step(stmt.get()) == SQLITE_ROW && sqlite3_column_type(stmt.get(), 0) != SQLITE_NULL)
        return sqlite3_column_int64(stmt.get(), 0);
    return 0;
}

qint64 FlightStore::newestTimestampMs() const {
    if (!m_db)
        return 0;
    Stmt stmt(m_db, "SELECT MAX(ts_ms) FROM system_samples;");
    if (stmt && sqlite3_step(stmt.get()) == SQLITE_ROW && sqlite3_column_type(stmt.get(), 0) != SQLITE_NULL)
        return sqlite3_column_int64(stmt.get(), 0);
    return 0;
}

qint64 FlightStore::databaseSizeBytes() const {
    qint64 total = QFileInfo(m_dbPath).size();
    total += QFileInfo(m_dbPath + QStringLiteral("-wal")).size();
    return std::max<qint64>(0, total);
}
