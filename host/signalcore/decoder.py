"""Bounded streaming parser for SignalCore v1 (no third party dependencies)."""
import binascii
import math
import struct

MAGIC = b'SCOR'
MAX_PACKET = 566
HEADER = struct.Struct('<4sBBHII')
PAYLOAD = struct.Struct('<HHIIIIffff')

def crc16(data):
    return binascii.crc_hqx(data, 0xffff)

class Decoder:
    def __init__(self):
        self.buffer = bytearray()
        self.crc_errors = self.invalid_headers = self.missing = 0
        self.duplicates = self.out_of_order = self.noise_bytes = 0
        self.last_sequence = None

    def feed(self, data):
        packets = []
        # Never retain a caller-sized input in the parser's working buffer.
        for offset in range(0, len(data), MAX_PACKET):
            self.buffer.extend(data[offset:offset+MAX_PACKET])
            packets.extend(self._parse())
        return packets

    def _parse(self):
        packets = []
        while True:
            start = self.buffer.find(MAGIC)
            if start < 0:
                discard = max(0, len(self.buffer)-3)
                self.noise_bytes += discard
                del self.buffer[:discard]
                break
            if start:
                self.noise_bytes += start
                del self.buffer[:start]
            if len(self.buffer) < 18:
                break
            _, version, flags, length, sequence, rate = HEADER.unpack_from(self.buffer)
            n = struct.unpack_from('<H', self.buffer, 16)[0]
            if (version != 1 or flags != 0 or n not in (32,64,128,256)
                    or length != 36+2*n or not 0 < rate <= 1000000):
                self.invalid_headers += 1
                del self.buffer[0]
                continue
            total = HEADER.size+length+2
            if len(self.buffer) < total:
                # A corrupt count/length pair must not block a complete later packet.
                recovered = False
                pos = self.buffer.find(MAGIC, 4)
                while pos >= 0:
                    if len(self.buffer)-pos >= 18:
                        _, v, f, size, _, r = HEADER.unpack_from(self.buffer, pos)
                        count = struct.unpack_from('<H', self.buffer, pos+16)[0]
                        end = pos+16+size+2
                        if (v == 1 and f == 0 and count in (32,64,128,256)
                                and size == 36+2*count and 0 < r <= 1000000
                                and end <= len(self.buffer)
                                and crc16(self.buffer[pos:end-2]) == struct.unpack_from('<H',self.buffer,end-2)[0]):
                            self.invalid_headers += 1
                            del self.buffer[:pos]
                            recovered = True
                            break
                    pos = self.buffer.find(MAGIC, pos+1)
                if recovered:
                    continue
                break
            if crc16(self.buffer[:total-2]) != struct.unpack_from('<H',self.buffer,total-2)[0]:
                self.crc_errors += 1
                del self.buffer[0]
                continue
            count, reserved, first, overruns, clipped, triggers, rms, p2p, hz, dc = PAYLOAD.unpack_from(self.buffer,16)
            if reserved or clipped > count or triggers > count or not all(map(math.isfinite,(rms,p2p,hz,dc))) or rms < 0 or p2p < 0 or not 0 <= hz <= rate/2:
                self.invalid_headers += 1
                del self.buffer[0]
                continue
            packets.append(dict(sequence=sequence, sample_rate=rate, frame_size=count,
                                first_sample=first, overruns=overruns, clipped=clipped,
                                triggers=triggers, rms=rms, peak_to_peak=p2p,
                                dominant_hz=hz, dc=dc,
                                samples=list(struct.unpack_from('<'+'h'*count,self.buffer,52))))
            if self.last_sequence is None:
                self.last_sequence = sequence
            else:
                delta = (sequence-self.last_sequence) & 0xffffffff
                if delta == 0:
                    self.duplicates += 1
                elif delta < 0x80000000:
                    self.missing += delta-1
                    self.last_sequence = sequence
                else:
                    self.out_of_order += 1
            del self.buffer[:total]
        return packets

    def diagnostics(self):
        return {name: getattr(self, name) for name in ('crc_errors','invalid_headers','missing','duplicates','out_of_order','noise_bytes')} | {'trailing_bytes': len(self.buffer)}
