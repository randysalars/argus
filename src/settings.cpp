#include "settings.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>

QString ArgusSettings::defaultPath() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + QStringLiteral("/argus/settings.json");
}

ArgusSettings ArgusSettings::load(const QString &path) {
    ArgusSettings s;
    const QString target = path.isEmpty() ? defaultPath() : path;
    QFile file(target);
    if (!file.open(QIODevice::ReadOnly))
        return s;

    const QJsonObject o = QJsonDocument::fromJson(file.readAll()).object();
    if (o.isEmpty())
        return s;

    s.refreshIntervalMs = std::clamp(o.value("refresh_interval_ms").toInt(1500), 500, 10000);
    s.defaultRangeIndex = std::clamp(o.value("default_range_index").toInt(1), 0, 6);
    s.chartStyle = std::clamp(o.value("chart_style").toInt(0), 0, 2);
    s.visualEffects = o.value("visual_effects").toBool(true);
    s.showPeakEnvelope = o.value("show_peak_envelope").toBool(true);
    s.uiScalePercent = std::clamp(o.value("ui_scale_percent").toInt(100), 85, 135);
    s.cpuAlertThreshold = std::clamp(o.value("cpu_alert_threshold").toInt(80), 30, 99);
    s.alertsEnabled = o.value("alerts_enabled").toBool(true);
    return s;
}

bool ArgusSettings::save(const QString &path, QString *errorOut) const {
    const QString target = path.isEmpty() ? defaultPath() : path;
    if (!QDir().mkpath(QFileInfo(target).absolutePath())) {
        if (errorOut)
            *errorOut = QStringLiteral("Failed to create config directory.");
        return false;
    }

    QJsonObject o;
    o["refresh_interval_ms"] = refreshIntervalMs;
    o["default_range_index"] = defaultRangeIndex;
    o["chart_style"] = chartStyle;
    o["visual_effects"] = visualEffects;
    o["show_peak_envelope"] = showPeakEnvelope;
    o["ui_scale_percent"] = uiScalePercent;
    o["cpu_alert_threshold"] = cpuAlertThreshold;
    o["alerts_enabled"] = alertsEnabled;

    QSaveFile file(target);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        if (errorOut)
            *errorOut = file.errorString();
        return false;
    }
    const QByteArray bytes = QJsonDocument(o).toJson(QJsonDocument::Indented);
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        if (errorOut)
            *errorOut = file.errorString();
        return false;
    }
    return true;
}
