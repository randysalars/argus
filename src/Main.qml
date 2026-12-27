import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1160
    height: 790
    minimumWidth: 880
    minimumHeight: 600
    visible: true
    title: "Argus"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    onActiveChanged: backend.windowActive = active

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property bool modalOpen: help.opened || killDialog.opened || niceDialog.opened
                                      || locksDialog.opened || agentDialog.opened
                                      || settingsDialog.opened || bookmarkDialog.opened
                                      || restartServiceDialog.opened
    readonly property bool typing: searchField.activeFocus || cmdEdit.activeFocus || modalOpen

    property double chartHoverRatio: -1.0
    property bool commandCopied: false
    property bool pointerMotion: false

    // Strong ease-out cubic-bezier(0.23, 1, 0.32, 1) for crisp tactile press & sliding pill motion.
    readonly property var strongEaseOut: [0.23, 1.0, 0.32, 1.0, 1.0, 1.0]

    // Layered surfaces derived live from the active Omarchy theme palette.
    readonly property color surfaceColor: theme.colors.lighter_background
        || (theme.light ? Qt.darker(theme.background, 1.035) : Qt.lighter(theme.background, 1.38))
    readonly property color elevatedColor: theme.light
        ? Qt.darker(win.surfaceColor, 1.03)
        : Qt.lighter(win.surfaceColor, 1.18)
    readonly property color trackColor: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b,
                                                theme.light ? 0.055 : 0.05)
    readonly property color borderColor: theme.colors.selection
        || (theme.light ? "#d2d2dc" : "#2b2b34")
    readonly property color hoverBorderColor: Qt.tint(win.borderColor, Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.42))
    readonly property color mutedText: theme.colors.muted || (theme.light ? "#646470" : "#8c8c9a")
    readonly property color peakTone: theme.colors.orange || theme.colors.yellow || "#ff9e64"
    readonly property color secondaryTone: theme.colors.cyan || theme.colors.blue || "#7dcfff"
    readonly property color dangerTone: theme.colors.red || "#f7768e"
    readonly property color okTone: theme.colors.green || "#9ece6a"

    Timer {
        id: pointerMotionReset
        interval: 220
        repeat: false
        onTriggered: win.pointerMotion = false
    }

    function triggerPointerMotion() {
        win.pointerMotion = true
        pointerMotionReset.restart()
    }

    function sc(px) {
        return Math.max(9, Math.round(px * (backend.uiScalePercent / 100.0)))
    }

    function num(value, decimals) {
        const lang = translator.language
        void lang
        return Number(value).toLocaleString(Qt.locale(), "f", decimals)
    }

    function formatBytes(bytes) {
        const lang = translator.language
        void lang
        const b = Math.max(0, Number(bytes))
        if (b >= 1024 * 1024 * 1024)
            return qsTr("%1 GiB").arg((b / (1024 * 1024 * 1024)).toLocaleString(Qt.locale(), "f", 1))
        if (b >= 1024 * 1024)
            return qsTr("%1 MiB").arg((b / (1024 * 1024)).toLocaleString(Qt.locale(), "f", 0))
        if (b >= 1024)
            return qsTr("%1 KiB").arg((b / 1024).toLocaleString(Qt.locale(), "f", 0))
        return qsTr("%1 B").arg(b.toLocaleString(Qt.locale(), "f", 0))
    }

    function formatTimestamp(ms, includeDate) {
        const lang = translator.language
        void lang
        if (ms <= 0)
            return "—"
        const d = new Date(ms)
        return includeDate
            ? d.toLocaleString(Qt.locale(), "MMM d HH:mm:ss")
            : d.toLocaleTimeString(Qt.locale(), "HH:mm:ss")
    }

    function metricTitle(idx) {
        switch (idx) {
        case 0: return qsTr("CPU")
        case 1: return qsTr("Memory")
        case 2: return qsTr("GPU")
        case 3: return qsTr("Disk")
        case 4: return qsTr("Network")
        case 5: return qsTr("Thermal")
        }
        return qsTr("CPU")
    }

    function formatMetricValue(val, idx) {
        if (idx === 3 || idx === 4)
            return qsTr("%1 MB/s").arg(win.num(val, val < 10 ? 1 : 0))
        if (idx === 5)
            return qsTr("%1 °C").arg(win.num(val, 0))
        return qsTr("%1%").arg(win.num(val, 1))
    }

    function rangeLabel(idx) {
        switch (idx) {
        case 0: return qsTr("1m")
        case 1: return qsTr("15m")
        case 2: return qsTr("1h")
        case 3: return qsTr("6h")
        case 4: return qsTr("24h")
        case 5: return qsTr("7d")
        case 6: return qsTr("30d")
        }
        return qsTr("15m")
    }

    function sortName(col) {
        switch (col) {
        case 0: return qsTr("CPU")
        case 1: return qsTr("Memory")
        case 2: return qsTr("Disk I/O")
        case 3: return qsTr("PID")
        case 4: return qsTr("Name")
        }
        return qsTr("CPU")
    }

    function eventTone(kind) {
        if (kind === "boot")
            return win.okTone
        if (kind === "package")
            return win.secondaryTone
        if (kind === "alert" || kind === "oom")
            return win.dangerTone
        return theme.accent
    }

    // Keyboard shortcuts (keyboard-initiated actions execute in 0 ms with zero transition lag).
    Shortcut { sequence: "?"; enabled: !searchField.activeFocus && !cmdEdit.activeFocus && !hostsField.activeFocus && !bookmarkField.activeFocus; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: ","; enabled: !win.typing; onActivated: settingsDialog.open() }
    Shortcut { sequences: [StandardKey.Preferences]; enabled: !win.modalOpen; onActivated: settingsDialog.open() }
    Shortcut { sequence: "Ctrl+B"; enabled: !win.modalOpen; onActivated: bookmarkDialog.open() }
    Shortcut { sequence: "Q"; enabled: !win.typing; onActivated: Qt.quit() }
    Shortcut { sequence: "Space"; enabled: !win.typing; onActivated: { win.pointerMotion = false; backend.togglePause() } }
    Shortcut {
        sequence: "Escape"
        enabled: !win.modalOpen
        onActivated: {
            if (cmdEdit.activeFocus) {
                cmdEdit.deselect()
                cmdEdit.focus = false
            } else if (searchField.activeFocus || searchField.text !== "") {
                searchField.text = ""
                backend.searchQuery = ""
                searchField.focus = false
            } else if (backend.timeTravel || backend.paused) {
                backend.returnToLive()
            }
        }
    }
    Shortcut { sequence: "/"; enabled: !win.typing; onActivated: searchField.forceActiveFocus() }
    Shortcut { sequences: [StandardKey.Find]; enabled: !win.modalOpen; onActivated: searchField.forceActiveFocus() }
    Shortcut { sequence: "1"; enabled: !win.typing; onActivated: { win.pointerMotion = false; backend.setRangeIndex(0) } }
    Shortcut { sequence: "2"; enabled: !win.typing; onActivated: { win.pointerMotion = false; backend.setRangeIndex(1) } }
    Shortcut { sequence: "3"; enabled: !win.typing; onActivated: { win.pointerMotion = false; backend.setRangeIndex(2) } }
    Shortcut { sequence: "4"; enabled: !win.typing; onActivated: { win.pointerMotion = false; backend.setRangeIndex(3) } }
    Shortcut { sequence: "5"; enabled: !win.typing; onActivated: { win.pointerMotion = false; backend.setRangeIndex(4) } }
    Shortcut { sequence: "6"; enabled: !win.typing; onActivated: { win.pointerMotion = false; backend.setRangeIndex(5) } }
    Shortcut { sequence: "7"; enabled: !win.typing; onActivated: { win.pointerMotion = false; backend.setRangeIndex(6) } }
    Shortcut { sequence: "M"; enabled: !win.typing; onActivated: { win.pointerMotion = false; backend.cycleMetric() } }
    Shortcut { sequence: "O"; enabled: !win.typing; onActivated: { win.pointerMotion = false; backend.cycleOverlayMetric() } }
    Shortcut { sequence: "["; enabled: !win.typing; onActivated: { win.pointerMotion = false; backend.stepTimeTravel(-1) } }
    Shortcut { sequence: "]"; enabled: !win.typing; onActivated: { win.pointerMotion = false; backend.stepTimeTravel(1) } }
    Shortcut { sequence: "L"; enabled: !win.typing; onActivated: { win.pointerMotion = false; backend.returnToLive() } }
    Shortcut { sequence: "S"; enabled: !win.typing; onActivated: backend.cycleSortColumn() }
    Shortcut { sequence: "T"; enabled: !win.typing && !backend.timeTravel; onActivated: { win.pointerMotion = false; backend.toggleTreeMode() } }
    Shortcut { sequence: "G"; enabled: !win.typing; onActivated: { win.pointerMotion = false; backend.toggleAppsMode() } }
    Shortcut { sequence: "J"; enabled: !win.typing; onActivated: { win.pointerMotion = false; backend.setInspectorTab(backend.inspectorTab === 0 ? 1 : 0) } }
    Shortcut {
        sequence: "Return"
        enabled: !win.typing && backend.processViewMode === 2 && backend.selectedPid > 0
        onActivated: { win.pointerMotion = false; backend.drillIntoSelectedGroup() }
    }
    Shortcut { sequence: "Up"; enabled: !win.typing; onActivated: backend.moveSelection(-1) }
    Shortcut { sequence: "Down"; enabled: !win.typing; onActivated: backend.moveSelection(1) }
    Shortcut {
        sequence: "K"
        enabled: !win.typing && !backend.timeTravel && backend.selectedPid > 1
        onActivated: killDialog.open()
    }
    Shortcut {
        sequence: "Delete"
        enabled: !win.typing && !backend.timeTravel && backend.selectedPid > 1
        onActivated: killDialog.open()
    }
    Shortcut {
        sequence: "P"
        enabled: !win.typing && !backend.timeTravel && backend.selectedPid > 1
        onActivated: niceDialog.open()
    }
    Shortcut {
        sequence: "F"
        enabled: !win.typing
        onActivated: locksDialog.open()
    }
    Shortcut {
        sequence: "B"
        enabled: !win.typing && !backend.isRemoteHost
        onActivated: backend.toggleBackgroundService()
    }
    Shortcut {
        sequence: "H"
        enabled: !win.typing
        onActivated: { win.pointerMotion = false; backend.cycleHost() }
    }
    Shortcut {
        sequence: "A"
        enabled: !win.typing
        onActivated: agentDialog.open()
    }

    Connections {
        target: backend
        function onStateChanged() { timelineCanvas.requestPaint() }
        function onMetricIndexChanged() { timelineCanvas.requestPaint() }
        function onOverlayMetricChanged() { timelineCanvas.requestPaint() }
        function onRangeIndexChanged() { timelineCanvas.requestPaint() }
        function onSettingsChanged() { timelineCanvas.requestPaint() }
        function onFilterChanged() {
            if (searchField.text !== backend.searchQuery)
                searchField.text = backend.searchQuery
        }
    }
    Connections {
        target: theme
        function onChanged() { timelineCanvas.requestPaint() }
    }
    Connections {
        target: translator
        function onChanged() { timelineCanvas.requestPaint() }
    }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        // Subtle ambient top glow washing the header when visual effects are active.
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: 150
            visible: backend.visualEffects
            gradient: Gradient {
                GradientStop {
                    position: 0.0
                    color: backend.timeTravel
                        ? Qt.rgba(win.peakTone.r, win.peakTone.g, win.peakTone.b, theme.light ? 0.11 : 0.09)
                        : Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, theme.light ? 0.08 : 0.065)
                }
                GradientStop { position: 1.0; color: "transparent" }
            }
        }

        DropArea {
            anchors.fill: parent
            onDropped: function(drop) {
                if (drop.hasUrls && drop.urls.length > 0) {
                    const dropped = drop.urls[0].toString()
                    lockPathField.text = dropped
                    backend.inspectFileLocks(dropped)
                    locksDialog.open()
                }
            }
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 14
            spacing: 10

            // 1. Decluttered Header Bar: live beacon, unified sliding fleet host track, DB status, tools & settings.
            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Rectangle {
                    objectName: "modeBadge"
                    Layout.preferredHeight: 30
                    implicitWidth: badgeRow.implicitWidth + 20
                    radius: Math.min(5, theme.radius)
                    color: backend.timeTravel
                        ? Qt.rgba(win.peakTone.r, win.peakTone.g, win.peakTone.b, 0.2)
                        : (backend.paused
                           ? Qt.rgba(win.mutedText.r, win.mutedText.g, win.mutedText.b, 0.22)
                           : Qt.rgba(win.okTone.r, win.okTone.g, win.okTone.b, 0.16))
                    border.width: 1
                    border.color: backend.timeTravel ? win.peakTone : (backend.paused ? win.mutedText : win.okTone)

                    RowLayout {
                        id: badgeRow
                        anchors.centerIn: parent
                        spacing: 7

                        Item {
                            Layout.preferredWidth: 10
                            Layout.preferredHeight: 10

                            // GPU-only scale + opacity pulse ring while actively streaming live metrics.
                            Rectangle {
                                id: beaconHalo
                                anchors.centerIn: parent
                                width: 8
                                height: 8
                                radius: 4
                                color: win.okTone
                                visible: backend.visualEffects && win.active && !backend.timeTravel && !backend.paused
                                SequentialAnimation {
                                    running: beaconHalo.visible
                                    loops: Animation.Infinite
                                    ParallelAnimation {
                                        NumberAnimation { target: beaconHalo; property: "scale"; from: 0.95; to: 2.1; duration: 1500; easing.type: Easing.OutCubic }
                                        NumberAnimation { target: beaconHalo; property: "opacity"; from: 0.65; to: 0.0; duration: 1500; easing.type: Easing.OutCubic }
                                    }
                                    PauseAnimation { duration: 400 }
                                }
                            }

                            Rectangle {
                                anchors.centerIn: parent
                                width: 8
                                height: 8
                                radius: 4
                                color: backend.timeTravel ? win.peakTone : (backend.paused ? win.mutedText : win.okTone)
                            }
                        }

                        Label {
                            objectName: "modeBadgeText"
                            font.pixelSize: win.sc(12)
                            font.bold: true
                            color: theme.foreground
                            text: backend.timeTravel
                                ? qsTr("TIME TRAVEL · %1").arg(win.formatTimestamp(backend.scrubbedTimestampMs, backend.rangeIndex >= 4))
                                : (backend.paused ? qsTr("PAUSED") : qsTr("LIVE"))
                        }
                    }
                }

                Button {
                    id: returnLiveButton
                    objectName: "returnLiveButton"
                    visible: backend.timeTravel || backend.paused
                    Layout.preferredHeight: 30
                    text: qsTr("Return to Live")
                    highlighted: true
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    onClicked: backend.returnToLive()
                    contentItem: Label {
                        text: returnLiveButton.text
                        font.pixelSize: win.sc(12)
                        font.bold: true
                        color: theme.accentForeground
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }

                Rectangle {
                    objectName: "headerAskAgentButton"
                    visible: backend.timeTravel
                    Layout.preferredHeight: 30
                    implicitWidth: headerAgentLbl.implicitWidth + 18
                    radius: Math.min(5, theme.radius)
                    scale: (backend.visualEffects && headerAgentArea.pressed) ? 0.97 : 1.0
                    color: headerAgentArea.containsMouse
                        ? Qt.rgba(win.peakTone.r, win.peakTone.g, win.peakTone.b, 0.28)
                        : Qt.rgba(win.peakTone.r, win.peakTone.g, win.peakTone.b, 0.16)
                    border.width: 1
                    border.color: win.peakTone
                    Behavior on scale {
                        enabled: backend.visualEffects
                        NumberAnimation { duration: 130; easing.type: Easing.BezierSpline; easing.bezierCurve: win.strongEaseOut }
                    }

                    Label {
                        id: headerAgentLbl
                        anchors.centerIn: parent
                        font.pixelSize: win.sc(12)
                        font.bold: true
                        color: theme.foreground
                        text: qsTr("Ask Agent")
                    }
                    MouseArea {
                        id: headerAgentArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: agentDialog.open()
                    }
                }

                // Unified Sliding Fleet Host Switcher with Live Peer CPU Health Badges (e.g. workstation · 28% | render-node · 44%).
                Rectangle {
                    id: hostTrack
                    visible: backend.availableHosts.length > 1
                    readonly property int hostCount: Math.max(1, backend.availableHosts.length)
                    readonly property int segWidth: win.sc(126)
                    readonly property int pad: 2
                    readonly property int activeIdx: Math.max(0, backend.availableHosts.indexOf(backend.activeHost))

                    Layout.preferredHeight: 30
                    Layout.preferredWidth: hostCount * segWidth + pad * 2
                    LayoutMirroring.enabled: false
                    radius: Math.min(5, theme.radius)
                    color: win.trackColor
                    border.width: 1
                    border.color: win.borderColor

                    Rectangle {
                        x: hostTrack.pad
                        y: hostTrack.pad
                        width: hostTrack.segWidth
                        height: hostTrack.height - hostTrack.pad * 2
                        radius: Math.max(0, Math.min(4, theme.radius - 1))
                        color: theme.accent
                        transform: Translate {
                            x: (win.rightToLeft ? (hostTrack.hostCount - 1 - hostTrack.activeIdx) : hostTrack.activeIdx) * hostTrack.segWidth
                            Behavior on x {
                                enabled: backend.visualEffects && win.pointerMotion
                                NumberAnimation { duration: 160; easing.type: Easing.BezierSpline; easing.bezierCurve: win.strongEaseOut }
                            }
                        }
                    }

                    Row {
                        x: hostTrack.pad
                        y: hostTrack.pad
                        LayoutMirroring.enabled: win.rightToLeft

                        Repeater {
                            model: backend.availableHosts
                            delegate: Item {
                                id: hostSeg
                                required property string modelData
                                required property int index
                                readonly property bool isActiveHost: backend.activeHost === modelData
                                readonly property var peerCpu: backend.hostCpuMap[modelData]

                                objectName: "hostPill_" + index
                                width: hostTrack.segWidth
                                height: hostTrack.height - hostTrack.pad * 2
                                scale: (backend.visualEffects && hostPillArea.pressed) ? 0.96 : 1.0
                                Behavior on scale {
                                    enabled: backend.visualEffects
                                    NumberAnimation { duration: 120; easing.type: Easing.BezierSpline; easing.bezierCurve: win.strongEaseOut }
                                }

                                Label {
                                    anchors.centerIn: parent
                                    width: parent.width - 12
                                    horizontalAlignment: Text.AlignHCenter
                                    elide: Text.ElideRight
                                    font.pixelSize: win.sc(11)
                                    font.bold: hostSeg.isActiveHost
                                    color: hostSeg.isActiveHost
                                        ? theme.accentForeground
                                        : (hostPillArea.containsMouse ? theme.foreground : win.mutedText)
                                    text: (hostSeg.peerCpu !== undefined && Number(hostSeg.peerCpu) >= 0)
                                        ? qsTr("%1 · %2%").arg(modelData).arg(win.num(hostSeg.peerCpu, 0))
                                        : modelData
                                }
                                MouseArea {
                                    id: hostPillArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        win.triggerPointerMotion()
                                        backend.setActiveHost(modelData)
                                    }
                                }
                            }
                        }
                    }
                }

                Label {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    font.pixelSize: win.sc(11)
                    font.family: "monospace"
                    color: win.mutedText
                    text: qsTr("%Ln snapshots", "", backend.recordedSamplesCount) + " · " + win.formatBytes(backend.databaseSizeBytes)
                }

                // 24/7 Background Recorder toggle pill.
                Rectangle {
                    visible: !backend.isRemoteHost && !backend.timeTravel
                    Layout.preferredHeight: 30
                    implicitWidth: recRow.implicitWidth + 16
                    radius: Math.min(5, theme.radius)
                    scale: (backend.visualEffects && recArea.pressed) ? 0.97 : 1.0
                    color: backend.backgroundServiceEnabled
                        ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16)
                        : (recArea.containsMouse ? win.elevatedColor : win.surfaceColor)
                    border.width: 1
                    border.color: backend.backgroundServiceEnabled ? theme.accent : win.borderColor
                    Behavior on scale {
                        enabled: backend.visualEffects
                        NumberAnimation { duration: 130; easing.type: Easing.BezierSpline; easing.bezierCurve: win.strongEaseOut }
                    }

                    RowLayout {
                        id: recRow
                        anchors.centerIn: parent
                        spacing: 6

                        Rectangle {
                            Layout.preferredWidth: 7
                            Layout.preferredHeight: 7
                            radius: 4
                            color: backend.backgroundServiceEnabled ? theme.accent : win.mutedText
                        }
                        Label {
                            font.pixelSize: win.sc(11)
                            color: theme.foreground
                            text: backend.backgroundServiceEnabled ? qsTr("24/7 Recorder On") : qsTr("24/7 Recorder Off")
                        }
                    }
                    MouseArea {
                        id: recArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: backend.toggleBackgroundService()
                    }
                }

                Rectangle {
                    Layout.preferredHeight: 30
                    implicitWidth: locksBtnLabel.implicitWidth + 16
                    radius: Math.min(5, theme.radius)
                    scale: (backend.visualEffects && locksBtnArea.pressed) ? 0.97 : 1.0
                    color: locksBtnArea.containsMouse ? win.elevatedColor : win.surfaceColor
                    border.width: 1
                    border.color: locksBtnArea.containsMouse ? win.hoverBorderColor : win.borderColor
                    Behavior on scale {
                        enabled: backend.visualEffects
                        NumberAnimation { duration: 130; easing.type: Easing.BezierSpline; easing.bezierCurve: win.strongEaseOut }
                    }

                    Label {
                        id: locksBtnLabel
                        anchors.centerIn: parent
                        font.pixelSize: win.sc(11)
                        text: qsTr("File Locks")
                    }
                    MouseArea {
                        id: locksBtnArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: locksDialog.open()
                    }
                }

                Rectangle {
                    objectName: "settingsButton"
                    Layout.preferredHeight: 30
                    implicitWidth: settingsBtnLabel.implicitWidth + 16
                    radius: Math.min(5, theme.radius)
                    scale: (backend.visualEffects && settingsBtnArea.pressed) ? 0.97 : 1.0
                    color: settingsBtnArea.containsMouse ? win.elevatedColor : win.surfaceColor
                    border.width: 1
                    border.color: settingsBtnArea.containsMouse ? win.hoverBorderColor : win.borderColor
                    Behavior on scale {
                        enabled: backend.visualEffects
                        NumberAnimation { duration: 130; easing.type: Easing.BezierSpline; easing.bezierCurve: win.strongEaseOut }
                    }

                    Label {
                        id: settingsBtnLabel
                        anchors.centerIn: parent
                        font.pixelSize: win.sc(11)
                        text: qsTr("Settings")
                    }
                    MouseArea {
                        id: settingsBtnArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: settingsDialog.open()
                    }
                }

                Rectangle {
                    objectName: "helpButton"
                    Layout.preferredHeight: 30
                    Layout.preferredWidth: 30
                    radius: Math.min(5, theme.radius)
                    scale: (backend.visualEffects && helpBtnArea.pressed) ? 0.96 : 1.0
                    color: helpBtnArea.containsMouse ? win.elevatedColor : win.surfaceColor
                    border.width: 1
                    border.color: helpBtnArea.containsMouse ? win.hoverBorderColor : win.borderColor
                    Behavior on scale {
                        enabled: backend.visualEffects
                        NumberAnimation { duration: 130; easing.type: Easing.BezierSpline; easing.bezierCurve: win.strongEaseOut }
                    }

                    Label {
                        anchors.centerIn: parent
                        text: "?"
                        font.bold: true
                        font.pixelSize: win.sc(13)
                    }
                    MouseArea {
                        id: helpBtnArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: help.opened ? help.close() : help.open()
                    }
                }
            }

            // Optional error banner ("Say what's wrong").
            Rectangle {
                visible: backend.errorDetail !== ""
                Layout.fillWidth: true
                Layout.preferredHeight: 34
                radius: Math.min(4, theme.radius)
                color: Qt.rgba(win.dangerTone.r, win.dangerTone.g, win.dangerTone.b, 0.16)
                border.width: 1
                border.color: win.dangerTone

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 8

                    Label {
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        font.pixelSize: win.sc(12)
                        color: theme.foreground
                        text: backend.errorDetail
                    }
                    Label {
                        font.pixelSize: win.sc(12)
                        font.bold: true
                        color: theme.accent
                        text: qsTr("Dismiss")
                        MouseArea {
                            anchors.fill: parent
                            onClicked: backend.clearError()
                        }
                    }
                }
            }

            // 2. Six aviation-style metric cards with live 30-point background sparklines & Shift+Click dual-metric overlay.
            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Repeater {
                    model: [
                        {
                            idx: 0,
                            label: qsTr("CPU"),
                            value: qsTr("%1%").arg(win.num(backend.cpuPercent, 1)),
                            sub: qsTr("%1 cores · Load %2").arg(backend.logicalCores).arg(win.num(backend.loadAvg1, 2)),
                            ratio: Math.min(1.0, Math.max(0.0, backend.cpuPercent / 100.0)),
                            hot: backend.cpuPercent >= backend.cpuAlertThreshold
                        },
                        {
                            idx: 1,
                            label: qsTr("Memory"),
                            value: qsTr("%1%").arg(win.num(backend.memPercent, 1)),
                            sub: qsTr("%1 / %2").arg(win.formatBytes(backend.memUsedBytes)).arg(win.formatBytes(backend.memTotalBytes)),
                            ratio: Math.min(1.0, Math.max(0.0, backend.memPercent / 100.0)),
                            hot: backend.memPercent >= backend.cpuAlertThreshold
                        },
                        {
                            idx: 2,
                            label: qsTr("GPU"),
                            value: backend.hasGpu ? qsTr("%1%").arg(win.num(backend.gpuPercent, 0)) : "—",
                            sub: backend.gpuWatts > 0
                                ? qsTr("%1 W").arg(win.num(backend.gpuWatts, 0))
                                : (backend.gpuVramTotalBytes > 0 ? win.formatBytes(backend.gpuVramUsedBytes) : qsTr("No sensor")),
                            ratio: backend.hasGpu ? Math.min(1.0, Math.max(0.0, backend.gpuPercent / 100.0)) : 0.0,
                            hot: backend.hasGpu && backend.gpuPercent >= backend.cpuAlertThreshold
                        },
                        {
                            idx: 3,
                            label: qsTr("Disk"),
                            value: qsTr("%1 MB/s").arg(win.num(backend.diskReadMbs + backend.diskWriteMbs, 1)),
                            sub: qsTr("R %1 · W %2").arg(win.num(backend.diskReadMbs, 1)).arg(win.num(backend.diskWriteMbs, 1)),
                            ratio: Math.min(1.0, Math.max(0.0, (backend.diskReadMbs + backend.diskWriteMbs) / 250.0)),
                            hot: false
                        },
                        {
                            idx: 4,
                            label: qsTr("Network"),
                            value: qsTr("%1 MB/s").arg(win.num(backend.netRxMbs + backend.netTxMbs, 1)),
                            sub: qsTr("Down %1 · Up %2").arg(win.num(backend.netRxMbs, 1)).arg(win.num(backend.netTxMbs, 1)),
                            ratio: Math.min(1.0, Math.max(0.0, (backend.netRxMbs + backend.netTxMbs) / 100.0)),
                            hot: false
                        },
                        {
                            idx: 5,
                            label: qsTr("Thermal"),
                            value: backend.cpuTempC > 0 ? qsTr("%1 °C").arg(win.num(backend.cpuTempC, 0)) : "—",
                            sub: backend.gpuTempC > 0
                                ? qsTr("GPU %1 °C").arg(win.num(backend.gpuTempC, 0))
                                : (backend.nvmeTempC > 0 ? qsTr("NVMe %1 °C").arg(win.num(backend.nvmeTempC, 0)) : qsTr("Sensors")),
                            ratio: backend.cpuTempC > 0 ? Math.min(1.0, Math.max(0.0, backend.cpuTempC / 100.0)) : 0.0,
                            hot: backend.cpuTempC >= 85
                        }
                    ]

                    delegate: Rectangle {
                        id: metricCard
                        required property var modelData
                        readonly property bool selected: backend.metricIndex === modelData.idx
                        readonly property bool isOverlay: backend.overlayMetricIndex === modelData.idx
                        readonly property var sparkSeries: backend.cardSparklines.length > modelData.idx
                            ? backend.cardSparklines[modelData.idx]
                            : []
                        readonly property color barTone: modelData.hot
                            ? win.dangerTone
                            : (selected ? theme.accent : win.secondaryTone)

                        onSparkSeriesChanged: miniSparkCanvas.requestPaint()

                        objectName: "metricCard_" + modelData.idx
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        Layout.preferredHeight: 82
                        radius: Math.min(6, theme.radius)
                        clip: true
                        scale: (backend.visualEffects && cardArea.pressed) ? 0.975 : 1.0
                        color: selected
                            ? Qt.tint(win.surfaceColor, Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, theme.light ? 0.08 : 0.07))
                            : (isOverlay
                               ? Qt.tint(win.surfaceColor, Qt.rgba(win.secondaryTone.r, win.secondaryTone.g, win.secondaryTone.b, theme.light ? 0.08 : 0.07))
                               : (cardArea.containsMouse ? win.elevatedColor : win.surfaceColor))
                        border.width: (selected || isOverlay) ? 2 : 1
                        border.color: modelData.hot
                            ? win.dangerTone
                            : (selected ? theme.accent : (isOverlay ? win.secondaryTone : (cardArea.containsMouse ? win.hoverBorderColor : win.borderColor)))

                        Behavior on scale {
                            enabled: backend.visualEffects
                            NumberAnimation { duration: 130; easing.type: Easing.BezierSpline; easing.bezierCurve: win.strongEaseOut }
                        }
                        Behavior on color {
                            enabled: backend.visualEffects
                            ColorAnimation { duration: 150; easing.type: Easing.OutCubic }
                        }

                        // Subtle 30-point background sparkline waveform across the lower half of each metric card.
                        Canvas {
                            id: miniSparkCanvas
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            anchors.bottomMargin: 3
                            height: 36
                            LayoutMirroring.enabled: false
                            opacity: (metricCard.selected || metricCard.isOverlay) ? 0.48 : 0.28

                            Connections {
                                target: theme
                                function onChanged() { miniSparkCanvas.requestPaint() }
                            }

                            onPaint: {
                                const ctx = getContext("2d")
                                const w = width
                                const h = height
                                ctx.clearRect(0, 0, w, h)
                                const pts = metricCard.sparkSeries
                                if (!pts || pts.length < 2 || w < 16 || h < 10)
                                    return

                                const tone = metricCard.barTone
                                const n = pts.length
                                function px(i) { return (i / (n - 1)) * w }
                                function py(v) { return h - Math.max(0.03, Math.min(0.96, Number(v || 0))) * (h - 4) - 1 }

                                const grad = ctx.createLinearGradient(0, 0, 0, h)
                                grad.addColorStop(0.0, Qt.rgba(tone.r, tone.g, tone.b, 0.34))
                                grad.addColorStop(1.0, Qt.rgba(tone.r, tone.g, tone.b, 0.01))

                                ctx.fillStyle = grad
                                ctx.beginPath()
                                ctx.moveTo(0, h)
                                ctx.lineTo(px(0), py(pts[0]))
                                for (let i = 0; i < n - 1; ++i) {
                                    const mx = (px(i) + px(i + 1)) * 0.5
                                    const my = (py(pts[i]) + py(pts[i + 1])) * 0.5
                                    ctx.quadraticCurveTo(px(i), py(pts[i]), mx, my)
                                }
                                ctx.lineTo(px(n - 1), py(pts[n - 1]))
                                ctx.lineTo(w, h)
                                ctx.closePath()
                                ctx.fill()

                                ctx.strokeStyle = Qt.rgba(tone.r, tone.g, tone.b, 0.85)
                                ctx.lineWidth = 1.35
                                ctx.beginPath()
                                ctx.moveTo(px(0), py(pts[0]))
                                for (let j = 0; j < n - 1; ++j) {
                                    const mx2 = (px(j) + px(j + 1)) * 0.5
                                    const my2 = (py(pts[j]) + py(pts[j + 1])) * 0.5
                                    ctx.quadraticCurveTo(px(j), py(pts[j]), mx2, my2)
                                }
                                ctx.lineTo(px(n - 1), py(pts[n - 1]))
                                ctx.stroke()
                            }
                        }

                        // Top luminous hairline when selected, overlaid, or hot.
                        Rectangle {
                            visible: backend.visualEffects && (metricCard.selected || metricCard.isOverlay || modelData.hot)
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            height: 2
                            color: modelData.hot ? win.dangerTone : (metricCard.selected ? theme.accent : win.secondaryTone)
                            opacity: 0.88
                        }

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            anchors.topMargin: 8
                            anchors.bottomMargin: 10
                            spacing: 2

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 4

                                Label {
                                    Layout.fillWidth: true
                                    text: modelData.label
                                    font.pixelSize: win.sc(11)
                                    font.bold: true
                                    color: modelData.hot
                                        ? win.dangerTone
                                        : (metricCard.selected ? theme.accent : (metricCard.isOverlay ? win.secondaryTone : win.mutedText))
                                    elide: Text.ElideRight
                                }

                                Rectangle {
                                    visible: metricCard.isOverlay
                                    Layout.preferredHeight: 15
                                    implicitWidth: ovTagLbl.implicitWidth + 8
                                    radius: Math.min(3, theme.radius)
                                    color: Qt.rgba(win.secondaryTone.r, win.secondaryTone.g, win.secondaryTone.b, 0.2)

                                    Label {
                                        id: ovTagLbl
                                        anchors.centerIn: parent
                                        font.pixelSize: win.sc(9)
                                        font.bold: true
                                        color: win.secondaryTone
                                        text: qsTr("Overlay")
                                    }
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                text: modelData.value
                                font.pixelSize: win.sc(18)
                                font.family: "monospace"
                                font.bold: true
                                color: theme.foreground
                                elide: Text.ElideRight
                            }
                            Label {
                                Layout.fillWidth: true
                                text: modelData.sub
                                font.pixelSize: win.sc(10)
                                color: win.mutedText
                                elide: Text.ElideRight
                            }
                        }

                        // Bottom live load gauge track + GPU xScale fill bar (horizontal-only transform, zero layout reflow).
                        Rectangle {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            height: 3
                            color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.06)

                            Rectangle {
                                width: parent.width
                                height: parent.height
                                color: metricCard.barTone
                                opacity: metricCard.selected || metricCard.isOverlay || modelData.hot ? 0.95 : 0.55
                                transform: Scale {
                                    xScale: Math.max(0.01, Number(modelData.ratio || 0))
                                    Behavior on xScale {
                                        enabled: backend.visualEffects
                                        NumberAnimation { duration: 220; easing.type: Easing.OutCubic }
                                    }
                                }
                            }
                        }

                        MouseArea {
                            id: cardArea
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            cursorShape: Qt.PointingHandCursor
                            onClicked: function(mouse) {
                                if (mouse.button === Qt.RightButton || (mouse.modifiers & Qt.ShiftModifier))
                                    backend.toggleOverlayMetric(modelData.idx)
                                else
                                    backend.setMetricIndex(modelData.idx)
                            }
                        }
                    }
                }
            }

            // 3. Interactive 30-day Time-Travel Timeline Card + Sliding Range Selector + Event Pins + Spike Strip.
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: backend.spikeEvents.length > 0 ? 228 : 196
                radius: theme.radius
                color: win.surfaceColor
                border.width: 1
                border.color: backend.timeTravel ? win.peakTone : win.borderColor

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 6

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Label {
                            font.pixelSize: win.sc(12)
                            font.bold: true
                            color: theme.foreground
                            text: qsTr("%1 Timeline (%2)").arg(win.metricTitle(backend.metricIndex)).arg(win.rangeLabel(backend.rangeIndex))
                        }

                        // Active secondary overlay legend chip (click to clear).
                        Rectangle {
                            objectName: "overlayLegendChip"
                            visible: backend.overlayMetricIndex >= 0
                            Layout.preferredHeight: 22
                            implicitWidth: ovChipLbl.implicitWidth + 14
                            radius: Math.min(4, theme.radius)
                            color: Qt.rgba(win.secondaryTone.r, win.secondaryTone.g, win.secondaryTone.b, 0.18)
                            border.width: 1
                            border.color: win.secondaryTone

                            Label {
                                id: ovChipLbl
                                anchors.centerIn: parent
                                font.pixelSize: win.sc(10)
                                font.bold: true
                                color: win.secondaryTone
                                text: qsTr("+ %1 ×").arg(win.metricTitle(backend.overlayMetricIndex))
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: backend.setOverlayMetricIndex(-1)
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            font.pixelSize: win.sc(11)
                            color: win.chartHoverRatio >= 0 ? theme.accent : win.mutedText
                            text: {
                                if (win.chartHoverRatio >= 0) {
                                    const nearEv = backend.eventNearRatio(win.chartHoverRatio)
                                    if (nearEv.label !== undefined) {
                                        return qsTr("%1 · %2")
                                            .arg(win.formatTimestamp(nearEv.ts, true))
                                            .arg(nearEv.label)
                                    }
                                    const sample = backend.sampleNearRatio(win.chartHoverRatio)
                                    if (sample.avg !== undefined) {
                                        const baseTxt = qsTr("%1 · Avg %2 · Peak %3")
                                            .arg(win.formatTimestamp(sample.ts, backend.rangeIndex >= 4))
                                            .arg(win.formatMetricValue(sample.avg, backend.metricIndex))
                                            .arg(win.formatMetricValue(sample.peak, backend.metricIndex))
                                        if (backend.overlayMetricIndex >= 0 && sample.overlayAvg !== undefined) {
                                            return baseTxt + " · " + win.metricTitle(backend.overlayMetricIndex)
                                                + " " + win.formatMetricValue(sample.overlayAvg, backend.overlayMetricIndex)
                                        }
                                        return baseTxt
                                    }
                                }
                                return qsTr("Click or drag to time-travel · Shift+Click a card to overlay")
                            }
                        }

                        // Manual timeline bookmark button (`Ctrl+B`).
                        Rectangle {
                            objectName: "addBookmarkButton"
                            Layout.preferredHeight: 26
                            implicitWidth: addNoteLbl.implicitWidth + 14
                            radius: Math.min(4, theme.radius)
                            scale: (backend.visualEffects && addNoteArea.pressed) ? 0.96 : 1.0
                            color: addNoteArea.containsMouse ? win.elevatedColor : win.trackColor
                            border.width: 1
                            border.color: addNoteArea.containsMouse ? win.hoverBorderColor : win.borderColor
                            Behavior on scale {
                                enabled: backend.visualEffects
                                NumberAnimation { duration: 120; easing.type: Easing.BezierSpline; easing.bezierCurve: win.strongEaseOut }
                            }

                            Label {
                                id: addNoteLbl
                                anchors.centerIn: parent
                                font.pixelSize: win.sc(11)
                                font.bold: true
                                color: theme.foreground
                                text: qsTr("+ Note")
                            }
                            MouseArea {
                                id: addNoteArea
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: bookmarkDialog.open()
                            }
                        }

                        // Unified Sliding Range Segmented Control (1m .. 30d), spatially attached to the chart it controls.
                        Rectangle {
                            id: rangeTrack
                            readonly property int segCount: 7
                            readonly property int segWidth: win.sc(36)
                            readonly property int pad: 2

                            Layout.preferredHeight: 26
                            Layout.preferredWidth: segCount * segWidth + pad * 2
                            LayoutMirroring.enabled: false
                            radius: Math.min(5, theme.radius)
                            color: win.trackColor
                            border.width: 1
                            border.color: win.borderColor

                            Rectangle {
                                x: rangeTrack.pad
                                y: rangeTrack.pad
                                width: rangeTrack.segWidth
                                height: rangeTrack.height - rangeTrack.pad * 2
                                radius: Math.max(0, Math.min(4, theme.radius - 1))
                                color: theme.accent
                                transform: Translate {
                                    x: (win.rightToLeft ? (rangeTrack.segCount - 1 - backend.rangeIndex) : backend.rangeIndex) * rangeTrack.segWidth
                                    Behavior on x {
                                        enabled: backend.visualEffects && win.pointerMotion
                                        NumberAnimation { duration: 160; easing.type: Easing.BezierSpline; easing.bezierCurve: win.strongEaseOut }
                                    }
                                }
                            }

                            Row {
                                x: rangeTrack.pad
                                y: rangeTrack.pad
                                LayoutMirroring.enabled: win.rightToLeft

                                Repeater {
                                    model: rangeTrack.segCount
                                    delegate: Item {
                                        required property int index
                                        objectName: "rangePill_" + index
                                        width: rangeTrack.segWidth
                                        height: rangeTrack.height - rangeTrack.pad * 2
                                        scale: (backend.visualEffects && rangeArea.pressed) ? 0.95 : 1.0
                                        Behavior on scale {
                                            enabled: backend.visualEffects
                                            NumberAnimation { duration: 120; easing.type: Easing.BezierSpline; easing.bezierCurve: win.strongEaseOut }
                                        }

                                        Label {
                                            anchors.centerIn: parent
                                            text: win.rangeLabel(index)
                                            font.pixelSize: win.sc(11)
                                            font.bold: backend.rangeIndex === index
                                            color: backend.rangeIndex === index
                                                ? theme.accentForeground
                                                : (rangeArea.containsMouse ? theme.foreground : win.mutedText)
                                        }
                                        MouseArea {
                                            id: rangeArea
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                win.triggerPointerMotion()
                                                backend.setRangeIndex(index)
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Chronological left-to-right timeline canvas (Spline / Linear / Step Bars + Overlay + Event Pins + Loupe).
                    Item {
                        id: chartHost
                        objectName: "timelineChart"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        LayoutMirroring.enabled: false

                        readonly property real leftPad: 8
                        readonly property real rightPad: 58
                        readonly property real topPad: 12
                        readonly property real bottomPad: 20

                        Canvas {
                            id: timelineCanvas
                            anchors.fill: parent
                            renderStrategy: Canvas.Immediate

                            onPaint: {
                                const ctx = getContext("2d")
                                const w = width
                                const h = height
                                ctx.clearRect(0, 0, w, h)
                                if (w < 40 || h < 30)
                                    return

                                const lPad = chartHost.leftPad
                                const rPad = chartHost.rightPad
                                const tPad = chartHost.topPad
                                const bPad = chartHost.bottomPad
                                const plotW = Math.max(10, w - lPad - rPad)
                                const plotH = Math.max(10, h - tPad - bPad)
                                const baseY = tPad + plotH
                                const maxVal = Math.max(1, backend.chartMaxValue)
                                const ovMaxVal = Math.max(1, backend.overlayMaxValue)
                                const startMs = backend.windowStartMs
                                const endMs = backend.windowEndMs
                                const spanMs = Math.max(1, endMs - startMs)
                                const fx = backend.visualEffects
                                const styleMode = backend.chartStyle // 0=Spline, 1=Linear, 2=Bars
                                const hasOverlayMetric = backend.overlayMetricIndex >= 0

                                function xFor(ts) {
                                    const r = Math.max(0, Math.min(1, (ts - startMs) / spanMs))
                                    return lPad + r * plotW
                                }
                                function yFor(v) {
                                    const r = Math.max(0, Math.min(1, v / maxVal))
                                    return tPad + plotH * (1.0 - r)
                                }
                                function yForOverlay(v) {
                                    const r = Math.max(0, Math.min(1, v / ovMaxVal))
                                    return tPad + plotH * (1.0 - r)
                                }

                                // Monotone cubic Hermite spline path builder (zero spike overshoot).
                                function traceCurve(pts, propName, moveFirst) {
                                    if (pts.length === 0)
                                        return
                                    if (moveFirst)
                                        ctx.moveTo(pts[0].x, pts[0][propName])
                                    else
                                        ctx.lineTo(pts[0].x, pts[0][propName])

                                    if (styleMode === 1 || pts.length < 3) {
                                        for (let i = 1; i < pts.length; ++i)
                                            ctx.lineTo(pts[i].x, pts[i][propName])
                                        return
                                    }

                                    const n = pts.length
                                    const dx = new Array(n - 1)
                                    const dy = new Array(n - 1)
                                    const m = new Array(n - 1)
                                    for (let i = 0; i < n - 1; ++i) {
                                        dx[i] = Math.max(0.5, pts[i + 1].x - pts[i].x)
                                        dy[i] = pts[i + 1][propName] - pts[i][propName]
                                        m[i] = dy[i] / dx[i]
                                    }
                                    const tangents = new Array(n)
                                    tangents[0] = m[0]
                                    tangents[n - 1] = m[n - 2]
                                    for (let i = 1; i < n - 1; ++i) {
                                        if (m[i - 1] * m[i] <= 0)
                                            tangents[i] = 0
                                        else
                                            tangents[i] = (m[i - 1] + m[i]) * 0.5
                                    }
                                    for (let i = 0; i < n - 1; ++i) {
                                        if (Math.abs(m[i]) < 1e-6) {
                                            tangents[i] = 0
                                            tangents[i + 1] = 0
                                        } else {
                                            const a = tangents[i] / m[i]
                                            const b = tangents[i + 1] / m[i]
                                            const s = a * a + b * b
                                            if (s > 9.0) {
                                                const tau = 3.0 / Math.sqrt(s)
                                                tangents[i] = tau * a * m[i]
                                                tangents[i + 1] = tau * b * m[i]
                                            }
                                        }
                                    }
                                    for (let i = 0; i < n - 1; ++i) {
                                        const seg = dx[i] / 3.0
                                        const cp1x = pts[i].x + seg
                                        const cp1y = Math.max(tPad, Math.min(baseY, pts[i][propName] + tangents[i] * seg))
                                        const cp2x = pts[i + 1].x - seg
                                        const cp2y = Math.max(tPad, Math.min(baseY, pts[i + 1][propName] - tangents[i + 1] * seg))
                                        ctx.bezierCurveTo(cp1x, cp1y, cp2x, cp2y, pts[i + 1].x, pts[i + 1][propName])
                                    }
                                }

                                // 1. Grid lines & right-hand scale ticks.
                                ctx.font = "10px monospace"
                                ctx.textAlign = "left"
                                ctx.textBaseline = "middle"
                                const steps = [0.0, 0.25, 0.5, 0.75, 1.0]
                                for (let s = 0; s < steps.length; ++s) {
                                    const st = steps[s]
                                    const gy = tPad + plotH * (1.0 - st)
                                    ctx.strokeStyle = Qt.rgba(win.mutedText.r, win.mutedText.g, win.mutedText.b, 0.18)
                                    ctx.lineWidth = 1
                                    ctx.beginPath()
                                    ctx.moveTo(lPad, gy)
                                    ctx.lineTo(lPad + plotW, gy)
                                    ctx.stroke()

                                    if (st === 0.0 || st === 0.5 || st === 1.0) {
                                        const lv = maxVal * st
                                        const dec = (maxVal < 10 && st > 0) ? 1 : 0
                                        ctx.fillStyle = Qt.rgba(win.mutedText.r, win.mutedText.g, win.mutedText.b, 0.85)
                                        ctx.fillText(win.num(lv, dec) + backend.chartUnitSuffix, lPad + plotW + 6, gy)
                                    }
                                }

                                // Alert threshold reference line on percentage metrics.
                                if (backend.metricIndex <= 2 && backend.cpuAlertThreshold < 99) {
                                    const ay = yFor(backend.cpuAlertThreshold)
                                    ctx.save()
                                    ctx.setLineDash([4, 4])
                                    ctx.strokeStyle = Qt.rgba(win.dangerTone.r, win.dangerTone.g, win.dangerTone.b, 0.35)
                                    ctx.lineWidth = 1
                                    ctx.beginPath()
                                    ctx.moveTo(lPad, ay)
                                    ctx.lineTo(lPad + plotW, ay)
                                    ctx.stroke()
                                    ctx.restore()
                                }

                                // 2. Bottom timestamps.
                                const tickCount = Math.max(2, Math.min(6, Math.floor(plotW / 155)))
                                ctx.fillStyle = Qt.rgba(win.mutedText.r, win.mutedText.g, win.mutedText.b, 0.85)
                                ctx.textBaseline = "top"
                                for (let ti = 0; ti <= tickCount; ++ti) {
                                    const tr = ti / tickCount
                                    const tts = startMs + tr * spanMs
                                    const tx = lPad + tr * plotW
                                    const lbl = win.formatTimestamp(tts, backend.rangeIndex >= 4)
                                    const tw = ctx.measureText(lbl).width
                                    const clampedX = Math.max(lPad, Math.min(lPad + plotW - tw, tx - tw * 0.5))
                                    ctx.fillText(lbl, clampedX, baseY + 4)
                                }

                                // 3. Prepare primary data coordinates.
                                const rawPts = backend.timelinePoints
                                const coords = []
                                let hasPeakGap = false
                                let hasSec = false
                                for (let i = 0; i < rawPts.length; ++i) {
                                    const p = rawPts[i]
                                    const avg = Number(p.avg || 0)
                                    const pk = Math.max(avg, Number(p.peak || 0))
                                    const scVal = Number(p.sec || 0)
                                    if (pk - avg > maxVal * 0.025)
                                        hasPeakGap = true
                                    if (!hasOverlayMetric && scVal > 0.05)
                                        hasSec = true
                                    coords.push({
                                        x: xFor(Number(p.ts)),
                                        yAvg: yFor(avg),
                                        yPeak: yFor(pk),
                                        ySec: yFor(scVal)
                                    })
                                }

                                if (coords.length === 1) {
                                    const single = coords[0]
                                    coords[0] = { x: Math.max(lPad, single.x - 10), yAvg: single.yAvg, yPeak: single.yPeak, ySec: single.ySec }
                                    coords.push({ x: lPad + plotW, yAvg: single.yAvg, yPeak: single.yPeak, ySec: single.ySec })
                                }

                                if (coords.length >= 2) {
                                    // Optional Peak Burst Envelope (toggleable in Settings).
                                    if (backend.showPeakEnvelope && hasPeakGap) {
                                        ctx.fillStyle = Qt.rgba(win.peakTone.r, win.peakTone.g, win.peakTone.b, 0.15)
                                        ctx.beginPath()
                                        ctx.moveTo(coords[0].x, baseY)
                                        traceCurve(coords, "yPeak", false)
                                        ctx.lineTo(coords[coords.length - 1].x, baseY)
                                        ctx.closePath()
                                        ctx.fill()

                                        ctx.save()
                                        ctx.setLineDash([3, 3])
                                        ctx.strokeStyle = Qt.rgba(win.peakTone.r, win.peakTone.g, win.peakTone.b, 0.6)
                                        ctx.lineWidth = 1.2
                                        ctx.beginPath()
                                        traceCurve(coords, "yPeak", true)
                                        ctx.stroke()
                                        ctx.restore()
                                    }

                                    if (styleMode === 2) {
                                        const barW = Math.max(2.0, Math.min(14.0, (plotW / Math.max(12, coords.length)) * 0.78))
                                        for (let bi = 0; bi < coords.length; ++bi) {
                                            const bx = Math.max(lPad, Math.min(lPad + plotW - barW, coords[bi].x - barW * 0.5))
                                            const bh = Math.max(1.5, baseY - coords[bi].yAvg)
                                            ctx.fillStyle = Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.34)
                                            ctx.fillRect(bx, coords[bi].yAvg, barW, bh)
                                            ctx.fillStyle = theme.accent
                                            ctx.fillRect(bx, coords[bi].yAvg, barW, Math.min(2.5, bh))
                                        }
                                    } else {
                                        const grad = ctx.createLinearGradient(0, tPad, 0, baseY)
                                        grad.addColorStop(0.0, Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, fx ? 0.40 : 0.26))
                                        grad.addColorStop(0.55, Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, fx ? 0.14 : 0.08))
                                        grad.addColorStop(1.0, Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.01))
                                        ctx.fillStyle = grad
                                        ctx.beginPath()
                                        ctx.moveTo(coords[0].x, baseY)
                                        traceCurve(coords, "yAvg", false)
                                        ctx.lineTo(coords[coords.length - 1].x, baseY)
                                        ctx.closePath()
                                        ctx.fill()

                                        if (hasSec) {
                                            ctx.strokeStyle = Qt.rgba(win.secondaryTone.r, win.secondaryTone.g, win.secondaryTone.b, 0.72)
                                            ctx.lineWidth = 1.4
                                            ctx.beginPath()
                                            traceCurve(coords, "ySec", true)
                                            ctx.stroke()
                                        }

                                        if (fx) {
                                            ctx.strokeStyle = Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.24)
                                            ctx.lineWidth = 6.0
                                            ctx.lineCap = "round"
                                            ctx.lineJoin = "round"
                                            ctx.beginPath()
                                            traceCurve(coords, "yAvg", true)
                                            ctx.stroke()
                                        }

                                        ctx.strokeStyle = theme.accent
                                        ctx.lineWidth = 2.1
                                        ctx.lineCap = "round"
                                        ctx.lineJoin = "round"
                                        ctx.beginPath()
                                        traceCurve(coords, "yAvg", true)
                                        ctx.stroke()

                                        if (fx && !backend.timeTravel) {
                                            const tip = coords[coords.length - 1]
                                            ctx.fillStyle = Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.28)
                                            ctx.beginPath()
                                            ctx.arc(tip.x, tip.yAvg, 6.5, 0, Math.PI * 2)
                                            ctx.fill()

                                            ctx.fillStyle = theme.accent
                                            ctx.beginPath()
                                            ctx.arc(tip.x, tip.yAvg, 3.2, 0, Math.PI * 2)
                                            ctx.fill()
                                        }
                                    }
                                }

                                // 3b. Pinned Secondary Overlay Metric Curve (Shift+Click / O key).
                                if (hasOverlayMetric) {
                                    const ovRaw = backend.overlayTimelinePoints
                                    const ovCoords = []
                                    for (let oi = 0; oi < ovRaw.length; ++oi) {
                                        ovCoords.push({
                                            x: xFor(Number(ovRaw[oi].ts)),
                                            yOv: yForOverlay(Number(ovRaw[oi].avg || 0))
                                        })
                                    }
                                    if (ovCoords.length >= 2) {
                                        if (fx) {
                                            ctx.strokeStyle = Qt.rgba(win.secondaryTone.r, win.secondaryTone.g, win.secondaryTone.b, 0.22)
                                            ctx.lineWidth = 4.6
                                            ctx.lineCap = "round"
                                            ctx.beginPath()
                                            traceCurve(ovCoords, "yOv", true)
                                            ctx.stroke()
                                        }
                                        ctx.strokeStyle = win.secondaryTone
                                        ctx.lineWidth = 1.9
                                        ctx.lineCap = "round"
                                        ctx.beginPath()
                                        traceCurve(ovCoords, "yOv", true)
                                        ctx.stroke()
                                    }
                                }

                                // 4. Spike markers on the top rail.
                                const spikes = backend.spikeTimestamps
                                for (let si = 0; si < spikes.length; ++si) {
                                    const sts = Number(spikes[si])
                                    if (sts < startMs || sts > endMs)
                                        continue
                                    const sx = xFor(sts)
                                    if (fx) {
                                        ctx.fillStyle = Qt.rgba(win.peakTone.r, win.peakTone.g, win.peakTone.b, 0.25)
                                        ctx.beginPath()
                                        ctx.arc(sx, tPad + 2, 7, 0, Math.PI * 2)
                                        ctx.fill()
                                    }
                                    ctx.fillStyle = win.peakTone
                                    ctx.beginPath()
                                    ctx.moveTo(sx - 4.5, tPad - 1)
                                    ctx.lineTo(sx + 4.5, tPad - 1)
                                    ctx.lineTo(sx, tPad + 6.5)
                                    ctx.closePath()
                                    ctx.fill()
                                }

                                // 4b. System Event & Bookmark diamond pins along the bottom axis rail.
                                const events = backend.timelineEvents
                                for (let ei = 0; ei < events.length; ++ei) {
                                    const ev = events[ei]
                                    const ets = Number(ev.ts)
                                    if (ets < startMs || ets > endMs)
                                        continue
                                    const ex = xFor(ets)
                                    const eColor = win.eventTone(String(ev.kind || "note"))

                                    ctx.strokeStyle = Qt.rgba(eColor.r, eColor.g, eColor.b, 0.45)
                                    ctx.lineWidth = 1.2
                                    ctx.beginPath()
                                    ctx.moveTo(ex, baseY - 12)
                                    ctx.lineTo(ex, baseY)
                                    ctx.stroke()

                                    if (fx) {
                                        ctx.fillStyle = Qt.rgba(eColor.r, eColor.g, eColor.b, 0.24)
                                        ctx.beginPath()
                                        ctx.arc(ex, baseY - 6, 6.5, 0, Math.PI * 2)
                                        ctx.fill()
                                    }

                                    ctx.fillStyle = eColor
                                    ctx.beginPath()
                                    ctx.moveTo(ex, baseY - 10.5)
                                    ctx.lineTo(ex + 4.5, baseY - 6)
                                    ctx.lineTo(ex, baseY - 1.5)
                                    ctx.lineTo(ex - 4.5, baseY - 6)
                                    ctx.closePath()
                                    ctx.fill()
                                }

                                // 5. Hover guide line + floating readout loupe.
                                if (win.chartHoverRatio >= 0 && win.chartHoverRatio <= 1) {
                                    const hx = lPad + win.chartHoverRatio * plotW
                                    ctx.save()
                                    ctx.setLineDash([3, 3])
                                    ctx.strokeStyle = Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.45)
                                    ctx.lineWidth = 1
                                    ctx.beginPath()
                                    ctx.moveTo(hx, tPad)
                                    ctx.lineTo(hx, baseY)
                                    ctx.stroke()
                                    ctx.restore()

                                    const nearEv = backend.eventNearRatio(win.chartHoverRatio)
                                    const hs = backend.sampleNearRatio(win.chartHoverRatio)
                                    if (hs.avg !== undefined) {
                                        const hy = yFor(Number(hs.avg))
                                        ctx.fillStyle = theme.accent
                                        ctx.beginPath()
                                        ctx.arc(hx, hy, 3.8, 0, Math.PI * 2)
                                        ctx.fill()

                                        if (hasOverlayMetric && hs.overlayAvg !== undefined) {
                                            const ohy = yForOverlay(Number(hs.overlayAvg))
                                            ctx.fillStyle = win.secondaryTone
                                            ctx.beginPath()
                                            ctx.arc(hx, ohy, 3.4, 0, Math.PI * 2)
                                            ctx.fill()
                                        }

                                        let pillTxt = win.formatTimestamp(hs.ts, false) + " · " + win.formatMetricValue(hs.peak, backend.metricIndex)
                                        if (nearEv.label !== undefined)
                                            pillTxt = "◆ " + String(nearEv.label).slice(0, 36)
                                        else if (hasOverlayMetric && hs.overlayAvg !== undefined)
                                            pillTxt += " · " + win.formatMetricValue(hs.overlayAvg, backend.overlayMetricIndex)

                                        ctx.font = "bold 10px monospace"
                                        const pw = ctx.measureText(pillTxt).width + 14
                                        const ph = 18
                                        const px = Math.max(lPad + 2, Math.min(lPad + plotW - pw - 2, hx - pw * 0.5))
                                        const py = tPad + 4
                                        ctx.fillStyle = Qt.rgba(theme.background.r, theme.background.g, theme.background.b, 0.92)
                                        ctx.fillRect(px, py, pw, ph)
                                        ctx.strokeStyle = nearEv.label !== undefined ? win.eventTone(String(nearEv.kind || "note")) : theme.accent
                                        ctx.lineWidth = 1
                                        ctx.strokeRect(px, py, pw, ph)
                                        ctx.fillStyle = theme.foreground
                                        ctx.textBaseline = "middle"
                                        ctx.fillText(pillTxt, px + 7, py + ph * 0.5)
                                    }
                                }

                                // 6. Pinned Time-Travel cursor with halo.
                                if (backend.timeTravel && backend.scrubbedTimestampMs > 0) {
                                    const px = xFor(backend.scrubbedTimestampMs)
                                    if (fx) {
                                        ctx.strokeStyle = Qt.rgba(win.peakTone.r, win.peakTone.g, win.peakTone.b, 0.25)
                                        ctx.lineWidth = 7.0
                                        ctx.beginPath()
                                        ctx.moveTo(px, tPad)
                                        ctx.lineTo(px, baseY)
                                        ctx.stroke()
                                    }
                                    ctx.strokeStyle = win.peakTone
                                    ctx.lineWidth = 2.2
                                    ctx.beginPath()
                                    ctx.moveTo(px, tPad - 3)
                                    ctx.lineTo(px, baseY)
                                    ctx.stroke()

                                    ctx.fillStyle = win.peakTone
                                    ctx.beginPath()
                                    ctx.arc(px, tPad + 1, 4.8, 0, Math.PI * 2)
                                    ctx.fill()
                                }
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            hoverEnabled: true
                            preventStealing: true
                            cursorShape: Qt.CrossCursor

                            function ratioFromX(mx) {
                                const plotW = Math.max(10, chartHost.width - chartHost.leftPad - chartHost.rightPad)
                                return Math.max(0, Math.min(1, (mx - chartHost.leftPad) / plotW))
                            }

                            onPositionChanged: function(mouse) {
                                win.chartHoverRatio = ratioFromX(mouse.x)
                                timelineCanvas.requestPaint()
                                if (pressed)
                                    backend.scrubToRatio(win.chartHoverRatio)
                            }
                            onExited: {
                                win.chartHoverRatio = -1.0
                                timelineCanvas.requestPaint()
                            }
                            onPressed: function(mouse) {
                                const r = ratioFromX(mouse.x)
                                win.chartHoverRatio = r
                                const nearEv = backend.eventNearRatio(r, 0.018)
                                if (nearEv.ts !== undefined)
                                    backend.scrubToTimestamp(Number(nearEv.ts))
                                else
                                    backend.scrubToRatio(r)
                            }
                            onDoubleClicked: backend.returnToLive()
                        }
                    }

                    // Detected Spike / Incident pills ("What happened while you were away").
                    RowLayout {
                        visible: backend.spikeEvents.length > 0
                        Layout.fillWidth: true
                        spacing: 6

                        Label {
                            font.pixelSize: win.sc(11)
                            font.bold: true
                            color: win.peakTone
                            text: qsTr("Peak incidents:")
                        }

                        Repeater {
                            model: backend.spikeEvents
                            delegate: Rectangle {
                                required property var modelData
                                required property int index
                                objectName: "spikeChip_" + index
                                Layout.preferredHeight: 24
                                implicitWidth: Math.min(250, spikeRow.implicitWidth + 14)
                                radius: Math.min(4, theme.radius)
                                scale: (backend.visualEffects && spikeChipArea.pressed) ? 0.97 : 1.0
                                color: spikeChipArea.containsMouse
                                    ? Qt.rgba(win.peakTone.r, win.peakTone.g, win.peakTone.b, 0.24)
                                    : Qt.rgba(win.peakTone.r, win.peakTone.g, win.peakTone.b, 0.14)
                                border.width: 1
                                border.color: Qt.rgba(win.peakTone.r, win.peakTone.g, win.peakTone.b, spikeChipArea.containsMouse ? 0.85 : 0.55)
                                Behavior on scale {
                                    enabled: backend.visualEffects
                                    NumberAnimation { duration: 130; easing.type: Easing.BezierSpline; easing.bezierCurve: win.strongEaseOut }
                                }

                                RowLayout {
                                    id: spikeRow
                                    anchors.centerIn: parent
                                    spacing: 5

                                    Label {
                                        font.pixelSize: win.sc(11)
                                        font.bold: true
                                        color: theme.foreground
                                        elide: Text.ElideRight
                                        text: modelData.culpritName
                                            ? qsTr("%1 · %2 · %3")
                                                .arg(win.formatMetricValue(modelData.peakValue, backend.metricIndex))
                                                .arg(modelData.culpritName)
                                                .arg(win.formatTimestamp(modelData.ts, backend.rangeIndex >= 4))
                                            : qsTr("%1 · %2")
                                                .arg(win.formatMetricValue(modelData.peakValue, backend.metricIndex))
                                                .arg(win.formatTimestamp(modelData.ts, backend.rangeIndex >= 4))
                                    }
                                }
                                MouseArea {
                                    id: spikeChipArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: backend.scrubToTimestamp(modelData.ts)
                                }
                            }
                        }

                        Item { Layout.fillWidth: true }
                    }
                }
            }

            // 4. Split Process Table (left) and Process Inspector (right).
            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 10

                // Left pane: custom 32px search pill, List | Tree | Apps segmented toggle, column headers, and scrollable process list.
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: theme.radius
                    color: win.surfaceColor
                    border.width: 1
                    border.color: win.borderColor

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 6

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            // Custom sleek 32px Search Pill with `/` keycap affordance & instant clear button.
                            Rectangle {
                                Layout.preferredWidth: 248
                                Layout.preferredHeight: 32
                                radius: Math.min(5, theme.radius)
                                color: theme.background
                                border.width: searchField.activeFocus ? 2 : 1
                                border.color: searchField.activeFocus
                                    ? theme.accent
                                    : (searchPillHover.containsMouse ? win.hoverBorderColor : win.borderColor)

                                HoverHandler { id: searchPillHover }

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 7
                                    spacing: 6

                                    Item {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true

                                        TextInput {
                                            id: searchField
                                            objectName: "searchField"
                                            anchors.fill: parent
                                            verticalAlignment: TextInput.AlignVCenter
                                            clip: true
                                            selectByMouse: true
                                            font.pixelSize: win.sc(12)
                                            color: theme.foreground
                                            selectionColor: theme.accent
                                            selectedTextColor: theme.accentForeground
                                            onTextChanged: {
                                                if (backend.searchQuery !== text)
                                                    backend.searchQuery = text
                                            }
                                        }

                                        Label {
                                            anchors.fill: parent
                                            verticalAlignment: Text.AlignVCenter
                                            visible: searchField.text.length === 0
                                            font.pixelSize: win.sc(12)
                                            color: win.mutedText
                                            elide: Text.ElideRight
                                            text: qsTr("Filter processes")
                                        }
                                    }

                                    // Clear chip when active text exists; `/` keycap hint when empty.
                                    Rectangle {
                                        visible: searchField.text.length > 0
                                        Layout.preferredWidth: 18
                                        Layout.preferredHeight: 18
                                        radius: Math.min(3, theme.radius)
                                        color: win.trackColor

                                        Label {
                                            anchors.centerIn: parent
                                            text: "×"
                                            font.pixelSize: win.sc(12)
                                            font.bold: true
                                            color: win.mutedText
                                        }
                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                searchField.text = ""
                                                backend.searchQuery = ""
                                            }
                                        }
                                    }

                                    Rectangle {
                                        visible: searchField.text.length === 0 && !searchField.activeFocus
                                        Layout.preferredWidth: 18
                                        Layout.preferredHeight: 18
                                        radius: Math.min(3, theme.radius)
                                        color: win.trackColor
                                        border.width: 1
                                        border.color: win.borderColor

                                        Label {
                                            anchors.centerIn: parent
                                            text: "/"
                                            font.pixelSize: win.sc(10)
                                            font.family: "monospace"
                                            color: win.mutedText
                                        }
                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: searchField.forceActiveFocus()
                                        }
                                    }
                                }
                            }

                            Label {
                                objectName: "processCountLabel"
                                font.pixelSize: win.sc(12)
                                color: win.mutedText
                                text: backend.processViewMode === 2
                                    ? qsTr("%Ln apps", "", backend.processCount)
                                    : qsTr("%Ln processes", "", backend.processCount)
                            }

                            Item { Layout.fillWidth: true }

                            Label {
                                font.pixelSize: win.sc(11)
                                color: win.mutedText
                                text: qsTr("Sort: %1").arg(win.sortName(backend.sortColumn))
                            }

                            // Unified Sliding View Mode Control: List · Tree · Apps.
                            Rectangle {
                                id: viewModeTrack
                                visible: !backend.timeTravel
                                readonly property int segCount: 3
                                readonly property int segWidth: win.sc(62)
                                readonly property int pad: 2

                                Layout.preferredHeight: 30
                                Layout.preferredWidth: segCount * segWidth + pad * 2
                                LayoutMirroring.enabled: false
                                radius: Math.min(5, theme.radius)
                                color: win.trackColor
                                border.width: 1
                                border.color: win.borderColor

                                Rectangle {
                                    x: viewModeTrack.pad
                                    y: viewModeTrack.pad
                                    width: viewModeTrack.segWidth
                                    height: viewModeTrack.height - viewModeTrack.pad * 2
                                    radius: Math.max(0, Math.min(4, theme.radius - 1))
                                    color: theme.accent
                                    transform: Translate {
                                        x: (win.rightToLeft ? (viewModeTrack.segCount - 1 - backend.processViewMode) : backend.processViewMode) * viewModeTrack.segWidth
                                        Behavior on x {
                                            enabled: backend.visualEffects && win.pointerMotion
                                            NumberAnimation { duration: 160; easing.type: Easing.BezierSpline; easing.bezierCurve: win.strongEaseOut }
                                        }
                                    }
                                }

                                Row {
                                    x: viewModeTrack.pad
                                    y: viewModeTrack.pad
                                    LayoutMirroring.enabled: win.rightToLeft

                                    Repeater {
                                        model: [
                                            { mode: 0, label: qsTr("List") },
                                            { mode: 1, label: qsTr("Tree") },
                                            { mode: 2, label: qsTr("Apps") }
                                        ]
                                        delegate: Item {
                                            required property var modelData
                                            objectName: "viewModePill_" + modelData.mode
                                            width: viewModeTrack.segWidth
                                            height: viewModeTrack.height - viewModeTrack.pad * 2

                                            Label {
                                                anchors.centerIn: parent
                                                width: parent.width - 6
                                                horizontalAlignment: Text.AlignHCenter
                                                elide: Text.ElideRight
                                                font.pixelSize: win.sc(11)
                                                font.bold: backend.processViewMode === modelData.mode
                                                color: backend.processViewMode === modelData.mode
                                                    ? theme.accentForeground
                                                    : (vmArea.containsMouse ? theme.foreground : win.mutedText)
                                                text: modelData.label
                                            }
                                            MouseArea {
                                                id: vmArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: {
                                                    win.triggerPointerMotion()
                                                    backend.setProcessViewMode(modelData.mode)
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        // Column headers.
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 28
                            radius: Math.min(4, theme.radius)
                            color: Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.045)

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                spacing: 8

                                Label {
                                    Layout.preferredWidth: 64
                                    font.pixelSize: win.sc(11)
                                    font.bold: true
                                    color: backend.sortColumn === 3 ? theme.accent : win.mutedText
                                    text: qsTr("PID")
                                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.setSortColumn(3) }
                                }
                                Label {
                                    Layout.fillWidth: true
                                    font.pixelSize: win.sc(11)
                                    font.bold: true
                                    color: backend.sortColumn === 4 ? theme.accent : win.mutedText
                                    text: backend.processViewMode === 2 ? qsTr("Application / Unit") : qsTr("Process")
                                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.setSortColumn(4) }
                                }
                                Label {
                                    Layout.preferredWidth: 74
                                    horizontalAlignment: Text.AlignRight
                                    font.pixelSize: win.sc(11)
                                    font.bold: true
                                    color: backend.sortColumn === 0 ? theme.accent : win.mutedText
                                    text: qsTr("CPU")
                                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.setSortColumn(0) }
                                }
                                Label {
                                    Layout.preferredWidth: 132
                                    horizontalAlignment: Text.AlignRight
                                    font.pixelSize: win.sc(11)
                                    font.bold: true
                                    color: backend.sortColumn === 1 ? theme.accent : win.mutedText
                                    text: qsTr("Memory (PSS)")
                                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.setSortColumn(1) }
                                }
                                Label {
                                    Layout.preferredWidth: 84
                                    horizontalAlignment: Text.AlignRight
                                    font.pixelSize: win.sc(11)
                                    font.bold: true
                                    color: backend.sortColumn === 2 ? theme.accent : win.mutedText
                                    text: qsTr("Disk I/O")
                                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.setSortColumn(2) }
                                }
                            }
                        }

                        Item {
                            Layout.fillWidth: true
                            Layout.fillHeight: true

                            ListView {
                                id: processList
                                objectName: "processList"
                                anchors.fill: parent
                                clip: true
                                spacing: 2
                                model: backend.processes

                                delegate: Rectangle {
                                    id: procRow
                                    required property var modelData
                                    required property int index
                                    readonly property bool isSelected: backend.selectedPid === modelData.pid
                                    readonly property bool isHot: Number(modelData.cpuPercent) >= (backend.cpuAlertThreshold * 0.5)
                                    readonly property double memDelta: Number(modelData.memDeltaBytes || 0)
                                    readonly property bool hasLeakBadge: !modelData.historical && memDelta >= 32 * 1024 * 1024

                                    width: ListView.view.width
                                    height: win.sc(33)
                                    radius: Math.min(4, theme.radius)
                                    color: isSelected
                                        ? (theme.colors.selection || Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.22))
                                        : (rowArea.containsMouse
                                           ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.04)
                                           : "transparent")

                                    // Inline resource intensity bar scaled horizontally on GPU (full row height).
                                    Rectangle {
                                        width: parent.width
                                        height: parent.height
                                        radius: parent.radius
                                        color: procRow.isHot
                                            ? Qt.rgba(win.peakTone.r, win.peakTone.g, win.peakTone.b, 0.14)
                                            : Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.08)
                                        transform: Scale {
                                            xScale: Math.max(0.0, Math.min(1.0, Number(modelData.cpuPercent) / 100.0))
                                        }
                                    }

                                    // Selected left accent indicator bar.
                                    Rectangle {
                                        visible: procRow.isSelected
                                        anchors.left: parent.left
                                        anchors.top: parent.top
                                        anchors.bottom: parent.bottom
                                        anchors.topMargin: 5
                                        anchors.bottomMargin: 5
                                        width: 3
                                        radius: 1.5
                                        color: theme.accent
                                    }

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 10
                                        anchors.rightMargin: 10
                                        spacing: 8

                                        Label {
                                            Layout.preferredWidth: 64
                                            font.pixelSize: win.sc(12)
                                            font.family: "monospace"
                                            color: win.mutedText
                                            text: String(modelData.pid)
                                            elide: Text.ElideRight
                                        }

                                        RowLayout {
                                            Layout.fillWidth: true
                                            Layout.preferredWidth: 1
                                            spacing: 6

                                            Label {
                                                Layout.fillWidth: true
                                                font.pixelSize: win.sc(12)
                                                font.bold: procRow.isSelected || Number(modelData.cpuPercent) >= 10.0
                                                color: theme.foreground
                                                elide: Text.ElideRight
                                                text: {
                                                    const d = Number(modelData.depth || 0)
                                                    let prefix = ""
                                                    for (let i = 0; i < d; ++i)
                                                        prefix += "  "
                                                    if (d > 0)
                                                        prefix += "└ "
                                                    return prefix + modelData.name
                                                }
                                            }

                                            // Multi-process rollup count badge in Grouped Apps view (e.g. ×3).
                                            Rectangle {
                                                visible: Number(modelData.procCount || 1) > 1
                                                Layout.preferredHeight: 18
                                                implicitWidth: cntLbl.implicitWidth + 10
                                                radius: Math.min(3, theme.radius)
                                                color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.18)

                                                Label {
                                                    id: cntLbl
                                                    anchors.centerIn: parent
                                                    font.pixelSize: win.sc(10)
                                                    font.family: "monospace"
                                                    font.bold: true
                                                    color: theme.accent
                                                    text: "×" + String(modelData.procCount)
                                                }
                                            }
                                        }

                                        Label {
                                            Layout.preferredWidth: 74
                                            horizontalAlignment: Text.AlignRight
                                            font.pixelSize: win.sc(12)
                                            font.family: "monospace"
                                            font.bold: procRow.isHot
                                            color: procRow.isHot ? win.peakTone : theme.foreground
                                            text: qsTr("%1%").arg(win.num(modelData.cpuPercent, 1))
                                        }

                                        RowLayout {
                                            Layout.fillWidth: false
                                            Layout.preferredWidth: 132
                                            Layout.minimumWidth: 132
                                            Layout.maximumWidth: 132
                                            spacing: 5

                                            Item { Layout.fillWidth: true }

                                            // 10-minute memory growth delta badge (+320 MiB).
                                            Rectangle {
                                                visible: procRow.hasLeakBadge
                                                Layout.preferredHeight: 17
                                                implicitWidth: deltaLbl.implicitWidth + 8
                                                radius: Math.min(3, theme.radius)
                                                color: procRow.memDelta >= 512 * 1024 * 1024
                                                    ? Qt.rgba(win.dangerTone.r, win.dangerTone.g, win.dangerTone.b, 0.2)
                                                    : Qt.rgba(win.peakTone.r, win.peakTone.g, win.peakTone.b, 0.18)

                                                Label {
                                                    id: deltaLbl
                                                    anchors.centerIn: parent
                                                    font.pixelSize: win.sc(9)
                                                    font.family: "monospace"
                                                    font.bold: true
                                                    color: procRow.memDelta >= 512 * 1024 * 1024 ? win.dangerTone : win.peakTone
                                                    text: "+" + win.formatBytes(procRow.memDelta)
                                                }
                                            }

                                            Label {
                                                horizontalAlignment: Text.AlignRight
                                                font.pixelSize: win.sc(12)
                                                font.family: "monospace"
                                                color: theme.foreground
                                                text: win.formatBytes(modelData.memBytes !== undefined ? modelData.memBytes : modelData.rssBytes)
                                            }
                                        }

                                        Label {
                                            Layout.preferredWidth: 84
                                            horizontalAlignment: Text.AlignRight
                                            font.pixelSize: win.sc(12)
                                            font.family: "monospace"
                                            color: Number(modelData.ioMbs) >= 1.0 ? win.secondaryTone : win.mutedText
                                            text: qsTr("%1 MB/s").arg(win.num(modelData.ioMbs, 1))
                                        }
                                    }

                                    MouseArea {
                                        id: rowArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        onClicked: backend.selectPid(modelData.pid)
                                        onDoubleClicked: {
                                            backend.selectPid(modelData.pid)
                                            if (backend.processViewMode === 2)
                                                backend.drillIntoSelectedGroup()
                                        }
                                    }
                                }
                            }

                            Label {
                                anchors.centerIn: parent
                                visible: backend.processCount === 0
                                font.pixelSize: win.sc(13)
                                color: win.mutedText
                                text: backend.timeTravel
                                    ? qsTr("No snapshot recorded near this moment")
                                    : qsTr("No matching processes")
                            }
                        }
                    }
                }

                // Right pane: Selected Process Inspector, systemd Unit, Command | Logs Tabs & Guarded Actions.
                Rectangle {
                    Layout.preferredWidth: 368
                    Layout.fillHeight: true
                    radius: theme.radius
                    color: win.surfaceColor
                    border.width: 1
                    border.color: win.borderColor

                    Timer {
                        id: copiedResetTimer
                        interval: 1500
                        repeat: false
                        onTriggered: win.commandCopied = false
                    }

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 7
                        visible: backend.selectedPid > 0

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Label {
                                objectName: "inspectorTitle"
                                Layout.fillWidth: true
                                font.pixelSize: win.sc(19)
                                font.bold: true
                                elide: Text.ElideRight
                                text: backend.selectedProcess.name || ""
                            }

                            Rectangle {
                                visible: Boolean(backend.selectedProcess.historical)
                                Layout.preferredHeight: 24
                                implicitWidth: histLbl.implicitWidth + 14
                                radius: Math.min(4, theme.radius)
                                color: Qt.rgba(win.peakTone.r, win.peakTone.g, win.peakTone.b, 0.18)

                                Label {
                                    id: histLbl
                                    anchors.centerIn: parent
                                    font.pixelSize: win.sc(11)
                                    font.bold: true
                                    color: win.peakTone
                                    text: qsTr("Historical")
                                }
                            }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 12
                            rowSpacing: 3

                            Label { font.pixelSize: win.sc(12); color: win.mutedText; text: qsTr("PID") }
                            Label {
                                Layout.fillWidth: true
                                font.pixelSize: win.sc(13)
                                font.family: "monospace"
                                text: Number(backend.selectedProcess.procCount || 1) > 1
                                    ? (String(backend.selectedProcess.pid || 0) + " (×" + String(backend.selectedProcess.procCount) + ")")
                                    : String(backend.selectedProcess.pid || 0)
                            }

                            Label { font.pixelSize: win.sc(12); color: win.mutedText; text: qsTr("CPU") }
                            Label {
                                Layout.fillWidth: true
                                font.pixelSize: win.sc(13)
                                font.family: "monospace"
                                text: qsTr("%1% (%2% cores)")
                                    .arg(win.num(backend.selectedProcess.cpuPercent || 0, 1))
                                    .arg(win.num(backend.selectedProcess.coreCpuPercent || 0, 0))
                            }

                            Label { font.pixelSize: win.sc(12); color: win.mutedText; text: qsTr("Memory") }
                            Label {
                                Layout.fillWidth: true
                                font.pixelSize: win.sc(12)
                                font.family: "monospace"
                                wrapMode: Text.Wrap
                                text: {
                                    const pss = Number(backend.selectedProcess.pssBytes || backend.selectedProcess.rssBytes || 0)
                                    const rss = Number(backend.selectedProcess.rssBytes || 0)
                                    const delta = Number(backend.selectedProcess.memDeltaBytes || 0)
                                    let base = (!backend.selectedProcess.historical && rss > pss * 1.04)
                                        ? qsTr("%1 PSS (%2 RSS)").arg(win.formatBytes(pss)).arg(win.formatBytes(rss))
                                        : win.formatBytes(pss)
                                    if (!backend.selectedProcess.historical && delta >= 32 * 1024 * 1024)
                                        base += " · +" + win.formatBytes(delta)
                                    return base
                                }
                            }

                            Label { font.pixelSize: win.sc(12); color: win.mutedText; text: qsTr("Disk I/O") }
                            Label {
                                Layout.fillWidth: true
                                font.pixelSize: win.sc(13)
                                font.family: "monospace"
                                text: qsTr("%1 MB/s").arg(win.num(backend.selectedProcess.ioMbs || 0, 1))
                            }

                            Label { font.pixelSize: win.sc(12); color: win.mutedText; text: qsTr("Threads") }
                            Label { Layout.fillWidth: true; font.pixelSize: win.sc(13); font.family: "monospace"; text: String(backend.selectedProcess.threads || 1) }

                            Label {
                                visible: Boolean(backend.selectedProcess.systemdUnit)
                                font.pixelSize: win.sc(12)
                                color: win.mutedText
                                text: qsTr("Unit")
                            }
                            Label {
                                visible: Boolean(backend.selectedProcess.systemdUnit)
                                Layout.fillWidth: true
                                font.pixelSize: win.sc(12)
                                font.family: "monospace"
                                elide: Text.ElideMiddle
                                color: String(backend.selectedProcess.systemdUnit || "").endsWith(".service")
                                    ? win.secondaryTone
                                    : theme.foreground
                                text: String(backend.selectedProcess.systemdUnit || "")
                            }

                            Label {
                                visible: !backend.selectedProcess.historical
                                font.pixelSize: win.sc(12)
                                color: win.mutedText
                                text: qsTr("User / Nice")
                            }
                            Label {
                                visible: !backend.selectedProcess.historical
                                Layout.fillWidth: true
                                font.pixelSize: win.sc(13)
                                elide: Text.ElideRight
                                text: (backend.selectedProcess.user || "—") + " · " + String(backend.selectedProcess.niceValue || 0)
                            }

                            Label {
                                visible: !backend.selectedProcess.historical
                                font.pixelSize: win.sc(12)
                                color: win.mutedText
                                text: qsTr("Ports")
                            }
                            Label {
                                visible: !backend.selectedProcess.historical
                                Layout.fillWidth: true
                                font.pixelSize: win.sc(13)
                                font.family: "monospace"
                                wrapMode: Text.Wrap
                                color: (backend.selectedProcess.ports && backend.selectedProcess.ports.length > 0)
                                    ? win.secondaryTone
                                    : win.mutedText
                                text: (backend.selectedProcess.ports && backend.selectedProcess.ports.length > 0)
                                    ? backend.selectedProcess.ports.join(", ")
                                    : qsTr("None")
                            }
                        }

                        // Command | Logs sliding segmented toggle + Copy button.
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            Rectangle {
                                id: inspTabTrack
                                readonly property int segCount: 2
                                readonly property int segWidth: win.sc(82)
                                readonly property int pad: 2

                                Layout.preferredHeight: 26
                                Layout.preferredWidth: segCount * segWidth + pad * 2
                                LayoutMirroring.enabled: false
                                radius: Math.min(4, theme.radius)
                                color: win.trackColor
                                border.width: 1
                                border.color: win.borderColor

                                Rectangle {
                                    x: inspTabTrack.pad
                                    y: inspTabTrack.pad
                                    width: inspTabTrack.segWidth
                                    height: inspTabTrack.height - inspTabTrack.pad * 2
                                    radius: Math.max(0, Math.min(3, theme.radius - 1))
                                    color: theme.accent
                                    transform: Translate {
                                        x: (win.rightToLeft ? (inspTabTrack.segCount - 1 - backend.inspectorTab) : backend.inspectorTab) * inspTabTrack.segWidth
                                        Behavior on x {
                                            enabled: backend.visualEffects && win.pointerMotion
                                            NumberAnimation { duration: 150; easing.type: Easing.BezierSpline; easing.bezierCurve: win.strongEaseOut }
                                        }
                                    }
                                }

                                Row {
                                    x: inspTabTrack.pad
                                    y: inspTabTrack.pad
                                    LayoutMirroring.enabled: win.rightToLeft

                                    Repeater {
                                        model: [
                                            { tab: 0, label: qsTr("Command") },
                                            { tab: 1, label: qsTr("Logs") }
                                        ]
                                        delegate: Item {
                                            required property var modelData
                                            objectName: "inspectorTab_" + modelData.tab
                                            width: inspTabTrack.segWidth
                                            height: inspTabTrack.height - inspTabTrack.pad * 2

                                            Label {
                                                anchors.centerIn: parent
                                                width: parent.width - 6
                                                horizontalAlignment: Text.AlignHCenter
                                                elide: Text.ElideRight
                                                font.pixelSize: win.sc(11)
                                                font.bold: backend.inspectorTab === modelData.tab
                                                color: backend.inspectorTab === modelData.tab
                                                    ? theme.accentForeground
                                                    : (inspTabArea.containsMouse ? theme.foreground : win.mutedText)
                                                text: modelData.label
                                            }
                                            MouseArea {
                                                id: inspTabArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: {
                                                    win.triggerPointerMotion()
                                                    backend.setInspectorTab(modelData.tab)
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            Item { Layout.fillWidth: true }

                            Rectangle {
                                visible: backend.inspectorTab === 1 && Boolean(backend.selectedProcess.systemdUnit)
                                Layout.preferredHeight: 24
                                implicitWidth: refreshLogsLbl.implicitWidth + 12
                                radius: Math.min(4, theme.radius)
                                color: refreshLogsArea.containsMouse ? win.elevatedColor : theme.background
                                border.width: 1
                                border.color: win.borderColor

                                Label {
                                    id: refreshLogsLbl
                                    anchors.centerIn: parent
                                    font.pixelSize: win.sc(11)
                                    color: theme.foreground
                                    text: qsTr("Refresh")
                                }
                                MouseArea {
                                    id: refreshLogsArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: backend.requestSelectedUnitLogs()
                                }
                            }

                            Rectangle {
                                objectName: "copyCommandButton"
                                Layout.preferredHeight: 24
                                implicitWidth: copyCmdLbl.implicitWidth + 16
                                radius: Math.min(4, theme.radius)
                                scale: (backend.visualEffects && copyCmdArea.pressed) ? 0.96 : 1.0
                                color: win.commandCopied
                                    ? Qt.rgba(win.okTone.r, win.okTone.g, win.okTone.b, 0.2)
                                    : (copyCmdArea.containsMouse ? win.elevatedColor : theme.background)
                                border.width: 1
                                border.color: win.commandCopied ? win.okTone : win.borderColor
                                Behavior on scale {
                                    enabled: backend.visualEffects
                                    NumberAnimation { duration: 120; easing.type: Easing.BezierSpline; easing.bezierCurve: win.strongEaseOut }
                                }

                                Label {
                                    id: copyCmdLbl
                                    anchors.centerIn: parent
                                    font.pixelSize: win.sc(11)
                                    font.bold: true
                                    color: win.commandCopied ? win.okTone : theme.foreground
                                    text: win.commandCopied ? qsTr("Copied") : qsTr("Copy")
                                }
                                MouseArea {
                                    id: copyCmdArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        const toCopy = cmdEdit.selectedText.length > 0
                                            ? cmdEdit.selectedText
                                            : cmdEdit.text
                                        backend.copyToClipboard(toCopy)
                                        win.commandCopied = true
                                        copiedResetTimer.restart()
                                    }
                                }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.minimumHeight: 74
                            radius: Math.min(4, theme.radius)
                            color: theme.background
                            border.width: cmdEdit.activeFocus ? 2 : 1
                            border.color: cmdEdit.activeFocus ? theme.accent : win.borderColor

                            ScrollView {
                                id: cmdScroll
                                anchors.fill: parent
                                anchors.margins: 9
                                clip: true
                                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                                TextEdit {
                                    id: cmdEdit
                                    objectName: "commandTextEdit"
                                    width: Math.max(40, cmdScroll.availableWidth)
                                    readOnly: true
                                    selectByMouse: true
                                    selectByKeyboard: true
                                    persistentSelection: true
                                    font.pixelSize: win.sc(14)
                                    font.family: "monospace"
                                    wrapMode: backend.inspectorTab === 0 ? TextEdit.WrapAnywhere : TextEdit.Wrap
                                    color: theme.foreground
                                    selectionColor: theme.accent
                                    selectedTextColor: theme.accentForeground
                                    text: {
                                        if (backend.inspectorTab === 0)
                                            return backend.selectedProcess.cmdline || ""
                                        if (!backend.selectedProcess.systemdUnit)
                                            return qsTr("No systemd unit recorded for this snapshot")
                                        if (backend.unitLogsLoading && backend.selectedUnitLogs === "")
                                            return qsTr("Loading journal logs…")
                                        return backend.selectedUnitLogs
                                    }
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Button {
                                id: inspectorAskAgentBtn
                                objectName: "inspectorAskAgentButton"
                                Layout.fillWidth: true
                                Layout.preferredHeight: 34
                                text: qsTr("Ask Agent")
                                highlighted: backend.timeTravel
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                onClicked: agentDialog.open()
                                contentItem: Label {
                                    text: inspectorAskAgentBtn.text
                                    font.pixelSize: win.sc(12)
                                    font.bold: true
                                    color: backend.timeTravel ? theme.accentForeground : theme.foreground
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                            }

                            Button {
                                id: restartSvcBtn
                                objectName: "restartServiceButton"
                                visible: !backend.timeTravel && Boolean(backend.selectedProcess.isUserService)
                                Layout.fillWidth: true
                                Layout.preferredHeight: 34
                                text: qsTr("Restart Service")
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                onClicked: restartServiceDialog.open()
                            }
                        }

                        RowLayout {
                            visible: !backend.timeTravel
                            Layout.fillWidth: true
                            spacing: 8

                            Button {
                                id: priorityButton
                                Layout.fillWidth: true
                                Layout.preferredHeight: 34
                                text: qsTr("Priority")
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                enabled: backend.selectedPid > 1
                                onClicked: niceDialog.open()
                            }

                            Button {
                                id: endProcessButton
                                objectName: "endProcessButton"
                                Layout.fillWidth: true
                                Layout.preferredHeight: 34
                                text: qsTr("End Process")
                                highlighted: true
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                enabled: backend.selectedPid > 1
                                onClicked: killDialog.open()
                                contentItem: Label {
                                    text: endProcessButton.text
                                    font.pixelSize: win.sc(12)
                                    font.bold: true
                                    color: theme.accentForeground
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                            }
                        }
                    }

                    Label {
                        anchors.centerIn: parent
                        visible: backend.selectedPid <= 0
                        font.pixelSize: win.sc(12)
                        color: win.mutedText
                        text: qsTr("Select a process")
                    }
                }
            }
        }
    }

    // Add Timeline Bookmark Dialog (`Ctrl+B` or "+ Note").
    Dialog {
        id: bookmarkDialog
        objectName: "bookmarkDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        title: qsTr("Add Timeline Note")
        Material.roundedScale: theme.radius
        onOpened: bookmarkField.forceActiveFocus()
        background: Rectangle {
            color: theme.background
            border.color: win.borderColor
            radius: theme.radius
        }

        Item {
            implicitWidth: 400
            implicitHeight: bookmarkCol.implicitHeight
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            ColumnLayout {
                id: bookmarkCol
                anchors.fill: parent
                spacing: 12

                TextField {
                    id: bookmarkField
                    objectName: "bookmarkField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Deploy, config change, or incident note")
                    Material.roundedScale: theme.radius
                    onAccepted: {
                        if (text.trim().length > 0) {
                            backend.addBookmark(text)
                            text = ""
                            bookmarkDialog.close()
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Button {
                        text: qsTr("Cancel")
                        Material.roundedScale: theme.radius
                        onClicked: bookmarkDialog.close()
                    }
                    Item { Layout.fillWidth: true }
                    Button {
                        id: saveBookmarkBtn
                        objectName: "saveBookmarkButton"
                        text: qsTr("Save Note")
                        highlighted: true
                        Material.roundedScale: theme.radius
                        onClicked: {
                            backend.addBookmark(bookmarkField.text)
                            bookmarkField.text = ""
                            bookmarkDialog.close()
                        }
                        contentItem: Label {
                            text: saveBookmarkBtn.text
                            font: saveBookmarkBtn.font
                            color: theme.accentForeground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }
            }
        }
    }

    // Guarded Restart User Service Dialog.
    Dialog {
        id: restartServiceDialog
        objectName: "restartServiceDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        title: qsTr("Restart Service")
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: win.borderColor
            radius: theme.radius
        }

        Item {
            implicitWidth: 380
            implicitHeight: restartCol.implicitHeight
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            ColumnLayout {
                id: restartCol
                anchors.fill: parent
                spacing: 14

                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Restart user service %1?").arg(backend.selectedProcess.systemdUnit || "")
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Button {
                        text: qsTr("Cancel")
                        Material.roundedScale: theme.radius
                        onClicked: restartServiceDialog.close()
                    }
                    Item { Layout.fillWidth: true }
                    Button {
                        id: confirmRestartSvcBtn
                        text: qsTr("Restart Service")
                        highlighted: true
                        Material.roundedScale: theme.radius
                        onClicked: {
                            backend.restartSelectedUserService()
                            restartServiceDialog.close()
                        }
                        contentItem: Label {
                            text: confirmRestartSvcBtn.text
                            font: confirmRestartSvcBtn.font
                            color: theme.accentForeground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }
            }
        }
    }

    // Settings Dialog (`,` or `Ctrl+,` or header "Settings" button).
    Dialog {
        id: settingsDialog
        objectName: "settingsDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        title: qsTr("Settings")
        Material.roundedScale: theme.radius
        onOpened: hostsField.text = backend.configuredHostsText
        background: Rectangle {
            color: theme.background
            border.color: win.borderColor
            radius: theme.radius
        }

        Item {
            implicitWidth: 560
            implicitHeight: settingsCol.implicitHeight
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            ColumnLayout {
                id: settingsCol
                anchors.fill: parent
                spacing: 12

                // 1. Live refresh cadence.
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Label {
                        Layout.preferredWidth: 165
                        font.pixelSize: 12
                        font.bold: true
                        text: qsTr("Refresh speed")
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Repeater {
                            model: [
                                { ms: 750, label: qsTr("Fast (0.75s)") },
                                { ms: 1500, label: qsTr("Balanced (1.5s)") },
                                { ms: 3000, label: qsTr("Gentle (3s)") },
                                { ms: 5000, label: qsTr("Low (5s)") }
                            ]
                            delegate: Rectangle {
                                required property var modelData
                                Layout.fillWidth: true
                                Layout.preferredHeight: 28
                                radius: Math.min(4, theme.radius)
                                color: backend.refreshIntervalMs === modelData.ms ? theme.accent : win.surfaceColor
                                border.width: 1
                                border.color: backend.refreshIntervalMs === modelData.ms ? theme.accent : win.borderColor

                                Label {
                                    anchors.centerIn: parent
                                    font.pixelSize: 11
                                    font.bold: backend.refreshIntervalMs === modelData.ms
                                    color: backend.refreshIntervalMs === modelData.ms ? theme.accentForeground : theme.foreground
                                    text: modelData.label
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: backend.refreshIntervalMs = modelData.ms
                                }
                            }
                        }
                    }
                }

                // 2. Chart style (Spline / Linear / Bars).
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Label {
                        Layout.preferredWidth: 165
                        font.pixelSize: 12
                        font.bold: true
                        text: qsTr("Timeline style")
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Repeater {
                            model: [
                                { mode: 0, label: qsTr("Smooth Spline") },
                                { mode: 1, label: qsTr("Crisp Linear") },
                                { mode: 2, label: qsTr("Step Bars") }
                            ]
                            delegate: Rectangle {
                                required property var modelData
                                objectName: "chartStyleOption_" + modelData.mode
                                Layout.fillWidth: true
                                Layout.preferredHeight: 28
                                radius: Math.min(4, theme.radius)
                                color: backend.chartStyle === modelData.mode ? theme.accent : win.surfaceColor
                                border.width: 1
                                border.color: backend.chartStyle === modelData.mode ? theme.accent : win.borderColor

                                Label {
                                    anchors.centerIn: parent
                                    font.pixelSize: 11
                                    font.bold: backend.chartStyle === modelData.mode
                                    color: backend.chartStyle === modelData.mode ? theme.accentForeground : theme.foreground
                                    text: modelData.label
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: backend.chartStyle = modelData.mode
                                }
                            }
                        }
                    }
                }

                // 3. Default time window on launch.
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Label {
                        Layout.preferredWidth: 165
                        font.pixelSize: 12
                        font.bold: true
                        text: qsTr("Startup window")
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Repeater {
                            model: 7
                            delegate: Rectangle {
                                required property int index
                                Layout.fillWidth: true
                                Layout.preferredHeight: 28
                                radius: Math.min(4, theme.radius)
                                color: backend.defaultRangeIndex === index ? theme.accent : win.surfaceColor
                                border.width: 1
                                border.color: backend.defaultRangeIndex === index ? theme.accent : win.borderColor

                                Label {
                                    anchors.centerIn: parent
                                    font.pixelSize: 11
                                    font.bold: backend.defaultRangeIndex === index
                                    color: backend.defaultRangeIndex === index ? theme.accentForeground : theme.foreground
                                    text: win.rangeLabel(index)
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: backend.defaultRangeIndex = index
                                }
                            }
                        }
                    }
                }

                // 4. Text & UI scale.
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Label {
                        Layout.preferredWidth: 165
                        font.pixelSize: 12
                        font.bold: true
                        text: qsTr("Text size")
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Repeater {
                            model: [95, 100, 110, 120]
                            delegate: Rectangle {
                                required property int modelData
                                Layout.fillWidth: true
                                Layout.preferredHeight: 28
                                radius: Math.min(4, theme.radius)
                                color: backend.uiScalePercent === modelData ? theme.accent : win.surfaceColor
                                border.width: 1
                                border.color: backend.uiScalePercent === modelData ? theme.accent : win.borderColor

                                Label {
                                    anchors.centerIn: parent
                                    font.pixelSize: 11
                                    font.bold: backend.uiScalePercent === modelData
                                    color: backend.uiScalePercent === modelData ? theme.accentForeground : theme.foreground
                                    text: qsTr("%1%").arg(modelData)
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: backend.uiScalePercent = modelData
                                }
                            }
                        }
                    }
                }

                // 5. Alert threshold.
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Label {
                        Layout.preferredWidth: 165
                        font.pixelSize: 12
                        font.bold: true
                        text: qsTr("Spike alert threshold")
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Repeater {
                            model: [50, 70, 80, 90]
                            delegate: Rectangle {
                                required property int modelData
                                Layout.fillWidth: true
                                Layout.preferredHeight: 28
                                radius: Math.min(4, theme.radius)
                                color: backend.cpuAlertThreshold === modelData ? theme.accent : win.surfaceColor
                                border.width: 1
                                border.color: backend.cpuAlertThreshold === modelData ? theme.accent : win.borderColor

                                Label {
                                    anchors.centerIn: parent
                                    font.pixelSize: 11
                                    font.bold: backend.cpuAlertThreshold === modelData
                                    color: backend.cpuAlertThreshold === modelData ? theme.accentForeground : theme.foreground
                                    text: qsTr("%1%").arg(modelData)
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: backend.cpuAlertThreshold = modelData
                                }
                            }
                        }
                    }
                }

                // 6. Visual Effects, Peak Envelope & Proactive Alerts toggles.
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 34
                        radius: Math.min(4, theme.radius)
                        color: backend.visualEffects
                            ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.16)
                            : win.surfaceColor
                        border.width: 1
                        border.color: backend.visualEffects ? theme.accent : win.borderColor

                        Label {
                            anchors.centerIn: parent
                            font.pixelSize: 11
                            font.bold: backend.visualEffects
                            text: backend.visualEffects ? qsTr("Visual glow & motion: On") : qsTr("Visual glow & motion: Off")
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: backend.visualEffects = !backend.visualEffects
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 34
                        radius: Math.min(4, theme.radius)
                        color: backend.showPeakEnvelope
                            ? Qt.rgba(win.peakTone.r, win.peakTone.g, win.peakTone.b, 0.18)
                            : win.surfaceColor
                        border.width: 1
                        border.color: backend.showPeakEnvelope ? win.peakTone : win.borderColor

                        Label {
                            anchors.centerIn: parent
                            font.pixelSize: 11
                            font.bold: backend.showPeakEnvelope
                            text: backend.showPeakEnvelope ? qsTr("Peak burst envelope: On") : qsTr("Peak burst envelope: Off")
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: backend.showPeakEnvelope = !backend.showPeakEnvelope
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 34
                        radius: Math.min(4, theme.radius)
                        color: backend.alertsEnabled
                            ? Qt.rgba(win.okTone.r, win.okTone.g, win.okTone.b, 0.16)
                            : win.surfaceColor
                        border.width: 1
                        border.color: backend.alertsEnabled ? win.okTone : win.borderColor

                        Label {
                            anchors.centerIn: parent
                            font.pixelSize: 11
                            font.bold: backend.alertsEnabled
                            text: backend.alertsEnabled ? qsTr("Proactive alerts: On") : qsTr("Proactive alerts: Off")
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: backend.alertsEnabled = !backend.alertsEnabled
                        }
                    }
                }

                // 7. Monitored remote SSH / Tailscale hosts.
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    TextField {
                        id: hostsField
                        Layout.fillWidth: true
                        placeholderText: qsTr("Remote Tailscale / SSH hosts (comma-separated)")
                        Material.roundedScale: theme.radius
                        onAccepted: backend.updateConfiguredHosts(text)
                    }

                    Button {
                        text: qsTr("Apply Hosts")
                        Material.roundedScale: theme.radius
                        onClicked: backend.updateConfiguredHosts(hostsField.text)
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Button {
                        text: qsTr("Reset Defaults")
                        Material.roundedScale: theme.radius
                        onClicked: backend.resetSettings()
                    }
                    Item { Layout.fillWidth: true }
                    Button {
                        id: closeSettingsBtn
                        text: qsTr("Done")
                        highlighted: true
                        Material.roundedScale: theme.radius
                        onClicked: settingsDialog.close()
                        contentItem: Label {
                            text: closeSettingsBtn.text
                            font: closeSettingsBtn.font
                            color: theme.accentForeground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }
            }
        }
    }

    // Confirm End Process dialog.
    Dialog {
        id: killDialog
        objectName: "killDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        title: qsTr("End Process")
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: win.borderColor
            radius: theme.radius
        }

        Item {
            implicitWidth: 370
            implicitHeight: killCol.implicitHeight
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            ColumnLayout {
                id: killCol
                anchors.fill: parent
                spacing: 14

                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Stop %1 (PID %2)?").arg(backend.selectedProcess.name || "").arg(backend.selectedPid)
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Button {
                        text: qsTr("Cancel")
                        Material.roundedScale: theme.radius
                        onClicked: killDialog.close()
                    }
                    Item { Layout.fillWidth: true }
                    Button {
                        text: qsTr("Force Kill")
                        Material.roundedScale: theme.radius
                        onClicked: {
                            backend.terminateProcess(backend.selectedPid, true)
                            killDialog.close()
                        }
                    }
                    Button {
                        id: confirmTerminateBtn
                        objectName: "confirmTerminateButton"
                        text: qsTr("Terminate")
                        highlighted: true
                        Material.roundedScale: theme.radius
                        onClicked: {
                            backend.terminateProcess(backend.selectedPid, false)
                            killDialog.close()
                        }
                        contentItem: Label {
                            text: confirmTerminateBtn.text
                            font: confirmTerminateBtn.font
                            color: theme.accentForeground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }
            }
        }
    }

    // Priority / Nice dialog.
    Dialog {
        id: niceDialog
        objectName: "niceDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        title: qsTr("Process Priority")
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: win.borderColor
            radius: theme.radius
        }

        Item {
            implicitWidth: 300
            implicitHeight: niceCol.implicitHeight
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            ColumnLayout {
                id: niceCol
                anchors.fill: parent
                spacing: 8

                Repeater {
                    model: [
                        { niceVal: -10, label: qsTr("High (-10)") },
                        { niceVal: 0, label: qsTr("Normal (0)") },
                        { niceVal: 10, label: qsTr("Low (+10)") },
                        { niceVal: 19, label: qsTr("Idle (+19)") }
                    ]
                    delegate: Button {
                        required property var modelData
                        Layout.fillWidth: true
                        text: modelData.label
                        Material.roundedScale: theme.radius
                        onClicked: {
                            backend.reniceProcess(backend.selectedPid, modelData.niceVal)
                            niceDialog.close()
                        }
                    }
                }
            }
        }
    }

    // File Lock Inspector dialog (also triggered by dropping a file/folder onto the window).
    Dialog {
        id: locksDialog
        objectName: "locksDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        title: qsTr("File Locks")
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: win.borderColor
            radius: theme.radius
        }
        onOpened: lockPathField.forceActiveFocus()

        Item {
            implicitWidth: 460
            implicitHeight: locksCol.implicitHeight
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            ColumnLayout {
                id: locksCol
                anchors.fill: parent
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    TextField {
                        id: lockPathField
                        Layout.fillWidth: true
                        placeholderText: qsTr("File or folder path")
                        Material.roundedScale: theme.radius
                        onAccepted: backend.inspectFileLocks(text)
                    }

                    Button {
                        id: inspectLocksBtn
                        text: qsTr("Inspect")
                        highlighted: true
                        Material.roundedScale: theme.radius
                        onClicked: backend.inspectFileLocks(lockPathField.text)
                        contentItem: Label {
                            text: inspectLocksBtn.text
                            font: inspectLocksBtn.font
                            color: theme.accentForeground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 180
                    radius: Math.min(4, theme.radius)
                    color: win.surfaceColor
                    border.width: 1
                    border.color: win.borderColor

                    ListView {
                        anchors.fill: parent
                        anchors.margins: 6
                        clip: true
                        model: backend.fileLockHolders
                        spacing: 4

                        delegate: Rectangle {
                            required property var modelData
                            width: ListView.view.width
                            height: 34
                            radius: Math.min(4, theme.radius)
                            color: theme.background

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                spacing: 8

                                Label { font.pixelSize: 12; font.family: "monospace"; color: theme.accent; text: String(modelData.pid) }
                                Label { font.pixelSize: 12; font.bold: true; text: modelData.name }
                                Label { font.pixelSize: 11; color: win.mutedText; text: modelData.mode }
                                Label {
                                    Layout.fillWidth: true
                                    font.pixelSize: 11
                                    color: win.mutedText
                                    elide: Text.ElideMiddle
                                    text: modelData.targetPath
                                }
                            }
                            MouseArea {
                                anchors.fill: parent
                                onClicked: {
                                    backend.selectPid(modelData.pid)
                                    locksDialog.close()
                                }
                            }
                        }
                    }

                    Label {
                        anchors.centerIn: parent
                        visible: backend.fileLockHolders.length === 0
                        font.pixelSize: 12
                        color: win.mutedText
                        text: backend.lockCheckPath === ""
                            ? qsTr("Drop a file on the window or enter a path")
                            : qsTr("No processes are holding this path")
                    }
                }
            }
        }
    }

    // Investigate with AI Coding Agent dialog (`A` or "Ask Agent" button).
    Dialog {
        id: agentDialog
        objectName: "agentDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        title: qsTr("Investigate with Agent")
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: win.borderColor
            radius: theme.radius
        }

        Item {
            implicitWidth: 380
            implicitHeight: agentCol.implicitHeight
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            ColumnLayout {
                id: agentCol
                anchors.fill: parent
                spacing: 10

                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    font.pixelSize: 12
                    color: win.mutedText
                    text: qsTr("Launch an AI coding agent with this snapshot and process evidence:")
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 34
                    radius: Math.min(4, theme.radius)
                    color: win.surfaceColor
                    border.width: 1
                    border.color: win.borderColor

                    Label {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                        font.pixelSize: 12
                        font.bold: true
                        text: backend.activeHost + " · " + (backend.selectedProcess.name || "system")
                            + (backend.selectedPid > 0 ? " (PID " + String(backend.selectedPid) + ")" : "")
                    }
                }

                Button {
                    id: defaultAgentBtn
                    objectName: "launchDefaultAgentButton"
                    Layout.fillWidth: true
                    text: qsTr("Default Agent")
                    highlighted: true
                    Material.roundedScale: theme.radius
                    onClicked: {
                        backend.investigateWithAgent("default")
                        agentDialog.close()
                    }
                    contentItem: Label {
                        text: defaultAgentBtn.text
                        font: defaultAgentBtn.font
                        color: theme.accentForeground
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Repeater {
                        model: [
                            { id: "agy", label: qsTr("Antigravity") },
                            { id: "claude", label: qsTr("Claude Code") },
                            { id: "codex", label: qsTr("Codex") }
                        ]
                        delegate: Button {
                            required property var modelData
                            objectName: "agentChoice_" + modelData.id
                            Layout.fillWidth: true
                            text: modelData.label
                            Material.roundedScale: theme.radius
                            onClicked: {
                                backend.investigateWithAgent(modelData.id)
                                agentDialog.close()
                            }
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Button {
                        text: qsTr("Cancel")
                        Material.roundedScale: theme.radius
                        onClicked: agentDialog.close()
                    }
                    Item { Layout.fillWidth: true }
                    Button {
                        text: qsTr("Copy Prompt")
                        Material.roundedScale: theme.radius
                        onClicked: {
                            backend.copyInvestigationPrompt()
                            agentDialog.close()
                        }
                    }
                }
            }
        }
    }

    // Keyboard shortcuts overlay (`?`).
    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 22
        background: Rectangle {
            color: theme.background
            border.color: win.borderColor
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 7
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                font.pixelSize: 15
                font.bold: true
                text: qsTr("Keyboard Shortcuts")
            }

            Repeater {
                model: [
                    { keys: "1 – 7", action: qsTr("Select time window (1m to 30d)") },
                    { keys: "[ / ]", action: qsTr("Step backward or forward in time") },
                    { keys: "M / O", action: qsTr("Cycle primary or overlay metric") },
                    { keys: "Space", action: qsTr("Pause updates or return to Live") },
                    { keys: "/ · Ctrl+F", action: qsTr("Filter processes") },
                    { keys: "S", action: qsTr("Cycle sort column") },
                    { keys: "T / G", action: qsTr("Toggle process tree or grouped apps") },
                    { keys: "J", action: qsTr("Toggle command or unit journal logs") },
                    { keys: "Ctrl+B", action: qsTr("Add timeline bookmark") },
                    { keys: "A", action: qsTr("Investigate incident or process with AI agent") },
                    { keys: "K · Del", action: qsTr("End selected process") },
                    { keys: "P", action: qsTr("Change process priority") },
                    { keys: "F", action: qsTr("Inspect file locks") },
                    { keys: "H", action: qsTr("Switch monitored host") },
                    { keys: "B", action: qsTr("Toggle 24/7 background recorder") },
                    { keys: ", · Ctrl+,", action: qsTr("Open settings") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 20

                    Label {
                        Layout.preferredWidth: 88
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                        font.pixelSize: 12
                    }
                    Label {
                        text: modelData.action
                        font.pixelSize: 12
                    }
                }
            }
        }
    }
}
