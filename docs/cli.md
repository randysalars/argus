# Argus Headless CLI & JSON RPC Reference

Every Argus CLI subcommand runs under `QCoreApplication` before `QGuiApplication` touches a display server, so all query, bookmark, lock-inspection, and daemon commands work over headless SSH, inside `systemd --user`, and from AI coding agents with no X11 or Wayland session.

---

## Global Options & Timestamp Formats

| Flag | Description |
| --- | --- |
| `--json` | Emit compact, machine-readable JSON on `stdout` (`0` exit code on success, `1` on error) |
| `--host <peer>` | Execute transparently against a remote Tailscale / SSH host running Argus at `~/.local/bin/argus` |
| `--db <path>` | Override SQLite database path (defaults to `~/.local/share/argus/flight.db`) |
| `--demo` | Use deterministic synthetic 2-host telemetry (`workstation` & `render-node`) instead of host `/proc` |

### Supported `--at` Timestamp Specs

- `"now"` — Current epoch timestamp
- Relative offsets: `-30s`, `-15m`, `-2h`, `-4d` (also accepted without leading `-`, e.g. `15m`)
- Unix epoch seconds (`1798330000`) or milliseconds (`1798330000000`)
- ISO-8601 date/time strings (`2026-12-27T08:15:00` or `2026-12-27T08:15:00-07:00`)

---

## Commands

### `argus [open] [--host PEER] [--at TIME] [--demo]`
Opens the desktop Qt Quick window. When `--at` is supplied (used by desktop notifications and the Omarchy bar widget), Argus opens directly into **Time-Travel** mode pinned to that incident timestamp with an appropriate range window selected.

---

### `argus status [--host PEER] [--top N] [--json]`
Captures a live hardware and top-process snapshot (primed over a 45 ms delta window so CPU% and disk/network throughput are immediately accurate).

```bash
argus status --top 5 --json
```

```json
{
  "timestamp_ms": 1798384585266,
  "hostname": "workstation",
  "cpu_percent": 28.4,
  "cpu_temp_c": 61.5,
  "load_avg_1m": 4.42,
  "mem_percent": 36.9,
  "mem_used_bytes": 25340307046,
  "mem_total_bytes": 68719476736,
  "gpu_percent": 34.0,
  "gpu_temp_c": 58.0,
  "gpu_watts": 142.0,
  "disk_read_bps": 19398656.0,
  "disk_write_bps": 11744051.0,
  "net_rx_bps": 6710886.0,
  "net_tx_bps": 1887436.0,
  "top_processes": [
    {
      "pid": 4820,
      "name": "clang++",
      "user": "builder",
      "cpu_percent": 14.8,
      "rss_bytes": 2369781760,
      "io_bps": 14889779.2,
      "cmdline": "clang++ -O3 -std=c++20 -c engine/renderer_pipeline.cpp"
    }
  ]
}
```

---

### `argus away [--host PEER] [--since DURATION] [--metric METRIC] [--json]`
Finds distinct peak load incidents over the requested lookback window (`--since 6h`, `--since 7d`, `--since 30d`) for any metric (`cpu`, `memory`, `gpu`, `disk`, `network`, `temp`) and attributes each spike to its top culprit process.

```bash
argus away --since 6h --metric cpu --json
```

```json
{
  "metric": "cpu",
  "since_ms": 1798362985000,
  "until_ms": 1798384585000,
  "incidents": [
    {
      "ts_ms": 1798383485000,
      "iso": "2026-12-27T07:58:05",
      "peak_value": 94.6,
      "culprit_pid": 5214,
      "culprit_name": "ld.lld",
      "culprit_cmdline": "ld.lld --threads=16 --lto-O3 -o build/studio_engine"
    }
  ]
}
```

---

### `argus blame [--host PEER] [--at TIME] [--json]`
Returns the nearest recorded system telemetry and ranked process table around a past timestamp.

```bash
argus blame --at -18m --json
```

---

### `argus history [--host PEER] [--range DURATION] [--metric METRIC] [--buckets N] [--json]`
Queries downsampled timeline buckets (`avg`, `peak`, `secondary`) across up to 30 days.

```bash
argus history --range 24h --metric memory --buckets 120 --json
```

---

### `argus bookmark "<label>" [--at TIME] [--host PEER] [--json]`
Drops a named manual event pin (`kind = "note"`) onto the 30-day timeline at `now` or any `--at` timestamp.

```bash
argus bookmark "Deployed PostgreSQL pooler config" --json
```

---

### `argus events [--host PEER] [--range DURATION] [--json]`
Lists automatic system events (`boot`, `package`, `alert`) and manual bookmarks (`note`) within the requested window.

```bash
argus events --range 7d --json
```

---

### `argus locks <path> [--json]`
Scans `/proc/[pid]/cwd` and `/proc/[pid]/fd/*` to report every process holding an open handle on `<path>` (or inside `<path>` when given a directory).

```bash
argus locks /mnt/external-drive --json
```

---

### `argus investigate [--host PEER] [--at TIME] [--agent AGENT] [--print]`
Builds a structured forensic prompt from the recorded snapshot at `--at` and launches `omarchy-agent --pick` (`--agent agy|claude|codex|opencode|local`). Pass `--print` to output the generated prompt to `stdout` without launching a terminal.

```bash
argus investigate --at -15m --agent claude
argus investigate --host render-node --at -2h --print
```

---

### `argus service <install|uninstall|status> [--json]`
Manages the `systemd --user` background flight recorder (`argus-recorder.service`).

```bash
argus service install
argus service status --json
argus service uninstall
```

---

### `argus skill install [--json]`
Writes `~/.agents/skills/argus/SKILL.md` so AI coding agents can query Argus autonomously.

---

## File & Directory Locations

| Path | Purpose |
| --- | --- |
| `~/.local/bin/argus` | Single compiled desktop + CLI + daemon binary (user install) |
| `~/.local/share/argus/flight.db` | 30-day SQLite3 WAL flight recorder database (`-wal`, `-shm`, `.lock`) |
| `~/.local/state/argus/pulse.json` | Atomic live telemetry & active anomaly state watched by the bar widget |
| `~/.config/argus/settings.json` | Persisted UI preferences (refresh speed, spline style, scale, alert threshold) |
| `~/.config/argus/hosts.json` | JSON array of remote Tailscale / SSH peer hostnames |
| `~/.config/systemd/user/argus-recorder.service` | User systemd unit for 24/7 background recording |
| `~/.cache/argus/cm-%C` | OpenSSH `ControlMaster` socket directory (`0700` permissions) |
| `~/.config/omarchy/plugins/io.github.randysalars.argus/` | Optional Omarchy Quickshell top-bar widget |
| `~/.agents/skills/argus/SKILL.md` | Optional AI coding agent skill |
