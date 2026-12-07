# Validation record — 2026-12-07

These results were executed on the implementation machine, not inferred from source or invented for a resume. Remote CI status is separate.

## Environment

macOS 26.7.3, arm64; AppleClang 21.0.0.21000101; Python 3.13.5; CMake 3.31.6; Ninja 1.11.1.4; west 1.3.0. ARM compiler: Zephyr GCC 12.2.0 in SDK 0.17.2. Zephyr 4.2.0 commit `413b789deb391d3a37d06b463288a5fe765ee57e`. QEMU 11.1.4. Optional plot tested using Matplotlib 3.10.3 and NumPy 2.2.6, noninteractive Agg backend.

Build tools, SDK and Zephyr sources were downloaded during implementation. Initial network-restricted authentication checks failed; with authorized network access GitHub authenticated successfully. A Homebrew certificate metadata error interrupted QEMU dependency installation; the QEMU binary and runtime dependencies were installed and actual boot succeeded. This environment issue did not require source workarounds. No hardware was attached.

## Tests and observed output

Release build and sanitizer build both passed two CTest targets:

```text
Start 1: core   Passed
Start 2: python Passed
100% tests passed, 0 tests failed out of 2
```

Within those targets: **6 C test groups and 14 Python tests**. C groups cover ownership/overrun, source/config/clipping, DSP reference signals, Nyquist at every supported size, trigger boundaries and CRC/serialization. Python tests comprise 10 decoder cases and 4 C-to-Python integration cases. The nested-packet regression exercises all 565 split positions of a valid 566-byte packet.

Release commands:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Sanitizer commands:

```sh
cmake -S . -B build-sanitize -DCMAKE_BUILD_TYPE=Debug -DSIGNALCORE_SANITIZE=ON
cmake --build build-sanitize --parallel
ctest --test-dir build-sanitize --output-on-failure
```

Known waveform: requested 4096 Hz, 256 samples, 0.5 peak 256 Hz sine with 0.1 DC. Expected AC RMS = 0.5/sqrt(2) = 0.35355339. C and ARM packets report **0.35353413** (absolute error 0.00001926) and exactly **256 Hz**, within 0.0002 RMS tolerance. Peak-to-peak = 0.99993896. Bin width = 16 Hz. The first frame reports 15 triggers because it begins above threshold; subsequent continuous frames report 16.

## Native CPU timing and storage

Command: `./build/signalcore_demo --frames 10000 > capture.bin` (Release). [Raw JSON](evidence/native-benchmark.json).

| Quantity | Observed |
|---|---:|
| Processed frames | 10,000 |
| Acquisition overruns | 0 |
| Requested sample rate | 4,096 Hz |
| Samples/frame | 256 |
| Virtual frame duration | 62.5 ms |
| Mean DSP CPU time/frame | 3.024 µs |
| Maximum observed DSP CPU time/frame | 6.000 µs |
| `sizeof(sc_pool)` | 1,076 bytes |
| `sizeof(sc_source)` including sine table | 2,084 bytes |
| `sizeof(sc_metrics)` including spectrum | 536 bytes |
| Maximum packet length | 566 bytes |

The demo measures `clock()` CPU time around analysis only, excluding acquisition, serialization and UART. Timer granularity and instrumentation affect these short measurements; no benchmark baseline or statistical real-time guarantee is asserted. Native acquisition runs as fast as possible in virtual time. Zero overruns in sequential native execution is not evidence of schedulability. Source/pool byte counts are compiler ABI-specific; they are not the full executable/stack footprint.

## ARM build and boot

Both the normal and fault Zephyr firmware were **compiled, linked and booted** on QEMU's `lm3s6965evb` Cortex-M3. The smoke script captured raw UART output and decoded it using the production Python decoder.

| Build | Flash used | RAM used |
|---|---:|---:|
| Clean, transmit limit 8 | 30,188 bytes / 256 KiB | 21,216 bytes / 64 KiB |
| Fault injection, continuous | 30,036 bytes / 256 KiB | 21,216 bytes / 64 KiB |

These are link-map region totals, including statically reserved stacks and queue storage. Runtime stack high-water marks and target DSP cycle latency were not measured. Flash varies by configuration because constant-condition code is eliminated.

Clean smoke result ([raw JSON](evidence/arm-clean.json)):

```json
{"arm_frames":8,"last_sequence":7,"last_rms":0.35353413224220276,"last_hz":256.0,"overruns":0,"clipped":0,"crc_errors":0,"missing":0,"noise_bytes":0}
```

Fault smoke result ([raw JSON](evidence/arm-faults.json)):

```json
{"arm_frames":10,"last_sequence":15,"overruns":4,"clipped":128,"crc_errors":1,"missing":6}
```

The four dropped acquisition windows plus one corrupted packet plus one deliberately omitted packet account for the six missing IDs. Ten valid decoded frames ending at sequence 15 prove continuation after faults. The final clipped frame's RMS is 0.8196572 and is intentionally not compared with the unclipped reference. Overrun totals can vary with emulator scheduling; the automated smoke assertions use nonzero loss and recovery rather than fixing this observed count.

Native fault capture independently produced 2 overruns, 9 emitted packets, 8 valid decoded packets, 1 CRC error and 4 missing IDs, ending at sequence 11. [Decoder diagnostics](evidence/native-fault-decoder.json).

## Review findings and fixes

A separate read-only reviewer inspected the core, firmware, decoder and tests. It found two important defects that were reproduced in failing tests before correction:

1. A CRC-valid packet embedded in waveform bytes could replace a legitimate incomplete outer packet depending on read split. Normal streaming now waits for the bounded outer candidate. An explicit EOF `finish()` handles truncated candidate recovery. The test verifies every split position.
2. Nyquist Hann leakage combined with one-sided amplitude scaling could select the penultimate bin. Dominant frequency now ranks raw FFT magnitudes independently of plotted amplitude scaling. The test verifies Nyquist at N=32,64,128,256.

The review's minor integer printf portability issue was also corrected using `PRIu32`. C formatting is consistent via the included clang-format configuration. No important review finding remains open.

## Limits and honest interpretation

The requested sample rate is metadata and a synthesis parameter, not a measured physical guarantee. Native timing is virtual; Zephyr uses a periodic kernel timer (one nominal tick/sample at defaults); QEMU execution exercises real RTOS code against emulated SysTick/UART registers. No physical ADC, physical DMA, SPI, watchdog, real hardware timing, sustained hardware serial throughput, external timing trace or hard real-time deadline was verified. The two acquisition buffers implement software DMA-style ownership only.

Zephyr's `telemetry_drops` and `dsp_max_cycles` are debugger-visible counters, not fields in v1 packets. Sequence gaps expose loss without fully attributing it. Errors on an unready UART result in no binary output, detected by smoke timeout. Real hardware bring-up needs a separate diagnostic transport.

Initial remote CI: Linux native sanitizer/tests/demo passed. The first ARM setup failed before compilation because the manifest's nested directory placed `.west` below the command working directory. The manifest was moved to the repository root, and west initialization/import resolution were checked locally. GitHub rejected the old `macos-14` runner label before execution; CI now uses supported `macos-15`. Current results are available in Actions.
