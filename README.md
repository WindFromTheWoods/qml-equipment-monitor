# Qt/QML Equipment Monitor

[![CI](https://github.com/WindFromTheWoods/qml-equipment-monitor/actions/workflows/ci.yml/badge.svg)](https://github.com/WindFromTheWoods/qml-equipment-monitor/actions/workflows/ci.yml)
![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C)
![Qt 6.8+](https://img.shields.io/badge/Qt-6.8%2B-41CD52)
![Platform](https://img.shields.io/badge/Platform-Windows%20%7C%20Linux-64748B)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

A cross-platform desktop application for industrial equipment monitoring, built with modern C++, Qt 6 and QML. It combines live telemetry visualization, persistent alarm management and asynchronous SQLite storage in a layered architecture.

Version 1.4.0 adds a telemetry history dashboard, per-metric alarm rules, alarm history and CSV export. The application monitors simulated devices and external MQTT publishers side by side. Build with `-DEQUIPMENT_WITH_MQTT=ON` and Eclipse Paho C to receive live telemetry. The default simulator-only build starts with three example devices. Use **Manage devices** to update the catalog without restarting. The header counts devices receiving live data, including those in alarm.

![Equipment Monitor — live telemetry dashboard](docs/screenshots/dashboard.png)

## Features

- **Live monitoring:** seven simulated metrics every 500 ms, a separate rolling chart of the latest 120 readings per metric and device connection status.
- **Alarm management:** configurable thresholds per metric, alarm creation, operator acknowledgement and automatic resolution.
- **Asynchronous persistence:** a dedicated Qt worker thread, bounded telemetry and alarm queues, batched SQLite transactions and periodic flushing.
- **Persistent storage:** SQLite with WAL, versioned schema migrations and restoration of recent telemetry and unresolved alarms on startup.
- **Retention policy:** configurable history retention and background cleanup.
- **Cross-platform UI:** reusable Qt Quick components and centralized visual theme.

## Alarm workflow

The operator can select a metric, configure its threshold, enable or disable its rule, acknowledge an active alarm and start or stop monitoring. Alarm state is published to the dashboard after a successful database write. If a measurement matches its rule but no alarm has been recorded, the interface indicates that condition separately.

![Dashboard with an active high-temperature alarm](docs/screenshots/active-alarm.png)

![Dashboard after operator acknowledgement](docs/screenshots/acknowledged-alarm.png)

### Alarm journal and rule settings

Open **Alarms** for a paged journal of all devices, including retained alarms
from removed devices identified by UUID. Filter by device, severity, status
and local time raised. Dates use `yyyy-MM-dd` or `yyyy-MM-dd HH:mm`. The
start is inclusive and the end exclusive. Empty bounds are unrestricted.
The newest page refreshes every five seconds when scrolled to the top.
Each query reads up to 50 events plus a lookahead on a worker-owned
read-only connection.

**Rule settings** edits comparison, severity, hysteresis in the metric unit
and activation delay in seconds. With an **Above** threshold of 80, hysteresis
of 5 and a two-second delay, the first reading above 80 starts a pending
period. Another reading above 80 at least two seconds later raises the alarm
if every intervening reading was also above 80. The alarm stays open at 75
and resolves below 75. Low thresholds reverse the recovery direction. A
disconnect, rule edit or non-matching measurement resets the pending period.
Delays use sample timestamps and require new data. No timer raises an alarm
from a single sample. Zero delay and zero hysteresis preserve the original
threshold behavior.

Migration 5 adds UTC acknowledgement and resolution timestamps and saves
the two new rule parameters. Duration runs from activation until resolution,
including time spent acknowledged. Legacy events without recorded transition
times show a dash for unknown values. Existing rules receive zero delay and
zero hysteresis.

## Architecture

The application follows a Clean Architecture-inspired design with MVVM for its presentation layer.

```text
src/
  app/                 Composition root and application lifecycle
  domain/              Device, DeviceConfig, DeviceState, TelemetrySample, Alarm, AlarmRule
  application/         MonitoringService, AlarmEngine, AlarmWrite, ports
  infrastructure/      Transport, asynchronous writer, SQLite adapters
  presentation/        DeviceListModel, TelemetryViewModel and Qt Quick components
    qml/
      components/      DeviceSidebar, StatusCard, TemperatureChart, AlarmPanel, MonitoringControls
      theme/           Shared visual theme
      Main.qml
tests/                Qt Test unit and integration tests
```

```text
GUI thread
  QML dashboard <-> TelemetryViewModel <-> MonitoringService
                                              |      ^
                                   writer port|      | committed alarm state
                                              v      |
                                   Bounded queues    |
                                              |      |
Worker thread                                 v      |
                                   Persistence worker+
                                              |
                                   SQLite repositories
                                              |
                                   Worker-local connection
```

`DeviceFleet` reads the SQLite catalog on startup and creates a transport, service and view model for each supported device. All sessions share one writer and restore their own telemetry, alarm rules and alarms by UUID. The dashboard binds to the selected view model through `DeviceListModel`.

`MonitoringService` coordinates telemetry and alarms through application-layer interfaces. Infrastructure adapters implement the ports, keeping transport and storage implementation details outside the view model and core monitoring logic.

### Device list

`DeviceListModel` exposes `id`, `name`, `type`, `status`, `temperature`, `alarmState`, `lastSeen` and `enabled` alongside the existing dashboard roles. The alarm state is `Normal`, `Active` or `Acknowledged`. Live updates notify only the affected row and changed roles.

Use `insertDevice(row, viewModel)` and `removeRow(row)` to change the displayed list. Hidden sessions keep running. To delete a registered device, `DeviceFleet::removeDevice` drains pending writes, deletes the catalog entry and rules, then stops the session and releases its objects. If the database rejects deletion, monitoring continues. Selection follows the same device as rows move. Removing the selected device selects its successor, or the previous device at the end of the list. An empty list has index -1 and no current device.

### Managing devices

Open **Manage devices** in the header, even when the catalog is empty.
Select a device to edit it or choose **Add device**. Enter a name, equipment
type and optional description. Accept the generated UUID or paste the device's
UUID before the first save. Existing UUIDs cannot be edited.

- **Save device** applies changes immediately. Name and description edits keep
  the current connection. Changing the endpoint, credentials or protocol
  replaces the transport while preserving the chart, rules and selection.
- **Enabled** controls monitoring across launches. A disabled device still shows
  its history. Start and Stop on the dashboard only affect the current session.
- **Test connection** uses an isolated client. Simulator tests wait for one
  sample. MQTT tests check broker acceptance and both subscriptions without
  recording measurements or changing the live session.
- **Delete** requires confirmation. Register the same UUID again to restore
  retained measurements and alarm history. Deleted rules are not recreated.

Migration 4 adds `mqtt_host`, `mqtt_port` and `mqtt_username` to `devices`.
Legacy connections with empty hosts use the environment defaults. The password
stays in memory for reconnects. A blank password on edit preserves the current
one only for the same host, port and username. Use **Clear session password**
to remove it. Enter it again after restarting. MQTT uses unencrypted TCP.
Use only trusted test networks and credentials.

### Device configuration and state

Migration 3 creates `devices` and `alarm_rules` in one transaction. It inserts the three original simulators with their existing UUIDs and a critical temperature rule above 80 °C. Subsequent launches respect changes to the catalog, including an empty catalog.

`IDeviceRepository` and `IAlarmRuleRepository` provide access through `SqliteDeviceRepository` and `SqliteAlarmRuleRepository`. Each device can have one rule per metric. The live and history dashboards use the rule for the selected metric. Missing or disabled rules do not trigger alarms. A threshold edit takes effect after SQLite accepts it. Removing a device deletes its rules and retains historical measurements and alarm records.

`TransportFactory::create` selects a stopped adapter from `DeviceConfig`. Each session owns its transport and lends it to `MonitoringService`. Disabled devices with supported transports remain visible and can load history. Start and Stop affect the current session without changing the saved enabled flag.

On normal exit, `QSettings` saves the window size, maximized state, light or dark theme and selected device UUID. If the selected device is unavailable on startup, the dashboard selects the first available device.

`DeviceState` holds the connection status and `lastSeen`, the UTC time when the service received the latest live sample of any metric. It starts unset each session and survives a stop. The dashboard's “Last update” shows the selected metric's own timestamp, which can come from restored history.

### MQTT v1 telemetry

Enable the asynchronous Eclipse Paho C client with `-DEQUIPMENT_WITH_MQTT=ON`.
Simulator-only builds (default) skip MQTT devices with a warning. Install
`libpaho-mqtt-dev` on Ubuntu or build Paho C with the application's toolchain.
For example, with Qt and the compiler on PATH in a MinGW developer shell:

```sh
git clone --depth 1 --branch v1.3.15 https://github.com/eclipse-paho/paho.mqtt.c.git build-paho-src
cmake -S build-paho-src -B build-paho -G Ninja -DCMAKE_BUILD_TYPE=Release -DPAHO_BUILD_STATIC=ON -DPAHO_BUILD_SHARED=OFF -DPAHO_ENABLE_TESTING=OFF
cmake --build build-paho
cmake --install build-paho --prefix build-paho-install
cmake -S . -B build-v1-mqtt -G Ninja -DCMAKE_BUILD_TYPE=Release -DEQUIPMENT_WITH_MQTT=ON -Declipse-paho-mqtt-c_DIR:PATH=build-paho-install/lib/cmake/eclipse-paho-mqtt-c
cmake --build build-v1-mqtt
ctest --test-dir build-v1-mqtt --output-on-failure
```

Project code remains MIT. Paho C is used under the
[Eclipse Distribution License 1.0](https://www.eclipse.org/org/documents/edl-v10/).
Include [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt) with MQTT binaries
and retain the upstream notices for the version distributed. The build prefers
the static asynchronous client. Shared builds also require the Paho runtime.

#### External MQTT simulator

Run the independent Python simulator in `tools/mqtt-simulator/` to
exercise normal telemetry, overheating, spikes, outages, invalid frames and
high-rate input. With Docker Compose, start the broker and publisher from
the repository root using `docker compose -f tools/docker-compose.yml up --build`.
Use the MQTT demo UUID below in the dashboard. See `tools/mqtt-simulator/README.md`
for scenario commands and how to use an existing broker without Qt or Docker.

#### Local broker and demo

1. Run `docker compose up -d --wait mosquitto`. Anonymous, unencrypted TCP is
   exposed on host loopback only. The client defaults to `127.0.0.1:1883`.
   Override `EQUIPMENT_MQTT_HOST` and `EQUIPMENT_MQTT_PORT` before launch.
2. In the MQTT build, open **Manage devices → Add device**. Name the device
   **MQTT demo**, set the UUID to `25bbd3a6-17a0-4c65-9709-635ea0541df8`
   and select **MQTT**. Keep the local defaults with no username or password.
   Choose **Test connection**, then **Save device** and close the editor.
3. Wait for **Broker connected** on the dashboard. Run
   `docker compose run --rm publish` from the repository root. Expect 76.4 °C
   on the chart and three rows in SQLite. The demo uses Unix microseconds
   rounded down to whole seconds. Wait at least one second between publishes
   or after stopping the external simulator for the same device.
4. Run `docker compose down` when finished. To exercise the broker without
   editing the catalog, run the Linux CI smoke test from the project root
   with the broker up:
   `EQUIPMENT_TEST_MOSQUITTO=1 ./build-v1-mqtt/test_mqtt_transport mosquitto`.

#### Wire contract

Each enabled device subscribes at QoS 1 to two exact topics under
`equipment/v1/devices/<lowercase-uuid>/`. The payload UUID must match the session.

- `telemetry` carries a JSON object such as

  ```json
  {
    "device_id": "25bbd3a6-17a0-4c65-9709-635ea0541df8",
    "timestamp": "2026-12-20T14:30:00Z",
    "sequence": 1245,
    "metrics": {"temperature": 76.4, "humidity": 34.2, "voltage": 12.1}
  }
  ```

- `status` carries `{"device_id":"25bbd3a6-17a0-4c65-9709-635ea0541df8","status":"offline"}`
  or the same object with `"online"`. An offline event marks the device
  Disconnected while leaving the subscriptions active. An online event alone
  never establishes telemetry freshness.

#### Connection lifecycle

The broker session progresses from Disconnected to Connected (CONNACK) and
Subscribed (both SUBACKs). Device state is tracked independently.

- **Connecting** starts the initial connection. After subscription the device
  remains **Disconnected** until a valid live measurement arrives.
- **Online** requires fresh telemetry. Malformed, duplicate, retained and
  out-of-order telemetry cannot establish Online or extend the deadline.
- **Stale** means no valid measurement arrived within 10 seconds of subscription
  or the last valid frame. Set `EQUIPMENT_TELEMETRY_TIMEOUT_MS` to a positive
  millisecond interval to override it. The next valid frame restores Online
  without reconnecting. Explicitly offline devices remain Disconnected until
  a new measurement or an online event resumes the wait for telemetry.
- **Reconnecting** indicates a lost session or a retry in progress. Failed
  attempts and the 10-second setup timeout report **Error**. Automatic retries
  wait 1, 2, 4, 8, 16 and then 30 seconds, resetting after both subscriptions
  succeed. Invalid local settings require correction and a restart.
- **Stop monitoring** cancels timers and pending work in every state. Exiting
  stops all transports before the SQLite writer drains its queue.

Timestamps require seconds, an explicit UTC offset or Z and optionally 1–3
fractional digits. The monitor stores UTC. Sequence numbers must be nonnegative
integers increasing per device. The last accepted sequence survives Stop/Start
in memory and resets when the session is recreated. Publishers should preserve
their counter across restarts. Duplicate and out-of-order frames are dropped.

The client ignores unknown metrics, unexpected topics and payloads over 64 KiB.
Each frame needs at least one recognized finite number. A malformed known metric
rejects the entire frame without consuming its sequence. Publishers can send
any subset of the following keys in a frame.

- `temperature` in °C (minimum -273.15)
- `humidity` in % (0-100)
- `voltage` in V
- `current` in A
- `rpm` in revolutions per minute
- `pressure` in bar
- `vibration` in mm/s

### Multi-metric monitoring

Each device tracks its latest reading, count, bounded live history, rule and
unresolved alarm independently for each metric. A missing metric in an MQTT
frame leaves its last reading unchanged. The built-in simulator generates all
seven metrics. The external Python publisher sends the first three.

Select a metric above the live chart to edit its threshold. You can set a
threshold while the rule is off, then switch it on to evaluate the last
reading. New rules default to a strict greater-than comparison. Existing
comparison operators and severity levels survive edits. Missing rules start
disabled. A dot marks each metric with an unresolved alarm. Acknowledgement
only applies to the selected metric. The device list reports an active alarm
until all outstanding alarms are acknowledged or resolved.

At startup the fleet loads all saved rules per device and restores recent
readings and unresolved alarms by device UUID and metric key. Changing the
selected metric does not restart the transport or reset other channels.

### Asynchronous persistence

- A worker-local SQLite connection keeps live database writes off the GUI thread.
- Telemetry is queued in arrival order, with a default queue capacity of 10,000 samples.
- Up to 128 samples are committed in one transaction; partial batches are flushed every 250 ms by default.
- Failed telemetry batches are requeued subject to capacity limits. Queue overflow and persistence failures are reported to the operator.
- Alarm operations are processed in order against committed repository state; stale acknowledgement requests are ignored.
- Configuration reads and edits, startup history reads and the controlled shutdown flush remain synchronous.

### History dashboard

Open **History** in the header and choose a device in the sidebar. Select
one of the seven metrics and a rolling 1h, 24h, 7d or 30d window.
The chart uses local time and shows the currently enabled threshold for the selected metric. Historical rule changes
are not reconstructed.

Scroll over the plot to zoom around the pointer, drag horizontally to pan,
or use the zoom buttons. **Fit data** focuses on the first and last visible
measurements. **Reset** returns to the latest selected preset. **Refresh**
updates a preset to now or rereads a custom window in place.

For each visible window the worker streams matching SQLite rows in chronological
order. It calculates the statistics over all matching readings and keeps the
first, lowest, highest and last reading in each of 300 time buckets, removing
duplicates. QML receives at most 1,200 points. Hover shows a retained reading.
Zooming requests fresh detail from storage. Live monitoring continues in the
background.

### CSV export

In **History**, select a device and zoom or pan to the period you need.
Choose **Export CSV** and either the selected metric or **All metrics**.
The file contains every retained reading in the visible time window, ordered
by timestamp and row ID. Chart downsampling does not affect the export.

In **Alarms**, set the device, severity, status and time raised. Apply any
date edits with **Search**, then choose **Export CSV**. The export includes
all matching pages, newest first. Duration is in milliseconds. Open events
use the export time as their end. Unknown dates and durations are empty.

Both exports use UTF-8, comma separators, CRLF records, decimal points and
UTC ISO 8601 timestamps with milliseconds. The start is inclusive and the end
exclusive. A leading apostrophe protects formula-like text fields. Empty
selections produce a header only. Each export reads committed data on a
worker thread and replaces the destination only after a successful write.

### Telemetry history API

The root window exposes `historyViewModel` for QML consumers. Call
`load(deviceId, metricKey, from, until, limit)` to start a new selection.
The default page size is 200 measurements (valid range 1–5000).
The underlying `TelemetryFilter` accepts a null UUID for all devices, an empty
metric key for all metrics and invalid dates for open bounds. Times are compared
in UTC, including `from` and excluding `until`.

Observe `loading` and `errorMessage`. The `samples` list contains the current page,
newest first. The `statistics` list contains count, minimum, maximum and average
over the entire selection, grouped by device, metric and unit. Use `nextPage()`
and `previousPage()` with `hasNext`, `hasPrevious` and the one-based `pageNumber`.

Each request opens a read-only SQLite connection on a worker thread. A new
selection supersedes pending results. Pages use timestamp and row ID as a
cursor and exclude later inserts until the next `load()`. No transaction stays
open between pages, so retention can remove expired rows during navigation.
Reload to refresh the statistics after cleanup.

### Storage and retention

SQLite stores telemetry and alarm state in the platform-specific application data directory. Schema migrations create the required tables and indexes. By default, telemetry older than 30 days is removed during background cleanup. Alarm records are preserved.

The worker checks retention at startup and hourly, deleting expired samples in bounded batches. Reducing the retention period permanently removes older telemetry. SQLite may reuse freed pages without immediately reducing the database file size.

## Technology stack

- C++20, Qt 6.8+, QML, Qt Quick Controls 2
- Qt Core, Qt SQL, Qt Test
- SQLite, WAL, transactions and migrations
- QThread, queued connections, QMutex, RAII and atomic variables
- CMake, Ninja, GCC, MSVC and MinGW
- GitHub Actions, Dependabot and Doxygen

## Build and run

### Requirements

- Qt 6.8 or newer (Core, Gui, Quick, Quick Controls 2, SQL and Test modules, including the SQLite driver)
- CMake 3.21 or newer
- C++20-compatible compiler matching the installed Qt kit
- Ninja

### Qt Creator

Open the root `CMakeLists.txt`, select a compatible Qt desktop kit, configure, build and run `equipment-monitor`.

### Linux

With the appropriate compiler, Ninja and Qt installed, set `QT_ROOT_DIR` to the Qt installation prefix for your desktop kit:

```bash
export QT_ROOT_DIR=/path/to/Qt/6.8.0/gcc_64
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$QT_ROOT_DIR"
cmake --build build
ctest --test-dir build --output-on-failure --no-tests=error
./build/equipment-monitor
```

### Windows (PowerShell)

Use a PowerShell environment with the compiler matching your Qt kit configured and Ninja on `PATH`. Replace the Qt installation path with your local path:

```powershell
$env:QT_ROOT_DIR = 'C:\path\to\Qt\6.8.0\mingw_64'
$env:PATH = "$env:QT_ROOT_DIR\bin;$env:PATH"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$env:QT_ROOT_DIR"
cmake --build build
ctest --test-dir build --output-on-failure --no-tests=error
.\build\equipment-monitor.exe
```

Qt Creator configures the kit and runtime environment automatically. The Windows runtime and compiler dependencies must also be available when running outside Qt Creator.

### Configure telemetry retention

Pass `--retention-days` on each launch to override the default for that run. Valid values are integers from 1 to 36500.

```bash
./build/equipment-monitor --retention-days 90
```

```powershell
.\build\equipment-monitor.exe --retention-days 90
```

## Testing and CI

Run the test suite after building:

```bash
ctest --test-dir build --output-on-failure --no-tests=error
```

The project runs eight CTest suites by default and nine in MQTT builds.

- `TransportFactory` checks independent transport ownership, UUID routing and unsupported protocols.
- `MqttParser` checks JSON validation, measurement units, UTC conversion, duplicate sequences and invalid status messages. It runs without a broker or Paho.
- `MqttTransport` (MQTT builds) tests simultaneous devices, subscriptions, disconnects, retry delays, stale telemetry and recovery on loopback. Linux CI also runs the Mosquitto and external simulator cases explicitly.
- `DeviceManagement` registers and deletes active devices, reopens SQLite with fresh sessions and verifies configuration and history recovery.
- `DeviceFleet`: registration, session teardown, signal disconnection, independent telemetry, alarms and recovery from a reopened database.
- `Dashboard`: the QML sidebar, charts and controls with three live simulators running offscreen. Thresholds of 40, 45 and 120 °C give predictable active, acknowledged and normal states after acknowledging the second device.
- `CsvExport`: raw readings, alarm pages, filters, escaping, cancellation and write failures.
- `AlarmEngine`: rule evaluation, metric filtering and threshold behavior.
- `SqlitePersistence`: migrations from schema versions 1 through 4, preservation of measurements and alarms across UUIDs, configuration, restart restoration and write failure handling.
- `AsyncTelemetryWriter`: bounded queues, timer-based flushing, batch persistence of 5,000 samples, retention and cleanup retry behavior.

The [CI workflow](https://github.com/WindFromTheWoods/qml-equipment-monitor/actions/workflows/ci.yml) builds and tests the project on Linux/GCC, Windows/MSVC 2022 and Windows/MinGW 13.1. It also runs QML linting, generates API documentation on Linux and packages Windows runtime artifacts on successful builds.

For current Windows builds, see the artifacts attached to successful [GitHub Actions runs](https://github.com/WindFromTheWoods/qml-equipment-monitor/actions). Artifacts are retained for 14 days. Published builds and checksums are available on the [Releases page](https://github.com/WindFromTheWoods/qml-equipment-monitor/releases).

### API documentation

With Doxygen installed:

```bash
cmake --build build --target docs
```

Open `build/docs/html/index.html`.

## Roadmap

- [x] Single-device simulation and live dashboard
- [x] Persistent alarm lifecycle and telemetry history
- [x] Asynchronous writes and bounded queues
- [x] Configurable retention and cleanup
- [x] Unit and integration tests, cross-platform CI
- [x] Multi-device monitoring with QAbstractListModel
- [x] Optional MQTT v1 telemetry and device status
- [x] Persistent device configuration, per-device thresholds and dashboard preferences
- [x] Browse alarm history
- [ ] Persistence metrics and performance benchmarks

## Current scope

This portfolio project supports simulation and read-only MQTT telemetry. Remote device control is outside its current scope. It is not intended for safety-critical production use.

## Automated releases

Push a commit to `main` with the single-line message `Release vX.Y.Z` matching the CMake project version. After all CI jobs pass, GitHub Actions verifies the archives, creates an annotated tag on the tested commit and publishes both Windows packages with SHA-256 checksums. Pushing a version tag directly also runs the release workflow.

## Author and license

**Yehor Zheludchenko** — C++ / Qt / Embedded Software Engineer

[GitHub](https://github.com/WindFromTheWoods) · [LinkedIn](https://www.linkedin.com/in/zheludchenko-egor/)

Distributed under the [MIT License](LICENSE).
