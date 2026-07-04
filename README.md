# Edge Autonomy Command & Control Platform for SITL/HIL UAV Systems

A containerized **Embedded Linux edge / companion‑computer platform** for UAV/UGV
command authorization, mission management, health monitoring, telemetry recording
and deterministic replay — integrated with ArduPilot/PX4 **SITL** through MAVLink.

> The flight controller (FC) owns low‑level stabilization and actuator control.
> This project owns everything *above* the FC: mission intent, **command
> authorization (the C2 safety gate)**, service health, telemetry recording,
> replay, and deployment supervision.

This repository grew out of a "Homework 12" C2 bring‑up exercise and was expanded,
per [`embedded_edge_uav_pet_project_architecture.docx`](embedded_edge_uav_pet_project_architecture.docx),
into a realistic multi‑service edge architecture.

---

## 1. Architecture

```
                     Operator UI / CLI
                            |
                            v
                     Mission Manager  ── owns mission intent + arbitration
                            |
        +-------------------+--------------------+
        |                   |                    |
        v                   v                    v
   Geofence Svc       Navigation Svc        Obstacle Svc
        |                   |                    |
        +-------------------+--------------------+
                            |
                            v
                    Event Bus / IPC              (MQTT / ZeroMQ / DDS / in‑proc)
                            |
                            v
                     C2 Command Gate  ── the safety gate (policy, not mechanism)
                            |
                            v
                    MAVLink Bridge / FcLink
                            |
                            v
                  PX4 / ArduPilot / SITL FC

  Telemetry Recorder <── events + MAVLink + C2 decisions   (JSONL, replayable)
  Health Manager     <── service heartbeats + timeouts      (degraded modes)
```

**Core idea:** *Mission Manager decides **what** to do; the C2 gate decides
**whether it is currently safe and allowed**; the FC executes low‑level movement.*
That separation of **policy vs mechanism** is the platform's key design signal.

---

## 2. What is implemented

All domain logic lives in a single, dependency‑light, fully unit‑tested C++20
library, **`edge_core`** (no MAVSDK, no sockets), so it builds and tests anywhere.

| Plan expansion point | Component (`edge/core`) | Header |
| --- | --- | --- |
| Baseline C2 gate | `C2Policy` — stateless forward/block/stale decision | `c2_policy.hpp` |
| 1 · Mission Manager | `MissionManager` — mission state machine + arbitration | `mission_manager.hpp` |
| 2 · Event Bus / IPC | `IEventBus` + `InProcessBus` — prefix‑topic pub/sub | `event_bus.hpp` |
| 3 · Health Manager | `HealthManager` — heartbeats, timeouts, degraded modes | `health_manager.hpp` |
| 4 · Telemetry Recorder + Replay | `Recorder`, `ReplaySource`, `analyze()` — JSONL record/replay/audit | `recorder.hpp` |
| — Contracts | versioned `Command` / `FcState` / `Heartbeat` / `Event` + enums | `schema.hpp` |
| — Testability | `IClock` / `SteadyClock` / `ManualClock` (injectable time) | `clock.hpp` |

Two executables consume the library:

- **`c2_service`** (in `edge/c2`) — the real MAVSDK/UDP service. It is now a thin
  MAVLink/UDP shell around `edge::C2Policy`, so the safety policy it enforces is
  the exact code covered by unit tests.
- **`edge_demo`** (in `edge/services`) — a deterministic, offline integration of
  the *whole* pipeline (Mission Manager → Event Bus → C2 gate → Recorder) over an
  in‑process bus and a manual clock. It doubles as the **replay demo** and the CI
  smoke test.

### Design decisions worth calling out

- **Safety gate as pure logic.** The single most safety‑critical decision is
  extracted from the MAVSDK‑bound controller into `C2Policy` so it is
  deterministically testable and replayable.
- **Injectable clock.** Age/TTL/timeout logic never calls `std::chrono` directly;
  it takes an `IClock`. Tests wire a `ManualClock` for fully deterministic time.
- **Stale‑command rejection.** Commands carry monotonic timestamps + sequence
  numbers; the gate rejects intent older than a configurable TTL.
- **Transport‑agnostic bus.** Business logic depends only on `IEventBus`; a real
  deployment swaps `InProcessBus` for an `MqttBus` with the same interface.
- **Deterministic replay.** `record → parse → re‑record` is byte‑identical, and
  replaying a recording reproduces the same C2 decisions (tested).

---

## 3. Repository layout

```
edge/
  CMakeLists.txt          # single build entry (core + demo + tests; c2 opt‑in)
  core/                   # edge_core: pure, testable domain library
    include/edge/*.hpp
    src/*.cpp
  services/
    edge_demo.cpp         # full‑pipeline offline demo / CI smoke test
    Dockerfile            # image for the `replay` compose profile
  c2/                     # MAVSDK‑backed c2_service (thin shell over C2Policy)
    src/*.{hpp,cpp}
    Dockerfile
  tests/                  # GoogleTest suites (36 tests)
  config/                 # versioned config + profiles (sitl/hil/pi/production)
  docker-compose.yml      # c2_service + auto_stub (+ replay profile)
sim/                      # ArduPilot Rover SITL container
qgc/                      # QGroundControl route plan
.github/workflows/ci.yml  # build + unit tests + demo smoke + format check
```

---

## 4. Build & test (local)

Requires a C++20 compiler, CMake ≥ 3.20, and GoogleTest (`libgtest-dev`).
`nlohmann_json` is fetched automatically by CMake.

```bash
cd edge
cmake -S . -B build -G Ninja -DEDGE_BUILD_TESTS=ON -DEDGE_BUILD_C2=OFF
cmake --build build
ctest --test-dir build --output-on-failure     # 36/36 tests
```

Run the deterministic full‑pipeline demo and inspect its recording:

```bash
./build/services/edge_demo mission_recording.jsonl
# [edge_demo] events=38 forwarded=6 blocked=3 stale=0 fc_state=10 health=10
# [edge_demo] final mission=ABORTED health=OK
head mission_recording.jsonl
```

> `EDGE_BUILD_C2` is **off** by default because it requires MAVSDK, which is only
> installed inside the service container (see below).

---

## 5. Run the SITL + C2 stack (Docker)

Terminal 1 — ArduPilot Rover SITL:

```bash
cd sim
docker compose -f compose.sitl.yml up --build
```

Terminal 2 — edge stack (C2 service + waypoint stub):

```bash
cd edge
docker compose up --build
```

Then open **QGroundControl** and switch the FC between **Guided / Manual / Hold /
Disarmed**. Watch `edge/logs/c2.log` (or `docker compose logs`):

- **ARMED_GUIDED** → waypoints are **forwarded** (`[C2] fwd: ...`)
- **ARMED_MANUAL / ARMED_HOLD / DISARMED** → waypoints are **blocked**
- commands older than `command_ttl_ms` → **stale**

Offline replay demo as a container:

```bash
cd edge
docker compose --profile replay up --build edge_demo
```

---

## 6. Configuration

Config follows the plan's layered model (`edge/config/`): every file is versioned
(`schema_version`), containers mount config **read‑only**, and profiles select an
environment. Runtime state (logs, recordings) is stored separately from config.

```
edge/config/
  common.json            mission_manager.json   health_manager.json   recorder.json
  c2_config.json         # { fc_port, command_ttl_ms }
  profiles/  sitl.json  hil.json  raspberry_pi.json  production_safe.json
```

---

## 7. Roadmap & maturity

| Milestone | Scope | Status |
| --- | --- | --- |
| M1 | Clean C2 gate (guided forwards; manual/hold/disarmed block) | ✅ `C2Policy` + `c2_service` |
| M2 | Mission Manager (state machine + arbitration) | ✅ `MissionManager` |
| M3 | Event Bus / IPC | ✅ `IEventBus` / `InProcessBus` (MQTT swap‑in planned) |
| M4 | Health Manager + degraded modes | ✅ `HealthManager` |
| M5 | Telemetry Recorder + deterministic replay | ✅ `Recorder` / `ReplaySource` / `analyze()` |
| M6 | Supervisor + deployment (`edgectl`, systemd) | 🔜 compose profiles today; systemd next |
| M7 | Hardware / HIL (Raspberry Pi / Jetson / QEMU) | 🔜 profile + plan |

**Deployment maturity:** L1 Compose on dev PC ✅ · L2 Compose profiles + healthchecks ✅
· L3 systemd on boot 🔜 · L4 Raspberry Pi / Jetson target 🔜 · L5 Yocto layer 🔜.

---

## 8. Continuous integration

`.github/workflows/ci.yml` builds `edge_core`, runs the 36‑test GoogleTest suite,
runs the `edge_demo` integration smoke, and performs an advisory `clang-format`
check — matching the plan's "build, unit tests, integration tests, formatting" CI.

---

## 9. Interview talking points

1. **Architecture** — separation between Mission Manager, C2 gate, Event Bus,
   Health Manager, Recorder and FC; *why C2 is a safety gate, not a route planner*.
2. **Live demo** — SITL + QGC; switch modes and show forward/block decisions.
3. **Failure demo** — kill a service; Health Manager detects the timeout and
   classifies the system as DEGRADED / LIMITED / CRITICAL.
4. **Replay demo** — record a short mission, replay it, show identical C2 decisions.
5. **Code walkthrough** — dependency injection around `FcLink`/`IClock`, unit tests
   for C2 state transitions, message schemas, and stale‑command handling.
6. **Deployment story** — Compose profiles today; systemd / Yocto / Raspberry Pi next.
