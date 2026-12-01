# SmartCoop

A C++20 embedded control and telemetry application designed for the Raspberry Pi 4. SmartCoop monitors coop environmental conditions, regulates climate via heater and fan relays, indicates system heartbeat via an LED, and buffers sensor readings into local SQLite databases for periodic batch uploads.



\-------------------------------------------------------------


Features \& Hardware Setup
---

SmartCoop interacts with hardware through the lgpio C API. Default pin assignments and thresholds (configured in embedded/src/factory.cpp and embedded/header/coop_config.hpp) are:

|Component|GPIO Pin|Configuration / Behavior|
|-|-|-|
|**DHT11 Sensor**|GPIO 4|Reads temperature; hardware polled at most every 2 s (caches up to 10 s).|
|**Fan Relay (IN1)**|GPIO 18|Active high; triggered when temperature > 25.0 C.|
|**Heater Relay (IN2)**|GPIO 23|Active high; triggered when temperature < 24.0 C.|
|**Status LED**|GPIO 17|ON automatically when lux < 3 (BH1750), or via MQTT override; always OFF on exit.|



\-------------------------------------------------------------



## Getting Started

### Dependencies

Install the required system libraries on your Raspberry Pi via apt:

bash
sudo apt update
sudo apt install -y cmake build-essential libsqlitecpp-dev liblgpio-dev libgtest-dev libgmock-dev libpaho-mqttpp-dev libpaho-mqtt-dev libssl-dev libcurl4-openssl-dev


\-------------------------------------------------------------

### 

### Building the Project

From the project root directory (`\~/SmartCoop`), create a build directory and compile using CMake:

bash
mkdir -p build \&\& cd build
cmake ..
make


This generates the main application binary, the test suite, and standalone hardware verification utilities in tools/ (dht11\_read, fan\_test, heater\_test).



\--------------------------------------------------------------

### 

### Running the Application \& Tests

* **Run the main application** (requires `GPIO 17`, `4`, `18`, and `23` to be free):

bash
  ./embedded/smart\_coop


* **Run the unit test suite** (takes \~5 seconds due to SQLite busy-timeout testing):

bash
  ./unit\_test/coop\_unit\_tests
`

\------------------------------------------------------------

## Project Structure

```text
SmartCoop/
├── CMakeLists.txt           # Top-level build configuration (adds embedded/ and unit\_test/)
├── embedded/
│   ├── header/              # Class headers \& interfaces (i\_\*.hpp)
│   └── src/                 # Production C++20 source files
│       ├── main.cpp         # Entry point: Factory::createSmartCoop()->run()
│       ├── factory.\*        # Composition root \& hardware/timing constants
│       ├── smart\_coop.\*     # Main 1-second execution loop \& signal handling
│       ├── climate\_controller.\* # Temperature hysteresis \& relay safety logic
│       ├── database\_handler.\*   # In-memory buffering, batch SQLite writes, rotation \& upload
│       ├── file\_sender.\*    # Network upload handler (currently stubbed)
│       ├── dht11\_sensor.\*   # Hardware DHT11 driver with caching
│       ├── relay.\*          # Safe GPIO relay abstraction
│       ├── gpio\_handler.\*   # LED pin lifecycle management
│       └── real\_lgpio.\*     # Thin wrapper around the C lgpio library
├── tools/                   # Standalone hardware test binaries (dht11\_read, fan\_test, heater\_test)
└── unit\_test/               # GoogleTest / GoogleMock suite (coop\_unit\_tests)
    └── mocks/               # GMock implementations of all core interfaces


### CMake Targets

* smart\_coop\_core: Hardware-independent business logic (linked by unit tests).
* smart\_coop\_platform: Hardware-dependent implementations (RealLgpio, Dht11Sensor, Factory).
* smart\_coop: Final executable combining core and platform targets.



\-------------------------------------------------------------



## Architecture \& Design

### Dependency Injection

* **Strict Class-Based Design:** Every component except `main()` is encapsulated in a class, even stateless wrappers.
* **One-Way Dependency Graph:** Circular dependencies are strictly avoided:

  * SmartCoop -> IClimateController -> ITemperatureSensor + 2x IRelay -> ILgpio
  * SmartCoop -> IDatabaseHandler -> IFileSender
  * SmartCoop -> IGpioHandler -> ILgpio
* **Composition Root:** Factory::createSmartCoop() instantiates all concrete hardware objects and injects them via std::unique\_ptr. Core classes have no knowledge of the factory.



\-------------------------------------------------------------

### 

### Climate Control Logic

ClimateController is evaluated every 1 second by SmartCoop::step():

1. **Temperature Band (24.0 C - 25.0 C):**

   * Below 24.0 C: Heater turns on for a minimum 5-second run window.
   * Above 25.0 C: Fan turns on for a minimum 5-second run window.
   * Within 24.0C - 25.0 C: Any active device completes its current 5-second window before shutting off.
   * At the 5-second deadline, if the condition persists, the active device remains on without toggling.
2. **Mutual Exclusion \& Safety:** Heater and fan relays are never energized simultaneously. On overshoot, the active device switches off before the opposing device starts. If a sensor read fails, no new device starts, and any running device stops at its deadline.
3. **Sensor Polling \& Caching:** Because polling the DHT11 faster than every 2 seconds yields high failure rates on the Pi, `Dht11Sensor` enforces a 2-second hardware cooldown and serves the last valid reading for up to 10 seconds before reporting a read failure.
4. **Graceful \& Fail-Safe Shutdown:** Catching `SIGINT` or `SIGTERM` exits the loop cleanly and triggers `shutdown()`, explicitly turning off the LED, heater, and fan relays before destructors run. In the event of `SIGKILL` or power loss, Raspberry Pi GPIO pins revert to inputs with pull-downs, ensuring relays fail-safe to OFF.



\-------------------------------------------------------------



### Database Lifecycle \& Upload Flow

DatabaseHandler manages the complete lifecycle of telemetry data without blocking the 1-second control loop:

1. **Buffering:** setValue() appends `{name, value, recorded\_at\_ms} (e.g., temperature\_x10) to a pre-allocated std::vector (reserved capacity: 500) with zero disk I/O.
2. **Hand-off:** Every UPLOAD\_INTERVAL (default 5 s), SmartCoop triggers handOff() (provided no prior upload is still in flight). Under a mutex, the active buffer is swapped out and an asynchronous `std::async` task runs:

   * **Batch Write:** Opens smartcoop\_database.db (default journal mode, 5 s busy timeout), creates the append-only test table if missing, inserts all buffered rows in a single transaction, and closes the file.
   * **Atomic Rotation:** Renames the file to smartcoop\_database\_<YYYYMMDD\_HHMMSS\_mmm UTC>.db (appending \_N on collision) so subsequent writes start a fresh database.
   * **Upload \& Cleanup:** Passes the rotated file path to IFileSender::send(). If send() returns true, the local file is deleted. If it returns false or throws an exception, the file is preserved on disk.



\-------------------------------------------------------------

## 

## Testing Strategy

Unit tests link strictly against smart\_coop\_core, requiring no Raspberry Pi hardware or lgpio installation:

* **Mocked Hardware \& Time:** SmartCoop, ClimateController, GpioHandler, and Relay are tested using StrictMock/NiceMock interfaces and deterministic, injected time points (no sleep() calls).
* **Real SQLite Integration:** DatabaseHandler is tested against real SQLiteCpp instances and temporary files, using NiceMock<MockFileSender> to verify batch integrity, concurrent writes (4 x 500 threads), same-millisecond filename collisions, external database locks, and file retention on upload failure.
* **Untested Components:** Factory, RealLgpio, Dht11Sensor, and SmartCoop::run() are excluded from unit tests due to direct OS/hardware dependencies and are verified via the tools/ binaries.



\-------------------------------------------------------------

## 

## Known Trade-offs \& Current Status

* **Current Status:** Core control logic, hardware drivers, local SQLite rotation, and unit tests are complete. Network upload (FileSender::send) is currently a stub returning true.
* **Volatile Buffer:** Unflushed readings in RAM are lost if power is cut before handOff().
* **No Retry Queue:** Failed uploads preserve the timestamped .db file on disk, but automatic retry logic is not yet implemented.
* **Configuration:** Pin numbers, intervals, and buffer capacities are currently compile-time constants in factory.cpp (a runtime configuration object is planned).
* **Working Directory Paths:** DATABASE\_PATH is relative to the working directory; configure an explicit working directory or absolute path when deploying as a systemd service.


## systemd Deployment and Watchdog

The production binary can be installed and started by systemd. The CMake install rules install:

- `/usr/local/bin/smart_coop` — the same binary built by the `smart_coop` target.
- `/usr/local/lib/systemd/system/smart-coop.service` — the service unit.

The service uses `Type=notify`. The application sends `READY=1` after startup and sends a `WATCHDOG=1` heartbeat during every one-second control-loop iteration. The unit has a 15-second watchdog timeout. A hung process is restarted, as are processes that crash or exit due to a failure; a clean exit is not restarted.

Build, install, and enable the service on the Raspberry Pi:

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

The service stores its working database under `/var/lib/smartcoop` using systemd's `StateDirectory` support. Check the service and follow its logs with:

```bash
systemctl status smart-coop.service
systemctl is-enabled smart-coop.service
journalctl -u smart-coop.service -f
```

If a manually started `smart_coop` process is already using the GPIO pins, stop it before starting the systemd service. The service should be the only process that owns the production GPIO pins.

The unit file is `systemd/smart-coop.service`; main settings: `Type=notify`, `NotifyAccess=main`, `WatchdogSec=15s` (a stalled loop is aborted and restarted), `Restart=on-failure`, `RestartSec=5s`, `TimeoutStopSec=30s` (shutdown switches the relays/LED off and uploads the last database batch), `After=network-online.target`. See ARCHITECTURE.txt section 12. Under systemd the database is written to `/var/lib/smartcoop`. A loop stalled over 15 s by blocking MQTT/network calls triggers a restart.


### Managing the Service

Disable automatic startup while leaving the unit installed:

```bash
sudo systemctl disable smart-coop.service
```

Stop it immediately:

```bash
sudo systemctl stop smart-coop.service
```

Disable and stop it together:

```bash
sudo systemctl disable --now smart-coop.service
```

To prevent manual or dependency-based starts entirely, mask the unit:

```bash
sudo systemctl mask smart-coop.service
```

Undo the mask and make it start automatically at boot again:

```bash
sudo systemctl unmask smart-coop.service
sudo systemctl enable --now smart-coop.service
```

`disable` controls boot-time activation; `mask` is stronger and blocks all starts until the unit is unmasked.

### Viewing and Following Logs

A systemd service does not normally print into the SSH terminal. Its standard output and error are captured by the journal.

Follow new log lines live, equivalent to the old foreground output:

```bash
sudo journalctl -u smart-coop.service -f
```

Show recent logs and continue following:

```bash
sudo journalctl -u smart-coop.service -n 100 -f
```

Show logs from the current boot:

```bash
sudo journalctl -u smart-coop.service -b
```

Show only the latest service state and recent failure details:

```bash
systemctl status smart-coop.service
```

To run the program interactively and see its output directly, stop the systemd instance first, then run the installed binary:

```bash
sudo systemctl stop smart-coop.service
sudo /usr/local/bin/smart_coop
```

Press `Ctrl+C` to stop the foreground process, then restore normal boot-time operation with:

```bash
sudo systemctl enable --now smart-coop.service
```

## Runtime Configuration over MQTT

The embedded defaults are temperature min/max 24/25 C, light threshold 3 lux, climate run time 5 s, manual override 300 s, temperature sampling 2 s, light sampling 5 s, metrics sampling 5 s, and database upload 10 s.

Publish partial JSON updates to `smartcoop/config/set`. Omitted fields retain their current values. The controller validates and publishes the active full configuration to `smartcoop/config/state`.

```json
{"temp_min_c":23.5,"temp_max_c":26,"lux_led_threshold":3,"manual_override_s":120,"upload_interval_s":30}
```

Supported keys are `temp_min_c`, `temp_max_c`, `lux_led_threshold`, `climate_run_time_s`, `manual_override_s`, `temperature_interval_s`, `light_interval_s`, `metrics_interval_s`, and `upload_interval_s`. Intervals and durations must be positive; the minimum temperature must remain below the maximum.

Actuator commands remain on `actuators/heater`, `actuators/fan`, and `actuators/led`. `ON` uses the configured manual override duration; `ON:<seconds>` requests a positive per-command duration; `OFF` immediately turns the actuator off and returns climate control to automatic operation. While an ON override is active, automatic control leaves that actuator alone. The override expires and automatic control resumes afterward.

The server exposes `GET /config` and `POST /config` for reading and changing configuration. Its `/control/{device}/{state}?duration_s=N` endpoint can also request a timed ON command. The server publishes changes to the same MQTT topics.
