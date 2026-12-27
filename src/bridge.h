#pragma once

#include "flightstore.h"
#include "probe.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

struct BridgePayload {
    bool ok = false;
    QString error;
    QString host;
    bool hasLiveSnapshot = false;
    SystemSnapshot liveSnapshot;
    bool timeTravel = false;
    qint64 windowStartMs = 0;
    qint64 windowEndMs = 0;
    qint64 scrubbedTsMs = 0;
    HistoricalSnapshot historicalSnapshot;
    QVector<TimelinePoint> timeline;
    int overlayMetricIndex = -1;
    QVector<TimelinePoint> overlayTimeline;
    QVector<SpikeEvent> spikes;
    QVector<TimelineEvent> events;
    MultiMetricSparklines sparklines;
    QHash<int, qint64> baselineRssByPid;
    QHash<QString, qint64> baselineRssByName;
    bool recordingActive = false;
    qint64 sampleCount = 0;
    qint64 dbSizeBytes = 0;
    qint64 oldestTsMs = 0;
};

struct HostSummary {
    bool ok = false;
    QString host;
    double cpuPercent = 0.0;
    double memPercent = 0.0;
    double gpuPercent = -1.0;
};

namespace Bridge {

bool isValidHostName(const QString &host);
QStringList loadConfiguredRemoteHosts();
bool saveConfiguredRemoteHosts(const QStringList &hosts, QString *errorOut = nullptr);

QJsonObject buildLocalPayloadJson(SystemProbe *probe,
                                  FlightStore &store,
                                  int rangeIndex,
                                  int metricIndex,
                                  bool timeTravel,
                                  qint64 scrubTsMs,
                                  bool includeLive,
                                  int overlayMetricIndex = -1);

BridgePayload parsePayloadJson(const QJsonObject &root);

bool runRemoteBridgeSsh(const QString &host,
                        const QStringList &bridgeArgs,
                        int timeoutMs,
                        QJsonObject *jsonOut,
                        QString *errorOut);

BridgePayload fetchRemoteFrame(const QString &host,
                               int rangeIndex,
                               int metricIndex,
                               bool timeTravel,
                               qint64 scrubTsMs,
                               bool includeLive,
                               int timeoutMs = 4500,
                               int overlayMetricIndex = -1);

HostSummary fetchRemoteHostSummary(const QString &host, int timeoutMs = 3000);

} // namespace Bridge
