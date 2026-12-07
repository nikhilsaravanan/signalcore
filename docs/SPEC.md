# SignalCore — Codex implementation handoff

## Objective
Build a working, resume-ready embedded data acquisition and digital signal processing system in one development day. The developer is a UT Austin ECE student applying to Analog Devices' Embedded Software Engineer Intern role (R269548). Emphasize C firmware, RTOS concurrency, peripheral interfaces, ARM emulation, DSP, fault handling and automated validation. Avoid a generic web dashboard. No physical hardware is available today; a TI LaunchPad is available later, but its exact model is unknown.

## Instructions to Codex
Act as the implementation agent, not just a planning assistant. Inspect the current workspace and available toolchains, create the project in a dedicated repository named `signalcore` (if an existing repo is supplied, use it instead), implement incrementally, run tests, and document actual results. Use the user's authorized GitHub connection if available; do not assume credentials or push to an unrelated repo. If repository creation or push is unavailable, leave a local git repository ready for publishing. Do not claim that hardware, emulation, or benchmarks worked unless actually verified. Prefer a completed smaller MVP over an unfinished ambitious system.

## Architecture
```
Synthetic signal / virtual peripheral
         |
Timer-driven ADC acquisition (HAL)
         |
DMA-style ping-pong sample buffers
         |
RTOS acquisition -> processing -> telemetry
         |             |             |
    overrun count   RMS/FFT       UART packets
                   trigger        CRC-16
                                     |
                             Python host decoder
```

Use C11 for firmware, Zephyr RTOS, CMake/west, ARM Cortex-M, QEMU or Renode, Python 3 for host-side testing and plotting, GitHub Actions for CI. Start with Zephyr's `qemu_cortex_m3` target if supported by the installed SDK/version; check official docs and board list first. Renode is optional if peripheral fidelity is useful and the selected board has verified support. Clearly distinguish actual modeled registers, software ADC emulation, and simulated DMA semantics. Do not call a timer callback or memory copy real hardware DMA. Keep the HAL portable for eventual TI LaunchPad support; do not select a specific TI board without its model.

## MVP requirements
- Configurable acquisition sample rate (default 4096 Hz) and frame size (default 256 samples); sample rate represents the requested rate, not a measured guarantee. If timer resolution cannot support it reliably, use virtual time or a supported rate and document the distinction.
- Deterministic synthetic ADC source: sine waves, DC offset, optional noise and clipping. Signed 16-bit normalized samples; document scaling and quantization.
- Two statically allocated sample buffers, explicit ownership states (FREE, FILLING, READY, PROCESSING), no overwriting a buffer held by the consumer. Count and report overruns; no heap allocations in the acquisition hot path.
- Timer-driven producer and RTOS processing/telemetry consumers; use ISR-safe signaling, keep heavy DSP outside interrupt context, and document synchronization and memory ownership. If native simulation is used initially, label its scheduling behavior accurately.
- DSP: DC removal, RMS, peak-to-peak, Hann window, radix-2 FFT or an appropriate supported DSP library, dominant frequency. Document FFT normalization and bin resolution (16 Hz at defaults). Verify against reference signals.
- Rising-edge trigger with threshold and optional hysteresis; preserve crossing across frame boundaries. Pre-trigger capture is stretch scope.
- Binary UART telemetry with explicit little-endian serialization, protocol version, sequence, payload length, sample rate, diagnostics and CRC-16/CCITT-FALSE. Define a max frame length and resynchronization behavior. Keep text logs off the binary channel, or use a separate transport. Python decoder must handle partial reads, noise, invalid lengths, CRC errors and missing sequence IDs.
- Fault injection: acquisition overrun, corrupted packet, dropped sequence, clipped input; counters and graceful continuation. Watchdog and external SPI ADC driver are stretch goals, not mandatory for MVP.
- Host CLI reads captured binary telemetry from file/stdin or optional serial port, prints metrics and optionally saves a waveform/spectrum plot. Ensure it works without a GUI.

## Suggested repository structure
```
signalcore/
  README.md
  LICENSE
  CMakeLists.txt            # portable host tests/build
  core/                     # portable acquisition, DSP, protocol
  include/signalcore/       # public interfaces
  firmware/                 # Zephyr app: CMakeLists.txt, prj.conf, src/
  host/                     # Python decoder, CLI, optional plot
  tests/                    # C and Python unit/integration tests
  docs/                     # architecture, protocol, measurements
  .github/workflows/ci.yml
  .gitignore
```
Adjust structure when needed to follow Zephyr conventions. Pin dependencies and document exact versions actually used.

## Implementation order
1. Inspect environment (`git status`, compilers, CMake, Python, west, Zephyr SDK, QEMU/Renode); initialize repo if needed. Establish portable C build and basic tests first.
2. Implement synthetic ADC and static ping-pong buffer ownership; test full/empty, producer/consumer sequencing and deliberate overrun.
3. Implement DSP and trigger; test 256 Hz bin-centered sine at 4096 Hz sampling, mixed tones, DC, silence, clipping, trigger across boundaries. Use tolerances and explain them.
4. Implement binary protocol and Python decoder; share test vectors across C and Python. Verify CRC check vector `123456789` -> `0x29B1` and corruption/resync cases.
5. Integrate Zephyr threads/timer and emulated ARM target; attempt actual build and boot. Capture output and decode on host. If SDK/emulator installation is blocked, keep native executable and reproducible Zephyr instructions, report blocker explicitly.
6. Add CI, README, reproducible demo commands, architecture diagram (Mermaid is fine), sample output, and measured performance report. Commit coherent changes. Publish only through authorized GitHub access.

## Acceptance criteria
- Clean checkout builds and runs host tests with documented commands.
- At least one end-to-end demo produces binary frames from C and validates them in Python.
- Synthetic known-frequency test resolves expected dominant bin; RMS agrees with reference within documented tolerance.
- Overrun cannot silently overwrite consumer-owned samples; corrupt packet rejected and next valid packet recovered.
- ARM/Zephyr build and emulation smoke test attempted and status recorded honestly; if unavailable, separate unverified target from verified host implementation.
- Record test counts, sample rate configuration, frame duration, frame processing latency and memory footprint where measurable. Label host timing, virtual time and real hardware timing distinctly. Do not invent performance numbers or claim hard real-time guarantees.
- README explains exactly which peripherals are modeled versus actually implemented and how to port to hardware.

## Scope controls
No frontend, cloud backend, custom PCB, full oscilloscope UI, hardware procurement or excessive infrastructure today. Add external SPI ADC, hardware DMA, GPIO trigger, watchdog or Renode custom peripheral model only after the MVP is verified. Keep firmware understandable enough for the user to explain in an interview.

## Final deliverables
Working source, tests and CI configuration; repository URL if published; exact demo commands; actual test output and known limitations; 2–3 concise technical resume bullets reflecting completed and verified work only. Prefer concrete technical language over generic phrases like “building systems at scale.”

Start implementing now. Make reasonable decisions independently, asking only when access, destructive changes, or genuinely essential missing information prevents progress.
