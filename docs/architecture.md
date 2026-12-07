# Architecture, math and porting

## Ownership and synchronization

`sc_pool` contains exactly two arrays of 256 signed 16-bit samples. Active frame size may be smaller. No allocation occurs in acquisition. On the first sample of each window, the producer claims a FREE buffer; if none exists, it drops that entire window even if a buffer becomes free mid-window. Each dropped window increments overruns once, advances sequence once, and advances the sample index normally. A READY or PROCESSING frame is never reused. Consumer selection uses unsigned age relative to the current sequence so ordering survives wraparound.

The portable library deliberately does not implement locking. Its caller serializes all pool operations. Zephyr wraps push, take, release, and overrun snapshots in one spinlock; its release/acquire semantics make samples visible across ISR/thread boundaries. DSP reads a PROCESSING frame outside the lock while the producer writes only a separate FILLING frame. A binary semaphore coalesces notifications; the processing thread drains READY frames and blocks only when no frame remains. A signal arriving between the empty check and wait remains pending.

The timer callback synthesizes one sample using integer operations, pushes it, and gives the ISR-safe semaphore when a frame completes. Sine-table generation occurs before timer start. Processing priority 3 runs FFT/trigger/serialization on an 8192-byte stack. Telemetry priority 5 drains a four-packet queue and polls the UART on a 2048-byte stack. Main has 2048 bytes; the workqueue has 1024 bytes. Queue insertion never blocks. A full queue increments debugger-visible `telemetry_drops`; gaps reveal transport loss, while packet `overruns` reports acquisition loss. `dsp_max_cycles` is also debugger-visible; no measured cycle result is claimed without reading it.

Processing resets trigger arming when sample indices reveal a gap, preventing a fabricated crossing over missing samples. Normal frame boundaries preserve arming. Packet transmission never holds pool ownership or a spinlock. Text logging, console, printk and boot banner are disabled. A fatal fault therefore has no readable UART log; the smoke timeout is the external failure signal.

## Signal and DSP definitions

- Normalized value = signed sample / 32768, range [-1, 1 - 1/32768]. The synthetic source uses a 1024-point signed sine table scaled to 32767, integer mixer terms rounded/truncated during synthesis, and saturates values outside signed 16-bit range. `clipped` counts source saturation, not merely samples equal to a rail. LUT phase quantization is up to one table step for non-grid tones; defaults hit exact table phases. This is a software ADC model, not a hardware ENOB specification.
- Source configuration supports two frequencies below requested Nyquist, amplitudes and DC up to absolute 4 full scale, nonnegative noise up to 4 full scale. Noise is uniform, deterministic xorshift32 with seed; seed 0 maps to 1. Frequency phase increments truncate to 32-bit DDS steps. These bounds protect integer conversion/mixing.
- DC = arithmetic raw mean / 32768. AC RMS = sqrt(mean((normalized sample - DC)^2)). Peak-to-peak uses raw max minus raw min. Double precision accumulates energy; storage/FFT are float. No heap is used.
- Symmetric Hann window: `0.5 - 0.5*cos(2*pi*i/(N-1))`. Iterative radix-2 FFT is unnormalized. One-sided amplitude spectrum divides magnitude by sum(window); doubles interior bins, but not DC/Nyquist. This recovers peak amplitude for a bin-centered isolated sine. Dominant frequency selects the largest raw non-DC FFT magnitude, independent of display scaling; reports the bin center, with no interpolation. At DC/silence it is 0. At defaults spacing is 4096/256 = 16 Hz. Window leakage and off-bin amplitude attenuation are expected. Raw magnitude ranking near Nyquist is not identical to peak-amplitude ranking between a Nyquist cosine and an interior sine.
- Trigger starts unarmed. A sample strictly below `threshold - hysteresis` arms it; a subsequent sample >= threshold fires once and disarms. Hysteresis is a nonnegative raw sample count. Starting above threshold does not fabricate an edge. No pre-trigger capture is included.
- Reference tolerances: expected RMS within 0.0002 normalized full scale, Hann amplitude within 0.001, and exact expected bin for bin-centered tones. Tolerances include LUT scaling and integer quantization, not a claim about physical noise.

## Faults

Native `--faults` defers consumption over the first four windows, corrupts sequence 4, drops sequence 6, and increases amplitude to 1.4 from window 8. At 12 windows, expected acquisition overruns = 2; emitted packets = 9, valid decoded = 8; missing = 4 includes acquisition and telemetry faults. Final sequence 11 proves continuation.

Zephyr `CONFIG_SC_FAULTS=y` uses amplitude 1.4, sleeps the processing thread 250 ms after the first ready frame (forcing overrun), corrupts sequence 6 and drops sequence 8. These are actual scheduler/timer/UART tests in QEMU, not native sequential scheduling tests. Exact overrun counts may vary with emulator scheduling; smoke checks require nonzero overrun, clipping, CRC rejection and missing sequences, then continued valid frames.

## Port to the eventual TI LaunchPad

First identify the exact board/MCU and check Zephyr support. Do not reuse the emulated LM3S board configuration as if it matched the physical board. Keep the core and packet layout unchanged. Replace `sc_source_next` with a board-specific signed-sample HAL, configure analog reference/gain and conversion to signed normalized samples, and define sample-clock behavior.

For an actual ADC/DMA port, adapt completion callbacks to ownership transitions. Set up physical ping-pong descriptors, cache maintenance where needed, interrupt priorities and board-specific overrun flags; never point DMA at a READY/PROCESSING buffer. Validate DMA coherency and ordering on the target. Move sampling clock generation into a peripheral timer/ADC trigger when supported. Budget processing, UART and interrupt latency with target cycle counters and hardware captures. Route logging to a separate UART/RTT transport. Only after those tests should the README claim a real ADC, physical DMA, sustained physical throughput or hard real-time deadlines.

Reference: the official [QEMU Cortex-M3 board documentation](https://docs.zephyrproject.org/4.2.0/boards/qemu/cortex_m3/doc/index.html), and the pinned Zephyr sources for timer/semaphore/spinlock/UART APIs. No Renode model was needed for this MVP.
