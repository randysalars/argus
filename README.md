# Argus

**Live system monitor and 30-day time-travel flight recorder for Omarchy & Arch Linux.**

[![Website](https://img.shields.io/badge/docs-GitHub%20Pages-FFD60A?logo=github)](https://randysalars.github.io/argus/)
[![Platform](https://img.shields.io/badge/platform-Omarchy%20%C2%B7%20Arch%20Linux-7DCFFF)](https://omarchy.org/)
[![Stack](https://img.shields.io/badge/stack-C%2B%2B17%20%C2%B7%20Qt%206%20Quick%20%C2%B7%20SQLite3-9ECE6A)](docs/architecture.md)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

![Argus — Live Grouped Apps, PSS Memory, Leak Badges, Dual-Metric Overlay & 6 Sparkline Cards](docs/screenshot.png)

Standard Linux system monitors (`btop`, `htop`, `top`) only show the last 60 seconds. Once a compiler linker storm, runaway background job, container memory leak, or database vacuum finishes spiking your machine, the culprit disappears before you unlock your screen.

**Argus** continuously records a 30-day rolling flight log into a local SQLite3 WAL database (`~/.local/share/argus/flight.db`) using tiered `avg + peak` downsampling (~15–22 MB for an entire month). Scrub backward across **1m · 15m · 1h · 6h · 24h · 7d · 30d**, overlay any two metrics (`CPU + Disk`, `Memory + Network`), group multi-process apps with true kernel **Proportional Set Size (`PSS`)** memory, inspect owning `systemd` unit `journalctl` logs, monitor remote **Tailscale / SSH** machines, or hand any peak incident directly to your **AI coding agent** (`Antigravity`, `Claude Code`, `Codex`) in one click.

- **Web Showcase & Docs**: <https://randysalars.github.io/argus/>
- **Deep References**: [Architecture & SQLite Storage Schema](docs/architecture.md) · [Headless CLI & JSON RPC Guide](docs/cli.md)

---

## Key Capabilities

- **30-Day Time-Travel & Peak Blame**: Click or drag anywhere on the chart (or step with `[` and `]`) to freeze Argus at any historical timestamp and inspect the exact processes recorded at that moment. Tiered downsampling (`<24h` @ 2s, `1d–7d` @ 30s, `7d–30d` @ 120s) preserves both average load and brief 2-second peak spikes.
- **6 Live Metric Sparklines & Dual-Metric Overlay**: All six top cards (`CPU`, `Memory`, `GPU`, `Disk`, `Network`, `Thermal`) breathe simultaneously with 30-point background waveforms. `Shift+Click` (or right-click / press `O`) on a second card to overlay two metrics on the main monotone cubic Hermite spline chart.
- **Grouped Apps (`G`), True `PSS` Memory & 10-Minute Leak Badges**: Switch between `List`, `Tree` (`T`), and grouped `Apps` (`G`) rolling up multi-process workloads by application / `systemd` cgroup unit (e.g. `studio-build ×3`), using `/proc/[pid]/smaps_rollup` `PSS` so shared libraries are never double-counted, plus `+MiB` 10-minute memory growth badges.
- **`systemd` Unit Awareness, Live `journalctl` Logs & Service Controls**: Displays each process's owning `Unit` in the right inspector, provides a copyable `Command | Logs` toggle (`J`) streaming `journalctl` entries locally or over SSH, and exposes a guarded **Restart Service** action for `--user` services.
- **System Event Pins & Manual Timeline Bookmarks**: Automatically pins system boots, `pacman` package upgrade transactions, and sustained anomaly alerts along the timeline axis alongside manual notes (`+ Note` / `Ctrl+B` or `argus bookmark`).
- **Proactive Sustained Anomaly & Memory-Leak Alerts**: `argus-recorder.service` detects sustained high CPU, 90%+ memory pressure, 88°C+ thermals, and rapid 15-minute memory growth (+1.5 GiB) with a 15-minute anti-spam cooldown—lighting up an unread badge + actionable banner in the Omarchy top-bar widget and optional desktop notifications.
- **Multi-Host Tailscale / SSH Fleet Time-Travel**: Switch between your workstation and remote Tailscale/SSH peers (`H`) with live CPU health badges directly on each host tab (`workstation · 38%` | `render-node · 49%`), powered by a multiplexed `ControlMaster` SSH JSON RPC bridge.
- **One-Click AI Coding Agent Handoff (`A`)**: Launch Omarchy's default agent, `Antigravity`, `Claude Code`, or `Codex` pre-loaded with structured incident telemetry, blamed PIDs, full command lines, `systemd` unit names, and listening ports.
- **File Lock Inspector (`F` or Drag & Drop)**: Drop any file or folder onto the window (or run `argus locks /path`) to see every process holding an open file descriptor or working directory inside it.
- **Native Omarchy Craft**: Single C++17 / Qt 6 Quick binary, live dark & light theme tracking (`colors.toml`), Hyprland corner rounding, RTL mirroring, and 100% translated English (`en`), Danish (`da`), and Arabic (`ar`) catalogs.

---

## Visual Tour

### 30-Day Time-Travel Incident Scrubbing
Click any **Peak incident** chip beneath the chart (or drag across the timeline) to pin the Time-Travel cursor and inspect historical process blame, peak envelopes, and system event markers:

![Time-Travel Incident Scrubbing](docs/screenshots/time-travel.png)

### `systemd` Unit Awareness, Live `journalctl` Logs & Service Controls
Flip the right inspector from **Command** to **Logs** (`J`) to read and copy recent `journalctl` entries for the selected process's `systemd` unit—locally or on a remote Tailscale host—and restart `--user` services safely:

![Systemd Unit Logs & Remote Host Inspection](docs/screenshots/unit-logs.png)

### One-Click AI Coding Agent Investigation (`A`)
Hand any live process or historical peak spike directly to an AI coding agent with full forensic context:

![Investigate with AI Coding Agent](docs/screenshots/ask-agent.png)

### Live Light Theme & Hierarchical Process Tree (`T`)
Follows Omarchy theme switches (`colors.toml`, dark and light) and Hyprland window corner rounding live without a restart:

![Light Theme and Process Tree](docs/screenshots/light-theme.png)

### Live Settings & Visual Customization (`,`)
Tune refresh cadence, chart style (*Smooth Spline*, *Crisp Linear*, *Step Bars*), startup time window, UI text scaling (`95%–120%`), spike alert threshold, visual glow & motion, peak burst envelope, proactive alerts, and Tailscale/SSH peer hosts:

![Argus Settings Dialog](docs/screenshots/settings.png)

### Zero-Polling Omarchy Shell Top-Bar Plugin
Watches `~/.local/state/argus/pulse.json` via `inotify` (`FileView`) with zero background timers while closed, lighting up an unread dot (`•`) when a sustained anomaly is detected:

![Omarchy Shell Top-Bar Widget](docs/screenshots/bar-widget.png)

---

## Installation

### 1. Install Dependencies (Omarchy / Arch Linux)

```bash
sudo pacman -S --needed base-devel cmake qt6-base qt6-declarative qt6-svg sqlite
```

### 2. Clone, Build, Test & Install Desktop App

```bash
git clone https://github.com/randysalars/argus.git
cd argus
bin/build
bin/test
cmake --install build --prefix ~/.local
```

Ensure `~/.local/bin` is on your `PATH` (standard on Omarchy). **Argus** will immediately appear in the Omarchy app launcher (`Super + Space`).

### 3. Enable the 24/7 Background Flight Recorder (`systemd --user`)

```bash
~/.local/bin/argus service install
```

This creates and enables `~/.config/systemd/user/argus-recorder.service` (`Nice=10`), recording samples every 2 seconds even when the desktop window is closed. You can also toggle it anytime inside the app by pressing **`B`**.

### 4. Optional: Install the Omarchy Top-Bar Widget

```bash
mkdir -p ~/.config/omarchy/plugins
cp -r contrib/omarchy-plugin/randysalars.argus ~/.config/omarchy/plugins/
omarchy plugin validate ~/.config/omarchy/plugins/randysalars.argus
omarchy bar put randysalars.argus --section centerEnd
omarchy restart shell
```

Left-click **`󰐷 Argus`** in the top bar to open the live popup card (with host switching, 1h sparkline, anomaly banner, and one-click **Time-Travel** + **Agent** buttons); right-click to open the full desktop app.

### 5. Optional: Multi-Host Tailscale / SSH Setup

1. Install Argus and enable `argus service install` on each remote Linux machine (accessible via passwordless SSH / Tailscale, with binary at `~/.local/bin/argus`).
2. Open Argus Settings (`,`), enter your remote hostnames in **Remote Tailscale / SSH hosts** (e.g. `render-node, nas-01`), and click **Apply Hosts** (saved to `~/.config/argus/hosts.json`).
3. Press **`H`** or click any host tab in the top header to switch hosts live.

### 6. Optional: Install the AI Coding Agent Skill

```bash
~/.local/bin/argus skill install
```

Installs `~/.agents/skills/argus/SKILL.md` so local AI coding agents know how to query your 30-day flight recorder headlessly.

---

## Updating

```bash
cd argus
git pull
bin/build
cmake --install build --prefix ~/.local
systemctl --user restart argus-recorder.service
```

If you use the Omarchy top-bar widget, sync any updated QML files and reload the shell:

```bash
cp -r contrib/omarchy-plugin/randysalars.argus ~/.config/omarchy/plugins/
omarchy restart shell
```

---

## Uninstalling / Clean Removal

Follow these steps to cleanly remove Argus without leaving stray services, bar widgets, or files behind.

### 1. Stop & Remove the Background Recorder Service

```bash
~/.local/bin/argus service uninstall
```

*(Equivalent manual cleanup if the binary was already removed: `systemctl --user disable --now argus-recorder.service && rm -f ~/.config/systemd/user/argus-recorder.service && systemctl --user daemon-reload`.)*

### 2. Remove the Omarchy Top-Bar Plugin (if installed)

```bash
omarchy bar remove randysalars.argus
rm -rf ~/.config/omarchy/plugins/randysalars.argus
omarchy restart shell
```

### 3. Remove the Desktop App Binary, Launcher Entry & Icon

If you still have your `build/` directory:

```bash
xargs rm -f < build/install_manifest.txt
```

Or remove the four installed files directly:

```bash
rm -f ~/.local/bin/argus \
      ~/.local/share/applications/argus.desktop \
      ~/.local/share/icons/hicolor/scalable/apps/argus.svg \
      ~/.local/share/licenses/argus/LICENSE
```

### 4. Optional: Delete Recorded 30-Day History, Config, Cache & Agent Skill

Skip this step if you plan to reinstall later and want to keep your 30-day flight log. To wipe all stored data completely:

```bash
rm -rf ~/.local/share/argus \
       ~/.local/state/argus \
       ~/.config/argus \
       ~/.cache/argus \
       ~/.agents/skills/argus
```

---

## Keyboard Shortcuts

| Keys | Action |
| --- | --- |
| `1` – `7` | Select time window (`1m`, `15m`, `1h`, `6h`, `24h`, `7d`, `30d`) |
| `[` / `]` | Step backward or forward through recorded history |
| `M` | Cycle primary timeline metric (`CPU`, `Memory`, `GPU`, `Disk`, `Network`, `Thermal`) |
| `O` · `Shift+Click` | Cycle or pin a secondary overlay metric on the timeline chart |
| `Space` | Pause live updates, or return from Time-Travel to Live |
| `L` / `Esc` | Clear active filter or return to Live |
| `/` · `Ctrl+F` | Focus the process search bar (matches name, command, unit, app group, user, or PID) |
| `Up` / `Down` | Move process or app selection |
| `S` | Cycle sort column (`CPU`, `Memory (PSS)`, `Disk I/O`, `PID`, `Name`) |
| `T` | Toggle hierarchical process tree |
| `G` / `Enter` | Toggle grouped applications/units view (`G`); press `Enter` or double-click a group to drill in |
| `J` | Toggle right inspector between full `Command` and `systemd` unit `Logs` (`journalctl`) |
| `Ctrl+B` | Drop a named bookmark pin at the live or scrubbed timestamp |
| `A` | Open **Investigate with Agent** dialog (`Default`, `Antigravity`, `Claude Code`, `Codex`, or `Copy Prompt`) |
| `K` · `Delete` | End selected process (`SIGTERM` or `SIGKILL` confirmation) |
| `P` | Change selected process priority (`nice` `-10` to `+19`) |
| `F` | Open File Lock Inspector (or drag & drop a file/folder onto the window) |
| `H` | Switch monitored host (`local` ↔ configured Tailscale/SSH peers) |
| `B` | Toggle 24/7 `systemd --user` background flight recorder |
| `,` · `Ctrl+,` | Open Settings dialog |
| `?` | Show or hide keyboard shortcuts overlay |
| `Q` | Quit |

---

## Headless CLI Quick Reference

Every query command runs without a Wayland/X11 display server (`QCoreApplication`) and supports `--json` and `--host <peer>`. See [docs/cli.md](docs/cli.md) for full flag and JSON schema documentation.

```bash
argus status --top 15 --json                        # Live system & top-process snapshot
argus status --host render-node --top 10 --json     # Remote Tailscale/SSH peer snapshot
argus away --since 6h --metric cpu --json           # Peak incidents while you were away
argus blame --at -15m --json                        # Busiest processes 15 minutes ago (or ISO timestamp)
argus history --range 24h --metric memory --json    # Downsampled avg + peak timeline buckets
argus bookmark "Deployed v2.4" --json               # Drop a named bookmark pin onto the timeline
argus events --range 7d --json                      # List recorded boot, package, alert & bookmark pins
argus locks /path/to/dir --json                     # List processes holding open files inside a path
argus investigate --at -15m --agent codex           # Launch AI coding agent with incident evidence
argus service status --json                         # Check 24/7 systemd --user recorder status
argus --demo                                        # Launch desktop UI with deterministic synthetic history
```

---

## Documentation & Development

- **[Architecture & Storage Design](docs/architecture.md)** — Kernel `/proc` & `/sys` probes, `PSS` memory accounting, tiered SQLite WAL rollup math, anomaly cooldowns, and SSH RPC security.
- **[CLI & JSON RPC Reference](docs/cli.md)** — Complete command-line specification, JSON payload examples, and file locations.

Run the full offscreen unit, translation catalog, headless CLI, and QML window interaction test suite:

```bash
/usr/lib/qt6/bin/qmllint --unqualified disable src/*.qml
bin/test -V
```

## License

MIT — Copyright (c) 2026 Randy Salars. Starter files adapted from the [Omarchy](https://omarchy.org/) app templates under the MIT license.
