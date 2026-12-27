#include "bridge.h"
#include "backend.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QSysInfo>

#include <algorithm>

namespace {

QJsonObject serializeProcessRecord(const ProcessRecord &p) {
    QJsonObject o;
    o["pid"] = p.pid;
    o["ppid"] = p.ppid;
    o["uid"] = static_cast<qint64>(p.uid);
    o["user"] = p.user;
    o["name"] = p.name;
    o["cmdline"] = p.cmdline;
    o["state"] = p.state;
    o["cpu_percent"] = p.cpuPercent;
    o["core_cpu_percent"] = p.coreCpuPercent;
    o["rss_bytes"] = p.rssBytes;
    o["pss_bytes"] = p.pssBytes;
    o["io_bps"] = p.ioBytesPerSec;
    o["threads"] = p.threads;
    o["nice"] = p.niceValue;
    o["systemd_unit"] = p.systemdUnit;
    o["is_user_unit"] = p.isUserUnit;
    return o;
}

ProcessRecord deserializeProcessRecord(const QJsonObject &o) {
    ProcessRecord p;
    p.pid = o.value("pid").toInt();
    p.ppid = o.value("ppid").toInt();
    p.uid = static_cast<quint32>(o.value("uid").toInteger());
    p.user = o.value("user").toString();
    p.name = o.value("name").toString();
    p.cmdline = o.value("cmdline").toString();
    p.state = o.value("state").toString();
    p.cpuPercent = o.value("cpu_percent").toDouble();
    p.coreCpuPercent = o.value("core_cpu_percent").toDouble();
    p.rssBytes = o.value("rss_bytes").toInteger();
    p.pssBytes = o.value("pss_bytes").toInteger(p.rssBytes);
    p.ioBytesPerSec = o.value("io_bps").toDouble();
    p.threads = std::max(1, o.value("threads").toInt(1));
    p.niceValue = o.value("nice").toInt();
    p.systemdUnit = o.value("systemd_unit").toString();
    p.isUserUnit = o.value("is_user_unit").toBool(false);
    return p;
}

QJsonObject serializeSystemSnapshot(const SystemSnapshot &s) {
    QJsonObject o;
    o["ts_ms"] = s.timestampMs;
    o["cpu_percent"] = s.cpuPercent;
    o["load_avg_1"] = s.loadAvg1;
    o["load_avg_5"] = s.loadAvg5;
    o["load_avg_15"] = s.loadAvg15;
    o["uptime_sec"] = s.uptimeSec;
    o["mem_used_bytes"] = s.memUsedBytes;
    o["mem_total_bytes"] = s.memTotalBytes;
    o["mem_percent"] = s.memPercent;
    o["swap_used_bytes"] = s.swapUsedBytes;
    o["swap_total_bytes"] = s.swapTotalBytes;
    o["gpu_percent"] = s.gpuPercent;
    o["gpu_vram_used_bytes"] = s.gpuVramUsedBytes;
    o["gpu_vram_total_bytes"] = s.gpuVramTotalBytes;
    o["gpu_temp_c"] = s.gpuTempC;
    o["gpu_watts"] = s.gpuWatts;
    o["cpu_temp_c"] = s.cpuTempC;
    o["nvme_temp_c"] = s.nvmeTempC;
    o["disk_read_bps"] = s.diskReadBps;
    o["disk_write_bps"] = s.diskWriteBps;
    o["net_rx_bps"] = s.netRxBps;
    o["net_tx_bps"] = s.netTxBps;
    o["logical_cores"] = s.logicalCores;
    o["cpu_model"] = s.cpuModel;
    o["gpu_model"] = s.gpuModel;
    o["hostname"] = s.hostname;

    QJsonArray procs;
    for (const ProcessRecord &p : s.processes)
        procs.append(serializeProcessRecord(p));
    o["processes"] = procs;
    return o;
}

SystemSnapshot deserializeSystemSnapshot(const QJsonObject &o) {
    SystemSnapshot s;
    s.timestampMs = o.value("ts_ms").toInteger();
    s.cpuPercent = o.value("cpu_percent").toDouble();
    s.loadAvg1 = o.value("load_avg_1").toDouble();
    s.loadAvg5 = o.value("load_avg_5").toDouble();
    s.loadAvg15 = o.value("load_avg_15").toDouble();
    s.uptimeSec = o.value("uptime_sec").toInteger();
    s.memUsedBytes = o.value("mem_used_bytes").toInteger();
    s.memTotalBytes = o.value("mem_total_bytes").toInteger();
    s.memPercent = o.value("mem_percent").toDouble();
    s.swapUsedBytes = o.value("swap_used_bytes").toInteger();
    s.swapTotalBytes = o.value("swap_total_bytes").toInteger();
    s.gpuPercent = o.value("gpu_percent").toDouble(-1.0);
    s.gpuVramUsedBytes = o.value("gpu_vram_used_bytes").toInteger();
    s.gpuVramTotalBytes = o.value("gpu_vram_total_bytes").toInteger();
    s.gpuTempC = o.value("gpu_temp_c").toDouble(-1.0);
    s.gpuWatts = o.value("gpu_watts").toDouble(-1.0);
    s.cpuTempC = o.value("cpu_temp_c").toDouble(-1.0);
    s.nvmeTempC = o.value("nvme_temp_c").toDouble(-1.0);
    s.diskReadBps = o.value("disk_read_bps").toDouble();
    s.diskWriteBps = o.value("disk_write_bps").toDouble();
    s.netRxBps = o.value("net_rx_bps").toDouble();
    s.netTxBps = o.value("net_tx_bps").toDouble();
    s.logicalCores = std::max(1, o.value("logical_cores").toInt(1));
    s.cpuModel = o.value("cpu_model").toString();
    s.gpuModel = o.value("gpu_model").toString();
    s.hostname = o.value("hostname").toString();

    const QJsonArray procs = o.value("processes").toArray();
    s.processes.reserve(procs.size());
    for (const QJsonValue &v : procs)
        s.processes.append(deserializeProcessRecord(v.toObject()));
    return s;
}

} // namespace

namespace Bridge {

bool isValidHostName(const QString &host) {
    static const QRegularExpression kSafeHost("^[A-Za-z0-9][A-Za-z0-9._-]{0,62}$");
    return kSafeHost.match(host).hasMatch();
}

QStringList loadConfiguredRemoteHosts() {
    const QString cfgDir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + QStringLiteral("/argus");
    const QString cfgPath = cfgDir + QStringLiteral("/hosts.json");
    const QString localHost = QSysInfo::machineHostName().trimmed().toLower();

    QStringList hosts;
    QFile file(cfgPath);
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonArray arr = QJsonDocument::fromJson(file.readAll()).array();
        for (const QJsonValue &v : arr) {
            const QString h = v.toString().trimmed();
            if (isValidHostName(h) && h.toLower() != localHost && !hosts.contains(h))
                hosts.append(h);
        }
        return hosts;
    }
    return hosts;
}

bool saveConfiguredRemoteHosts(const QStringList &hosts, QString *errorOut) {
    const QString cfgDir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + QStringLiteral("/argus");
    if (!QDir().mkpath(cfgDir)) {
        if (errorOut)
            *errorOut = QStringLiteral("Failed to create ~/.config/argus.");
        return false;
    }

    const QString localHost = QSysInfo::machineHostName().trimmed().toLower();
    QJsonArray arr;
    QStringList seen;
    for (const QString &raw : hosts) {
        const QString h = raw.trimmed();
        if (isValidHostName(h) && h.toLower() != localHost && !seen.contains(h.toLower())) {
            seen.append(h.toLower());
            arr.append(h);
        }
    }

    QSaveFile save(cfgDir + QStringLiteral("/hosts.json"));
    save.setDirectWriteFallback(false);
    if (!save.open(QIODevice::WriteOnly)) {
        if (errorOut)
            *errorOut = save.errorString();
        return false;
    }
    const QByteArray bytes = QJsonDocument(arr).toJson(QJsonDocument::Compact) + '\n';
    if (save.write(bytes) != bytes.size() || !save.commit()) {
        if (errorOut)
            *errorOut = save.errorString();
        return false;
    }
    return true;
}

QJsonObject buildLocalPayloadJson(SystemProbe *probe,
                                  FlightStore &store,
                                  int rangeIndex,
                                  int metricIndex,
                                  bool timeTravel,
                                  qint64 scrubTsMs,
                                  bool includeLive,
                                  int overlayMetricIndex) {
    QJsonObject root;
    root["ok"] = true;
    root["host"] = QSysInfo::machineHostName();

    SystemSnapshot live;
    if (includeLive && probe) {
        live = probe->sample();
        root["has_live"] = true;
        root["live"] = serializeSystemSnapshot(live);
        if (!live.hostname.isEmpty())
            root["host"] = live.hostname;
    } else {
        root["has_live"] = false;
    }

    const qint64 newestDb = store.isOpen() ? store.newestTimestampMs() : 0;
    const qint64 bestRecorded = std::max(live.timestampMs, newestDb);
    const qint64 anchorNow = (bestRecorded > 0) ? bestRecorded : QDateTime::currentMSecsSinceEpoch();
    const qint64 spanMs = Backend::rangeDurationMs(rangeIndex);
    const qint64 windowEndMs = anchorNow;
    const qint64 windowStartMs = anchorNow - spanMs;
    const qint64 clampedScrub = timeTravel ? std::clamp(scrubTsMs, windowStartMs, windowEndMs) : 0;

    root["time_travel"] = timeTravel;
    root["window_start_ms"] = windowStartMs;
    root["window_end_ms"] = windowEndMs;
    root["scrubbed_ts_ms"] = clampedScrub;

    const auto metric = static_cast<MetricKind>(std::clamp(metricIndex, 0, 5));
    if (store.isOpen()) {
        root["recording_active"] = store.holdsWriterLock() || store.isExternalRecorderActive();
        root["sample_count"] = store.sampleCount();
        root["db_size_bytes"] = store.databaseSizeBytes();
        root["oldest_ts_ms"] = store.oldestTimestampMs();

        QJsonArray tlArr;
        for (const TimelinePoint &pt : store.queryTimeline(windowStartMs, windowEndMs, metric, 200)) {
            QJsonObject o;
            o["ts_ms"] = pt.timestampMs;
            o["avg"] = pt.avgValue;
            o["peak"] = pt.peakValue;
            o["sec"] = pt.secondaryValue;
            tlArr.append(o);
        }
        root["timeline"] = tlArr;

        root["overlay_metric_idx"] = overlayMetricIndex;
        if (overlayMetricIndex >= 0 && overlayMetricIndex <= 5 && overlayMetricIndex != metricIndex) {
            QJsonArray ovArr;
            for (const TimelinePoint &pt : store.queryTimeline(
                     windowStartMs, windowEndMs, static_cast<MetricKind>(overlayMetricIndex), 200)) {
                QJsonObject o;
                o["ts_ms"] = pt.timestampMs;
                o["avg"] = pt.avgValue;
                o["peak"] = pt.peakValue;
                ovArr.append(o);
            }
            root["overlay_timeline"] = ovArr;
        }

        const MultiMetricSparklines sparks = store.queryMiniSparklines(windowStartMs, windowEndMs, 30);
        QJsonArray sparkOuter;
        for (int m = 0; m < 6; ++m) {
            QJsonArray seriesArr;
            for (double v : sparks.series[m])
                seriesArr.append(v);
            sparkOuter.append(seriesArr);
        }
        root["sparklines"] = sparkOuter;

        QJsonArray evArr;
        for (const TimelineEvent &ev : store.queryEvents(windowStartMs, windowEndMs, 64)) {
            evArr.append(QJsonObject{
                {"id", ev.id},
                {"ts_ms", ev.timestampMs},
                {"kind", ev.kind},
                {"label", ev.label},
            });
        }
        root["events"] = evArr;

        if (!timeTravel) {
            QHash<int, qint64> byPid;
            QHash<QString, qint64> byName;
            store.queryProcessMemoryBaseline(anchorNow - 10 * 60 * 1000LL, 5 * 60 * 1000LL, &byPid, &byName);
            QJsonObject pidObj;
            for (auto it = byPid.cbegin(); it != byPid.cend(); ++it)
                pidObj[QString::number(it.key())] = it.value();
            QJsonObject nameObj;
            for (auto it = byName.cbegin(); it != byName.cend(); ++it)
                nameObj[it.key()] = it.value();
            root["mem_baseline_pid"] = pidObj;
            root["mem_baseline_name"] = nameObj;
        }

        QJsonArray spArr;
        for (const SpikeEvent &ev : store.queryTopSpikes(windowStartMs, windowEndMs, metric, 4)) {
            QJsonObject o;
            o["ts_ms"] = ev.timestampMs;
            o["peak_value"] = ev.peakValue;
            o["culprit_name"] = ev.culpritName;
            o["culprit_cmdline"] = ev.culpritCmdline;
            o["culprit_pid"] = ev.culpritPid;
            o["culprit_cpu"] = ev.culpritCpuPercent;
            o["culprit_rss"] = ev.culpritRssBytes;
            spArr.append(o);
        }
        root["spikes"] = spArr;

        if (timeTravel) {
            const HistoricalSnapshot hs = store.querySnapshotAt(clampedScrub, std::max<qint64>(300000, spanMs));
            QJsonObject ho;
            ho["found"] = hs.found;
            ho["ts_ms"] = hs.timestampMs;
            ho["cpu_percent"] = hs.cpuPercent;
            ho["cpu_peak"] = hs.cpuPeak;
            ho["mem_percent"] = hs.memPercent;
            ho["mem_peak"] = hs.memPeak;
            ho["mem_used_bytes"] = hs.memUsedBytes;
            ho["mem_total_bytes"] = hs.memTotalBytes;
            ho["gpu_percent"] = hs.gpuPercent;
            ho["gpu_peak"] = hs.gpuPeak;
            ho["disk_read_bps"] = hs.diskReadBps;
            ho["disk_write_bps"] = hs.diskWriteBps;
            ho["net_rx_bps"] = hs.netRxBps;
            ho["net_tx_bps"] = hs.netTxBps;
            ho["cpu_temp_c"] = hs.cpuTempC;
            ho["gpu_temp_c"] = hs.gpuTempC;
            ho["gpu_watts"] = hs.gpuWatts;

            QJsonArray hProcs;
            for (const HistoricalProcess &hp : hs.processes) {
                QJsonObject po;
                po["pid"] = hp.pid;
                po["name"] = hp.name;
                po["cmdline"] = hp.cmdline;
                po["state"] = hp.state;
                po["cpu_percent"] = hp.cpuPercent;
                po["rss_bytes"] = hp.rssBytes;
                po["io_bps"] = hp.ioBytesPerSec;
                po["threads"] = hp.threads;
                hProcs.append(po);
            }
            ho["processes"] = hProcs;
            root["historical"] = ho;
        }
    }

    return root;
}

BridgePayload parsePayloadJson(const QJsonObject &root) {
    BridgePayload out;
    out.ok = root.value("ok").toBool(false);
    out.error = root.value("error").toString();
    out.host = root.value("host").toString();
    out.hasLiveSnapshot = root.value("has_live").toBool(false);
    if (out.hasLiveSnapshot)
        out.liveSnapshot = deserializeSystemSnapshot(root.value("live").toObject());

    out.timeTravel = root.value("time_travel").toBool(false);
    out.windowStartMs = root.value("window_start_ms").toInteger();
    out.windowEndMs = root.value("window_end_ms").toInteger();
    out.scrubbedTsMs = root.value("scrubbed_ts_ms").toInteger();
    out.recordingActive = root.value("recording_active").toBool(false);
    out.sampleCount = root.value("sample_count").toInteger();
    out.dbSizeBytes = root.value("db_size_bytes").toInteger();
    out.oldestTsMs = root.value("oldest_ts_ms").toInteger();

    for (const QJsonValue &v : root.value("timeline").toArray()) {
        const QJsonObject o = v.toObject();
        TimelinePoint pt;
        pt.timestampMs = o.value("ts_ms").toInteger();
        pt.avgValue = o.value("avg").toDouble();
        pt.peakValue = o.value("peak").toDouble();
        pt.secondaryValue = o.value("sec").toDouble();
        out.timeline.append(pt);
    }

    out.overlayMetricIndex = root.value("overlay_metric_idx").toInt(-1);
    for (const QJsonValue &v : root.value("overlay_timeline").toArray()) {
        const QJsonObject o = v.toObject();
        TimelinePoint pt;
        pt.timestampMs = o.value("ts_ms").toInteger();
        pt.avgValue = o.value("avg").toDouble();
        pt.peakValue = o.value("peak").toDouble();
        out.overlayTimeline.append(pt);
    }

    const QJsonArray sparkOuter = root.value("sparklines").toArray();
    for (int m = 0; m < std::min<int>(6, sparkOuter.size()); ++m) {
        for (const QJsonValue &sv : sparkOuter[m].toArray())
            out.sparklines.series[m].append(sv.toDouble());
    }

    for (const QJsonValue &v : root.value("events").toArray()) {
        const QJsonObject o = v.toObject();
        TimelineEvent ev;
        ev.id = o.value("id").toInteger();
        ev.timestampMs = o.value("ts_ms").toInteger();
        ev.kind = o.value("kind").toString();
        ev.label = o.value("label").toString();
        out.events.append(ev);
    }

    const QJsonObject pidBase = root.value("mem_baseline_pid").toObject();
    for (auto it = pidBase.begin(); it != pidBase.end(); ++it) {
        const int pid = it.key().toInt();
        if (pid > 0)
            out.baselineRssByPid.insert(pid, it.value().toInteger());
    }
    const QJsonObject nameBase = root.value("mem_baseline_name").toObject();
    for (auto it = nameBase.begin(); it != nameBase.end(); ++it)
        out.baselineRssByName.insert(it.key(), it.value().toInteger());

    for (const QJsonValue &v : root.value("spikes").toArray()) {
        const QJsonObject o = v.toObject();
        SpikeEvent ev;
        ev.timestampMs = o.value("ts_ms").toInteger();
        ev.peakValue = o.value("peak_value").toDouble();
        ev.culpritName = o.value("culprit_name").toString();
        ev.culpritCmdline = o.value("culprit_cmdline").toString();
        ev.culpritPid = o.value("culprit_pid").toInt();
        ev.culpritCpuPercent = o.value("culprit_cpu").toDouble();
        ev.culpritRssBytes = o.value("culprit_rss").toInteger();
        out.spikes.append(ev);
    }

    if (root.contains("historical")) {
        const QJsonObject ho = root.value("historical").toObject();
        out.historicalSnapshot.found = ho.value("found").toBool(false);
        out.historicalSnapshot.timestampMs = ho.value("ts_ms").toInteger();
        out.historicalSnapshot.cpuPercent = ho.value("cpu_percent").toDouble();
        out.historicalSnapshot.cpuPeak = ho.value("cpu_peak").toDouble();
        out.historicalSnapshot.memPercent = ho.value("mem_percent").toDouble();
        out.historicalSnapshot.memPeak = ho.value("mem_peak").toDouble();
        out.historicalSnapshot.memUsedBytes = ho.value("mem_used_bytes").toInteger();
        out.historicalSnapshot.memTotalBytes = ho.value("mem_total_bytes").toInteger();
        out.historicalSnapshot.gpuPercent = ho.value("gpu_percent").toDouble();
        out.historicalSnapshot.gpuPeak = ho.value("gpu_peak").toDouble();
        out.historicalSnapshot.diskReadBps = ho.value("disk_read_bps").toDouble();
        out.historicalSnapshot.diskWriteBps = ho.value("disk_write_bps").toDouble();
        out.historicalSnapshot.netRxBps = ho.value("net_rx_bps").toDouble();
        out.historicalSnapshot.netTxBps = ho.value("net_tx_bps").toDouble();
        out.historicalSnapshot.cpuTempC = ho.value("cpu_temp_c").toDouble(-1.0);
        out.historicalSnapshot.gpuTempC = ho.value("gpu_temp_c").toDouble(-1.0);
        out.historicalSnapshot.gpuWatts = ho.value("gpu_watts").toDouble(-1.0);

        for (const QJsonValue &v : ho.value("processes").toArray()) {
            const QJsonObject po = v.toObject();
            HistoricalProcess hp;
            hp.pid = po.value("pid").toInt();
            hp.name = po.value("name").toString();
            hp.cmdline = po.value("cmdline").toString();
            hp.state = po.value("state").toString();
            hp.cpuPercent = po.value("cpu_percent").toDouble();
            hp.rssBytes = po.value("rss_bytes").toInteger();
            hp.ioBytesPerSec = po.value("io_bps").toDouble();
            hp.threads = std::max(1, po.value("threads").toInt(1));
            out.historicalSnapshot.processes.append(hp);
        }
    }

    return out;
}

bool runRemoteBridgeSsh(const QString &host,
                        const QStringList &bridgeArgs,
                        int timeoutMs,
                        QJsonObject *jsonOut,
                        QString *errorOut) {
    if (!isValidHostName(host)) {
        if (errorOut)
            *errorOut = QStringLiteral("Invalid remote hostname: %1").arg(host);
        return false;
    }

    // Validate that every remote bridge token contains strictly safe characters.
    static const QRegularExpression kSafeArg("^[A-Za-z0-9._=-]+$");
    for (const QString &arg : bridgeArgs) {
        if (!kSafeArg.match(arg).hasMatch()) {
            if (errorOut)
                *errorOut = QStringLiteral("Rejected unsafe remote bridge argument.");
            return false;
        }
    }

    const QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation)
        + QStringLiteral("/argus");
    QDir().mkpath(cacheDir);
    QFile::setPermissions(cacheDir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

    QStringList sshArgs{
        QStringLiteral("-o"), QStringLiteral("BatchMode=yes"),
        QStringLiteral("-o"), QStringLiteral("ConnectTimeout=4"),
        QStringLiteral("-o"), QStringLiteral("ControlMaster=auto"),
        QStringLiteral("-o"), QStringLiteral("ControlPersist=120"),
        QStringLiteral("-o"), QStringLiteral("ControlPath=") + cacheDir + QStringLiteral("/cm-%C"),
        QStringLiteral("--"),
        host,
        QStringLiteral("$HOME/.local/bin/argus"),
    };
    sshArgs.append(bridgeArgs);

    QProcess proc;
    proc.start(QStringLiteral("ssh"), sshArgs);
    if (!proc.waitForFinished(timeoutMs)) {
        proc.kill();
        proc.waitForFinished(300);
        if (errorOut)
            *errorOut = QStringLiteral("Timed out reaching %1 over SSH/Tailscale.").arg(host);
        return false;
    }

    const QByteArray rawOut = proc.readAllStandardOutput().trimmed();
    const QByteArray rawErr = proc.readAllStandardError().trimmed();
    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        if (errorOut) {
            const QString msg = QString::fromUtf8(rawErr.isEmpty() ? rawOut : rawErr);
            *errorOut = QStringLiteral("%1: %2").arg(host, msg.isEmpty() ? QStringLiteral("SSH failed") : msg);
        }
        return false;
    }

    QJsonParseError parseErr{};
    const QJsonDocument doc = QJsonDocument::fromJson(rawOut, &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut)
            *errorOut = QStringLiteral("%1 returned invalid JSON.").arg(host);
        return false;
    }

    if (jsonOut)
        *jsonOut = doc.object();
    return true;
}

BridgePayload fetchRemoteFrame(const QString &host,
                               int rangeIndex,
                               int metricIndex,
                               bool timeTravel,
                               qint64 scrubTsMs,
                               bool includeLive,
                               int timeoutMs,
                               int overlayMetricIndex) {
    QStringList args{
        QStringLiteral("bridge"),
        QStringLiteral("--json"),
        QStringLiteral("--range-idx"), QString::number(std::clamp(rangeIndex, 0, 6)),
        QStringLiteral("--metric-idx"), QString::number(std::clamp(metricIndex, 0, 5)),
        QStringLiteral("--time-travel"), timeTravel ? QStringLiteral("1") : QStringLiteral("0"),
        QStringLiteral("--scrub-ts"), QString::number(std::max<qint64>(0, scrubTsMs)),
        QStringLiteral("--include-live"), includeLive ? QStringLiteral("1") : QStringLiteral("0"),
    };
    if (overlayMetricIndex >= 0 && overlayMetricIndex <= 5)
        args << QStringLiteral("--overlay-idx") << QString::number(overlayMetricIndex);

    QJsonObject obj;
    QString err;
    if (!runRemoteBridgeSsh(host, args, timeoutMs, &obj, &err)) {
        BridgePayload failed;
        failed.ok = false;
        failed.host = host;
        failed.error = err;
        return failed;
    }
    return parsePayloadJson(obj);
}

HostSummary fetchRemoteHostSummary(const QString &host, int timeoutMs) {
    HostSummary sum;
    sum.host = host;
    QJsonObject obj;
    QString err;
    if (!runRemoteBridgeSsh(host,
                            {QStringLiteral("bridge"), QStringLiteral("--json"),
                             QStringLiteral("--summary-only"), QStringLiteral("1")},
                            timeoutMs, &obj, &err)
        || !obj.value("ok").toBool()) {
        return sum;
    }
    sum.ok = true;
    sum.cpuPercent = obj.value("cpu_percent").toDouble();
    sum.memPercent = obj.value("mem_percent").toDouble();
    sum.gpuPercent = obj.value("gpu_percent").toDouble(-1.0);
    return sum;
}

} // namespace Bridge
