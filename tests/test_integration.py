import json
import math
import os
import subprocess
import unittest
from signalcore.decoder import Decoder

DEMO=os.environ.get('SIGNALCORE_DEMO','build/signalcore_demo')
class IntegrationTests(unittest.TestCase):
    def run_demo(self,*args):
        self.assertTrue(os.path.isfile(DEMO),'C telemetry demo must exist')
        p=subprocess.run([DEMO,*args],capture_output=True,check=True)
        return p,Decoder()
    def test_reference(self):
        p,d=self.run_demo('--frames','8'); frames=d.feed(p.stdout)
        self.assertEqual(len(frames),8); self.assertEqual(d.missing,0)
        for f in frames:
            self.assertAlmostEqual(f['dominant_hz'],256)
            self.assertAlmostEqual(f['rms'],math.sqrt(.125),delta=.0002)
        self.assertEqual(json.loads(p.stderr)['overruns'],0)
    def test_fault_recovery(self):
        p,d=self.run_demo('--frames','12','--faults'); frames=d.feed(p.stdout)
        self.assertGreater(d.crc_errors,0); self.assertGreater(d.missing,0)
        self.assertGreater(frames[-1]['overruns'],0); self.assertGreater(frames[-1]['clipped'],0)
        self.assertEqual(frames[-1]['sequence'],11)
    def test_config(self):
        p,d=self.run_demo('--frames','3','--rate','8192','--size','128')
        f=d.feed(p.stdout)[0];self.assertEqual(f['frame_size'],128);self.assertEqual(f['sample_rate'],8192)
        self.assertAlmostEqual(f['dominant_hz'],256)
    def test_invalid_config(self):
        for args in [('--size','255'),('--rate','0'),('--frames','-1'),('--size','65568'),('--rate','nan')]:
            p=subprocess.run([DEMO,*args],capture_output=True)
            self.assertNotEqual(p.returncode,0); self.assertFalse(p.stdout)
