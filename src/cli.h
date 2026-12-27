#pragma once

#include <QHash>
#include <QString>
#include <QStringList>

class FlightStore;
struct SystemSnapshot;

// Headless CLI commands for agents, scripts, remote SSH bridge, and the systemd
// user recorder service (`status`, `history`, `blame`, `away`, `locks`, `bookmark`, `events`, `bridge`, `record`, `service`, `skill`).
namespace Cli {

struct PulseAlertInfo {
    bool active = false;
    qint64 timestampMs = 0;
    QString kind;
    QString summary;
    QString culprit;
};

struct SustainedAnomalyTracker {
    int highCpuTicks = 0;
    int highMemTicks = 0;
    int highTempTicks = 0;
    int leakTicks = 0;
    QHash<QString, qint64> lastNotifiedMs;
    PulseAlertInfo activeAlert;

    bool evaluate(const SystemSnapshot &snap, const FlightStore &store,
                  int cpuThresholdPct, int intervalMs, PulseAlertInfo *firedOut = nullptr);
};

bool isHeadlessInvocation(int argc, char *argv[]);
int run(int argc, char *argv[]);
bool writeSystemdServiceUnit(QString *errorOut = nullptr, const QString &binaryPath = {});
bool writePulseFile(const SystemSnapshot &snapshot, const FlightStore &store,
                    const QString &pulsePath = {}, const PulseAlertInfo *alert = nullptr);
bool sendDesktopAnomalyNotification(const PulseAlertInfo &alert, const QString &binaryPath = {});
bool launchOmarchyAgent(const QString &prompt, const QString &agentId = {}, QString *errorOut = nullptr);
qint64 parseTimestampSpec(const QString &spec, qint64 nowMs);

} // namespace Cli
