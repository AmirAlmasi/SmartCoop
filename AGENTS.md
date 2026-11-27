# AGENTS.md - SmartCoop handoff

Instructions for AI coding agents (Codex, Copilot, ...) working on SmartCoop.
Also read `ARCHITECTURE.txt` (design, tests, concerns).

## Project
C++20 chicken-coop controller on a Raspberry Pi 4 (hostname `group11`, repo `/home/group11/SmartCoop`,
GitHub `AmirAlmasi/SmartCoop`). Libraries: SQLiteCpp, lgpio, Eclipse Paho MQTT C++, GoogleTest/GoogleMock.
Build and tests run ON THE PI (the dev PC is Windows and has no toolchain for it).

## Access and security rules
- SSH: `ssh -o BatchMode=yes group11@100.86.60.113` (Tailscale address; Tailscale must be connected).
- NEVER store, request or transmit the SSH/sudo password. `sudo` is not available non-interactively:
  ask the user to run `sudo apt install ...` themselves.
- The Pi has no `gh`, `i2cdetect`, wiringPi. The user may have the repo checked out on another branch
  or stashed: run `git branch --show-current && git status -sb` before any work.
- PowerShell here-strings are CRLF. When sending files/scripts to the Pi pipe through `tr -d '\r'`:
  `$text | ssh -o BatchMode=yes group11@100.86.60.113 "tr -d '\r' > ~/SmartCoop/<path>"` and
  `$script | ssh -o BatchMode=yes group11@100.86.60.113 'tr -d "\r" | bash -s'`.
  Edit in place with `perl -0pi -e` or `sed -i`.

## Git workflow
- NEVER commit to `main`. Create a branch `amir/<snake_case_description>` from an up-to-date `main`,
  commit, `git push origin <branch>`, and give the user the URL
  `https://github.com/AmirAlmasi/SmartCoop/pull/new/<branch>` (the user opens the PR; PRs #10-#15 merged).
- Commit trailer for Copilot commits: `Co-authored-by: Copilot <223556219+Copilot@users.noreply.github.com>`.

## Build / test / run (on the Pi)
```
cd ~/SmartCoop/build && cmake .. && make
./unit_test/coop_unit_tests          # 86 tests, ~5 s (one waits for the SQLite busy timeout)
timeout -s INT 15 ./embedded/smart_coop   # live run; Ctrl+C = graceful shutdown
```
Only one process may own the GPIO: stop `pi_mqtt_lab.py` / `tools/*` first. Run live tests from a
temp dir (the app writes `smartcoop_database*.db` into the cwd). Local Mosquitto broker: `tcp://127.0.0.1:1883`.

## Hardware pins
DHT11 temperature GPIO4 | fan relay IN1 GPIO18 | heater relay IN2 GPIO23 (active high) |
status LED = coop light GPIO17 | BH1750 lux sensor on I2C bus 1, address 0x23 (GPIO2/3).
DHT11 reads fail occasionally (software bit-banging timing) and BH1750 occasionally; this is handled
(reads throttled/cached, failures logged and stored as `*_read_ok = 0`).

## Architecture (directory `embedded/`, formerly `app/`)
- Interfaces `i_*.hpp`; everything except `main` is a class; constructor-injected dependencies.
- `Factory` (composition root, config constants at top of `factory.cpp`) builds real objects; only `main`
  uses it. CMake: `smart_coop_core` (hardware-free, links Paho) + `smart_coop_platform` (bh1750, dht11,
  real_lgpio, factory) + `smart_coop` executable. `unit_test/` links core only and injects mocks
  from `unit_test/mocks/`.
- `SmartCoop::step(now)` (called every 1 s by `run`):
  1. `mqtt_->step(now)` -> `ActuatorCommand`s (`apply`): heater/fan go to `IClimateController::command`
     (manual ON stays until OFF, other device switched off first; OFF returns to automatic control);
     light drives the LED (off until commanded).
  2. `recordSwitches()` after commands and after the climate step -> `<heater|fan|led>_switched` (1/0)
     rows on every state change, so no transition is lost.
  3. Temperature (`climate_->step`) -> `temperature_c`, `temperature_read_ok`, MQTT.
  4. Every step: `heater_on`, `fan_on`, `led_on`; actuator states published to MQTT.
  5. Every `Intervals.light` (5 s): `lux`, `lux_read_ok`, MQTT. Every `Intervals.metrics` (5 s): all
     `ISystemMetrics` metrics (`cpu_usage_percent`, `cpu_temp_c`, `cpu_freq_mhz`, `load_*`,
     `mem_used_percent`, `mem_available_mb`, `swap_used_mb`, `uptime_s`, `process_rss_mb`, `disk_free_mb`).
  6. Every `Intervals.upload`: `IDatabaseHandler::handOff()` (async write+rename+send+delete).
  - Received commands are stored as `cmd_heater`, `cmd_fan`, `cmd_led`.
  - `Factory` writes `config_*` rows (temp limits, run time, intervals) at startup.
  - `shutdown()` (also on exceptions via guard): LED off, `climate_->shutdown()` (heater+fan off),
    records the switch-offs, then flushes (final `handOff()` awaited).
- Database: append-only long table `test(id, name, value REAL, recorded_at_ms)`; table name kept because
  `server/server.py` (FastAPI) reads `SELECT id, name, value, recorded_at_ms FROM test`.
  `FileSender::send` is still a STUB (upload not implemented).
- MQTT (`MqttGateway` over `IMqttClient`/`PahoMqttClient`): placeholder topics (built in Factory):
  `smartcoop/sensors/temperature`, `smartcoop/sensors/lux`,
  `smartcoop/actuators/{heater,fan,light}/set` (payload on/off) and `.../state`.
  Reconnects every 5 s; commands queued under a mutex from Paho's thread.
  NOTE: `server/server.py` expects `sensors/#`, `actuators/<device>` - not reconciled yet.

## Unit-test conventions
- gtest/gmock; tests describe real scenarios (not mirrors of the implementation).
- gmock: newest matching expectation wins, a saturated one errors (does not fall through);
  lambda actions for move-only `std::future`; throwing lambdas need explicit return type;
  `InSequence` forces strict global order - avoid with interleaved calls.
- `smart_coop_test.cpp` fixture: `allowAnyActivity()` adds catch-alls for `isOn`, `setLed`, `setValue`.
- DatabaseHandler tests use real SQLiteCpp + temp files; `LinuxSystemMetrics` tests use a fake `/proc`
  tree via the `root` constructor argument.

## User preferences
- Production code minimal and simple; objects for everything but `main`.
- After each change report what was added and tested, and concerns.
- Keep `ARCHITECTURE.txt` updated when design changes.
- Short answers.

## Open items / concerns
- Implement `FileSender::send` (real upload) and retry of leftover timestamped db files.
- Reconcile MQTT topics with `server/server.py`; no MQTT auth/TLS; state published every step, not retained.
- Manual heater ON has no time limit.
- Not recorded: CPU throttling flags, MQTT connection state. ~8 rows/s plus metrics -> large uploads.
- Heater/fan transitions are only detected inside `step` (1 s loop), which is where they can occur.
- `ARCHITECTURE.txt` still needs the `embedded/` layout, MQTT and database-logging sections.
- PR for branch `amir/record_actuator_switches` (switch recording + flush on shutdown) may not be merged yet.

