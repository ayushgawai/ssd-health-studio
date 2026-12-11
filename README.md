# ssd-health-studio

A Qt 6 Widgets desktop app and headless CLI for NVMe SSDs on Windows and Linux. It reads the
SMART / Health Information log (log page 0x02) and Identify Controller data through one
`ssd::Drive` interface. It also includes a simulated, staged firmware update with SHA-256
verification and rollback.

The simulated drive is the default everywhere: in the GUI, the CLI, the tests and CI. You don't
need root access or NVMe hardware to build or test.

## Design

```
                 +---------------------+        +-------------------------+
                 |  ssd-health-studio  |        |     ssd-health-cli      |
                 |  (Qt Widgets, GUI)  |        |  (headless, JSON out)   |
                 +----------+----------+        +------------+------------+
   UI thread                |                                |
   Window ── HealthModel <──┤ sampleReady(Snapshot)          |
       │      (QAbstract-   │ readFailed / updateFinished    |
       │       TableModel)  │ (queued signals)               |
       │                    |                                |
   ----│-------------- QThread ---------------               |
       │ refreshRequested / │                                |
       │ updateRequested    v                                |
       └──────────> DriveWorker (QTimer 2 s) ----------------+
                            |                                |
                            v                                v
            +----------------------------------------------------------+
            |                ssd_core  (no Qt dependency)               |
            |  parseSmart / parseIdentify / poll    update() + sha256() |
            |                 ssd::Drive  (readSmart, identify)         |
            +------+-------------------+--------------------+----------+
                   |                   |                    |
         SimulatedDrive          LinuxDrive            WindowsDrive
         fault injection:        NVME_IOCTL_ADMIN_CMD  IOCTL_STORAGE_QUERY_PROPERTY
         read/download/          on /dev/nvmeX         StorageDeviceProtocolSpecific-
         corrupt/commit                                Property (log page),
         2 firmware slots                              Adapter… (Identify)
```

| Concern | Choice | Why |
|---|---|---|
| Platform abstraction | `ssd::Drive` with two virtuals, and one `.cpp` per OS picked by CMake | Each backend returns raw 512 B / 4096 B pages, so the parsing is shared and tested once |
| Log-page parsing | Fixed wire offsets from the NVMe base spec. 128-bit counters are converted to decimal strings | Media errors and power-on hours are 128-bit. Nothing is truncated to 64 bits, which also matters on MSVC (no `__int128`) |
| Temperature | `std::optional<double>`, where 0 K means "not reported" | The UI shows "Unavailable" instead of -273 °C |
| Threading | `DriveWorker` QObject moved to a `QThread`, `QTimer` every 2 s, queued signals carrying `ssd::Snapshot` | Blocking ioctls never stall the UI thread. Refresh and update run on the same thread, so they never overlap |
| Firmware update | Verify → Download → Commit → Complete. A failure after Verify adds Rollback → Failed | Slot switch is A/B. A late commit failure goes back to the previously active slot |
| Integrity | SHA-256 of the image before download, and again of the staged copy after download | Catches both a wrong image and corruption in transit (`--inject corrupt`) |
| SHA-256 | ~50-line FIPS 180-4 implementation in `firmware.cpp` | No OpenSSL dependency to locate on Windows CI. Checked against FIPS vectors, including the 2-block padding case |
| CLI | Exact-match argument parsing, one JSON line on stdout. Exit code 0 = ok, 1 = runtime failure, 2 = usage | Easy to script. The `cli_contract` CTest exercises it end to end |
| Tests | GoogleTest for parsing and the update state machine. Qt Test plus `QAbstractItemModelTester` for the model and worker thread | GoogleTest uses the system install if found, otherwise FetchContent v1.15.2 |

## Build and run

Requirements: CMake ≥ 3.20, a C++17 compiler, Qt ≥ 6.2 (Core, Widgets, Test). GoogleTest is
optional, because it is fetched when missing. To build only the core library and the CLI, without
Qt, pass `-DSSD_BUILD_GUI=OFF`.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel

./build/ssd-health-studio                       # GUI, simulated drive
sudo ./build/ssd-health-studio --device /dev/nvme0   # GUI, real drive (Linux)
#   Windows: ssd-health-studio.exe --device \\.\PhysicalDrive0   (elevated)

./build/ssd-health-cli health                   # simulated drive, JSON
sudo ./build/ssd-health-cli health --device /dev/nvme0
./build/ssd-health-cli health --inject read     # injected read failure, exit 1
./build/ssd-health-cli update fw.bin <sha256>   # staged simulated update
./build/ssd-health-cli update fw.bin <sha256> --inject commit   # commit fails, rolls back
```

## Test

```sh
ctest --test-dir build -C Release --output-on-failure
```

| CTest | What it covers |
|---|---|
| `Smart.*`, `Identify.*`, `Parser.*` | Wire offsets, Kelvin → °C, full 128-bit counters, unreported temperature, truncated pages, fixed-width ASCII trimming |
| `Simulator.*` | An injected read fault is used up once, and the next poll recovers |
| `Firmware.*` | FIPS SHA-256 vectors. Upper- and lower-case digests. A bad digest never reaches Download. Empty and oversized images are refused. Download and corruption faults roll back before commit. A late commit fault restores the previous slot and revision |
| `cli_contract` | JSON fields, exit codes 0/1/2, update with and without an injected commit fault, missing image |
| `ui_model` | `QAbstractItemModelTester` conformance, formatted cells, `dataChanged` range, a worker on a real `QThread` delivering a sample to the model |

CI (`.github/workflows/ci.yml`) builds and runs all of this on `ubuntu-latest` (apt Qt 6, Ninja)
and `windows-latest` (MSVC, Qt 6.7.3). It then runs the simulation benchmark.

## Benchmark / sanity runs

```sh
./build/ssd-health-cli simulate 100000
```

This polls the simulated drive N times. Each poll builds and parses one Identify page and one
SMART page (4608 B). The command prints the payload volume, the temperature range seen, the
elapsed time and polls/s.

Captured from the GitHub Actions run (Release build, 100,000 polls). The firmware update line
below is the behavior asserted by the `cli_contract` test, not a copied run.

```
# ubuntu-latest
$ ssd-health-cli simulate 100000
{"samples":100000,"payload_bytes":460800000,"min_temperature_c":33.85,"max_temperature_c":36.85,"elapsed_ms":66.66,"polls_per_sec":1500240}

# windows-latest (MSVC, Qt 6.7.3)
$ ssd-health-cli.exe simulate 100000
{"samples":100000,"payload_bytes":460800000,"min_temperature_c":33.85,"max_temperature_c":36.85,"elapsed_ms":92.04,"polls_per_sec":1086463}

$ ssd-health-cli health
{"backend":"simulated","model":"Studio NVMe 1 TB","serial":"SIM00000001","firmware":"1.04","percentage_used":7,"temperature_c":33.85,"available_spare":99,"media_errors":"1","power_on_hours":"12480"}

$ printf abc > fw.bin
$ ssd-health-cli update fw.bin ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad --inject commit
{"backend":"simulated","stages":["verify","download","commit","rollback","failed"],"active_slot":1}
Injected failure after slot activation        # stderr, exit code 1
```

Scale: this measures parsing and simulator overhead only. A real drive's poll time is set by the
admin-command latency, typically hundreds of µs to a few ms, not by this code. Treat the polls/s
figure as an upper bound on parser cost, not as a device benchmark.

## Limitations

- **Verified in CI only.** The C++ build, GoogleTest and Qt Test suites and the simulation
  benchmark run in GitHub Actions on ubuntu-latest (GCC) and windows-latest (MSVC, Qt 6.7.3).
  The SHA-256 routine is also checked against `hashlib` through a line-by-line Python port.
- **Native backends are untested on hardware.** The Linux and Windows paths follow the kernel
  `nvme_ioctl.h` and the Windows `StorageDeviceProtocolSpecificProperty` conventions, but no real
  drive has been read. Both need root or Administrator rights. Neither is compiled on macOS, where
  `--device` reports "unsupported".
- **Firmware update is simulation-only.** No real Firmware Image Download (0x11) or Firmware
  Commit (0x10) is ever sent. `update` always targets `SimulatedDrive`, and the GUI hides the
  firmware panel when `--device` is set. On real hardware this would also need chunked
  transfers with FWUG alignment, commit actions, reset handling and vendor image formats.
- The simulator stores the first 8 hex digits of the digest as the new firmware revision. This is
  a readable stand-in, not real image parsing.
- Only the five headline health fields are shown. Critical warnings, thermal throttle counters
  and per-namespace logs are parsed nowhere yet.
- Windows device discovery is manual: you pass `\\.\PhysicalDriveN` yourself. Linux likewise
  takes an explicit `/dev/nvmeX`. There is no enumeration.
- The JSON output is hand-written. Fields are already normalized to printable ASCII, and that is
  the only reason the hand-written output stays valid.

## License

MIT. See [LICENSE](LICENSE).
