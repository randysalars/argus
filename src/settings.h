#pragma once

#include <QString>

// User-configurable preferences persisted atomically to ~/.config/argus/settings.json.
struct ArgusSettings {
    int refreshIntervalMs = 1500;   // 750, 1500, 3000, 5000
    int defaultRangeIndex = 1;      // 0=1m .. 6=30d
    int chartStyle = 0;             // 0=Smooth Spline, 1=Crisp Linear, 2=Step Bars
    bool visualEffects = true;      // Glows, pulse beacon, tactile press micro-interactions
    bool showPeakEnvelope = true;   // Dashed peak burst envelope on timeline
    int uiScalePercent = 100;       // 95, 100, 110, 120
    int cpuAlertThreshold = 80;     // 50..95% highlight & alert line
    bool alertsEnabled = true;      // Proactive sustained anomaly desktop alerts & bar badge

    static QString defaultPath();
    static ArgusSettings load(const QString &path = {});
    bool save(const QString &path = {}, QString *errorOut = nullptr) const;
};
