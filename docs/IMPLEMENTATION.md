# SignalCore implementation plan

Spec: SPEC.md, supplied by the user. Execution is authorized immediately; architectural questions are delegated to the implementer.

Architecture: portable C11 library with bounded storage, deterministic ADC HAL, explicit two-buffer ownership, radix-2 FFT, persistent Schmitt trigger and versioned CRC-protected telemetry. Native simulation uses virtual sample time; Zephyr uses a timer ISR, processing thread and bounded telemetry queue. No hardware DMA claim. Host decoder uses Python standard library; plotting/serial are optional.

1. Acquisition: define source/pool APIs in include/signalcore; write tests for deterministic source, clipping, frame ownership and overrun; observe failure; implement core/acquisition.c; run C suite.
2. DSP: write reference tests for silence, DC, sine, mixed tones, Hann normalization and cross-frame trigger; observe failure; implement core/dsp.c; run suite.
3. Protocol: C vector tests and Python streaming tests for partial/noisy/corrupt/invalid-length streams, gaps, duplicates and wrap; observe failure; implement core/protocol.c and host decoder; verify shared C-generated frames.
4. Integration: native CLI with fault injection and benchmarks; end-to-end tests; Zephyr timer/threads/UART app; attempt board build and boot against pinned Zephyr.
5. Delivery: CI, demo script, protocol/porting/measurement docs, clean build/test, independent code review, coherent commits, authorized GitHub creation if credentials work.

Review focus: invalid frame sizes/rates; a consumer holding a buffer over many producer frames; corrupt plausible packet lengths blocking recovery; sequence wrap and duplicate handling; UART backpressure cannot retain acquisition buffers indefinitely.

Progress and actual verification results are recorded in measurements.md.
