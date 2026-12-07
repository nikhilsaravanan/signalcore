#!/usr/bin/env python3
"""Boot a real Cortex-M3 ELF and validate raw UART packets; kill on completion."""
import argparse
import json
import os
from pathlib import Path
import select
import subprocess
import sys
import time
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'host'))
from signalcore.decoder import Decoder

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf');p.add_argument('--qemu',default='qemu-system-arm')
    p.add_argument('--frames',type=int,default=8);p.add_argument('--faults',action='store_true')
    p.add_argument('--capture',default='build/qemu.bin');p.add_argument('--timeout',type=float,default=30)
    args=p.parse_args()
    decoder=Decoder();frames=[];raw=bytearray()
    process=subprocess.Popen([args.qemu,'-machine','lm3s6965evb','-cpu','cortex-m3',
        '-display','none','-monitor','none','-serial','stdio','-kernel',args.elf],
        stdout=subprocess.PIPE,stderr=subprocess.PIPE)
    deadline=time.monotonic()+args.timeout
    try:
        while time.monotonic()<deadline and len(frames)<args.frames:
            readable,_,_=select.select([process.stdout],[],[],min(.25,max(0,deadline-time.monotonic())))
            if readable:
                data=os.read(process.stdout.fileno(),4096)
                if not data:break
                raw.extend(data);frames.extend(decoder.feed(data))
    finally:
        process.terminate()
        try:_,errors=process.communicate(timeout=3)
        except subprocess.TimeoutExpired:
            process.kill();_,errors=process.communicate()
    Path(args.capture).parent.mkdir(parents=True,exist_ok=True)
    Path(args.capture).write_bytes(raw)
    print(errors.decode(errors='replace'),file=sys.stderr,end='')
    if len(frames)<args.frames:raise SystemExit(f'Only {len(frames)} decoded frames before timeout/exit')
    if args.faults:
        assert decoder.crc_errors>0 and decoder.missing>0
        assert frames[-1]['overruns']>0 and frames[-1]['clipped']>0
    else:
        assert decoder.crc_errors==0 and decoder.missing==0 and decoder.noise_bytes==0
        assert [f['sequence'] for f in frames]==list(range(len(frames)))
        for frame in frames:
            assert abs(frame['rms']-2**-.5*.5)<.0002
            assert frame['dominant_hz']==256 and frame['overruns']==0 and frame['clipped']==0
    print(json.dumps({'arm_frames':len(frames),'last_sequence':frames[-1]['sequence'],
        'last_rms':frames[-1]['rms'],'last_hz':frames[-1]['dominant_hz'],
        'overruns':frames[-1]['overruns'],'clipped':frames[-1]['clipped'],**decoder.diagnostics()}))

if __name__=='__main__':main()
