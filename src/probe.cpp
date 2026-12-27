#include "probe.h"
#include "flightstore.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSysInfo>
#include <QThread>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstring>
#include <pwd.h>
#include <sys/resource.h>
#include <unistd.h>

namespace {

QByteArray readSmallFile(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

bool readDoubleFile(const QString &path, double scale, double *out) {
    if (path.isEmpty())
        return false;
    const QByteArray raw = readSmallFile(path).trimmed();
    if (raw.isEmpty())
        return false;
    bool ok = false;
    const double val = raw.toDouble(&ok);
    if (!ok)
        return false;
    *out = val * scale;
    return true;
}

bool readInt64File(const QString &path, qint64 *out) {
    if (path.isEmpty())
        return false;
    const QByteArray raw = readSmallFile(path).trimmed();
    if (raw.isEmpty())
        return false;
    bool ok = false;
    const qint64 val = raw.toLongLong(&ok);
    if (!ok)
        return false;
    *out = val;
    return true;
}

bool isPhysicalNetInterface(const QString &iface) {
    if (iface == "lo")
        return false;
    if (iface.startsWith("veth") || iface.startsWith("docker") || iface.startsWith("br-")
        || iface.startsWith("virbr"))
        return false;
    return true;
}

void parseListeningSocketTable(const QString &path, bool udp, bool ipv6, QHash<quint64, QString> *inodeToPort) {
    const QByteArray data = readSmallFile(path);
    if (data.isEmpty())
        return;
    const QList<QByteArray> lines = data.split('\n');
    for (int i = 1; i < lines.size(); ++i) {
        const QList<QByteArray> cols = lines[i].simplified().split(' ');
        if (cols.size() < 10)
            continue;
        // TCP LISTEN is 0A; UDP bound sockets use 07.
        const QByteArray state = cols[3];
        if (!udp && state != "0A")
            continue;
        if (udp && state != "07")
            continue;
        const QList<QByteArray> addrParts = cols[1].split(':');
        if (addrParts.size() != 2)
            continue;
        bool portOk = false;
        const uint port = addrParts[1].toUInt(&portOk, 16);
        bool inodeOk = false;
        const quint64 inode = cols[9].toULongLong(&inodeOk);
        if (!portOk || !inodeOk || inode == 0 || port == 0)
            continue;
        const QString proto = udp ? (ipv6 ? "UDP6" : "UDP") : (ipv6 ? "TCP6" : "TCP");
        inodeToPort->insert(inode, QString("%1 :%2").arg(proto).arg(port));
    }
}

} // namespace

bool LinuxSystemProbe::parseProcPidStat(const QByteArray &line, ParsedPidStat *out) {
    if (!out)
        return false;
    const int firstParen = line.indexOf('(');
    const int lastParen = line.lastIndexOf(')');
    if (firstParen <= 0 || lastParen <= firstParen || lastParen + 2 >= line.size())
        return false;

    bool pidOk = false;
    const int pid = line.left(firstParen).trimmed().toInt(&pidOk);
    if (!pidOk || pid <= 0)
        return false;

    const QString comm = QString::fromUtf8(line.mid(firstParen + 1, lastParen - firstParen - 1));
    const QList<QByteArray> rest = line.mid(lastParen + 2).simplified().split(' ');
    // Field 24 (rss) is index 21 after field 3 (state).
    if (rest.size() < 22)
        return false;

    out->pid = pid;
    out->comm = comm;
    out->state = QString::fromLatin1(rest[0]);
    out->ppid = rest[1].toInt();
    out->utimeTicks = rest[11].toULongLong();
    out->stimeTicks = rest[12].toULongLong();
    out->niceValue = rest[16].toInt();
    out->threads = std::max(1, rest[17].toInt());
    out->startTimeTicks = rest[19].toULongLong();
    out->rssPages = rest[21].toLongLong();
    return true;
}

namespace {

QString unescapeSystemdToken(const QString &input) {
    QByteArray out;
    const QByteArray utf8 = input.toUtf8();
    out.reserve(utf8.size());
    for (int i = 0; i < utf8.size(); ++i) {
        if (utf8[i] == '\\' && i + 3 < utf8.size() && utf8[i + 1] == 'x') {
            bool ok = false;
            const uint byteVal = utf8.mid(i + 2, 2).toUInt(&ok, 16);
            if (ok && byteVal >= 0x20 && byteVal <= 0x7e) {
                out.append(static_cast<char>(byteVal));
                i += 3;
                continue;
            }
        }
        out.append(utf8[i]);
    }
    return QString::fromUtf8(out);
}

} // namespace

bool LinuxSystemProbe::isSafeSystemdUnitName(const QString &unit) {
    if (unit.isEmpty() || unit.size() > 160 || unit.startsWith('-'))
        return false;
    if (!unit.endsWith(QStringLiteral(".service")) && !unit.endsWith(QStringLiteral(".scope")))
        return false;
    static const QRegularExpression kSafeUnit(QStringLiteral("^[A-Za-z0-9_.@:\\\\-]+$"));
    return kSafeUnit.match(unit).hasMatch();
}

bool LinuxSystemProbe::parseProcCgroup(const QByteArray &raw, QString *unitOut, bool *isUserUnitOut) {
    if (unitOut)
        unitOut->clear();
    if (isUserUnitOut)
        *isUserUnitOut = false;
    if (raw.isEmpty())
        return false;

    QString cgPath;
    for (const QByteArray &line : raw.split('\n')) {
        const QByteArray trimmed = line.trimmed();
        if (trimmed.isEmpty())
            continue;
        if (trimmed.startsWith("0::")) {
            cgPath = QString::fromUtf8(trimmed.mid(3));
            break;
        }
        const int lastColon = trimmed.lastIndexOf(':');
        if (lastColon >= 0 && cgPath.isEmpty())
            cgPath = QString::fromUtf8(trimmed.mid(lastColon + 1));
    }
    if (cgPath.isEmpty())
        return false;

    const bool userHierarchy = cgPath.contains(QStringLiteral("/user@"));
    static const QRegularExpression kUserManagerRe(QStringLiteral("^user@\\d+\\.service$"));
    static const QRegularExpression kSessionScopeRe(QStringLiteral("^session-\\d+\\.scope$"));

    const QStringList parts = cgPath.split('/', Qt::SkipEmptyParts);
    for (int i = parts.size() - 1; i >= 0; --i) {
        const QString &seg = parts[i];
        if (!seg.endsWith(QStringLiteral(".service")) && !seg.endsWith(QStringLiteral(".scope")))
            continue;
        if (seg == QStringLiteral("init.scope")
            || kUserManagerRe.match(seg).hasMatch()
            || kSessionScopeRe.match(seg).hasMatch()) {
            continue;
        }
        if (!isSafeSystemdUnitName(seg))
            continue;
        if (unitOut)
            *unitOut = seg;
        if (isUserUnitOut)
            *isUserUnitOut = userHierarchy;
        return true;
    }
    return false;
}

qint64 LinuxSystemProbe::parseSmapsRollupPssBytes(const QByteArray &raw) {
    if (raw.isEmpty())
        return 0;
    for (const QByteArray &line : raw.split('\n')) {
        if (line.startsWith("Pss:")) {
            const QList<QByteArray> parts = line.mid(4).simplified().split(' ');
            if (!parts.isEmpty()) {
                bool ok = false;
                const qint64 kb = parts[0].toLongLong(&ok);
                if (ok && kb > 0)
                    return kb * 1024LL;
            }
            break;
        }
    }
    return 0;
}

QString LinuxSystemProbe::deriveAppGroupName(const QString &procName, const QString &systemdUnit) {
    const QString fallback = procName.trimmed().isEmpty() ? QStringLiteral("system") : procName.trimmed();
    if (systemdUnit.isEmpty())
        return fallback;

    QString clean = unescapeSystemdToken(systemdUnit.trimmed());
    if (clean.endsWith(QStringLiteral(".service"))) {
        if (clean.startsWith(QStringLiteral("dbus-")))
            return fallback;
        return clean;
    }

    if (clean.endsWith(QStringLiteral(".scope"))) {
        clean.chop(6);
        if (clean.startsWith(QStringLiteral("app-")))
            clean = clean.mid(4);
        static const QStringList kPrefixes{
            QStringLiteral("Hyprland-"), QStringLiteral("wayland-"),
            QStringLiteral("gnome-"), QStringLiteral("flatpak-"),
            QStringLiteral("com.google."), QStringLiteral("org.mozilla."),
            QStringLiteral("org.gnome."), QStringLiteral("org.kde.")
        };
        for (const QString &pfx : kPrefixes) {
            if (clean.startsWith(pfx, Qt::CaseInsensitive)) {
                clean = clean.mid(pfx.size());
                break;
            }
        }
        static const QRegularExpression kTrailingInstance(
            QStringLiteral("-(?:[0-9a-fA-F]{6,32}|[0-9]{2,10})$"));
        clean.remove(kTrailingInstance);

        if (clean.compare(QStringLiteral("google-chrome-stable"), Qt::CaseInsensitive) == 0
            || clean.compare(QStringLiteral("chrome"), Qt::CaseInsensitive) == 0) {
            return QStringLiteral("chrome");
        }
        return clean.isEmpty() ? fallback : clean;
    }

    return fallback;
}

LinuxSystemProbe::LinuxSystemProbe() {
    const long ps = ::sysconf(_SC_PAGESIZE);
    if (ps > 0)
        m_pageSize = ps;
    const long ct = ::sysconf(_SC_CLK_TCK);
    if (ct > 0)
        m_clkTck = ct;
    const long cores = ::sysconf(_SC_NPROCESSORS_ONLN);
    if (cores > 0)
        m_logicalCores = static_cast<int>(cores);

    discoverStaticHardware();
}

void LinuxSystemProbe::discoverStaticHardware() {
    m_hostname = QSysInfo::machineHostName();

    // CPU model name from /proc/cpuinfo.
    const QList<QByteArray> cpuLines = readSmallFile("/proc/cpuinfo").split('\n');
    for (const QByteArray &line : cpuLines) {
        if (line.startsWith("model name")) {
            const int colon = line.indexOf(':');
            if (colon >= 0) {
                m_cpuModel = QString::fromUtf8(line.mid(colon + 1)).trimmed();
                break;
            }
        }
    }
    if (m_cpuModel.isEmpty())
        m_cpuModel = QSysInfo::currentCpuArchitecture();

    // Whole physical block devices only, so partitions never double-count I/O.
    for (const QString &entry : QDir("/sys/block").entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (entry.startsWith("loop") || entry.startsWith("ram") || entry.startsWith("zram")
            || entry.startsWith("dm-"))
            continue;
        m_wholeBlockDevices.insert(entry);
    }

    // Hardware monitors: CPU package temperature, NVMe temperature, and GPU sensors.
    const QDir hwmonRoot("/sys/class/hwmon");
    for (const QString &dirName : hwmonRoot.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString base = hwmonRoot.filePath(dirName);
        const QString chip = QString::fromUtf8(readSmallFile(base + "/name")).trimmed();
        const QString temp1 = base + "/temp1_input";

        if ((chip == "k10temp" || chip == "coretemp" || chip == "zenpower" || chip == "cpu_thermal")
            && QFileInfo::exists(temp1)) {
            m_cpuTempPath = temp1;
        } else if (m_cpuTempPath.isEmpty() && chip == "acpitz" && QFileInfo::exists(temp1)) {
            m_cpuTempPath = temp1;
        } else if (chip == "nvme" && m_nvmeTempPath.isEmpty() && QFileInfo::exists(temp1)) {
            m_nvmeTempPath = temp1;
        } else if (chip == "amdgpu") {
            if (m_gpuTempPath.isEmpty() && QFileInfo::exists(temp1))
                m_gpuTempPath = temp1;
            if (m_gpuPowerPath.isEmpty() && QFileInfo::exists(base + "/power1_average"))
                m_gpuPowerPath = base + "/power1_average";
            else if (m_gpuPowerPath.isEmpty() && QFileInfo::exists(base + "/power1_input"))
                m_gpuPowerPath = base + "/power1_input";
        }
    }

    // DRM GPU busy percentage and VRAM counters.
    const QDir drmRoot("/sys/class/drm");
    for (const QString &card : drmRoot.entryList({"card[0-9]*"}, QDir::Dirs)) {
        if (card.contains('-'))
            continue;
        const QString devDir = drmRoot.filePath(card + "/device");
        if (QFileInfo::exists(devDir + "/gpu_busy_percent")) {
            m_gpuBusyPath = devDir + "/gpu_busy_percent";
            if (QFileInfo::exists(devDir + "/mem_info_vram_used"))
                m_gpuVramUsedPath = devDir + "/mem_info_vram_used";
            if (QFileInfo::exists(devDir + "/mem_info_vram_total"))
                m_gpuVramTotalPath = devDir + "/mem_info_vram_total";
            const QString productName = QString::fromUtf8(readSmallFile(devDir + "/product_name")).trimmed();
            m_gpuModel = productName.isEmpty() ? QStringLiteral("AMD Radeon / DRM GPU") : productName;
            break;
        }
    }
}

QString LinuxSystemProbe::resolveUsername(quint32 uid) {
    auto it = m_userCache.constFind(uid);
    if (it != m_userCache.cend())
        return it.value();
    QString resolved = QString::number(uid);
    if (struct passwd *pw = ::getpwuid(uid)) {
        if (pw->pw_name && pw->pw_name[0] != '\0')
            resolved = QString::fromUtf8(pw->pw_name);
    }
    m_userCache.insert(uid, resolved);
    return resolved;
}

SystemSnapshot LinuxSystemProbe::sample() {
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (!m_initialized) {
        // Prime baseline counters so even a single-shot CLI `argus status` reports real CPU and I/O deltas.
        collectOnce(nowMs);
        QThread::msleep(45);
        return collectOnce(QDateTime::currentMSecsSinceEpoch());
    }
    return collectOnce(nowMs);
}

SystemSnapshot LinuxSystemProbe::collectOnce(qint64 nowMs) {
    SystemSnapshot snap;
    snap.timestampMs = nowMs;
    snap.logicalCores = m_logicalCores;
    snap.cpuModel = m_cpuModel;
    snap.gpuModel = m_gpuModel;
    snap.hostname = m_hostname;

    const double dtSec = (m_initialized && nowMs > m_lastSampleMs)
        ? static_cast<double>(nowMs - m_lastSampleMs) / 1000.0
        : 0.0;

    // 1. System and per-core CPU ticks from /proc/stat.
    quint64 deltaTotalCpuTicks = 0;
    const QList<QByteArray> statLines = readSmallFile("/proc/stat").split('\n');
    QVector<CpuCounters> currentCores;
    for (const QByteArray &line : statLines) {
        if (!line.startsWith("cpu"))
            continue;
        const QList<QByteArray> parts = line.simplified().split(' ');
        if (parts.size() < 5)
            continue;
        quint64 vals[10] = {0};
        for (int i = 1; i < parts.size() && i <= 10; ++i)
            vals[i - 1] = parts[i].toULongLong();
        // idle + iowait are idle; user + nice + system + irq + softirq + steal are active.
        const quint64 idle = vals[3] + vals[4];
        const quint64 active = vals[0] + vals[1] + vals[2] + vals[5] + vals[6] + vals[7];
        const CpuCounters counters{active, active + idle};

        if (parts[0] == "cpu") {
            if (m_initialized && counters.total > m_prevTotalCpu.total) {
                deltaTotalCpuTicks = counters.total - m_prevTotalCpu.total;
                const quint64 deltaActive = (counters.active >= m_prevTotalCpu.active)
                    ? (counters.active - m_prevTotalCpu.active)
                    : 0;
                snap.cpuPercent = std::clamp(100.0 * static_cast<double>(deltaActive)
                                                 / static_cast<double>(deltaTotalCpuTicks),
                                             0.0, 100.0);
            }
            m_prevTotalCpu = counters;
        } else {
            currentCores.append(counters);
        }
    }
    if (!currentCores.isEmpty()) {
        snap.corePercents.resize(currentCores.size());
        for (int i = 0; i < currentCores.size(); ++i) {
            double pct = 0.0;
            if (m_initialized && i < m_prevCoreCpus.size()
                && currentCores[i].total > m_prevCoreCpus[i].total) {
                const quint64 dTotal = currentCores[i].total - m_prevCoreCpus[i].total;
                const quint64 dActive = (currentCores[i].active >= m_prevCoreCpus[i].active)
                    ? (currentCores[i].active - m_prevCoreCpus[i].active)
                    : 0;
                pct = std::clamp(100.0 * static_cast<double>(dActive) / static_cast<double>(dTotal), 0.0, 100.0);
            }
            snap.corePercents[i] = pct;
        }
        m_prevCoreCpus = currentCores;
        snap.logicalCores = static_cast<int>(currentCores.size());
    }

    // 2. Load average and uptime.
    const QList<QByteArray> loadParts = readSmallFile("/proc/loadavg").simplified().split(' ');
    if (loadParts.size() >= 3) {
        snap.loadAvg1 = loadParts[0].toDouble();
        snap.loadAvg5 = loadParts[1].toDouble();
        snap.loadAvg15 = loadParts[2].toDouble();
    }
    const QList<QByteArray> upParts = readSmallFile("/proc/uptime").simplified().split(' ');
    if (!upParts.isEmpty())
        snap.uptimeSec = static_cast<qint64>(upParts[0].toDouble());

    // 3. Memory and swap from /proc/meminfo.
    qint64 memTotalKb = 0, memAvailKb = 0, swapTotalKb = 0, swapFreeKb = 0;
    for (const QByteArray &line : readSmallFile("/proc/meminfo").split('\n')) {
        if (line.startsWith("MemTotal:"))
            memTotalKb = line.simplified().split(' ').value(1).toLongLong();
        else if (line.startsWith("MemAvailable:"))
            memAvailKb = line.simplified().split(' ').value(1).toLongLong();
        else if (line.startsWith("SwapTotal:"))
            swapTotalKb = line.simplified().split(' ').value(1).toLongLong();
        else if (line.startsWith("SwapFree:"))
            swapFreeKb = line.simplified().split(' ').value(1).toLongLong();
    }
    snap.memTotalBytes = memTotalKb * 1024;
    snap.memUsedBytes = std::max<qint64>(0, (memTotalKb - memAvailKb) * 1024);
    snap.memPercent = (snap.memTotalBytes > 0)
        ? std::clamp(100.0 * static_cast<double>(snap.memUsedBytes) / static_cast<double>(snap.memTotalBytes),
                     0.0, 100.0)
        : 0.0;
    snap.swapTotalBytes = swapTotalKb * 1024;
    snap.swapUsedBytes = std::max<qint64>(0, (swapTotalKb - swapFreeKb) * 1024);

    // 4. Physical disk read/write rates from /proc/diskstats.
    quint64 diskReadBytes = 0, diskWriteBytes = 0;
    for (const QByteArray &line : readSmallFile("/proc/diskstats").split('\n')) {
        const QList<QByteArray> cols = line.simplified().split(' ');
        if (cols.size() < 10)
            continue;
        const QString dev = QString::fromLatin1(cols[2]);
        if (!m_wholeBlockDevices.contains(dev))
            continue;
        // Field 3 of disk entry (cols[5]) is sectors read; field 7 (cols[9]) is sectors written (512 B each).
        diskReadBytes += cols[5].toULongLong() * 512ULL;
        diskWriteBytes += cols[9].toULongLong() * 512ULL;
    }
    if (m_initialized && dtSec > 0.005) {
        if (diskReadBytes >= m_prevDiskReadBytes)
            snap.diskReadBps = static_cast<double>(diskReadBytes - m_prevDiskReadBytes) / dtSec;
        if (diskWriteBytes >= m_prevDiskWriteBytes)
            snap.diskWriteBps = static_cast<double>(diskWriteBytes - m_prevDiskWriteBytes) / dtSec;
    }
    m_prevDiskReadBytes = diskReadBytes;
    m_prevDiskWriteBytes = diskWriteBytes;

    // 5. Network RX/TX rates from /proc/net/dev (excluding loopback and virtual container mirrors).
    quint64 netRxBytes = 0, netTxBytes = 0;
    const QList<QByteArray> netLines = readSmallFile("/proc/net/dev").split('\n');
    for (int i = 2; i < netLines.size(); ++i) {
        const int colon = netLines[i].indexOf(':');
        if (colon < 0)
            continue;
        const QString iface = QString::fromLatin1(netLines[i].left(colon)).trimmed();
        if (!isPhysicalNetInterface(iface))
            continue;
        const QList<QByteArray> cols = netLines[i].mid(colon + 1).simplified().split(' ');
        if (cols.size() < 9)
            continue;
        netRxBytes += cols[0].toULongLong();
        netTxBytes += cols[8].toULongLong();
    }
    if (m_initialized && dtSec > 0.005) {
        if (netRxBytes >= m_prevNetRxBytes)
            snap.netRxBps = static_cast<double>(netRxBytes - m_prevNetRxBytes) / dtSec;
        if (netTxBytes >= m_prevNetTxBytes)
            snap.netTxBps = static_cast<double>(netTxBytes - m_prevNetTxBytes) / dtSec;
    }
    m_prevNetRxBytes = netRxBytes;
    m_prevNetTxBytes = netTxBytes;

    // 6. Temperatures and GPU telemetry.
    readDoubleFile(m_cpuTempPath, 0.001, &snap.cpuTempC);
    readDoubleFile(m_nvmeTempPath, 0.001, &snap.nvmeTempC);
    if (readDoubleFile(m_gpuBusyPath, 1.0, &snap.gpuPercent))
        snap.gpuPercent = std::clamp(snap.gpuPercent, 0.0, 100.0);
    readInt64File(m_gpuVramUsedPath, &snap.gpuVramUsedBytes);
    readInt64File(m_gpuVramTotalPath, &snap.gpuVramTotalBytes);
    readDoubleFile(m_gpuTempPath, 0.001, &snap.gpuTempC);
    readDoubleFile(m_gpuPowerPath, 0.000001, &snap.gpuWatts);

    // 7. Per-process sweep across /proc/[pid] with (pid, starttime) wraparound protection.
    QHash<int, ProcPrevState> nextProcs;
    const QStringList pidDirs = QDir("/proc").entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    snap.processes.reserve(pidDirs.size());

    for (const QString &entry : pidDirs) {
        if (entry.isEmpty() || !entry[0].isDigit())
            continue;
        bool pidOk = false;
        const int pid = entry.toInt(&pidOk);
        if (!pidOk || pid <= 0)
            continue;

        const QString procBase = QStringLiteral("/proc/") + entry;
        ParsedPidStat parsed;
        if (!parseProcPidStat(readSmallFile(procBase + "/stat"), &parsed))
            continue;

        const quint64 totalTicks = parsed.utimeTicks + parsed.stimeTicks;
        const auto prevIt = m_prevProcs.constFind(pid);
        const bool sameInstance = (prevIt != m_prevProcs.cend()
                                   && prevIt->startTimeTicks == parsed.startTimeTicks);

        ProcessRecord rec;
        rec.pid = pid;
        rec.ppid = parsed.ppid;
        rec.name = parsed.comm;
        rec.state = parsed.state;
        rec.niceValue = parsed.niceValue;
        rec.threads = parsed.threads;
        rec.startTimeTicks = parsed.startTimeTicks;
        rec.rssBytes = std::max<qint64>(0, parsed.rssPages) * static_cast<qint64>(m_pageSize);

        if (sameInstance && m_initialized && totalTicks >= prevIt->cpuTicks) {
            const quint64 procDelta = totalTicks - prevIt->cpuTicks;
            if (deltaTotalCpuTicks > 0) {
                rec.cpuPercent = std::clamp(100.0 * static_cast<double>(procDelta)
                                                / static_cast<double>(deltaTotalCpuTicks),
                                            0.0, 100.0);
                rec.coreCpuPercent = rec.cpuPercent * static_cast<double>(std::max(1, snap.logicalCores));
            } else if (dtSec > 0.005) {
                rec.coreCpuPercent = 100.0 * (static_cast<double>(procDelta) / static_cast<double>(m_clkTck)) / dtSec;
                rec.cpuPercent = std::clamp(rec.coreCpuPercent / static_cast<double>(std::max(1, snap.logicalCores)),
                                            0.0, 100.0);
            }
        }

        //Opportunistic per-process I/O (readable for user-owned processes; gracefully skipped on EACCES).
        quint64 ioTotalBytes = 0;
        const QByteArray ioRaw = readSmallFile(procBase + "/io");
        if (!ioRaw.isEmpty()) {
            for (const QByteArray &ioLine : ioRaw.split('\n')) {
                if (ioLine.startsWith("read_bytes:"))
                    ioTotalBytes += ioLine.mid(11).trimmed().toULongLong();
                else if (ioLine.startsWith("write_bytes:") && !ioLine.startsWith("cancelled"))
                    ioTotalBytes += ioLine.mid(12).trimmed().toULongLong();
            }
            if (sameInstance && m_initialized && dtSec > 0.005 && ioTotalBytes >= prevIt->ioBytes)
                rec.ioBytesPerSec = static_cast<double>(ioTotalBytes - prevIt->ioBytes) / dtSec;
        }

        // Cache cmdline and UID across ticks for the same (pid, starttime) to minimize /proc opens.
        ProcPrevState nextState;
        nextState.startTimeTicks = parsed.startTimeTicks;
        nextState.cpuTicks = totalTicks;
        nextState.ioBytes = ioTotalBytes;
        nextState.sampleMs = nowMs;

        if (sameInstance && prevIt->uidKnown) {
            nextState.cmdline = prevIt->cmdline;
            nextState.systemdUnit = prevIt->systemdUnit;
            nextState.isUserUnit = prevIt->isUserUnit;
            nextState.uid = prevIt->uid;
            nextState.uidKnown = true;
        } else {
            QByteArray cmdRaw = readSmallFile(procBase + "/cmdline");
            cmdRaw.replace('\0', ' ');
            nextState.cmdline = QString::fromUtf8(cmdRaw).trimmed();
            if (nextState.cmdline.isEmpty())
                nextState.cmdline = QStringLiteral("[%1]").arg(rec.name);

            parseProcCgroup(readSmallFile(procBase + "/cgroup"),
                            &nextState.systemdUnit, &nextState.isUserUnit);

            QFileInfo dirInfo(procBase);
            nextState.uid = dirInfo.ownerId();
            nextState.uidKnown = true;
        }

        // Opportunistic Proportional Set Size (PSS) from smaps_rollup for non-trivial processes,
        // refreshed every ~4.5s so shared libraries aren't double-counted while keeping overhead tiny.
        if (rec.rssBytes >= 4LL * 1024 * 1024) {
            if (sameInstance && prevIt->pssBytes > 0 && (nowMs - prevIt->pssSampleMs) < 4500) {
                nextState.pssBytes = prevIt->pssBytes;
                nextState.pssSampleMs = prevIt->pssSampleMs;
            } else {
                const qint64 pss = parseSmapsRollupPssBytes(readSmallFile(procBase + "/smaps_rollup"));
                nextState.pssBytes = pss > 0 ? pss : rec.rssBytes;
                nextState.pssSampleMs = nowMs;
            }
        } else {
            nextState.pssBytes = rec.rssBytes;
            nextState.pssSampleMs = nowMs;
        }

        rec.pssBytes = nextState.pssBytes;
        rec.cmdline = nextState.cmdline;
        rec.systemdUnit = nextState.systemdUnit;
        rec.isUserUnit = nextState.isUserUnit;
        rec.uid = nextState.uid;
        rec.user = resolveUsername(rec.uid);

        nextProcs.insert(pid, nextState);
        snap.processes.append(rec);
    }

    m_prevProcs = std::move(nextProcs);
    m_lastSampleMs = nowMs;
    m_initialized = true;
    return snap;
}

QStringList LinuxSystemProbe::listeningPortsForPid(int pid) {
    if (pid <= 0)
        return {};
    QHash<quint64, QString> inodeToPort;
    parseListeningSocketTable("/proc/net/tcp", false, false, &inodeToPort);
    parseListeningSocketTable("/proc/net/tcp6", false, true, &inodeToPort);
    parseListeningSocketTable("/proc/net/udp", true, false, &inodeToPort);
    parseListeningSocketTable("/proc/net/udp6", true, true, &inodeToPort);
    if (inodeToPort.isEmpty())
        return {};

    QSet<QString> found;
    const QDir fdDir(QString("/proc/%1/fd").arg(pid));
    for (const QFileInfo &fdInfo : fdDir.entryInfoList(QDir::Files | QDir::System)) {
        const QString target = fdInfo.symLinkTarget();
        // QFileInfo::symLinkTarget resolves relative paths; readlink gives raw "socket:[12345]".
        char buf[128] = {0};
        const QByteArray encoded = QFile::encodeName(fdInfo.filePath());
        const ssize_t len = ::readlink(encoded.constData(), buf, sizeof(buf) - 1);
        const QByteArray link = (len > 0) ? QByteArray(buf, static_cast<int>(len)) : target.toUtf8();
        if (link.startsWith("socket:[") && link.endsWith(']')) {
            const quint64 inode = link.mid(8, link.size() - 9).toULongLong();
            if (inodeToPort.contains(inode))
                found.insert(inodeToPort.value(inode));
        }
    }
    QStringList sorted = found.values();
    sorted.sort();
    return sorted;
}

QVector<FileLockHolder> LinuxSystemProbe::findFileLocks(const QString &path) {
    QVector<FileLockHolder> holders;
    const QString cleaned = QFileInfo(path).canonicalFilePath().isEmpty()
        ? QDir::cleanPath(path)
        : QFileInfo(path).canonicalFilePath();
    if (cleaned.isEmpty())
        return holders;

    const bool isDirectory = QFileInfo(cleaned).isDir();
    const QString prefix = isDirectory && !cleaned.endsWith('/') ? (cleaned + '/') : cleaned;

    auto matches = [&](const QString &candidate) {
        if (candidate.isEmpty())
            return false;
        if (candidate == cleaned)
            return true;
        return isDirectory && candidate.startsWith(prefix);
    };

    const int selfPid = static_cast<int>(::getpid());
    for (const QString &entry : QDir("/proc").entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (entry.isEmpty() || !entry[0].isDigit())
            continue;
        const int pid = entry.toInt();
        if (pid <= 0 || pid == selfPid)
            continue;

        const QString procBase = QStringLiteral("/proc/") + entry;
        QString matchedTarget;
        QString matchedMode;

        const QString cwdTarget = QFileInfo(procBase + "/cwd").symLinkTarget();
        if (matches(cwdTarget)) {
            matchedTarget = cwdTarget;
            matchedMode = QStringLiteral("cwd");
        }

        if (matchedTarget.isEmpty()) {
            const QDir fdDir(procBase + "/fd");
            for (const QFileInfo &fdInfo : fdDir.entryInfoList(QDir::Files | QDir::System)) {
                const QString target = fdInfo.symLinkTarget();
                if (matches(target)) {
                    matchedTarget = target;
                    const bool r = fdInfo.isReadable();
                    const bool w = fdInfo.isWritable();
                    matchedMode = (r && w) ? QStringLiteral("rw") : (w ? QStringLiteral("write") : QStringLiteral("read"));
                    break;
                }
            }
        }

        if (!matchedTarget.isEmpty()) {
            FileLockHolder holder;
            holder.pid = pid;
            holder.name = QString::fromUtf8(readSmallFile(procBase + "/comm")).trimmed();
            holder.user = resolveUsername(QFileInfo(procBase).ownerId());
            holder.targetPath = matchedTarget;
            holder.mode = matchedMode;
            holders.append(holder);
        }
    }
    return holders;
}

bool LinuxSystemProbe::sendSignalToProcess(int pid, int signalNumber, QString *errorOut) {
    if (pid <= 1) {
        if (errorOut)
            *errorOut = QStringLiteral("Refusing to signal PID 1 or invalid process.");
        return false;
    }
    if (::kill(pid, signalNumber) == 0)
        return true;
    if (errorOut)
        *errorOut = QString::fromLocal8Bit(std::strerror(errno));
    return false;
}

bool LinuxSystemProbe::setProcessNice(int pid, int niceValue, QString *errorOut) {
    if (pid <= 1) {
        if (errorOut)
            *errorOut = QStringLiteral("Refusing to renice PID 1 or invalid process.");
        return false;
    }
    const int clamped = std::clamp(niceValue, -20, 19);
    if (::setpriority(PRIO_PROCESS, static_cast<id_t>(pid), clamped) == 0)
        return true;
    if (errorOut)
        *errorOut = QString::fromLocal8Bit(std::strerror(errno));
    return false;
}

QString LinuxSystemProbe::queryUnitLogs(const QString &unit, bool userUnit, int lines) {
    if (!isSafeSystemdUnitName(unit))
        return QStringLiteral("Invalid or unsupported systemd unit.");

    QStringList args;
    if (userUnit)
        args << QStringLiteral("--user");
    args << QStringLiteral("-u") << unit
         << QStringLiteral("-n") << QString::number(std::clamp(lines, 5, 100))
         << QStringLiteral("--no-pager")
         << QStringLiteral("-o") << QStringLiteral("short-iso");

    QProcess proc;
    proc.start(QStringLiteral("journalctl"), args);
    if (!proc.waitForFinished(3000)) {
        proc.kill();
        proc.waitForFinished(200);
        return QStringLiteral("Timed out reading journalctl logs for %1.").arg(unit);
    }

    const QString out = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
    const QString err = QString::fromUtf8(proc.readAllStandardError()).trimmed();
    if (!out.isEmpty())
        return out;
    if (!err.isEmpty())
        return err;
    return QStringLiteral("No recent journal entries for %1.").arg(unit);
}

bool LinuxSystemProbe::restartUserService(const QString &unit, QString *errorOut) {
    if (!isSafeSystemdUnitName(unit) || !unit.endsWith(QStringLiteral(".service"))
        || unit.startsWith(QStringLiteral("user@"))) {
        if (errorOut)
            *errorOut = QStringLiteral("Only systemd --user .service units can be restarted directly.");
        return false;
    }

    QProcess proc;
    proc.start(QStringLiteral("systemctl"),
               {QStringLiteral("--user"), QStringLiteral("restart"), unit});
    if (!proc.waitForFinished(5000)) {
        proc.kill();
        proc.waitForFinished(200);
        if (errorOut)
            *errorOut = QStringLiteral("Timed out restarting %1.").arg(unit);
        return false;
    }
    if (proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0)
        return true;
    if (errorOut) {
        const QString err = QString::fromUtf8(proc.readAllStandardError()).trimmed();
        *errorOut = err.isEmpty() ? QStringLiteral("systemctl --user restart failed.") : err;
    }
    return false;
}

DemoSystemProbe::DemoSystemProbe(qint64 baseTimestampMs, bool secondNode)
    : m_baseMs(baseTimestampMs > 0 ? baseTimestampMs : QDateTime::currentMSecsSinceEpoch()),
      m_secondNode(secondNode) {}

SystemSnapshot DemoSystemProbe::sample() {
    ++m_tick;
    const double phase = static_cast<double>(m_tick) * 0.35 + (m_secondNode ? 1.4 : 0.0);

    SystemSnapshot snap;
    snap.timestampMs = m_baseMs + m_tick * 1000;
    snap.logicalCores = m_secondNode ? 32 : 16;
    snap.cpuModel = m_secondNode
        ? QStringLiteral("AMD EPYC 9354P 32-Core")
        : QStringLiteral("AMD Ryzen 9 9950X 16-Core");
    snap.gpuModel = m_secondNode
        ? QStringLiteral("AMD Instinct MI210")
        : QStringLiteral("AMD Radeon RX 7900 XTX");
    snap.hostname = m_secondNode ? QStringLiteral("render-node") : QStringLiteral("workstation");
    snap.uptimeSec = (m_secondNode ? 942100 : 184320) + m_tick;

    snap.cpuPercent = (m_secondNode ? 41.2 : 28.4) + 9.5 * std::sin(phase);
    snap.corePercents.resize(snap.logicalCores);
    for (int i = 0; i < snap.logicalCores; ++i)
        snap.corePercents[i] = std::clamp(snap.cpuPercent + 18.0 * std::sin(phase + i * 0.6), 3.0, 96.0);

    snap.loadAvg1 = 4.42;
    snap.loadAvg5 = 3.85;
    snap.loadAvg15 = 2.91;

    snap.memTotalBytes = 64LL * 1024 * 1024 * 1024;
    snap.memUsedBytes = static_cast<qint64>((23.6 + 0.4 * std::cos(phase * 0.5)) * 1024 * 1024 * 1024);
    snap.memPercent = 100.0 * static_cast<double>(snap.memUsedBytes) / static_cast<double>(snap.memTotalBytes);
    snap.swapTotalBytes = 16LL * 1024 * 1024 * 1024;
    snap.swapUsedBytes = 512LL * 1024 * 1024;

    snap.gpuPercent = 34.0 + 11.0 * std::sin(phase * 0.8);
    snap.gpuVramTotalBytes = 24LL * 1024 * 1024 * 1024;
    snap.gpuVramUsedBytes = 6800LL * 1024 * 1024;
    snap.gpuTempC = 58.0 + 2.5 * std::sin(phase * 0.3);
    snap.gpuWatts = 142.0 + 18.0 * std::sin(phase * 0.8);
    snap.cpuTempC = 61.5 + 3.0 * std::sin(phase * 0.4);
    snap.nvmeTempC = 43.0;

    snap.diskReadBps = (18.5 + 8.0 * std::abs(std::sin(phase))) * 1024 * 1024;
    snap.diskWriteBps = (11.2 + 5.0 * std::abs(std::cos(phase))) * 1024 * 1024;
    snap.netRxBps = (6.4 + 2.1 * std::abs(std::sin(phase * 1.2))) * 1024 * 1024;
    snap.netTxBps = (1.8 + 0.7 * std::abs(std::cos(phase * 0.9))) * 1024 * 1024;

    struct SeedProc {
        int pid;
        int ppid;
        const char *user;
        const char *name;
        const char *cmd;
        const char *unit;
        bool userUnit;
        double cpu;
        qint64 rssMb;
        double pssRatio;
        double ioMbs;
        int threads;
    };
    static const SeedProc kProcs[] = {
        {4820, 4800, "builder", "clang++", "clang++ -O3 -std=c++20 -c engine/renderer_pipeline.cpp",
         "app-Hyprland-studio\\x2dbuild-4800a1b2.scope", true, 14.8, 2260, 0.84, 14.2, 8},
        {3110, 1, "builder", "blender", "blender --background scene_lighting.blend --render-anim",
         "app-Hyprland-blender-3110c4d5.scope", true, 8.6, 6420, 0.94, 9.4, 32},
        {2405, 1, "postgres", "postgres", "postgres: checkpointer / walwriter local cluster",
         "postgresql.service", false, 2.9, 3280, 0.78, 6.1, 6},
        {1180, 1120, "builder", "Hyprland", "Hyprland --config /etc/xdg/hypr/hyprland.conf",
         "wayland-wm@Hyprland.service", true, 2.1, 420, 0.88, 0.0, 12},
        {5214, 4800, "builder", "ld.lld", "ld.lld -pie --build-id -o build/studio_app",
         "app-Hyprland-studio\\x2dbuild-4800a1b2.scope", true, 1.8, 1520, 0.82, 4.8, 16},
        {1940, 1, "builder", "firefox", "/usr/lib/firefox/firefox --wayland",
         "app-Hyprland-firefox-1940e6f7.scope", true, 1.4, 2890, 0.86, 0.6, 48},
        {2910, 1180, "builder", "ghostty", "ghostty --working-directory=/workspace/studio",
         "app-Hyprland-ghostty-2910b8c9.scope", true, 0.7, 290, 0.90, 0.1, 9},
        {1390, 1, "builder", "pipewire", "/usr/bin/pipewire",
         "pipewire.service", true, 0.4, 84, 0.92, 0.0, 4},
        {4800, 2910, "builder", "ninja", "ninja -C build -j16",
         "app-Hyprland-studio\\x2dbuild-4800a1b2.scope", true, 0.3, 62, 0.90, 0.2, 2},
        {1520, 1180, "builder", "quickshell", "quickshell -p omarchy-bar",
         "omarchy-shell.service", true, 0.2, 185, 0.88, 0.0, 8},
    };

    static const SeedProc kNodeProcs[] = {
        {8120, 1, "service", "llama-server", "llama-server --model qwen3-32b.gguf --port 8081 -ngl 99",
         "llama-server.service", true, 22.4, 19200, 0.96, 8.2, 32},
        {6410, 1, "postgres", "postgres", "postgres: wal sender primary -> replica",
         "postgresql.service", false, 7.8, 6120, 0.80, 19.5, 12},
        {5930, 1, "service", "ffmpeg", "ffmpeg -i ingest.ts -c:v av1_vaapi archive_segment.mp4",
         "media-transcode.service", true, 6.5, 2240, 0.91, 14.0, 16},
        {3020, 1, "service", "caddy", "caddy run --config /etc/caddy/Caddyfile",
         "caddy.service", false, 1.9, 310, 0.95, 0.4, 10},
        {2180, 1, "service", "tailscaled", "/usr/bin/tailscaled --state=/var/lib/tailscale/tailscaled.state",
         "tailscaled.service", false, 1.1, 145, 0.95, 0.2, 8},
        {2640, 1, "service", "syncthing", "/usr/bin/syncthing serve --no-browser",
         "syncthing.service", true, 0.8, 410, 0.94, 3.1, 11},
    };

    const SeedProc *table = m_secondNode ? kNodeProcs : kProcs;
    const int tableLen = m_secondNode
        ? static_cast<int>(sizeof(kNodeProcs) / sizeof(kNodeProcs[0]))
        : static_cast<int>(sizeof(kProcs) / sizeof(kProcs[0]));

    for (int idx = 0; idx < tableLen; ++idx) {
        const SeedProc &sp = table[idx];
        if (m_endedPids.contains(sp.pid))
            continue;
        ProcessRecord rec;
        rec.pid = sp.pid;
        rec.ppid = sp.ppid;
        rec.uid = 1000;
        rec.user = QString::fromLatin1(sp.user);
        rec.name = QString::fromLatin1(sp.name);
        rec.cmdline = QString::fromLatin1(sp.cmd);
        rec.systemdUnit = QString::fromLatin1(sp.unit);
        rec.isUserUnit = sp.userUnit;
        rec.state = (sp.cpu > 5.0) ? QStringLiteral("R") : QStringLiteral("S");
        rec.cpuPercent = std::max(0.1, sp.cpu + 1.1 * std::sin(phase + sp.pid % 7));
        rec.coreCpuPercent = rec.cpuPercent * 16.0;
        rec.rssBytes = sp.rssMb * 1024LL * 1024LL;
        rec.pssBytes = static_cast<qint64>(static_cast<double>(rec.rssBytes) * sp.pssRatio);
        rec.ioBytesPerSec = sp.ioMbs * 1024.0 * 1024.0;
        rec.threads = sp.threads;
        rec.niceValue = m_niceOverrides.value(sp.pid, 0);
        rec.startTimeTicks = static_cast<quint64>(sp.pid) * 100ULL;
        snap.processes.append(rec);
    }

    return snap;
}

QStringList DemoSystemProbe::listeningPortsForPid(int pid) {
    if (pid == 2405)
        return {QStringLiteral("TCP :5432")};
    if (pid == 1940)
        return {QStringLiteral("UDP :5353")};
    if (pid == 3110)
        return {QStringLiteral("TCP :8080")};
    return {};
}

QVector<FileLockHolder> DemoSystemProbe::findFileLocks(const QString &path) {
    return {
        {2405, QStringLiteral("postgres"), QStringLiteral("postgres"), path, QStringLiteral("rw")},
        {4820, QStringLiteral("clang++"), QStringLiteral("builder"), path, QStringLiteral("read")},
    };
}

bool DemoSystemProbe::sendSignalToProcess(int pid, int, QString *) {
    m_endedPids.insert(pid);
    return true;
}

bool DemoSystemProbe::setProcessNice(int pid, int niceValue, QString *) {
    m_niceOverrides.insert(pid, std::clamp(niceValue, -20, 19));
    return true;
}

QString DemoSystemProbe::queryUnitLogs(const QString &unit, bool userUnit, int) {
    const QString ts1 = QDateTime::fromMSecsSinceEpoch(m_baseMs - 42000).toString(Qt::ISODate);
    const QString ts2 = QDateTime::fromMSecsSinceEpoch(m_baseMs - 18000).toString(Qt::ISODate);
    const QString ts3 = QDateTime::fromMSecsSinceEpoch(m_baseMs - 4000).toString(Qt::ISODate);
    const QString host = m_secondNode ? QStringLiteral("render-node") : QStringLiteral("workstation");
    const QString scope = userUnit ? QStringLiteral("systemd[1200]") : QStringLiteral("systemd[1]");
    return QStringLiteral(
               "%1 %2 %3: Started %4.\n"
               "%5 %2 %4: Worker pool active (threads=16, pss_guard=ok).\n"
               "%6 %2 %4: Completed incremental checkpoint in 14.2 ms.")
        .arg(ts1, host, scope, unit, ts2, ts3);
}

bool DemoSystemProbe::restartUserService(const QString &unit, QString *errorOut) {
    if (!unit.endsWith(QStringLiteral(".service"))) {
        if (errorOut)
            *errorOut = QStringLiteral("Only .service units can be restarted.");
        return false;
    }
    return true;
}

void DemoSystemProbe::seedHistory(FlightStore &store, qint64 nowMs, bool secondNode) {
    const char *primarySpikeProc = secondNode ? "llama-server" : "ld.lld";
    const char *primarySpikeCmd = secondNode
        ? "llama-server --model qwen3-32b.gguf --batch-size 2048 --ctx-size 32768"
        : "ld.lld --threads=16 --lto-O3 -o build/studio_engine";
    const int primarySpikePid = secondNode ? 8120 : 5214;
    auto writePoint = [&](qint64 tsMs, double cpu, double memPct, double gpu, double diskR, double diskW,
                          double netRx, double cpuTemp, const char *topName, const char *topCmd, int topPid,
                          double topCpu, qint64 topRssMb, double topIoMb) {
        SystemSnapshot s;
        s.timestampMs = tsMs;
        s.logicalCores = 16;
        s.cpuPercent = cpu;
        s.memTotalBytes = 64LL * 1024 * 1024 * 1024;
        s.memPercent = memPct;
        s.memUsedBytes = static_cast<qint64>((memPct / 100.0) * static_cast<double>(s.memTotalBytes));
        s.gpuPercent = gpu;
        s.gpuTempC = 48.0 + gpu * 0.34;
        s.gpuWatts = 55.0 + gpu * 2.4;
        s.cpuTempC = cpuTemp;
        s.diskReadBps = diskR * 1024 * 1024;
        s.diskWriteBps = diskW * 1024 * 1024;
        s.netRxBps = netRx * 1024 * 1024;
        s.netTxBps = netRx * 0.28 * 1024 * 1024;

        ProcessRecord culprit;
        culprit.pid = topPid;
        culprit.ppid = 1;
        culprit.user = QStringLiteral("builder");
        culprit.name = QString::fromLatin1(topName);
        culprit.cmdline = QString::fromLatin1(topCmd);
        culprit.state = QStringLiteral("R");
        culprit.cpuPercent = topCpu;
        culprit.rssBytes = topRssMb * 1024LL * 1024LL;
        culprit.ioBytesPerSec = topIoMb * 1024.0 * 1024.0;
        culprit.threads = 16;
        s.processes.append(culprit);

        ProcessRecord second;
        second.pid = 2405;
        second.ppid = 1;
        second.user = QStringLiteral("postgres");
        second.name = QStringLiteral("postgres");
        second.cmdline = QStringLiteral("postgres: parallel worker local cluster");
        second.state = QStringLiteral("S");
        second.cpuPercent = std::max(2.0, cpu * 0.14);
        second.rssBytes = 3200LL * 1024 * 1024;
        second.ioBytesPerSec = diskW * 0.45 * 1024 * 1024;
        second.threads = 6;
        s.processes.append(second);

        ProcessRecord third;
        third.pid = 1180;
        third.ppid = 1;
        third.user = QStringLiteral("builder");
        third.name = QStringLiteral("Hyprland");
        third.cmdline = QStringLiteral("Hyprland --config /etc/xdg/hypr/hyprland.conf");
        third.state = QStringLiteral("S");
        third.cpuPercent = 2.2;
        third.rssBytes = 420LL * 1024 * 1024;
        third.threads = 12;
        s.processes.append(third);

        store.recordSnapshot(s, 8);
    };

    // Coarse 30-day backdrop (every 4 hours for 28 days) with two major multi-day incidents.
    const qint64 dayMs = 24LL * 3600 * 1000;
    for (qint64 t = nowMs - 28 * dayMs; t < nowMs - 24 * 3600 * 1000LL; t += 4 * 3600 * 1000LL) {
        const double wave = std::sin(static_cast<double>(t) / 1.7e7);
        double cpu = 18.0 + 9.0 * std::abs(wave);
        double mem = 34.0 + 8.0 * std::abs(std::cos(static_cast<double>(t) / 2.3e7));
        double gpu = 14.0 + 10.0 * std::abs(wave);
        const char *name = "clang++";
        const char *cmd = "clang++ -O2 -c workspace/core.cpp";
        int pid = 4820;

        // 12 days ago: runaway container memory & swap pressure incident.
        if (std::abs(t - (nowMs - 12 * dayMs)) < 5 * 3600 * 1000LL) {
            cpu = 74.0;
            mem = 91.5;
            name = "python3";
            cmd = "python3 scripts/batch_embeddings.py --workers 16";
            pid = 9140;
        }
        // 4 days ago: 4K video transcode storm.
        if (std::abs(t - (nowMs - 4 * dayMs)) < 4 * 3600 * 1000LL) {
            cpu = 88.4;
            gpu = 94.0;
            name = "ffmpeg";
            cmd = "ffmpeg -hwaccel vaapi -i master_4k.mov -c:v av1_vaapi release.mp4";
            pid = 7732;
        }
        writePoint(t, cpu, mem, gpu, 22.0, 14.0, 8.5, 54.0 + cpu * 0.32,
                   name, cmd, pid, cpu * 0.72, static_cast<qint64>(mem * 240), 28.0);
    }

    // Last 24 hours at 15-minute resolution, plus high-res last hour at 20-second resolution.
    for (qint64 t = nowMs - 24 * 3600 * 1000LL; t < nowMs - 3600 * 1000LL; t += 15 * 60 * 1000LL) {
        const double wave = std::sin(static_cast<double>(t) / 2.2e6);
        double cpu = 21.0 + 11.0 * std::abs(wave);
        double mem = 36.0 + 6.0 * std::abs(std::cos(static_cast<double>(t) / 3.1e6));
        double gpu = 18.0 + 14.0 * std::abs(wave);
        double diskR = 16.0;
        const char *name = "firefox";
        const char *cmd = "/usr/lib/firefox/firefox --wayland";
        int pid = 1940;

        // 3.5 hours ago: database index rebuild & NVMe read burst.
        if (std::abs(t - (nowMs - 210 * 60 * 1000LL)) < 25 * 60 * 1000LL) {
            cpu = 69.5;
            diskR = 640.0;
            name = "postgres";
            cmd = "postgres: REINDEX CONCURRENTLY events_archive";
            pid = 2405;
        }
        writePoint(t, cpu, mem, gpu, diskR, diskR * 0.4, 11.0, 55.0 + cpu * 0.3,
                   name, cmd, pid, cpu * 0.65, 3400, diskR * 0.7);
    }

    for (qint64 t = nowMs - 3600 * 1000LL; t <= nowMs; t += 20 * 1000LL) {
        const double secAgo = static_cast<double>(nowMs - t) / 1000.0;
        double cpu = 24.0 + 8.0 * std::sin(secAgo * 0.04) + 4.0 * std::cos(secAgo * 0.11);
        double mem = 37.2 + 2.5 * std::sin(secAgo * 0.015);
        double gpu = 29.0 + 10.0 * std::sin(secAgo * 0.03);
        double diskR = 24.0 + 12.0 * std::abs(std::sin(secAgo * 0.05));
        const char *name = secondNode ? "llama-server" : "clang++";
        const char *cmd = secondNode
            ? "llama-server --model qwen3-32b.gguf --port 8081 -ngl 99"
            : "clang++ -O3 -std=c++20 -c engine/renderer_pipeline.cpp";
        int pid = secondNode ? 8120 : 4820;
        qint64 rssMb = secondNode ? 18400 : 1940;

        // 18 minutes ago: full multi-core spike!
        if (secAgo > 1020.0 && secAgo < 1180.0) {
            cpu = 94.6 - 0.08 * std::abs(secAgo - 1100.0);
            gpu = 86.0;
            mem = 58.4;
            diskR = 310.0;
            name = primarySpikeProc;
            cmd = primarySpikeCmd;
            pid = primarySpikePid;
            rssMb = 9840;
        } else if (secAgo > 320.0 && secAgo < 420.0) {
            // 6 minutes ago: Blender Cycles GPU render burst.
            cpu = 62.0;
            gpu = 97.5;
            mem = 49.0;
            name = "blender";
            cmd = "blender --background scene_lighting.blend --render-anim";
            pid = 3110;
            rssMb = 6420;
        }

        writePoint(t, std::clamp(cpu, 4.0, 99.2), std::clamp(mem, 18.0, 96.0), std::clamp(gpu, 5.0, 99.0),
                   diskR, diskR * 0.55, 9.2 + 4.0 * std::abs(std::cos(secAgo * 0.07)),
                   56.0 + cpu * 0.31, name, cmd, pid, std::clamp(cpu * 0.74, 2.0, 91.0), rssMb, diskR * 0.6);
    }

    // Seed system events and manual timeline bookmarks across the 30-day & 15-minute windows.
    store.recordEvent(nowMs - (secondNode ? 10 * dayMs : 2 * dayMs),
                      QStringLiteral("boot"), QStringLiteral("System boot · Linux 6.14"));
    store.recordEvent(nowMs - 4 * 3600 * 1000LL,
                      QStringLiteral("package"), QStringLiteral("Updated 14 packages (mesa, qt6-base, +12)"));
    store.recordEvent(nowMs - 1100 * 1000LL,
                      QStringLiteral("alert"),
                      secondNode ? QStringLiteral("Sustained CPU 94% (llama-server)")
                                 : QStringLiteral("Sustained CPU 95% (ld.lld)"));
    store.recordEvent(nowMs - 380 * 1000LL,
                      QStringLiteral("note"),
                      secondNode ? QStringLiteral("Batch inference benchmark")
                                 : QStringLiteral("Scene lighting checkpoint"));
}
