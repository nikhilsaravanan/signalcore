# SignalCore telemetry v1

All multi-byte fields are little-endian; floats are IEEE-754 binary32. C writes bytes explicitly, never sends a compiler struct. Maximum packet size is 566 bytes, minimum 118. No text shares the binary UART/stdout transport.

| Offset | Type | Meaning |
|---:|---|---|
| 0 | 4 bytes | ASCII `SCOR` magic |
| 4 | u8 | Version = 1 |
| 5 | u8 | Flags = 0 |
| 6 | u16 | Payload bytes = 36 + 2N; excludes 16-byte header and CRC |
| 8 | u32 | Acquisition frame sequence, wraps modulo 2^32 |
| 12 | u32 | Requested sample rate in Hz |
| 16 | u16 | N = 32, 64, 128, or 256 |
| 18 | u16 | Reserved = 0 |
| 20 | u32 | First sample index, wraps modulo 2^32 |
| 24 | u32 | Cumulative acquisition frame overruns (snapshot) |
| 28 | u32 | Number of clipped samples in this frame |
| 32 | u32 | Rising trigger count for this frame |
| 36 | f32 | RMS after DC removal, normalized full scale |
| 40 | f32 | Peak-to-peak of raw samples, normalized |
| 44 | f32 | Dominant non-DC FFT bin in Hz; 0 for silence/DC |
| 48 | f32 | Raw sample mean, normalized |
| 52 | N × i16 | Raw signed ADC samples |
| 52+2N | u16 | CRC-16/CCITT-FALSE over header and payload |

CRC polynomial 0x1021, initial value 0xFFFF, no reflection, final XOR 0; ASCII `123456789` gives 0x29B1. Little-endian CRC trailer. The C test verifies this vector independently of Python's `binascii.crc_hqx` implementation; integration tests decode C-generated packets in Python.

Parser: scan for magic, validate version/flags/size/rate/count relation, wait for the bounded payload, verify CRC and semantic fields. On rejection advance one byte and scan again. Normal streaming waits for a complete candidate (at most 566 bytes) before rejection, so packet-like bytes inside valid samples never change decoding with read chunk boundaries. At EOF, `finish()` discards incomplete candidates and rescans for later complete packets; a live serial stream can otherwise wait up to the maximum frame length after a corrupt coherent size/count pair. The parser retains at most one incomplete packet between calls and processes large inputs in bounded chunks. As with any delimiter protocol with a 16-bit checksum, an accidental nested valid packet is theoretically possible; this transport provides corruption detection, not authentication.

Sequence accounting: forward deltas below 2^31 count missing IDs; zero delta counts a duplicate; backward deltas count out-of-order packets without moving the high-water sequence. Wrap from 0xFFFFFFFF to 0 is continuous. All valid packets remain visible to the caller, including duplicates. Gaps may represent acquisition loss, telemetry queue drops, fault injection, or transport loss; sequence alone cannot identify the cause.

At defaults each 566-byte packet represents 62.5 ms of virtual signal time: 9,056 bytes/s, or 90,560 bit/s with UART 8N1 framing, within nominal 115200 baud. Smaller frames increase overhead per sample. No claim of physical UART throughput is made from QEMU.
