"""Decode captured telemetry; optional serial input and headless plots."""
import argparse
import json
import sys
from .decoder import Decoder

def plot_frame(frame, path):
    try:
        import matplotlib
        matplotlib.use('Agg')
        import matplotlib.pyplot as plt
        import numpy as np
    except ImportError as exc:
        raise SystemExit('Plotting requires: pip install "signalcore[plot]"') from exc
    samples=np.asarray(frame['samples'],dtype=float)/32768
    n=len(samples); window=np.hanning(n)
    spectrum=np.abs(np.fft.rfft((samples-samples.mean())*window))/window.sum()
    spectrum[1:-1]*=2
    fig,axes=plt.subplots(2,1,figsize=(9,6),layout='constrained')
    axes[0].plot(np.arange(n)*1000/frame['sample_rate'],samples)
    axes[0].set(xlabel='Virtual sample time (ms)',ylabel='Normalized ADC',title=f"SignalCore frame {frame['sequence']} — {frame['dominant_hz']:g} Hz")
    axes[1].plot(np.fft.rfftfreq(n,1/frame['sample_rate']),spectrum)
    axes[1].set(xlabel='Frequency (Hz)',ylabel='Hann amplitude')
    fig.savefig(path,dpi=150);plt.close(fig)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('input',nargs='?',default='-',help='Binary file, or - for stdin')
    parser.add_argument('--serial',help='Serial port (optional pyserial dependency)')
    parser.add_argument('--baud',type=int,default=115200)
    parser.add_argument('--limit',type=int,default=0,help='Stop after N decoded frames; 0 reads to EOF')
    parser.add_argument('--plot',metavar='PNG',help='Save final waveform/spectrum without a GUI')
    args=parser.parse_args()
    if args.limit<0 or args.baud<=0:parser.error('limit must be nonnegative and baud positive')
    if args.serial:
        try:import serial
        except ImportError:parser.error('Serial input requires: pip install "signalcore[serial]"')
        stream=serial.Serial(args.serial,args.baud,timeout=1)
    else:stream=sys.stdin.buffer if args.input=='-' else open(args.input,'rb')
    decoder=Decoder();last=None;count=0
    def packets():
        while True:
            data=stream.read(566 if args.serial else 4096)
            if not data:
                if args.serial:continue
                break
            yield from decoder.feed(data)
        yield from decoder.finish()
    try:
        for frame in packets():
            last=frame;count+=1
            print(json.dumps({k:v for k,v in frame.items() if k!='samples'}))
            if args.limit and count>=args.limit:break
    except KeyboardInterrupt:
        pass
    finally:
        if stream is not sys.stdin.buffer:stream.close()
    print(json.dumps({'decoded':count,**decoder.diagnostics()}),file=sys.stderr)
    if args.plot and last:plot_frame(last,args.plot)
    return 0 if count else 1

if __name__=='__main__':raise SystemExit(main())
