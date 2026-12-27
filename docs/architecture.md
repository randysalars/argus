# Argus Architecture & Storage Reference

Argus is engineered as a **single native C++17 / Qt 6 Quick binary** (`argus`) that serves four roles without external runtime daemons or heavy dependencies:

1. **Desktop Cockpit (`argus` / `argus open`)** — 60 FPS GPU-accelerated Qt Quick interface with live dark/light Omarchy theme tracking and 30-day time-travel scrubbing.
2. **24/7 Headless Flight Recorder (`argus record`)** — Low-priority (`Nice=10`) `systemd --user` background service writing 2-second system and top-process snapshots to SQLite3 WAL.
3. **Headless Forensic CLI (`argus status|history|blame|away|events|bookmark|locks|investigate`)** — Runs under `QCoreApplication` with zero X11/Wayland display requirement for SSH sessions, scripts, and AI coding agents.
4. **Multiplexed Multi-Host RPC Endpoint (`argus bridge --json`)** — Single-roundtrip JSON RPC over OpenSSH `ControlMaster` for remote Tailscale/SSH peer monitoring and the Omarchy Quickshell top-bar widget.

---

## 1. Threading & Writer Coordination

```text
┌───────────────────────────┐         flock(flight.db.lock)        ┌────────────────────────────┐
│  argus-recorder.service   │ ───────────────────────────────────► │  ~/.local/share/argus/     │
│  (2s headless daemon)     │ ─── atomic QSaveFile ──► pulse.json  │  flight.db (SQLite3 WAL)   │
└───────────────────────────┘                                      └──────────────▲─────────────┘
                                                                                  │
┌──────────────────────────────────────────────────────────┐                      │
│  Argus Desktop Window (Qt Quick GUI Thread)              │                      │
│   └─ BackendWorker (Dedicated QThread)                   │ ─── concurrent WAL ──┘
│       ├─ LinuxSystemProbe (/proc, /sys, hwmon, drm)      │     reads (or acquires
│       ├─ FlightStore queries (timeline, blame, events)   │     writer lock if daemon
│       └─ OpenSSH ControlMaster RPC (--host <peer>)       │     is not running)
└──────────────────────────────────────────────────────────┘
```

- **Zero GUI-Thread Blocking**: All `/proc` sweeps, SQLite queries, `journalctl` log fetches, `systemctl --user` actions, file-lock scans, and remote SSH calls run exclusively on `BackendWorker`'s background thread. Monotonic request generations (`m_requestGeneration`) discard stale frames when rapidly switching hosts or scrubbing ranges.
- **Single-Writer `flock()` Handshake**: `argus-recorder.service` holds an exclusive non-blocking lock on `~/.local/share/argus/flight.db.lock`. When the desktop window opens while the daemon is active, `BackendWorker` detects the lock and reads `flight.db` concurrently via SQLite WAL without duplicating writes. If the background daemon is disabled, the open GUI automatically acquires the writer lock and records samples itself; enabling the service via `B` releases the GUI's lock immediately so the daemon takes over seamlessly.
- **Zero-Polling Top-Bar Widget**: `argus record` atomically writes `~/.local/state/argus/pulse.json` every 5 ticks (~10 seconds, or immediately when an anomaly triggers) using `QSaveFile`. The Omarchy Quickshell bar widget (`BarWidget.qml`) watches `pulse.json` via `inotify` (`FileView`), running **zero timers or subprocesses** whenever its popup card is closed.

---

## 2. Linux Kernel Telemetry (`LinuxSystemProbe`)

| Subsystem | Kernel Source | Implementation Details |
| --- | --- | --- |
| **System & Per-Core CPU** | `/proc/stat` | Computes active vs. `idle + iowait` tick deltas per logical core and system-wide. Single-shot CLI calls prime a 45 ms baseline so `argus status` reports real CPU and I/O rates immediately. |
| **Process CPU & Identity** | `/proc/[pid]/stat` | Uses `lastIndexOf(')')` rather than whitespace splitting so tricky `comm` names containing spaces and nested parentheses—e.g. `(Web Content (isolated 2))`—parse without shifting column offsets. Guards deltas by `(pid, startTimeTicks)` to survive PID wraparound. |
| **True `PSS` Memory** | `/proc/[pid]/smaps_rollup` | Reads kernel Proportional Set Size (`Pss:`) for processes `>= 4 MiB` (cached for 4.5s to keep CPU overhead `< 0.2%`), falling back cleanly to `stat` RSS when `EACCES` occurs on root-owned processes. Prevents shared libraries from being counted 20× across multi-process apps. |
| **10-Minute Memory Growth** | `process_samples` | Compares live PID RSS against the nearest recorded `flight.db` process snapshot from 10 minutes ago, surfacing `+MiB` growth badges immediately on launch. |
| **`systemd` Units & App Groups** | `/proc/[pid]/cgroup` | World-readable cgroup v2 (`0::/...`) parser extracts owning user or system `.service` / `.scope` units (preserving `\x2d` escapes for `journalctl -u`) and derives clean human app groups (`studio-build`, `chrome`, `warp-terminal`, `postgresql.service`) for **Apps** mode (`G`). |
| **Physical Disk I/O** | `/sys/block` + `/proc/diskstats` | Filters to whole physical block devices (excluding `loop*`, `ram*`, `zram*`, `dm-*`, and partition entries) so disk read/write MB/s is never double-counted. |
| **Physical & Tunnel Network** | `/proc/net/dev` | Sums real interfaces and WireGuard/Tailscale tunnels while excluding `lo`, `veth*`, `docker*`, `br-*`, and `virbr*` bridge mirrors. |
| **GPU & Thermals** | `/sys/class/drm` + `/sys/class/hwmon` | Reads `gpu_busy_percent`, `mem_info_vram_{used,total}`, `amdgpu` wattage (`power1_average` / `power1_input`), and package temperatures across `k10temp`, `coretemp`, `zenpower`, `amdgpu`, and `nvme`. |
| **Listening Ports & File Locks** | `/proc/net/{tcp,udp}*` + `/proc/[pid]/fd` | Maps socket inodes to listening `TCP`/`UDP` ports for the selected PID on demand, and resolves `/proc/[pid]/cwd` + `/proc/[pid]/fd/*` symlinks for `argus locks`. |

---

## 3. SQLite3 WAL Schema & 30-Day Tiered Rollup

`FlightStore` (`~/.local/share/argus/flight.db`) uses four normalized tables with `journal_mode = WAL` and `synchronous = NORMAL`:

1. **`programs(id, name, cmd)`** — Deduplicated string interning table (`UNIQUE(name, cmd)`, command truncated to 240 chars) so repeated 2-second process samples store an integer `program_id` instead of repeating long command strings.
2. **`system_samples(ts_ms, bucket_sec, cpu_avg, cpu_peak, mem_avg, mem_peak, ...)`** — Stores **both** `avg` and `peak` values per bucket alongside memory bytes, GPU load/watts, disk R/W B/s, network RX/TX B/s, and CPU/GPU temperatures.
3. **`process_samples(ts_ms, pid, program_id, cpu_pct, rss_bytes, io_bps, threads, state)`** — Stores the top 12 composite-load processes (`CPU + RSS + Disk I/O` score) per snapshot, indexed by `(ts_ms, pid)`.
4. **`system_events(id, ts_ms, kind, label)`** — Stores timeline event markers (`boot`, `package`, `alert`, `oom`, `note`) with `UNIQUE(ts_ms, kind, label)`.

### Tiered Retention & Peak Preservation (`runMaintenance`)

Every 5 minutes, `FlightStore::runMaintenance` compacts older tiers inside an atomic transaction while **preserving true brief spikes**:

| Age Window | `system_samples` Resolution | `process_samples` Resolution | Aggregation Rule |
| --- | --- | --- | --- |
| **0 – 24 hours** | `2s` raw samples | `2s` raw samples (0–6h), `60s` (6–24h) | Raw fidelity |
| **1 – 7 days** | `30s` buckets | Highest-load snapshot per `60s` | `AVG(*_avg)` + **`MAX(*_peak)`** |
| **7 – 30 days** | `120s` buckets | Highest-load snapshot per `300s` | `AVG(*_avg)` + **`MAX(*_peak)`** |
| **> 30 days** | Pruned | Pruned (+ orphaned `programs` garbage-collected) | Hard 30-day cap |

Because `MAX(cpu_peak)` and the single highest composite-load process snapshot inside each coarse bucket are retained, a 4-second `99%` compiler spike from 12 days ago remains visible in the dashed peak burst envelope **and** still blames the exact culprit PID and command line when clicked—all within **~15–22 MB** on disk.

---

## 4. Sustained Anomaly Detector & Anti-Spam Cooldown

`SustainedAnomalyTracker` inside `argus record` evaluates every sample tick against four conditions:

- **Sustained High CPU**: `cpuPercent >= cpuAlertThreshold` (default `80%`, configurable in Settings) for **~60 consecutive seconds**.
- **Critical Memory Pressure**: `memPercent >= 90%` for **~20 consecutive seconds**.
- **Thermal Throttling Risk**: `max(cpuTempC, gpuTempC) >= 88 °C` for **~20 consecutive seconds**.
- **Rapid Process Memory Leak**: Single live PID growing by **`>= +1.5 GiB` RSS over 15 minutes** across 3 consecutive checks.

Each alert category enforces a **15-minute cooldown** before firing a new desktop notification (`omarchy-notification-send` with `Inspect` and `Agent` action buttons), records an `"alert"` pin into `system_events`, and keeps the active alert summary in `pulse.json` for 10 minutes so the top-bar widget can jump directly to the incident timestamp.

---

## 5. Security & UI Hardening

- **Zero Shell Interpolation**: Remote SSH calls invoke `QProcess::start("ssh", ...)` directly with `--` before the hostname, validating hostnames against `^[A-Za-z0-9][A-Za-z0-9._-]{0,62}$` (blocking `-oProxyCommand=...` option injection) and encoding arbitrary paths, unit names, and bookmark notes with URL-safe Base64 (`^[A-Za-z0-9._=-]+$`).
- **Systemd Unit Guardrails**: `journalctl` and `systemctl --user restart` validate unit names against `^[A-Za-z0-9_.@:\\-]+$` ending in `.service` or `.scope` and reject leading dashes. Only user-owned `.service` units expose the guarded restart action.
- **Quickshell PlainText Sinks**: Every `Text` item in `BarWidget.qml` forces `textFormat: Text.PlainText`, and shared tooltip strings strip `<`, `>`, `&`, and control characters so crafted process names or command lines can never trigger QML rich-text/image loading.
- **Atomic Persistence**: `settings.json`, `hosts.json`, `argus-recorder.service`, `SKILL.md`, and `pulse.json` are written via `QSaveFile` with `setDirectWriteFallback(false)`.
