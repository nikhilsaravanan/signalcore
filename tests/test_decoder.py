import math
import struct
import unittest
from signalcore.decoder import Decoder, crc16

def packet(seq=0, n=32):
    payload = struct.pack('<HHIIIIffff', n, 0, (seq*n)&0xffffffff, 2, 0, 1, .353553, 1., 256., .1)
    payload += struct.pack('<'+'h'*n, *range(n))
    raw = struct.pack('<4sBBHII', b'SCOR', 1, 0, len(payload), seq, 4096)+payload
    return raw+struct.pack('<H',crc16(raw))

class DecoderTests(unittest.TestCase):
    def test_crc(self): self.assertEqual(crc16(b'123456789'),0x29b1)
    def test_partial_reads(self):
        d=Decoder(); got=[]
        for byte in packet(): got+=d.feed(bytes([byte]))
        self.assertEqual(len(got),1); self.assertEqual(got[0]['samples'],list(range(32)))
    def test_noise_crc_and_resync(self):
        bad=bytearray(packet(1)); bad[60]^=0x80
        d=Decoder(); got=d.feed(b'noise'+packet(0)+bad+packet(2))
        self.assertEqual([p['sequence'] for p in got],[0,2])
        self.assertEqual(d.crc_errors,1); self.assertEqual(d.missing,1)
    def test_invalid_length_version_shape(self):
        d=Decoder(); bad=bytearray(packet()); bad[6:8]=b'\xff\xff'
        wrong=bytearray(packet()); wrong[4]=99
        self.assertEqual(len(d.feed(bad+wrong+packet())),1)
        self.assertGreaterEqual(d.invalid_headers,2)
    def test_plausible_corrupt_length_cannot_hide_next(self):
        bad=bytearray(packet()); bad[6:8]=struct.pack('<H',548)
        d=Decoder(); self.assertEqual(len(d.feed(bad+packet(1))),1)
    def test_nested_packet_preserves_chunk_invariance(self):
        outer=bytearray(packet(7,256)); inner=packet(123)
        outer[52:52+len(inner)]=inner
        outer[-2:]=struct.pack('<H',crc16(outer[:-2]))
        for split in range(1,len(outer)):
            d=Decoder(); got=d.feed(outer[:split])+d.feed(outer[split:])
            self.assertEqual([p['sequence'] for p in got],[7],f'split={split}')
    def test_eof_recovers_corrupt_coherent_length(self):
        bad=bytearray(packet());bad[6:8]=struct.pack('<H',548);bad[16:18]=struct.pack('<H',256)
        d=Decoder(); got=d.feed(bad+packet(1)); got+=d.finish()
        self.assertEqual([p['sequence'] for p in got],[1])
    def test_wrap_duplicates_reordering(self):
        d=Decoder(); d.feed(packet(0xffffffff)+packet(0)+packet(0)+packet(0xffffffff)+packet(2))
        self.assertEqual(d.missing,1); self.assertEqual(d.duplicates,1); self.assertEqual(d.out_of_order,1)
    def test_bounded_noise(self):
        d=Decoder(); d.feed(b'x'*1000000); self.assertLessEqual(len(d.buffer),566)
    def test_reserved_and_nonfinite_rejected(self):
        for offset, value in [(18,b'\x01\x00'),(36,struct.pack('<f',math.nan))]:
            bad=bytearray(packet()); bad[offset:offset+len(value)]=value
            bad[-2:]=struct.pack('<H',crc16(bad[:-2]))
            d=Decoder(); self.assertEqual([p['sequence'] for p in d.feed(bad+packet(1))],[1])

if __name__=='__main__': unittest.main()
