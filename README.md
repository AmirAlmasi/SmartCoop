# SmartCoop

SmartCoop is a C++20 embedded control and telemetry system designed for the Raspberry Pi 4, paired with a Windows/Tailscale host backend for MQTT control and historical telemetry visualization.

The system monitors coop environmental conditions, regulates climate through heater and fan relays, controls coop lighting through an LED, buffers sensor and system-health metrics into local SQLite databases for periodic HTTP batch uploads, and provides real-time control and historical dashboards through Node-RED and Grafana.

## Table of Contents

- [Features and Hardware Setup](#features-and-hardware-setup)
- [Getting Started](#getting-started-raspberry-pi-edge-node)
- [Project Structure](#project-structure)
- [CMake Targets](#cmake-targets)
- [Architecture and Design](#architecture-and-design)
- [Database Lifecycle and Upload Flow](#database-lifecycle-and-upload-flow)
- [Host Backend, MQTT Broker, and Dashboards](#host-backend-mqtt-broker-and-dashboards)
- [Testing Strategy](#testing-strategy)
- [Known Trade-offs and Current Status](#known-trade-offs-and-current-status)
- [systemd Deployment and Watchdog](#systemd-deployment-and-watchdog)
- [Runtime Configuration over MQTT](#runtime-configuration-over-mqtt)

## Features and Hardware Setup

SmartCoop interacts with hardware through the `lgpio` C API. Default pin assignments and thresholds are configured in `embedded/src/factory.cpp` and `embedded/header/coop_config.hpp`.

| Component | GPIO pin | Configuration / behavior |
|---|---:|---|
| **DHT11 sensor** | 4 | Reads temperature. Hardware is polled at most once every 2 seconds, with valid readings cached for up to 10 seconds. |
| **Fan relay (IN1)** | 18 | Active high. Triggered when temperature is above 25.0 °C. |
| **Heater relay (IN2)** | 23 | Active high. Triggered when temperature is below 24.0 °C. |
| **Status LED** | 17 | Turns on automatically when illuminance is below 3 lux, based on the BH1750 reading, or through an MQTT override. Always turns off on exit. |

## Getting Started: Raspberry Pi Edge Node

### Dependencies

Install the required system libraries on the Raspberry Pi:

```bash
sudo apt update
sudo apt install -y cmake build-essential libsqlitecpp-dev liblgpio-dev \
  libgtest-dev libgmock-dev libpaho-mqttpp-dev libpaho-mqtt-dev \
  libssl-dev libcurl4-openssl-dev
```

### Build the Project

From the project root directory, normally `~/SmartCoop`, create a build directory and compile the project with CMake:

```bash
mkdir -p build
cd build
cmake ..
make
```

This produces:

- The main SmartCoop application
- The unit-test suite
- Standalone hardware-verification utilities in `tools/`:
  - `dht11_read`
  - `fan_test`
  - `heater_test`

### Run the Application

> [!IMPORTANT]
> GPIO pins 17, 4, 18, and 23 must not be in use by another process.

```bash
./embedded/smart_coop
```

### Run the Unit Tests

The suite takes approximately 5 seconds because it includes SQLite busy-timeout testing.

```bash
./unit_test/coop_unit_tests
```

## Project Structure

```text
SmartCoop/
├── CMakeLists.txt                  # Top-level build configuration
├── embedded/
│   ├── header/                     # Class headers and interfaces (i_*.hpp)
│   └── src/                        # Production C++20 source files
│       ├── main.cpp                # Factory::createSmartCoop()->run()
│       ├── factory.*               # Composition root and constants
│       ├── smart_coop.*            # Main 1-second loop and signal handling
│       ├── climate_controller.*    # Hysteresis and relay safety logic
│       ├── database_handler.*      # Buffering, SQLite writes, rotation, upload
│       ├── file_sender.*           # HTTP/MQTT transport
│       ├── dht11_sensor.*          # DHT11 driver and caching
│       ├── relay.*                 # Safe GPIO relay abstraction
│       ├── gpio_handler.*          # LED pin lifecycle
│       └── real_lgpio.*            # Wrapper around the C lgpio library
├── tools/                          # Hardware-test executables
├── unit_test/                      # GoogleTest/GoogleMock suite
│   └── mocks/                      # GMock implementations of core interfaces
├── systemd/
│   └── smart-coop.service          # Watchdog and restart configuration
├── server/
│   ├── server.py                   # FastAPI ingestion and MQTT control
│   └── mosquitto_setup.txt         # Windows Mosquitto and firewall guide
└── dashboard/
    ├── smartcoop_grafana_dashboard.json
    └── smartcoop_nodered_flow.json
```

## CMake Targets

| Target | Purpose |
|---|---|
| `smart_coop_core` | Hardware-independent business logic linked by the unit tests. |
| `smart_coop_platform` | Hardware-dependent implementations, including `RealLgpio`, `Dht11Sensor`, and `Factory`. |
| `smart_coop` | Final executable combining the core and platform targets. |

## Architecture and Design

### Dependency Injection

- **Strict class-based design:** Every component except `main()` is encapsulated in a class, including stateless wrappers.
- **One-way dependency graph:** Circular dependencies are avoided.
- **Composition root:** `Factory::createSmartCoop()` creates concrete hardware objects and injects them through `std::unique_ptr`. Core classes do not know about the factory.

```text
SmartCoop
├── IClimateController
│   ├── ITemperatureSensor
│   └── 2 × IRelay
│       └── ILgpio
├── IDatabaseHandler
│   └── IFileSender
└── IGpioHandler
    └── ILgpio
```

### Climate Control Logic

`ClimateController` is evaluated once per second by `SmartCoop::step()`.

#### Temperature Band: 24.0-25.0 °C

- **Below 24.0 °C:** The heater turns on for a minimum 5-second run window.
- **Above 25.0 °C:** The fan turns on for a minimum 5-second run window.
- **Between 24.0 °C and 25.0 °C:** An active device completes its current 5-second window before switching off.
- **At the 5-second deadline:** If the triggering condition still exists, the active device remains on without toggling.

#### Mutual Exclusion and Safety

- The heater and fan relays are never energized simultaneously.
- During an overshoot, the active device switches off before the opposing device starts.
- If a sensor read fails, no new climate-control device starts.
- A device that is already running stops when its current minimum run window ends.

#### Sensor Polling and Caching

Polling the DHT11 more frequently than once every 2 seconds can cause high failure rates on the Raspberry Pi. `Dht11Sensor` therefore:

1. Enforces a 2-second hardware polling cooldown.
2. Returns the last valid reading for up to 10 seconds.
3. Reports a read failure when no sufficiently recent valid reading is available.

#### Graceful and Fail-Safe Shutdown

When the application catches `SIGINT` or `SIGTERM`, it exits the loop cleanly and calls `shutdown()`. The shutdown process explicitly turns off the LED, heater, and fan before destructors run.

During `SIGKILL` or a power loss, Raspberry Pi GPIO pins revert to inputs with pull-downs, causing the relays to fail safe to the off state.

## Database Lifecycle and Upload Flow

`DatabaseHandler` manages telemetry without blocking the 1-second control loop.

### 1. Buffering

`setValue()` appends records in the following form to a pre-allocated `std::vector` with a reserved capacity of 500:

```text
{name, value, recorded_at_ms}
```

Example metric names include:

- `temperature_c`
- `cpu_temp_c`
- `heater_on`

Appending to the active buffer performs no disk I/O.

### 2. Hand-Off

Every `UPLOAD_INTERVAL`, which defaults to 10 seconds, `SmartCoop` calls `handOff()` if no previous upload remains in flight. Under a mutex, the active buffer is swapped out and processed by an asynchronous `std::async` task.

### 3. Batch Write

The asynchronous task:

1. Opens `smartcoop_database.db`.
2. Uses the default journal mode and a 5-second busy timeout.
3. Creates the append-only table if it does not exist.
4. Inserts the buffered rows in one transaction.
5. Closes the database file.

### 4. Atomic Rotation

The database is renamed using a UTC timestamp:

```text
smartcoop_database_<YYYYMMDD_HHMMSS_mmm UTC>.db
```

If a name collision occurs, an `_N` suffix is appended. New writes then begin in a fresh database.

### 5. Upload and Cleanup

The rotated file path is passed to `IFileSender::send()` and uploaded to the host backend through `POST /upload` over Tailscale.

- If `send()` returns `true`, corresponding to `201 Created`, the local rotated file is deleted.
- If the network request fails, the file is retained on disk.

## Host Backend, MQTT Broker, and Dashboards

The host machine communicates with the Raspberry Pi device, identified as `group11`, over Tailscale. It supplies real-time MQTT control and persistent SQLite visualization.

### Eclipse Mosquitto MQTT Broker

Setup instructions are in `server/mosquitto_setup.txt`.

- **Listener:** `0.0.0.0:1883`
- **Authentication setting:** `allow_anonymous true`
- **Firewall:** Windows Firewall must allow inbound TCP port `1883` for Tailscale traffic.

> [!CAUTION]
> Anonymous MQTT access is appropriate only on a trusted, restricted network such as the intended Tailscale network. Do not expose port 1883 directly to the public internet.

### FastAPI Telemetry Ingestion and SQLite Merge

The backend is implemented in `server/server.py`.

#### Batch Ingestion: `POST /upload`

The service:

1. Receives rotated `.db` files from the Raspberry Pi.
2. Stages them under `server/incoming/`.
3. Merges their rows into `server/telemetry.db` in one atomic transaction.
4. Uses `PRAGMA journal_mode=WAL` and `PRAGMA busy_timeout=5000`.
5. Moves processed files to `server/archive/`.

#### Strict Deduplication

The database enforces:

```sql
UNIQUE (device_id, metric, recorded_at_ms)
```

Rows are inserted with `INSERT OR IGNORE`, ensuring that retried batch uploads do not create duplicate telemetry points.

#### Run the Backend on Windows

```powershell
cd server
.\.venv\Scripts\Activate.ps1
uvicorn server:app --host 0.0.0.0 --port 8000 --workers 1
```

### Node-RED Real-Time Control Dashboard

Import `dashboard/smartcoop_nodered_flow.json` into Node-RED.

- **Flow editor:** <http://127.0.0.1:1880>
- **Live dashboard:** <http://127.0.0.1:1880/ui>
- **Required package:** `node-red-dashboard`

#### Dashboard Groups

**Coop Environment**

- Live coop-temperature gauge in °C
- Ambient-light gauge in lux
- 15-minute live temperature chart subscribed to `sensors/#`

**Actuator Control**

- Manual override switches for the heater, fan, and LED
- `ON`/`OFF` commands published through MQTT
- Live state display subscribed to `actuators/+/state`

**Coop Configuration**

- One-click JSON threshold publisher using `smartcoop/config/set`
- Active Raspberry Pi configuration display using `smartcoop/config/state`

#### Import the Flow

1. Open Node-RED.
2. Press <kbd>Ctrl</kbd> + <kbd>I</kbd>.
3. Import `dashboard/smartcoop_nodered_flow.json`.
4. Select **Deploy**.

### Grafana Historical Dashboard

Import `dashboard/smartcoop_grafana_dashboard.json` into Grafana.

- **Grafana URL:** <http://localhost:3000>
- **Dashboard:** `Smart_COOP_DASH`
- **Database:** `server/telemetry.db`
- **Plugin:** `frser-sqlite-datasource`
- **Path option:** `_busy_timeout=5000`

The busy timeout reduces read/write lock contention between Grafana and `server.py`.

#### Metrics for `device_id = 'group11'`

**Environmental and actuator metrics**

- `temperature_c`
- `lux`
- `heater_on`
- `fan_on`
- `led_on`

**Raspberry Pi health metrics**

- `cpu_temp_c`
- `cpu_usage_percent`
- `mem_used_percent`
- `swap_used_mb`
- `cpu_freq_mhz`
- `uptime_s`

#### Import the Dashboard

1. In Grafana, select **Dashboards > New > Import**.
2. Upload `dashboard/smartcoop_grafana_dashboard.json`.
3. Select the configured SQLite data source.

## Testing Strategy

Unit tests link only against `smart_coop_core`, so Raspberry Pi hardware and `lgpio` are not required.

### Mocked Hardware and Time

`SmartCoop`, `ClimateController`, `GpioHandler`, and `Relay` are tested with:

- GoogleTest and GoogleMock
- `StrictMock` and `NiceMock` interfaces
- Injected, deterministic time points
- No `sleep()` calls

### Real SQLite Integration

`DatabaseHandler` tests use real SQLiteCpp instances and temporary database files. A `NiceMock<MockFileSender>` verifies:

- Batch integrity
- Concurrent writes using 4 × 500 threads
- Same-millisecond filename collisions
- External database locks
- File retention after upload failure

### Components Verified Outside Unit Tests

The following components are excluded from unit tests because they depend directly on the operating system or physical hardware:

- `Factory`
- `RealLgpio`
- `Dht11Sensor`
- `SmartCoop::run()`

These components are verified through the standalone binaries in `tools/`.

## Known Trade-offs and Current Status

### Current Status

The following capabilities are complete and operational:

- Embedded climate and lighting control
- MQTT configuration and manual overrides
- SQLite batch rotation
- HTTP uploads over Tailscale
- FastAPI ingestion into `telemetry.db`
- Node-RED live control UI
- Grafana historical dashboards

### Known Trade-offs

- **Volatile buffer:** Readings that remain in memory are lost if power is interrupted before `handOff()`.
- **No automatic retry queue:** Failed uploads remain as timestamped `.db` files, but older failed files are not yet re-uploaded automatically in the background.
- **Working-directory paths:** `DATABASE_PATH` is relative to the process working directory. Use an explicit working directory or absolute path when deploying through systemd.

## systemd Deployment and Watchdog

The CMake install rules install:

- `/usr/local/bin/smart_coop`: the executable produced by the `smart_coop` target
- `/usr/local/lib/systemd/system/smart-coop.service`: the service unit

### Service Behavior

| Setting | Value and behavior |
|---|---|
| `Type` | `notify` |
| `NotifyAccess` | `main` |
| `WatchdogSec` | `15s`; a stalled loop is aborted and restarted |
| `Restart` | `on-failure`; crashes and failure exits restart, clean exits do not |
| `RestartSec` | `5s` |
| `TimeoutStopSec` | `30s`; allows shutdown to switch outputs off and upload the final batch |
| `After` | `network-online.target` |
| State directory | `/var/lib/smartcoop` |

The application sends `READY=1` after startup and `WATCHDOG=1` during every 1-second control-loop iteration. A network or MQTT call that blocks the loop for more than 15 seconds can cause systemd to restart the process.

### Build, Install, and Enable

```bash
cd ~/SmartCoop
git pull --ff-only origin main
cmake -S . -B build
cmake --build build -j2
cd build
sudo make install
sudo systemctl daemon-reload
sudo systemctl enable --now smart-coop.service
```

> [!IMPORTANT]
> Stop any manually launched `smart_coop` process before starting the service. Only one process should own the production GPIO pins.

### Check Service Status and Logs

```bash
systemctl status smart-coop.service
systemctl is-enabled smart-coop.service
journalctl -u smart-coop.service -f
```

### Manage the Service

Disable automatic startup while leaving the unit installed:

```bash
sudo systemctl disable smart-coop.service
```

Stop the service immediately:

```bash
sudo systemctl stop smart-coop.service
```

Disable automatic startup and stop the service:

```bash
sudo systemctl disable --now smart-coop.service
```

Prevent manual and dependency-based starts:

```bash
sudo systemctl mask smart-coop.service
```

Undo the mask and restore startup at boot:

```bash
sudo systemctl unmask smart-coop.service
sudo systemctl enable --now smart-coop.service
```

`disable` controls boot-time activation. `mask` is stronger and blocks all starts until the unit is unmasked.

### View and Follow Logs

A systemd service normally sends standard output and standard error to the journal rather than the active SSH terminal.

Follow new log entries:

```bash
sudo journalctl -u smart-coop.service -f
```

Show the most recent 100 entries and continue following:

```bash
sudo journalctl -u smart-coop.service -n 100 -f
```

Show logs from the current boot:

```bash
sudo journalctl -u smart-coop.service -b
```

Show current state and recent failure details:

```bash
systemctl status smart-coop.service
```

### Run Interactively

Stop the service before running the installed binary in the foreground:

```bash
sudo systemctl stop smart-coop.service
sudo /usr/local/bin/smart_coop
```

Press <kbd>Ctrl</kbd> + <kbd>C</kbd> to stop the foreground process, then restore normal boot-time operation:

```bash
sudo systemctl enable --now smart-coop.service
```

## Runtime Configuration over MQTT

### Default Values

| Setting | Default |
|---|---:|
| Minimum temperature | 24 °C |
| Maximum temperature | 25 °C |
| LED light threshold | 3 lux |
| Climate minimum run time | 5 s |
| Manual override duration | 300 s |
| Temperature sampling interval | 2 s |
| Light sampling interval | 5 s |
| System-metrics sampling interval | 5 s |
| Database upload interval | 10 s |

### Update Configuration

Publish partial JSON updates to:

```text
smartcoop/config/set
```

Omitted fields keep their current values. The controller validates the update and publishes the complete active configuration to:

```text
smartcoop/config/state
```

Example partial update:

```json
{
  "temp_min_c": 23.5,
  "temp_max_c": 26,
  "lux_led_threshold": 3,
  "manual_override_s": 120,
  "upload_interval_s": 30
}
```

### Supported Configuration Keys

- `temp_min_c`
- `temp_max_c`
- `lux_led_threshold`
- `climate_run_time_s`
- `manual_override_s`
- `temperature_interval_s`
- `light_interval_s`
- `metrics_interval_s`
- `upload_interval_s`

All intervals and durations must be positive, and `temp_min_c` must remain lower than `temp_max_c`.

### Actuator Commands

Commands remain available on:

- `actuators/heater`
- `actuators/fan`
- `actuators/led`

Supported payloads:

| Payload | Behavior |
|---|---|
| `ON` | Enables the actuator for the configured manual-override duration. |
| `ON:<seconds>` | Enables the actuator for a requested positive duration. |
| `OFF` | Immediately turns the actuator off and returns it to automatic control. |

While an `ON` override is active, automatic control leaves that actuator unchanged. When the override expires, automatic control resumes.

### Server Configuration and Control Endpoints

The backend provides:

- `GET /config`: read the active configuration
- `POST /config`: change the configuration
- `/control/{device}/{state}?duration_s=N`: request a timed `ON` command

The server publishes changes through the same MQTT topics used by the embedded controller.
