# SignalCore

An embedded data acquisition and DSP pipeline in C11 and Zephyr, validated on an emulated ARM Cortex-M3. A deterministic software ADC feeds two static buffers; DSP computes waveform metrics and a Hann-windowed radix-2 FFT; a separate thread sends CRC-protected binary UART telemetry to a streaming Python decoder.

No physical hardware is required. No web dashboard or cloud backend.

```mermaid
flowchart LR
    A[Software ADC HAL] --> B[Timer ISR]
    B --> C[Two static sample buffers]
    C -->|ISR-safe semaphore| D[Processing thread]
    D --> E[DC removal / RMS / FFT / trigger]
    E --> F[Bounded packet queue]
    F --> G[UART thread]
    G --> H[Python decoder / headless plot]
```

## Run the native MVP

Requires a C11 compiler, CMake >=3.20 and Python >=3.10. No Python packages are needed for decoding or tests.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/signalcore_demo --frames 8 > build/clean.bin
PYTHONPATH=host python3 -m signalcore build/clean.bin
```

Or run `./scripts/demo.sh` for build, tests, clean capture and fault capture. Diagnostic JSON goes to stderr; stdout contains only binary packets. Run from the repository root.

```sh
./build/signalcore_demo --frames 12 --faults > build/faults.bin
PYTHONPATH=host python3 -m signalcore build/faults.bin
./build/signalcore_demo --frames 3 --rate 8192 --size 128 > build/custom.bin
PYTHONPATH=host python3 -m signalcore build/custom.bin
```

`--frames` controls virtual acquisition windows. Default sample rate is requested 4096 Hz, frame size 256, bin spacing 16 Hz and frame duration 62.5 ms. Native execution advances one virtual sample per call, runs producer/consumer sequentially, and does not model RTOS scheduling or wall-clock sampling. Configurable sizes: 32, 64, 128, 256. Core rates: 1–1,000,000 Hz; the demo additionally requires >512 Hz to synthesize its 256 Hz reference tone without aliasing.

Optional installable CLI and plotting (GUI not needed):

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install '.[plot,serial]'
signalcore-decode build/clean.bin --plot build/waveform.png
signalcore-decode --serial /dev/ttyACM0 --baud 115200 --limit 8
```

The serial command is a supported interface, not a claim of a tested physical device. Ctrl-C ends serial reception. No GUI is opened; plots use Matplotlib Agg. For stdin: `cat build/clean.bin | PYTHONPATH=host python3 -m signalcore -`.

## Build and boot Zephyr on ARM

Pinned: Zephyr 4.2.0 (`413b789deb391d3a37d06b463288a5fe765ee57e`), SDK 0.17.2, west 1.3.0. Install the SDK's ARM toolchain and host QEMU; set `ZEPHYR_SDK_INSTALL_DIR` to the SDK directory. See the [Zephyr getting started guide](https://docs.zephyrproject.org/4.2.0/develop/getting_started/index.html) for platform dependencies.

From the parent directory containing this `signalcore` checkout, initialize a Zephyr workspace using the included filtered manifest:

```sh
python3 -m venv tooling
. tooling/bin/activate
python -m pip install west==1.3.0 cmake==3.31.6 ninja==1.11.1.4
west init -l signalcore/firmware
west update --narrow
python -m pip install -r zephyr/scripts/requirements-base.txt
west build -b qemu_cortex_m3 signalcore/firmware -d signalcore/build-zephyr -- -DCONFIG_SC_FRAME_LIMIT=8
python signalcore/scripts/qemu_smoke.py signalcore/build-zephyr/zephyr/zephyr.elf --capture signalcore/build/arm.bin
```

The smoke script launches `qemu-system-arm` with `lm3s6965evb`, captures raw UART bytes, verifies eight consecutive frames with known frequency/RMS, and terminates QEMU. It fails on timeout, CRC errors, gaps or unexpected metrics. For continuous production omit `CONFIG_SC_FRAME_LIMIT`. Decode the capture with the same CLI used for native output.

```sh
west build -b qemu_cortex_m3 signalcore/firmware -d signalcore/build-zephyr-faults -- -DCONFIG_SC_FAULTS=y
python signalcore/scripts/qemu_smoke.py signalcore/build-zephyr-faults/zephyr/zephyr.elf --frames 10 --faults --capture signalcore/build/arm-faults.bin
```

Firmware configuration uses `CONFIG_SC_SAMPLE_RATE`, `CONFIG_SC_FRAME_SIZE`, `CONFIG_SC_FRAME_LIMIT`, and `CONFIG_SC_FAULTS`. Kernel ticks default to 4096/s. A sample is requested every `ceil(ticks_per_second / requested_rate)` ticks; rate must not exceed the tick rate. Actual nominal timer rate is `ticks_per_second / period_ticks`, and telemetry identifies the requested rate. Defaults use one tick per sample. Non-divisor rates have different nominal timing; source phase and frequency labels still use the requested rate. QEMU wall time and physical ADC timing are not equivalent.

## What is verified

Native release and address/undefined-behavior sanitizer tests, C-to-Python integration, an ARM firmware build, and clean/fault UART captures in QEMU. Actual results, exact tool versions and limitations: [measurements](docs/measurements.md).

Tests cover static buffer ownership under overrun, deterministic noise/clipping, DC/silence, bin-centered and mixed tones, Nyquist, FFT amplitude, RMS, cross-frame triggers, CRC check vectors, partial reads, embedded packet bytes, malformed lengths, CRC recovery, sequence gaps/duplicates/reordering/wrap, configuration rejection and fault continuation.

CI runs native validation on Linux/macOS and builds/boots ARM on Linux. A local passing test does not imply remote CI has passed; inspect the repository's Actions results.

## What the peripherals mean

- **ADC:** deterministic software source, signed Q15-like samples (`sample/32768`); not modeled ADC registers. A 1024-entry sine lookup table is initialized before the timer starts, then integer phase accumulators, integer mixing, seeded xorshift noise and saturation run per sample.
- **DMA semantics:** two statically allocated buffers and explicit `FREE → FILLING → READY → PROCESSING → FREE` ownership. This is software ping-pong buffering, not hardware DMA. When both are unavailable, drop a complete acquisition window and increment an overrun counter.
- **ARM emulation:** QEMU models the Cortex-M3, SysTick and Stellaris UART registers used by Zephyr's drivers. The emulated SoC is TI LM3S6965, not a selection of the future unknown LaunchPad.
- **RTOS:** actual Zephyr timer ISR, semaphore, spinlock, preemptible processing/telemetry threads, and a bounded message queue. Heavy DSP never runs in interrupt context. UART backpressure cannot retain an acquisition buffer: it is released before queue insertion.
- **Physical hardware:** untested. No external SPI ADC, hardware DMA, watchdog or pre-trigger capture is claimed.

Details: [architecture and porting](docs/architecture.md), [binary protocol](docs/protocol.md), [implementation record](docs/IMPLEMENTATION.md).

## Interview talking points

- Implemented a portable C11/Zephyr acquisition pipeline with explicit two-buffer ownership, timer-to-thread signaling, bounded telemetry queues and loss diagnostics; built and booted it on an emulated ARM Cortex-M3.
- Implemented DC removal, RMS, Hann-windowed radix-2 FFT and persistent rising-edge triggering; validated synthetic 256 Hz signals at a requested 4096 Hz rate and 16 Hz bin spacing.
- Built a versioned little-endian UART protocol with CRC-16 and a streaming Python decoder; automated corruption, clipping, sequence-loss and buffer-overrun recovery tests on native and emulated ARM execution.
