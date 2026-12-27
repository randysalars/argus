#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QProcessEnvironment>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>
#include <cmath>
#include <memory>

#include "backend.h"
#include "bridge.h"
#include "cli.h"
#include "flightstore.h"
#include "probe.h"
#include "settings.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

} // namespace

class ArgusTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void pidStatParserHandlesSpacesAndNestedParentheses() {
        const QByteArray tricky =
            "42199 (Web Content (isolated 2)) R 1940 1940 1940 0 -1 4194304 "
            "1200 0 15 0 480 120 0 0 20 -5 18 0 98765432 104857600 32768 18446744073709551615";
        ParsedPidStat parsed;
        QVERIFY(LinuxSystemProbe::parseProcPidStat(tricky, &parsed));
        QCOMPARE(parsed.pid, 42199);
        QCOMPARE(parsed.comm, QString("Web Content (isolated 2)"));
        QCOMPARE(parsed.state, QString("R"));
        QCOMPARE(parsed.ppid, 1940);
        QCOMPARE(parsed.utimeTicks, 480ULL);
        QCOMPARE(parsed.stimeTicks, 120ULL);
        QCOMPARE(parsed.niceValue, -5);
        QCOMPARE(parsed.threads, 18);
        QCOMPARE(parsed.startTimeTicks, 98765432ULL);
        QCOMPARE(parsed.rssPages, 32768LL);
    }

    void cgroupAndSmapsRollupParsersDeriveSystemdUnitsAppsAndPss() {
        QString unit;
        bool isUser = false;

        QVERIFY(LinuxSystemProbe::parseProcCgroup(
            "0::/user.slice/user-1000.slice/user@1000.service/app.slice/argus-recorder.service\n",
            &unit, &isUser));
        QCOMPARE(unit, QString("argus-recorder.service"));
        QVERIFY(isUser);

        QVERIFY(LinuxSystemProbe::parseProcCgroup(
            "0::/system.slice/NetworkManager.service\n",
            &unit, &isUser));
        QCOMPARE(unit, QString("NetworkManager.service"));
        QVERIFY(!isUser);

        QVERIFY(LinuxSystemProbe::parseProcCgroup(
            "0::/user.slice/user-1000.slice/user@1000.service/app.slice/app-graphical.slice/app-Hyprland-warp\\x2dterminal-69bbb426.scope\n",
            &unit, &isUser));
        QCOMPARE(unit, QString("app-Hyprland-warp\\x2dterminal-69bbb426.scope"));
        QVERIFY(isUser);
        QCOMPARE(LinuxSystemProbe::deriveAppGroupName("warp", unit), QString("warp-terminal"));

        QCOMPARE(LinuxSystemProbe::deriveAppGroupName(
                     "chrome", "app-Hyprland-google\\x2dchrome\\x2dstable-7ecf9ff1.scope"),
                 QString("chrome"));
        QCOMPARE(LinuxSystemProbe::deriveAppGroupName(
                     "clang++", "app-Hyprland-studio\\x2dbuild-4800a1b2.scope"),
                 QString("studio-build"));
        QCOMPARE(LinuxSystemProbe::deriveAppGroupName("postgres", "postgresql.service"),
                 QString("postgresql.service"));

        // Top-level user manager and init.scope are excluded so unrelated processes don't merge.
        QVERIFY(!LinuxSystemProbe::parseProcCgroup("0::/init.scope\n", &unit, &isUser));
        QVERIFY(!LinuxSystemProbe::parseProcCgroup(
            "0::/user.slice/user-1000.slice/user@1000.service\n", &unit, &isUser));

        QVERIFY(LinuxSystemProbe::isSafeSystemdUnitName("argus-recorder.service"));
        QVERIFY(!LinuxSystemProbe::isSafeSystemdUnitName("-u"));
        QVERIFY(!LinuxSystemProbe::isSafeSystemdUnitName("bad;rm.service"));

        const QByteArray smaps =
            "5571a9bff000-7ffc1af31000 ---p 00000000 00:00 0 [rollup]\n"
            "Rss:                4096 kB\n"
            "Pss:                1536 kB\n"
            "Pss_Anon:           1024 kB\n";
        QCOMPARE(LinuxSystemProbe::parseSmapsRollupPssBytes(smaps), 1536LL * 1024LL);
    }

    void flightStoreSyncsEventsMiniSparklinesAndSustainedAnomalyCooldown() {
        QTemporaryDir dir;
        FlightStore store(dir.filePath("events.db"));
        QVERIFY(store.open());
        QVERIFY(store.tryAcquireWriterLock());

        const qint64 now = 1798330000000LL;
        DemoSystemProbe::seedHistory(store, now);

        const QString fakePacman = dir.filePath("pacman.log");
        const QString iso = QDateTime::fromMSecsSinceEpoch(now - 7200 * 1000LL).toString(Qt::ISODate);
        QVERIFY(write(fakePacman,
                      QString("[%1] [ALPM] upgraded linux (6.14.1-1 -> 6.14.2-1)\n"
                              "[%1] [ALPM] upgraded mesa (25.0.1-1 -> 25.0.2-1)\n"
                              "[%1] [ALPM] installed btop (1.4.0-1)\n")
                          .arg(iso)
                          .toUtf8()));

        store.syncHostSystemEvents(now, 36000, fakePacman);
        const int countFirst = store.queryEvents(now - 24 * 3600 * 1000LL, now).size();
        QVERIFY(countFirst >= 4);
        // Repeat sync must be idempotent (zero duplicate boot or package pins).
        store.syncHostSystemEvents(now + 1500, 36001, fakePacman);
        QCOMPARE(store.queryEvents(now - 24 * 3600 * 1000LL, now).size(), countFirst);

        const MultiMetricSparklines sparks = store.queryMiniSparklines(now - 3600 * 1000LL, now, 30);
        for (int m = 0; m < 6; ++m)
            QVERIFY2(sparks.series[m].size() >= 10, "Expected 30-point mini-sparkline buckets for every metric");

        // Sustained anomaly tracker requires consecutive high samples and honors 15m cooldown.
        Cli::SustainedAnomalyTracker tracker;
        SystemSnapshot hotSnap;
        hotSnap.hostname = QStringLiteral("workstation");
        hotSnap.cpuPercent = 93.5;
        hotSnap.memPercent = 48.0;
        ProcessRecord culprit;
        culprit.pid = 4820;
        culprit.name = QStringLiteral("clang++");
        culprit.cpuPercent = 88.0;
        hotSnap.processes.append(culprit);

        Cli::PulseAlertInfo fired;
        hotSnap.timestampMs = now + 20000;
        QVERIFY(!tracker.evaluate(hotSnap, store, 80, 20000, &fired));
        hotSnap.timestampMs = now + 40000;
        QVERIFY(!tracker.evaluate(hotSnap, store, 80, 20000, &fired));
        hotSnap.timestampMs = now + 60000;
        QVERIFY(tracker.evaluate(hotSnap, store, 80, 20000, &fired));
        QVERIFY(fired.active);
        QVERIFY(fired.summary.contains("clang++"));

        // Immediate next hot tick stays active in pulse.json but does not re-fire notification during cooldown.
        hotSnap.timestampMs = now + 80000;
        QVERIFY(!tracker.evaluate(hotSnap, store, 80, 20000, &fired));
        QVERIFY(tracker.activeAlert.active);

        const QString pulseFile = dir.filePath("alert-pulse.json");
        QVERIFY(Cli::writePulseFile(hotSnap, store, pulseFile, &tracker.activeAlert));
        const QJsonObject pulseObj = readCatalog(pulseFile);
        QCOMPARE(pulseObj.value("alert_active").toBool(), true);
        QVERIFY(pulseObj.value("alert_summary").toString().contains("clang++"));
    }

    void flightStoreRecordsTimelineAndBlamesCulpritAtPastSpike() {
        QTemporaryDir dir;
        FlightStore store(dir.filePath("flight.db"));
        QString err;
        QVERIFY2(store.open(&err), qPrintable(err));
        QVERIFY(store.tryAcquireWriterLock());

        const qint64 now = 1798330000000LL;
        DemoSystemProbe::seedHistory(store, now);
        QVERIFY(store.sampleCount() > 150);

        // Query the 1-hour timeline and ensure the 18-minute-ago linker spike is captured.
        const QVector<TimelinePoint> pts = store.queryTimeline(now - 3600 * 1000LL, now, MetricKind::Cpu, 120);
        QVERIFY(!pts.isEmpty());
        double maxPeak = 0.0;
        for (const TimelinePoint &pt : pts)
            maxPeak = std::max(maxPeak, pt.peakValue);
        QVERIFY2(maxPeak > 90.0, "Expected 94%+ linker spike in 1-hour CPU history");

        // Blame query 18 minutes ago should pinpoint ld.lld (PID 5214).
        const HistoricalSnapshot blamed = store.querySnapshotAt(now - 1100 * 1000LL);
        QVERIFY(blamed.found);
        QVERIFY(!blamed.processes.isEmpty());
        QCOMPARE(blamed.processes.first().name, QString("ld.lld"));
        QCOMPARE(blamed.processes.first().pid, 5214);

        // Away spike detector finds distinct GPU peaks (blender at -6m and ld.lld at -18m).
        const QVector<SpikeEvent> gpuSpikes = store.queryTopSpikes(now - 3600 * 1000LL, now, MetricKind::Gpu, 4);
        QVERIFY(gpuSpikes.size() >= 2);
        bool sawBlender = false;
        for (const SpikeEvent &ev : gpuSpikes) {
            if (ev.culpritName == "blender" && ev.peakValue > 95.0)
                sawBlender = true;
        }
        QVERIFY(sawBlender);
    }

    void flightStoreRollupPreservesBriefSpikesAndPrunesBeyond30Days() {
        QTemporaryDir dir;
        FlightStore store(dir.filePath("rollup.db"));
        QVERIFY(store.open());
        QVERIFY(store.tryAcquireWriterLock());

        const qint64 now = 1798330000000LL;
        const qint64 dayMs = 24LL * 3600 * 1000;

        auto makeSnap = [](qint64 ts, double cpu, const char *procName) {
            SystemSnapshot s;
            s.timestampMs = ts;
            s.cpuPercent = cpu;
            s.memPercent = 40.0;
            s.memTotalBytes = 16LL * 1024 * 1024 * 1024;
            s.memUsedBytes = 6LL * 1024 * 1024 * 1024;
            ProcessRecord p;
            p.pid = 777;
            p.name = QString::fromLatin1(procName);
            p.cmdline = p.name;
            p.state = QStringLiteral("R");
            p.cpuPercent = cpu;
            p.rssBytes = 512LL * 1024 * 1024;
            s.processes.append(p);
            return s;
        };

        // 1. Sample 35 days ago -> must be pruned by 30-day retention.
        QVERIFY(store.recordSnapshot(makeSnap(now - 35 * dayMs, 85.0, "ancient")));

        // 2. Five samples inside the same 2-minute bucket 10 days ago: four idle (10%), one brief 99% spike.
        const qint64 bucketBase = ((now - 10 * dayMs) / 120000LL) * 120000LL;
        QVERIFY(store.recordSnapshot(makeSnap(bucketBase + 2000, 10.0, "idle")));
        QVERIFY(store.recordSnapshot(makeSnap(bucketBase + 4000, 10.0, "idle")));
        QVERIFY(store.recordSnapshot(makeSnap(bucketBase + 6000, 99.0, "runaway_compiler")));
        QVERIFY(store.recordSnapshot(makeSnap(bucketBase + 8000, 10.0, "idle")));
        QVERIFY(store.recordSnapshot(makeSnap(bucketBase + 10000, 10.0, "idle")));

        QVERIFY(store.runMaintenance(now));

        // Ancient sample is gone; the 5 samples 10 days ago compacted into 1 coarse bucket.
        QCOMPARE(store.sampleCount(), 1LL);
        QVERIFY(store.oldestTimestampMs() >= now - 30 * dayMs);

        const HistoricalSnapshot rolled = store.querySnapshotAt(bucketBase + 6000);
        QVERIFY(rolled.found);
        // Average is ~27.8%, while peak must preserve the full 99.0% spike!
        QVERIFY(std::abs(rolled.cpuPercent - 27.8) < 0.5);
        QVERIFY(std::abs(rolled.cpuPeak - 99.0) < 0.01);
        QVERIFY(!rolled.processes.isEmpty());
        QCOMPARE(rolled.processes.first().name, QString("runaway_compiler"));
    }

    void flightStoreSingleWriterLockCoordinatesDaemonAndGui() {
        QTemporaryDir dir;
        const QString dbPath = dir.filePath("shared.db");

        FlightStore daemonStore(dbPath);
        FlightStore guiStore(dbPath);
        QVERIFY(daemonStore.open());
        QVERIFY(guiStore.open());

        QVERIFY(daemonStore.tryAcquireWriterLock());
        QVERIFY(!guiStore.tryAcquireWriterLock());
        QVERIFY(guiStore.isExternalRecorderActive());

        daemonStore.releaseWriterLock();
        QVERIFY(!guiStore.isExternalRecorderActive());
        QVERIFY(guiStore.tryAcquireWriterLock());
    }

    void settingsPersistRoundtripAndAtomicIncidentDeepLink() {
        QTemporaryDir dir;
        const QString settingsFile = dir.filePath("settings.json");

        {
            Backend b(dir.filePath("s.db"), std::make_unique<DemoSystemProbe>(), true, false, nullptr, settingsFile);
            b.setRefreshIntervalMs(750);
            b.setChartStyle(2);
            b.setVisualEffects(false);
            b.setShowPeakEnvelope(false);
            b.setUiScalePercent(110);
            b.setCpuAlertThreshold(70);
            b.setDefaultRangeIndex(3);

            const ArgusSettings disk = ArgusSettings::load(settingsFile);
            QCOMPARE(disk.refreshIntervalMs, 750);
            QCOMPARE(disk.chartStyle, 2);
            QCOMPARE(disk.visualEffects, false);
            QCOMPARE(disk.showPeakEnvelope, false);
            QCOMPARE(disk.uiScalePercent, 110);
            QCOMPARE(disk.cpuAlertThreshold, 70);
            QCOMPARE(disk.defaultRangeIndex, 3);

            const qint64 pastIncidentTs = QDateTime::currentMSecsSinceEpoch() - 2 * 3600 * 1000LL;
            b.openIncident("render-node", pastIncidentTs);
            QCOMPARE(b.activeHost(), QString("render-node"));
            QVERIFY(b.timeTravel());
            QCOMPARE(b.scrubbedTimestampMs(), pastIncidentTs);
            QVERIFY(b.rangeIndex() >= 3);

            b.resetSettings();
            QCOMPARE(b.chartStyle(), 0);
            QCOMPARE(b.visualEffects(), true);
        }
    }

    void bridgeJsonRoundtripPulseAndHostValidation() {
        QVERIFY(Bridge::isValidHostName("render-node"));
        QVERIFY(Bridge::isValidHostName("workstation-2"));
        QVERIFY(Bridge::isValidHostName("100.64.0.42"));
        QVERIFY(!Bridge::isValidHostName(""));
        QVERIFY(!Bridge::isValidHostName("-oProxyCommand=sh"));
        QVERIFY(!Bridge::isValidHostName("render-node;id"));
        QVERIFY(!Bridge::isValidHostName("host name"));

        QTemporaryDir dir;
        FlightStore store(dir.filePath("bridge.db"));
        QVERIFY(store.open());
        QVERIFY(store.tryAcquireWriterLock());

        DemoSystemProbe probe(1798330000000LL, true);
        const SystemSnapshot live = probe.sample();
        DemoSystemProbe::seedHistory(store, live.timestampMs, true);

        const QString pulsePath = dir.filePath("pulse.json");
        QVERIFY(Cli::writePulseFile(live, store, pulsePath));
        QFile pf(pulsePath);
        QVERIFY(pf.open(QIODevice::ReadOnly));
        const QJsonObject pulse = QJsonDocument::fromJson(pf.readAll()).object();
        QCOMPARE(pulse.value("hostname").toString(), QString("render-node"));
        QCOMPARE(pulse.value("top_process").toString(), QString("llama-server"));
        QVERIFY(pulse.value("recent_spike").toObject().value("peak_value").toDouble() > 90.0);

        const QJsonObject json = Bridge::buildLocalPayloadJson(&probe, store, 2, 0, true,
                                                               live.timestampMs - 1100 * 1000LL, true);
        const BridgePayload parsed = Bridge::parsePayloadJson(json);
        QVERIFY(parsed.ok);
        QVERIFY(parsed.hasLiveSnapshot);
        QCOMPARE(parsed.liveSnapshot.logicalCores, 32);
        QVERIFY(!parsed.timeline.isEmpty());
        QVERIFY(!parsed.spikes.isEmpty());
        QVERIFY(parsed.historicalSnapshot.found);
        QCOMPARE(parsed.historicalSnapshot.processes.first().name, QString("llama-server"));
    }

    void headlessCliProducesJsonWithNoDisplayServer() {
        QTemporaryDir dir;
        const QString dbPath = dir.filePath("cli.db");
        {
            FlightStore store(dbPath);
            QVERIFY(store.open());
            QVERIFY(store.tryAcquireWriterLock());
            DemoSystemProbe::seedHistory(store, QDateTime::currentMSecsSinceEpoch());
        }

        const QString argusBin = QCoreApplication::applicationDirPath() + "/argus";
        QVERIFY2(QFileInfo::exists(argusBin), qPrintable(argusBin));

        auto runHeadless = [&](const QStringList &args, QJsonObject *outObj) {
            QProcess proc;
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.remove("WAYLAND_DISPLAY");
            env.remove("DISPLAY");
            env.remove("QT_QPA_PLATFORM");
            proc.setProcessEnvironment(env);
            proc.start(argusBin, args);
            QVERIFY(proc.waitForFinished(8000));
            QCOMPARE(proc.exitCode(), 0);
            *outObj = QJsonDocument::fromJson(proc.readAllStandardOutput()).object();
        };

        QJsonObject statusObj;
        runHeadless({"status", "--demo", "--top", "3", "--json"}, &statusObj);
        QVERIFY(statusObj.contains("cpu_percent"));
        QCOMPARE(statusObj.value("top_processes").toArray().size(), 3);

        QJsonObject awayObj;
        runHeadless({"away", "--db", dbPath, "--since", "1h", "--metric", "cpu", "--json"}, &awayObj);
        QVERIFY(!awayObj.value("incidents").toArray().isEmpty());

        QJsonObject blameObj;
        runHeadless({"blame", "--db", dbPath, "--at", "-18m", "--json"}, &blameObj);
        QVERIFY(blameObj.value("found").toBool());
        QVERIFY(!blameObj.value("processes").toArray().isEmpty());

        QJsonObject bmObj;
        runHeadless({"bookmark", "Deployed shader patch", "--db", dbPath, "--json"}, &bmObj);
        QVERIFY(bmObj.value("ok").toBool());

        QJsonObject evObj;
        runHeadless({"events", "--db", dbPath, "--range", "24h", "--json"}, &evObj);
        QVERIFY(!evObj.value("events").toArray().isEmpty());

        QJsonObject sumObj;
        runHeadless({"bridge", "--demo", "--summary-only", "1", "--json"}, &sumObj);
        QVERIFY(sumObj.value("ok").toBool());
        QVERIFY(sumObj.value("cpu_percent").toDouble() > 0.0);

        QProcess invProc;
        invProc.start(argusBin, {"investigate", "--db", dbPath, "--at", "-18m", "--print"});
        QVERIFY(invProc.waitForFinished(5000));
        QCOMPARE(invProc.exitCode(), 0);
        const QString promptOut = QString::fromUtf8(invProc.readAllStandardOutput());
        QVERIFY(promptOut.contains("ld.lld"));
        QVERIFY(promptOut.contains("argus"));
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowLoadsAndDrivesTimeTravelSearchAndActions() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(dir.filePath("ui.db"), std::make_unique<DemoSystemProbe>(), true, false);

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        // Wait for worker thread's first seeded snapshot to populate UI.
        QTRY_COMPARE(backend.processCount(), 10);
        auto *modeBadgeText = item(window->contentItem(), "modeBadgeText");
        QVERIFY(modeBadgeText);
        QCOMPARE(modeBadgeText->property("text").toString(), QString("LIVE"));

        // Highlighted button text uses theme.accentForeground (black on fallback yellow).
        auto *endButton = item(window->contentItem(), "endProcessButton");
        QVERIFY(endButton);
        QCOMPARE(endButton->property("contentItem").value<QQuickItem *>()->property("color").value<QColor>(),
                 theme.accentForeground());

        // Range & metric keyboard controls.
        QTest::keyClick(window, Qt::Key_3);
        QCOMPARE(backend.rangeIndex(), 2);
        QTest::keyClick(window, Qt::Key_M);
        QCOMPARE(backend.metricIndex(), 1);

        // Step backward into Time-Travel with `[`, then return to Live with Space.
        QTest::keyClick(window, Qt::Key_BracketLeft);
        QTRY_VERIFY(backend.timeTravel());
        QVERIFY(modeBadgeText->property("text").toString().startsWith("TIME TRAVEL"));

        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(!backend.timeTravel());
        QCOMPARE(modeBadgeText->property("text").toString(), QString("LIVE"));

        // Filter processes via `/` and clear with Escape.
        QTest::keyClick(window, Qt::Key_Slash);
        auto *searchField = item(window->contentItem(), "searchField");
        QVERIFY(searchField);
        QTRY_VERIFY(searchField->property("activeFocus").toBool());
        for (char ch : QByteArray("clang"))
            QTest::keyClick(window, ch);
        QTRY_COMPARE(backend.processCount(), 1);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_COMPARE(backend.processCount(), 10);

        // Help popup opens on `?` and closes on Escape.
        auto *help = window->findChild<QObject *>("help");
        QVERIFY(help);
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        // Switch monitored host with `H` (workstation -> render-node -> workstation).
        QCOMPARE(backend.activeHost(), QString("workstation"));
        QTRY_VERIFY(backend.hostCpuMap().contains("render-node"));
        QCOMPARE(backend.cardSparklines().size(), 6);
        QVERIFY(backend.cardSparklines().first().toList().size() >= 2);

        // Dual-metric overlay via `O` / toggleOverlayMetric pins Disk curve cleanly.
        backend.toggleOverlayMetric(3);
        QCOMPARE(backend.overlayMetricIndex(), 3);
        QTRY_VERIFY(!backend.overlayTimelinePoints().isEmpty());
        auto *ovChip = item(window->contentItem(), "overlayLegendChip");
        QVERIFY(ovChip && ovChip->property("visible").toBool());
        backend.setOverlayMetricIndex(-1);
        QCOMPARE(backend.overlayMetricIndex(), -1);

        // Grouped Apps view (`G`) rolls clang++, ld.lld & ninja into studio-build (×3) with +320 MiB growth delta.
        QTest::keyClick(window, Qt::Key_G);
        QCOMPARE(backend.processViewMode(), 2);
        QCOMPARE(backend.processCount(), 8);
        QCOMPARE(backend.selectedProcess().value("name").toString(), QString("studio-build"));
        QCOMPARE(backend.selectedProcess().value("procCount").toInt(), 3);
        QVERIFY(backend.selectedProcess().value("memDeltaBytes").toLongLong() >= 300LL * 1024 * 1024);

        // Pressing Return on a grouped app drills into its member processes in List mode; Escape clears filter.
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(backend.processViewMode(), 0);
        QCOMPARE(backend.processCount(), 3);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_COMPARE(backend.processCount(), 10);

        // Inspector Logs tab fetches systemd unit logs asynchronously on worker thread.
        backend.setInspectorTab(1);
        auto *cmdEditCheck = item(window->contentItem(), "commandTextEdit");
        QVERIFY(cmdEditCheck);
        QTRY_VERIFY(cmdEditCheck->property("text").toString().contains("Worker pool active"));
        backend.setInspectorTab(0);

        // Manual timeline bookmark (`addBookmark`) pins a note onto timelineEvents.
        const int prevEventCount = backend.timelineEvents().size();
        backend.addBookmark("Release checkpoint");
        QTRY_COMPARE(backend.timelineEvents().size(), prevEventCount + 1);

        QTest::keyClick(window, Qt::Key_H);
        QCOMPARE(backend.activeHost(), QString("render-node"));
        QTRY_COMPARE(backend.logicalCores(), 32);
        QTRY_COMPARE(backend.processCount(), 6);
        QTest::keyClick(window, Qt::Key_H);
        QCOMPARE(backend.activeHost(), QString("workstation"));
        QTRY_COMPARE(backend.processCount(), 10);

        // Right-column command text window uses larger selectable TextEdit and supports copying.
        auto *cmdEdit = item(window->contentItem(), "commandTextEdit");
        QVERIFY(cmdEdit);
        QCOMPARE(cmdEdit->property("readOnly").toBool(), true);
        QCOMPARE(cmdEdit->property("selectByMouse").toBool(), true);
        QVERIFY(cmdEdit->property("font").value<QFont>().pixelSize() >= 14);
        backend.copyToClipboard(cmdEdit->property("text").toString());
        QCOMPARE(QGuiApplication::clipboard()->text(), cmdEdit->property("text").toString());

        // Settings dialog opens on `,` and updates chart style cleanly.
        auto *settingsDialog = window->findChild<QObject *>("settingsDialog");
        QVERIFY(settingsDialog);
        QTest::keyClick(window, Qt::Key_Comma);
        QTRY_VERIFY(settingsDialog->property("opened").toBool());
        backend.setChartStyle(2);
        QCOMPARE(backend.chartStyle(), 2);
        backend.setChartStyle(0);
        QMetaObject::invokeMethod(settingsDialog, "close");
        QTRY_VERIFY(!settingsDialog->property("visible").toBool());

        // Ask Agent dialog opens on `A` and records forensic prompt handoff cleanly.
        auto *agentDialog = window->findChild<QObject *>("agentDialog");
        QVERIFY(agentDialog);
        QTest::keyClick(window, Qt::Key_A);
        QTRY_VERIFY(agentDialog->property("opened").toBool());
        backend.investigateWithAgent("agy");
        QMetaObject::invokeMethod(agentDialog, "close");
        QTRY_VERIFY(!agentDialog->property("visible").toBool());
        QCOMPARE(backend.lastLaunchedAgent(), QString("agy"));
        QVERIFY(backend.lastInvestigationPrompt().contains("clang++"));

        // End Process dialog opens on `K` and terminates the fake demo process via Backend.
        auto *killDialog = window->findChild<QObject *>("killDialog");
        QVERIFY(killDialog);
        const int targetPid = backend.selectedPid();
        QVERIFY(targetPid > 1);
        QTest::keyClick(window, Qt::Key_K);
        QTRY_VERIFY(killDialog->property("opened").toBool());
        backend.terminateProcess(targetPid, false);
        QMetaObject::invokeMethod(killDialog, "close");
        QTRY_COMPARE(backend.processCount(), 9);

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(ArgusTests)
#include "argus_tests.moc"
