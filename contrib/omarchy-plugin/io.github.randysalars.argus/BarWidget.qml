import QtQuick
import Quickshell
import Quickshell.Io
import qs.Commons
import qs.Commons as Commons
import qs.Ui

BarWidget {
  id: root
  moduleName: "io.github.randysalars.argus"
  implicitWidth: root.vertical ? root.barSize : button.implicitWidth
  implicitHeight: button.implicitHeight

  // User-tunable shell.json settings (`omarchy bar set io.github.randysalars.argus <key> <value>`).
  readonly property bool showLoadSetting: {
    const s = root.settings
    const v = s && s.showLoad !== undefined && s.showLoad !== null ? s.showLoad : false
    return v === true || v === "true"
  }
  readonly property bool compactSetting: {
    const s = root.settings
    const v = s && s.compact !== undefined && s.compact !== null ? s.compact : false
    return v === true || v === "true"
  }
  readonly property int alertThresholdSetting: {
    const s = root.settings
    const raw = Number(s && s.alertThreshold !== undefined && s.alertThreshold !== null ? s.alertThreshold : 85)
    return Number.isFinite(raw) ? Math.max(30, Math.min(99, Math.round(raw))) : 85
  }

  // Live & pulse metrics (zero background timers while closed; watches pulse.json via inotify when companion recorder runs).
  property real cpuLoad: -1
  property real memLoad: -1
  property real gpuLoad: -1
  property real cpuTemp: -1
  property int sampleTotal: 0
  property string localHost: ""
  property bool hostPickedManually: false
  property string topProcName: ""
  property real lastSpikeCpu: 0
  property string lastSpikeProc: ""
  property double lastSpikeTs: 0
  property bool alertActive: false
  property double alertTs: 0
  property string alertSummary: ""
  property double acknowledgedAlertTs: 0
  readonly property bool hasUnreadAlert: root.alertActive && root.alertTs > 0 && root.alertTs > root.acknowledgedAlertTs

  // Companion 30-day C++ flight recorder detection (falls back seamlessly to standalone /proc sampling when absent).
  property bool hasCompanionRecorder: false
  property bool companionChecked: false
  property string resolvedArgusBin: ""
  property double prevCpuActive: -1
  property double prevCpuTotal: -1

  // Popup state (queries telemetry strictly while popupOpen === true).
  property bool popupOpen: false
  onPopupOpenChanged: {
    if (popupOpen) {
      if (root.alertTs > root.acknowledgedAlertTs)
        root.acknowledgedAlertTs = root.alertTs
      refreshPopup()
    }
  }
  property string selectedHost: "local"
  property var hostList: ["local"]
  property var popupLive: ({})
  property var popupTimeline: []
  property var popupSpikes: []
  property var popupProcesses: []
  property int popupSamples: 0
  property bool bridgeLoading: false
  property string bridgeError: ""
  property string pendingBridgeHost: ""
  property bool retryBridgeOnFinish: false

  readonly property string homeDir: Quickshell.env("HOME")
  readonly property string userArgusBin: homeDir + "/.local/bin/argus"
  readonly property color fgColor: Commons.Color.popups.text
  readonly property color dimColor: Qt.alpha(fgColor, 0.72)
  readonly property color faintColor: Qt.alpha(fgColor, 0.14)
  readonly property color cardFill: Qt.alpha(fgColor, 0.06)

  Commons.Translations { id: strings; directory: Qt.resolvedUrl("i18n") }

  component PlainLabel: Text {
    textFormat: Text.PlainText
    color: root.fgColor
    font.family: Style.font.family
    font.pixelSize: Style.font.body
  }

  // Neutralize markup and control characters before passing dynamic text to any shared tooltip or UI sink.
  function safeText(raw, maxLen) {
    const limit = maxLen || 64
    return String(raw === undefined || raw === null ? "" : raw)
      .replace(/[<>&\x00-\x1f]/g, " ")
      .replace(/\s+/g, " ")
      .trim()
      .slice(0, limit)
  }

  function validHost(h) {
    return /^[A-Za-z0-9][A-Za-z0-9._-]{0,62}$/.test(String(h || ""))
  }

  function fmtNum(val, decimals) {
    return Commons.I18n.formatNumber(Number(val || 0), decimals)
  }

  function fmtMem(bytes) {
    const b = Math.max(0, Number(bytes || 0))
    if (b >= 1073741824)
      return fmtNum(b / 1073741824, 1) + " GiB"
    return fmtNum(b / 1048576, 0) + " MiB"
  }

  function fmtClock(tsMs) {
    if (!tsMs || tsMs <= 0)
      return "—"
    return Qt.locale(Commons.I18n.formatLocale).toString(new Date(Number(tsMs)), "HH:mm:ss")
  }

  // One-time /proc/stat baseline prime (no timer, no subprocess) so the first standalone click reports an exact CPU delta.
  function primeCpuCounters(raw) {
    if (!raw || root.prevCpuTotal > 0)
      return
    const firstLine = String(raw).split("\n")[0] || ""
    if (!firstLine.startsWith("cpu "))
      return
    const parts = firstLine.trim().split(/\s+/).slice(1).map(Number)
    if (parts.length >= 8) {
      const idle = (parts[3] || 0) + (parts[4] || 0)
      const active = (parts[0] || 0) + (parts[1] || 0) + (parts[2] || 0)
                   + (parts[5] || 0) + (parts[6] || 0) + (parts[7] || 0)
      root.prevCpuActive = active
      root.prevCpuTotal = active + idle
    }
  }

  function parsePulseJson(raw) {
    if (!raw || raw.length > 65536)
      return
    try {
      const obj = JSON.parse(raw)
      if (!obj || typeof obj !== "object")
        return
      root.hasCompanionRecorder = true
      if (validHost(obj.hostname)) {
        root.localHost = obj.hostname
        if (!root.hostPickedManually)
          root.selectedHost = obj.hostname
        if (root.hostList.length === 0 || root.hostList[0] === "local" || root.hostList[0] !== obj.hostname) {
          const updated = [obj.hostname]
          for (let i = 0; i < root.hostList.length; ++i) {
            const existing = root.hostList[i]
            if (existing !== "local" && existing !== obj.hostname && updated.indexOf(existing) < 0)
              updated.push(existing)
          }
          root.hostList = updated
          hostsView.reload()
        }
      }
      root.cpuLoad = Math.max(0, Math.min(100, Number(obj.cpu_percent || 0)))
      root.memLoad = Math.max(0, Math.min(100, Number(obj.mem_percent || 0)))
      root.gpuLoad = Number(obj.gpu_percent !== undefined ? obj.gpu_percent : -1)
      root.cpuTemp = Number(obj.cpu_temp_c !== undefined ? obj.cpu_temp_c : -1)
      root.sampleTotal = Math.max(0, Math.floor(Number(obj.sample_count || 0)))
      root.topProcName = safeText(obj.top_process, 32)
      if (obj.recent_spike && typeof obj.recent_spike === "object") {
        root.lastSpikeCpu = Math.max(0, Math.min(100, Number(obj.recent_spike.peak_value || 0)))
        root.lastSpikeProc = safeText(obj.recent_spike.culprit_name, 32)
        root.lastSpikeTs = Math.max(0, Math.floor(Number(obj.recent_spike.ts_ms || 0)))
      }
      if (obj.alert_active !== undefined) {
        root.alertActive = Boolean(obj.alert_active)
        root.alertTs = Math.max(0, Math.floor(Number(obj.alert_ts_ms || 0)))
        root.alertSummary = safeText(obj.alert_summary, 72)
      }
    } catch (e) {
    }
  }

  function parseBridgeJson(raw) {
    const finishedHost = root.pendingBridgeHost
    root.pendingBridgeHost = ""
    if (root.retryBridgeOnFinish) {
      root.retryBridgeOnFinish = false
      root.bridgeLoading = false
      if (root.popupOpen)
        root.refreshPopup()
      return
    }
    if (finishedHost !== "" && finishedHost !== root.selectedHost) {
      root.bridgeLoading = false
      return
    }
    root.bridgeLoading = false
    if (!raw || raw.length === 0) {
      root.hasCompanionRecorder = false
      root.bridgeError = ""
      if (root.popupOpen && !standaloneProc.running)
        standaloneProc.running = true
      return
    }
    if (raw.length > 262144) {
      root.bridgeError = strings.t("unreachable").arg(safeText(root.selectedHost, 32))
      return
    }
    try {
      const obj = JSON.parse(raw)
      if (!obj || obj.ok !== true) {
        root.bridgeError = safeText(obj && obj.error ? obj.error : strings.t("unreachable").arg(root.selectedHost), 96)
        return
      }
      root.hasCompanionRecorder = true
      root.bridgeError = ""
      root.popupSamples = Math.max(0, Math.floor(Number(obj.sample_count || 0)))
      const live = (obj.live && typeof obj.live === "object") ? obj.live : ({})
      root.popupLive = {
        cpu: Math.max(0, Math.min(100, Number(live.cpu_percent || 0))),
        mem: Math.max(0, Math.min(100, Number(live.mem_percent || 0))),
        gpu: Number(live.gpu_percent !== undefined ? live.gpu_percent : -1),
        temp: Number(live.cpu_temp_c !== undefined ? live.cpu_temp_c : -1)
      }
      if (!root.hostPickedManually || root.selectedHost === root.localHost) {
        root.cpuLoad = root.popupLive.cpu
        root.memLoad = root.popupLive.mem
      }

      const tl = Array.isArray(obj.timeline) ? obj.timeline.slice(0, 180) : []
      root.popupTimeline = tl.map(pt => ({
        ts: Number(pt.ts_ms || 0),
        avg: Math.max(0, Math.min(100, Number(pt.avg || 0))),
        peak: Math.max(0, Math.min(100, Number(pt.peak || 0)))
      }))

      const sp = Array.isArray(obj.spikes) ? obj.spikes.slice(0, 3) : []
      root.popupSpikes = sp.map(ev => ({
        ts: Math.max(0, Math.floor(Number(ev.ts_ms || 0))),
        peak: Math.max(0, Math.min(100, Number(ev.peak_value || 0))),
        name: safeText(ev.culprit_name || "?", 28)
      }))

      const procs = Array.isArray(live.processes) ? live.processes.slice() : []
      procs.sort((a, b) => Number(b.cpu_percent || 0) - Number(a.cpu_percent || 0))
      root.popupProcesses = procs.slice(0, 4).map(p => ({
        pid: Math.floor(Number(p.pid || 0)),
        name: safeText(p.name || "?", 28),
        cpu: Math.max(0, Math.min(100, Number(p.cpu_percent || 0))),
        rss: Math.max(0, Number(p.rss_bytes || 0))
      }))
      sparkCanvas.requestPaint()
    } catch (e) {
      if (root.popupOpen && !standaloneProc.running)
        standaloneProc.running = true
    }
  }

  // Built-in standalone telemetry parser when running without the optional C++ 30-day recorder installed.
  function parseStandaloneSnapshot(raw) {
    root.bridgeLoading = false
    if (!raw || raw.length > 65536)
      return
    const lines = raw.trim().split("\n")
    if (lines.length < 3)
      return

    const hostLine = safeText(lines[0], 32)
    if (validHost(hostLine) && root.localHost === "") {
      root.localHost = hostLine
      root.selectedHost = hostLine
      root.hostList = [hostLine]
    }

    const cpuParts = lines[1].trim().split(/\s+/).map(Number)
    let cpuPct = Math.max(0, root.cpuLoad)
    if (cpuParts.length >= 8) {
      const idle = (cpuParts[3] || 0) + (cpuParts[4] || 0)
      const active = (cpuParts[0] || 0) + (cpuParts[1] || 0) + (cpuParts[2] || 0)
                   + (cpuParts[5] || 0) + (cpuParts[6] || 0) + (cpuParts[7] || 0)
      const total = active + idle
      if (root.prevCpuTotal > 0 && total > root.prevCpuTotal)
        cpuPct = Math.max(0, Math.min(100, ((active - root.prevCpuActive) / (total - root.prevCpuTotal)) * 100))
      root.prevCpuActive = active
      root.prevCpuTotal = total
    }

    const hwParts = lines[2].trim().split(/\s+/)
    const memTotalKb = Math.max(1, Number(hwParts[0] || 1))
    const memAvailKb = Math.max(0, Number(hwParts[1] || 0))
    const memPct = Math.max(0, Math.min(100, ((memTotalKb - memAvailKb) / memTotalKb) * 100))
    const gpuPct = Number(hwParts[2] !== undefined ? hwParts[2] : -1)
    const tempMilli = Number(hwParts[3] !== undefined ? hwParts[3] : -1)
    const tempC = tempMilli > 1000 ? tempMilli / 1000.0 : tempMilli

    const procs = []
    for (let i = 3; i < lines.length && procs.length < 4; ++i) {
      const m = lines[i].trim().match(/^(\d+)\s+([\d.]+)\s+(\d+)\s+(.+)$/)
      if (!m)
        continue
      procs.push({
        pid: Math.floor(Number(m[1])),
        cpu: Math.max(0, Math.min(100, Number(m[2]))),
        rss: Math.max(0, Number(m[3])) * 1024,
        name: safeText(m[4], 28)
      })
    }

    const nowMs = Date.now()
    root.cpuLoad = cpuPct
    root.memLoad = memPct
    root.gpuLoad = gpuPct
    root.cpuTemp = tempC
    root.popupLive = { cpu: cpuPct, mem: memPct, gpu: gpuPct, temp: tempC }
    root.popupProcesses = procs

    const nextTl = root.popupTimeline.slice(-59)
    nextTl.push({ ts: nowMs, avg: cpuPct, peak: cpuPct })
    if (nextTl.length === 1)
      nextTl.unshift({ ts: nowMs - 2000, avg: cpuPct, peak: cpuPct })
    root.popupTimeline = nextTl
    root.popupSamples = nextTl.length

    if (cpuPct >= 55 && procs.length > 0) {
      const nextSpikes = root.popupSpikes.slice(0, 2)
      nextSpikes.unshift({ ts: nowMs, peak: cpuPct, name: procs[0].name })
      root.popupSpikes = nextSpikes
      root.lastSpikeCpu = Math.max(root.lastSpikeCpu, cpuPct)
      root.lastSpikeProc = procs[0].name
    }
    sparkCanvas.requestPaint()
  }

  function refreshPopup() {
    if (!validHost(root.selectedHost))
      return
    if (bridgeProc.running || standaloneProc.running) {
      if (root.pendingBridgeHost !== root.selectedHost)
        root.retryBridgeOnFinish = true
      return
    }
    root.bridgeLoading = true
    if (root.companionChecked && !root.hasCompanionRecorder && root.resolvedArgusBin === "") {
      standaloneProc.running = true
      return
    }
    root.pendingBridgeHost = root.selectedHost
    const bin = root.resolvedArgusBin !== "" ? root.resolvedArgusBin : root.userArgusBin
    bridgeProc.command = [
      bin, "bridge",
      "--host", root.selectedHost,
      "--range-idx", "2",
      "--metric-idx", "0",
      "--json"
    ]
    bridgeProc.running = true
  }

  function switchHost(h) {
    if (!validHost(h) || root.selectedHost === h)
      return
    root.hostPickedManually = true
    root.selectedHost = h
    root.bridgeError = ""
    refreshPopup()
  }

  function launchArgus(hostName, atTsMs) {
    if (!root.hasCompanionRecorder && root.resolvedArgusBin === "") {
      launchAgentForIncident(hostName, atTsMs)
      return
    }
    const bin = root.resolvedArgusBin !== "" ? root.resolvedArgusBin : root.userArgusBin
    const safeHost = validHost(hostName) ? hostName : root.localHost
    let cmd = Util.shellQuote(bin) + " --host " + Util.shellQuote(safeHost)
    if (atTsMs && Number(atTsMs) > 0)
      cmd += " --at " + String(Math.floor(Number(atTsMs)))
    root.close()
    if (root.bar)
      root.bar.run(cmd)
  }

  function launchAgentForIncident(hostName, atTsMs) {
    const safeHost = validHost(hostName) ? hostName : (root.localHost || "local")
    if (root.hasCompanionRecorder || root.resolvedArgusBin !== "") {
      const bin = root.resolvedArgusBin !== "" ? root.resolvedArgusBin : root.userArgusBin
      let cmd = Util.shellQuote(bin) + " investigate --host " + Util.shellQuote(safeHost)
      if (atTsMs && Number(atTsMs) > 0)
        cmd += " --at " + String(Math.floor(Number(atTsMs)))
      root.close()
      if (root.bar)
        root.bar.run(cmd)
      return
    }
    const topSummary = root.popupProcesses.map(p => p.name + " (" + fmtNum(p.cpu, 1) + "% CPU, " + fmtMem(p.rss) + ")").join(", ")
    const prompt = "Inspect current system resource usage on Omarchy Linux (CPU "
      + fmtNum(root.popupLive.cpu || 0, 1) + "%, Memory " + fmtNum(root.popupLive.mem || 0, 0)
      + "%; top processes: " + (topSummary || "none") + ") and suggest any safe optimizations."
    root.close()
    if (root.bar)
      root.bar.run("omarchy-agent --pick --prompt " + Util.shellQuote(prompt))
  }

  function close() {
    root.popupOpen = false
  }

  Component.onCompleted: binDetectProc.running = true

  Process {
    id: binDetectProc
    running: false
    command: ["sh", "-c", "if [ -x \"$HOME/.local/bin/argus\" ]; then printf '%s' \"$HOME/.local/bin/argus\"; elif command -v argus >/dev/null 2>&1; then command -v argus; fi"]
    stdout: StdioCollector {
      onStreamFinished: {
        const found = String(text || "").trim()
        root.companionChecked = true
        if (found !== "") {
          root.resolvedArgusBin = found
          root.hasCompanionRecorder = true
        }
      }
    }
  }

  FileView {
    id: statPrimeView
    path: "/proc/stat"
    watchChanges: false
    printErrors: false
    onLoaded: root.primeCpuCounters(text())
  }

  FileView {
    id: pulseView
    path: root.homeDir + "/.local/state/argus/pulse.json"
    watchChanges: true
    printErrors: false
    onFileChanged: reload()
    onLoaded: root.parsePulseJson(text())
  }

  FileView {
    id: hostsView
    path: root.homeDir + "/.config/argus/hosts.json"
    watchChanges: true
    printErrors: false
    onFileChanged: reload()
    onLoaded: {
      try {
        const arr = JSON.parse(text())
        if (Array.isArray(arr)) {
          const first = root.validHost(root.localHost) ? root.localHost : "local"
          const list = [first]
          for (let i = 0; i < arr.length && list.length < 5; ++i) {
            const h = String(arr[i] || "").trim()
            if (root.validHost(h) && list.indexOf(h) < 0)
              list.push(h)
          }
          root.hostList = list
        }
      } catch (e) {
      }
    }
  }

  Process {
    id: bridgeProc
    running: false
    stdout: StdioCollector {
      onStreamFinished: root.parseBridgeJson(text)
    }
    onExited: function(exitCode) {
      if (exitCode !== 0 && !root.hasCompanionRecorder && root.popupOpen && !standaloneProc.running) {
        root.bridgeLoading = false
        standaloneProc.running = true
      }
    }
  }

  // Read-only /proc fallback used strictly while popup is open on machines without the companion C++ recorder.
  Process {
    id: standaloneProc
    running: false
    command: [
      "sh", "-c",
      "uname -n; awk '/^cpu /{print $2,$3,$4,$5,$6,$7,$8,$9; exit}' /proc/stat; "
      + "mt=$(awk '/^MemTotal:/{print $2}' /proc/meminfo); ma=$(awk '/^MemAvailable:/{print $2}' /proc/meminfo); "
      + "gpu=-1; for g in /sys/class/drm/card[0-9]/device/gpu_busy_percent; do [ -r \"$g\" ] && gpu=$(cat \"$g\") && break; done; "
      + "tmp=-1; for h in /sys/class/hwmon/hwmon*/; do n=$(cat \"${h}name\" 2>/dev/null || true); "
      + "if [ \"$n\" = k10temp ] || [ \"$n\" = coretemp ] || [ \"$n\" = zenpower ] || [ \"$n\" = cpu_thermal ]; then "
      + "[ -r \"${h}temp1_input\" ] && tmp=$(cat \"${h}temp1_input\") && break; fi; done; "
      + "echo \"$mt $ma $gpu $tmp\"; ps -eo pid=,pcpu=,rss=,comm= --sort=-pcpu | head -n 5"
    ]
    stdout: StdioCollector {
      onStreamFinished: root.parseStandaloneSnapshot(text)
    }
  }

  // Runs strictly while the popup card is open; idle bar widget runs zero timers.
  Timer {
    id: popupRefreshTimer
    interval: root.hasCompanionRecorder ? 4000 : 2000
    repeat: true
    running: root.popupOpen
    onTriggered: root.refreshPopup()
  }

  WidgetButton {
    id: button
    anchors.fill: parent
    bar: root.bar
    active: root.cpuLoad >= root.alertThresholdSetting || root.hasUnreadAlert
    text: {
      if (root.vertical)
        return "\u{F0437}"
      const dot = root.hasUnreadAlert ? " \u{2022}" : ""
      if (root.showLoadSetting && root.cpuLoad >= 0) {
        const loadTxt = root.fmtNum(root.cpuLoad, 0) + "%"
        return root.compactSetting
          ? ("\u{F0437} " + loadTxt + dot)
          : ("\u{F0437} Argus " + loadTxt + dot)
      }
      return root.compactSetting ? ("\u{F0437}" + dot) : ("\u{F0437} Argus" + dot)
    }
    tooltipText: {
      if (root.cpuLoad < 0 && !root.hasUnreadAlert)
        return strings.t("tooltipIdle")
      let tip = strings.t("tooltipLive")
        .arg(root.safeText(root.localHost || "local", 24))
        .arg(root.fmtNum(Math.max(0, root.cpuLoad), 0))
        .arg(root.fmtNum(Math.max(0, root.memLoad), 0))
      if (root.alertActive && root.alertSummary !== "") {
        tip += "\n" + strings.t("tooltipAlert").arg(root.safeText(root.alertSummary, 56))
      } else if (root.lastSpikeCpu > 0 && root.lastSpikeProc !== "") {
        tip += "\n" + strings.t("tooltipSpike")
          .arg(root.fmtNum(root.lastSpikeCpu, 0))
          .arg(root.safeText(root.lastSpikeProc, 24))
      }
      return tip
    }
    onPressed: function(mouseButton) {
      if (mouseButton === Qt.RightButton) {
        root.launchArgus(root.localHost, 0)
      } else if (mouseButton === Qt.MiddleButton) {
        root.launchAgentForIncident(root.localHost, root.alertActive ? root.alertTs : root.lastSpikeTs)
      } else {
        root.popupOpen = !root.popupOpen
      }
    }
  }

  PopupCard {
    id: popup
    anchorItem: root
    bar: root.bar
    owner: root
    open: root.popupOpen
    contentWidth: popup.fittedContentWidth(Style.space(324))
    contentHeight: popup.fittedContentHeight(cardCol.implicitHeight)

    Column {
      id: cardCol
      width: parent.width
      spacing: Style.space(8)

      // 1. Title + Open Desktop App / Ask Agent action.
      Item {
        width: parent.width
        height: Style.space(26)

        PlainLabel {
          anchors.left: parent.left
          anchors.verticalCenter: parent.verticalCenter
          text: strings.t("title")
          font.pixelSize: Style.font.subtitle
          font.bold: true
        }

        Rectangle {
          anchors.right: parent.right
          anchors.verticalCenter: parent.verticalCenter
          height: Style.space(24)
          width: openLbl.implicitWidth + Style.space(16)
          radius: Math.min(Style.space(4), Style.cornerRadius)
          color: Commons.Color.accent

          PlainLabel {
            id: openLbl
            anchors.centerIn: parent
            text: root.hasCompanionRecorder ? strings.t("openApp") : strings.t("askAgent")
            font.pixelSize: Style.font.bodySmall
            font.bold: true
            color: Commons.Color.background
          }
          MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: root.launchArgus(root.selectedHost, 0)
          }
        }
      }

      // 2. Host switcher pills (workstation · render-node).
      Row {
        width: parent.width
        spacing: Style.space(6)

        Repeater {
          model: root.hostList
          delegate: Rectangle {
            required property string modelData
            height: Style.space(24)
            width: hostPillLbl.implicitWidth + Style.space(18)
            radius: Math.min(Style.space(4), Style.cornerRadius)
            color: root.selectedHost === modelData
              ? Qt.alpha(Commons.Color.accent, 0.22)
              : root.cardFill
            border.width: 1
            border.color: root.selectedHost === modelData ? Commons.Color.accent : root.faintColor

            Behavior on color {
              ColorAnimation { duration: Style.duration(150); easing.type: Easing.OutCubic }
            }

            PlainLabel {
              id: hostPillLbl
              anchors.centerIn: parent
              text: root.safeText(modelData, 24)
              font.pixelSize: Style.font.bodySmall
              font.bold: root.selectedHost === modelData
              color: root.selectedHost === modelData ? Commons.Color.accent : root.fgColor
            }
            MouseArea {
              anchors.fill: parent
              cursorShape: Qt.PointingHandCursor
              onClicked: root.switchHost(modelData)
            }
          }
        }

        PlainLabel {
          anchors.verticalCenter: parent.verticalCenter
          visible: root.popupSamples > 0
          text: strings.tn("snapshots", root.popupSamples).arg(root.fmtNum(root.popupSamples, 0))
          font.pixelSize: Style.font.bodySmall
          color: root.dimColor
        }
      }

      // Proactive sustained anomaly / memory-leak banner with 1-click Time-Travel & Agent actions.
      Rectangle {
        width: parent.width
        height: alertCol.implicitHeight + Style.space(14)
        visible: root.alertActive && root.alertSummary !== ""
        radius: Math.min(Style.space(4), Style.cornerRadius)
        color: Qt.alpha(Commons.Color.urgent, 0.14)
        border.width: 1
        border.color: Qt.alpha(Commons.Color.urgent, 0.55)

        Column {
          id: alertCol
          anchors.left: parent.left
          anchors.right: parent.right
          anchors.top: parent.top
          anchors.margins: Style.space(7)
          spacing: Style.space(5)

          Item {
            width: parent.width
            height: Style.space(16)

            PlainLabel {
              anchors.left: parent.left
              anchors.verticalCenter: parent.verticalCenter
              text: strings.t("activeAlert") + " · " + root.fmtClock(root.alertTs)
              font.pixelSize: Style.font.caption
              font.bold: true
              color: Commons.Color.urgent
            }

            Row {
              anchors.right: parent.right
              anchors.verticalCenter: parent.verticalCenter
              spacing: Style.space(4)

              Rectangle {
                visible: root.hasCompanionRecorder
                height: Style.space(18)
                width: inspAlertLbl.implicitWidth + Style.space(10)
                radius: Math.min(Style.space(3), Style.cornerRadius)
                color: Qt.alpha(Commons.Color.urgent, 0.22)
                border.width: 1
                border.color: Commons.Color.urgent

                PlainLabel {
                  id: inspAlertLbl
                  anchors.centerIn: parent
                  text: strings.t("inspectAlert")
                  font.pixelSize: Style.font.caption
                  font.bold: true
                }
                MouseArea {
                  anchors.fill: parent
                  cursorShape: Qt.PointingHandCursor
                  onClicked: root.launchArgus(root.localHost, root.alertTs)
                }
              }

              Rectangle {
                height: Style.space(18)
                width: agtAlertLbl.implicitWidth + Style.space(10)
                radius: Math.min(Style.space(3), Style.cornerRadius)
                color: Commons.Color.accent

                PlainLabel {
                  id: agtAlertLbl
                  anchors.centerIn: parent
                  text: strings.t("askAgent")
                  font.pixelSize: Style.font.caption
                  font.bold: true
                  color: Commons.Color.background
                }
                MouseArea {
                  anchors.fill: parent
                  cursorShape: Qt.PointingHandCursor
                  onClicked: root.launchAgentForIncident(root.localHost, root.alertTs)
                }
              }
            }
          }

          PlainLabel {
            width: parent.width
            elide: Text.ElideRight
            text: root.alertSummary
            font.pixelSize: Style.font.bodySmall
            font.bold: true
          }
        }
      }

      PlainLabel {
        width: parent.width
        visible: root.bridgeLoading && root.popupTimeline.length === 0 && root.bridgeError === ""
        color: root.dimColor
        font.pixelSize: Style.font.bodySmall
        text: strings.t("loading").arg(root.safeText(root.selectedHost, 24))
      }

      PlainLabel {
        width: parent.width
        visible: root.bridgeError !== ""
        wrapMode: Text.Wrap
        color: Commons.Color.urgent
        font.pixelSize: Style.font.bodySmall
        text: root.bridgeError
      }

      // 3. Four-metric summary row.
      Row {
        width: parent.width
        spacing: Style.space(6)

        Repeater {
          model: [
            {
              k: strings.t("cpu"),
              v: root.popupLive.cpu !== undefined ? root.fmtNum(root.popupLive.cpu, 1) + "%" : "—"
            },
            {
              k: strings.t("memory"),
              v: root.popupLive.mem !== undefined ? root.fmtNum(root.popupLive.mem, 0) + "%" : "—"
            },
            {
              k: strings.t("gpu"),
              v: (root.popupLive.gpu !== undefined && root.popupLive.gpu >= 0) ? root.fmtNum(root.popupLive.gpu, 0) + "%" : "—"
            },
            {
              k: strings.t("temp"),
              v: (root.popupLive.temp !== undefined && root.popupLive.temp > 0) ? root.fmtNum(root.popupLive.temp, 0) + "°C" : "—"
            }
          ]
          delegate: Rectangle {
            required property var modelData
            width: (cardCol.width - Style.space(18)) / 4
            height: Style.space(44)
            radius: Math.min(Style.space(4), Style.cornerRadius)
            color: root.cardFill
            border.width: 1
            border.color: root.faintColor

            Column {
              anchors.centerIn: parent
              spacing: Style.space(2)

              PlainLabel {
                anchors.horizontalCenter: parent.horizontalCenter
                text: modelData.k
                font.pixelSize: Style.font.bodySmall
                color: root.dimColor
              }
              PlainLabel {
                anchors.horizontalCenter: parent.horizontalCenter
                text: modelData.v
                font.pixelSize: Style.font.body
                font.bold: true
              }
            }
          }
        }
      }

      // 4. Mini CPU sparkline canvas.
      Column {
        width: parent.width
        spacing: Style.space(4)

        PlainLabel {
          text: root.hasCompanionRecorder ? strings.t("timeline1h") : strings.t("timelineSession")
          font.pixelSize: Style.font.bodySmall
          color: root.dimColor
        }

        Rectangle {
          width: parent.width
          height: Style.space(54)
          radius: Math.min(Style.space(4), Style.cornerRadius)
          color: root.cardFill
          border.width: 1
          border.color: root.faintColor

          Canvas {
            id: sparkCanvas
            anchors.fill: parent
            anchors.margins: Style.space(4)
            onPaint: {
              const ctx = getContext("2d")
              const w = width
              const h = height
              ctx.clearRect(0, 0, w, h)
              const pts = root.popupTimeline
              if (!pts || pts.length < 2 || w < 20 || h < 12)
                return

              const minTs = pts[0].ts
              const maxTs = Math.max(minTs + 1, pts[pts.length - 1].ts)
              function px(ts) { return ((ts - minTs) / (maxTs - minTs)) * w }
              function py(v) { return h - (Math.max(0, Math.min(100, v)) / 100.0) * (h - 4) - 2 }

              ctx.fillStyle = Qt.alpha(Commons.Color.accent, 0.2)
              ctx.beginPath()
              ctx.moveTo(px(pts[0].ts), h)
              for (let i = 0; i < pts.length; ++i)
                ctx.lineTo(px(pts[i].ts), py(pts[i].peak))
              ctx.lineTo(px(pts[pts.length - 1].ts), h)
              ctx.closePath()
              ctx.fill()

              ctx.strokeStyle = Commons.Color.accent
              ctx.lineWidth = 1.6
              ctx.beginPath()
              ctx.moveTo(px(pts[0].ts), py(pts[0].avg))
              for (let j = 1; j < pts.length; ++j)
                ctx.lineTo(px(pts[j].ts), py(pts[j].avg))
              ctx.stroke()
            }
          }
        }
      }

      // 5. Recent Peak Incidents (click to time-travel or hand off to an Omarchy coding agent).
      Column {
        width: parent.width
        spacing: Style.space(4)

        PlainLabel {
          text: strings.t("incidents")
          font.pixelSize: Style.font.bodySmall
          color: root.dimColor
        }

        Repeater {
          model: root.popupSpikes
          delegate: Rectangle {
            required property var modelData
            width: cardCol.width
            height: Style.space(26)
            radius: Math.min(Style.space(4), Style.cornerRadius)
            color: Qt.alpha(Commons.Color.warning, 0.14)
            border.width: 1
            border.color: Qt.alpha(Commons.Color.warning, 0.45)

            MouseArea {
              anchors.fill: parent
              cursorShape: Qt.PointingHandCursor
              onClicked: root.launchArgus(root.selectedHost, modelData.ts)
            }

            Row {
              anchors.left: parent.left
              anchors.right: askAiPill.left
              anchors.top: parent.top
              anchors.bottom: parent.bottom
              anchors.leftMargin: Style.space(8)
              anchors.rightMargin: Style.space(6)
              spacing: Style.space(6)

              PlainLabel {
                anchors.verticalCenter: parent.verticalCenter
                text: root.fmtNum(modelData.peak, 1) + "%"
                font.pixelSize: Style.font.bodySmall
                font.bold: true
                color: Commons.Color.warning
              }
              PlainLabel {
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(Style.space(60), cardCol.width - Style.space(182))
                elide: Text.ElideRight
                text: modelData.name
                font.pixelSize: Style.font.bodySmall
              }
              PlainLabel {
                anchors.verticalCenter: parent.verticalCenter
                text: root.fmtClock(modelData.ts)
                font.pixelSize: Style.font.bodySmall
                color: root.dimColor
              }
            }

            Rectangle {
              id: askAiPill
              anchors.right: parent.right
              anchors.rightMargin: Style.space(5)
              anchors.verticalCenter: parent.verticalCenter
              height: Style.space(18)
              width: askAiLbl.implicitWidth + Style.space(12)
              radius: Math.min(Style.space(3), Style.cornerRadius)
              color: Commons.Color.accent

              PlainLabel {
                id: askAiLbl
                anchors.centerIn: parent
                text: strings.t("askAgent")
                font.pixelSize: Style.font.caption
                font.bold: true
                color: Commons.Color.background
              }
              MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: root.launchAgentForIncident(root.selectedHost, modelData.ts)
              }
            }
          }
        }

        PlainLabel {
          visible: root.popupSpikes.length === 0 && !root.bridgeLoading
          text: strings.t("noIncidents")
          font.pixelSize: Style.font.bodySmall
          color: root.dimColor
        }
      }

      // 6. Top live processes on selected host.
      Column {
        width: parent.width
        spacing: Style.space(3)
        visible: root.popupProcesses.length > 0

        PlainLabel {
          text: strings.t("topProcesses")
          font.pixelSize: Style.font.bodySmall
          color: root.dimColor
        }

        Repeater {
          model: root.popupProcesses
          delegate: Item {
            required property var modelData
            width: cardCol.width
            height: Style.space(20)

            PlainLabel {
              anchors.left: parent.left
              anchors.verticalCenter: parent.verticalCenter
              width: cardCol.width * 0.52
              elide: Text.ElideRight
              text: modelData.name
              font.pixelSize: Style.font.bodySmall
            }
            PlainLabel {
              anchors.right: memCol.left
              anchors.rightMargin: Style.space(10)
              anchors.verticalCenter: parent.verticalCenter
              text: root.fmtNum(modelData.cpu, 1) + "%"
              font.pixelSize: Style.font.bodySmall
              font.bold: true
            }
            PlainLabel {
              id: memCol
              anchors.right: parent.right
              anchors.verticalCenter: parent.verticalCenter
              width: Style.space(62)
              horizontalAlignment: Commons.I18n.rightToLeft ? Text.AlignLeft : Text.AlignRight
              text: root.fmtMem(modelData.rss)
              font.pixelSize: Style.font.bodySmall
              color: root.dimColor
            }
          }
        }
      }
    }
  }
}
