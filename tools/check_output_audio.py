"""Quantify immutable music/chime and bounded local output gain; optional host WAVs.

WAVs model the configured codec's95% register(+1dB), not an acoustic recording.
Worker tests separately verify these gain ratios at the real bsp_audio_write boundary.
"""
from pathlib import Path
import argparse, hashlib, importlib.util, json, math, struct, subprocess, tempfile, wave
import sys
sys.dont_write_bytecode=True
ROOT=Path(__file__).resolve().parents[1]
def stats(values):
 peak=max(map(abs,values));rms=math.sqrt(sum(v*v for v in values)/len(values))
 return {'samples':len(values),'peak':peak,'peak_dbfs':round(20*math.log10(peak/32768),3),
         'rms_dbfs':round(20*math.log10(rms/32768),3),
         'pcm_sha256':hashlib.sha256(struct.pack('<'+'h'*len(values),*values)).hexdigest()}
def main():
 parser=argparse.ArgumentParser();parser.add_argument('--wav-dir',type=Path);args=parser.parse_args()
 spec=importlib.util.spec_from_file_location('boot_adpcm',ROOT/'assets/source/audio/boot/adpcm_codec-reference.py')
 codec=importlib.util.module_from_spec(spec);spec.loader.exec_module(codec)
 boot=codec.decode((ROOT/'assets/source/audio/boot/startup_magicbox.adpcm').read_bytes())
 with tempfile.TemporaryDirectory(prefix='passport-chime-') as directory:
  executable=Path(directory)/'decode';pcm=Path(directory)/'decoded.pcm'
  subprocess.run(['cc','-std=c11','-I',str(ROOT/'main'),str(ROOT/'host_test/test_chime.c'),
                  str(ROOT/'main/passport_chime.c'),str(ROOT/'main/passport_chime_data.c'),
                  '-o',str(executable)],check=True)
  subprocess.run([str(executable),str(pcm)],check=True,stdout=subprocess.DEVNULL)
  decoded=pcm.read_bytes()
 assert hashlib.sha256(decoded).hexdigest()=='a61f7d1c8a31eb899aaf409937d512d37940131e08fc01d92d6e7d00fb51a819'
 assert decoded==(ROOT/'assets/audio/chime.pcm').read_bytes()
 with wave.open(str(ROOT/'assets/audio/pomodoro-chime.wav'),'rb') as original:
  assert decoded==original.readframes(original.getnframes())
 bell=struct.unpack('<22400h',decoded)
 report={}
 for name,source,denominator,expected in [('boot',boot,5,21380),('pomodoro',bell,2,21528)]:
  output=[int(v*7/denominator) for v in source];assert max(map(abs,output))==expected
  original=stats(source);level=stats(output);assert level['peak_dbfs']+3.5<0
  report[name]={'source':original,'output_i2s':level,'gain':7/denominator,
       'duration_ms':len(output)/16,'codec95_reg32':'0xC1','codec95_dac_db':1,
       'codec100_dac_db':3.5,'codec100_peak_headroom_db':round(-level['peak_dbfs']-3.5,3),
       '95_vs_old50_rms_db':round(level['rms_dbfs']+1-(original['rms_dbfs']-21.5),3)}
  if args.wav_dir:
   args.wav_dir.mkdir(parents=True,exist_ok=True)
   for label,pcm in [('source',source),('95-predicted', [round(v*10**(1/20)) for v in output])]:
    with wave.open(str(args.wav_dir/(name+'-'+label+'.wav')),'wb') as w:
     w.setparams((1,2,16000,0,'NONE','not compressed'));w.writeframes(struct.pack('<'+'h'*len(pcm),*pcm))
 print(json.dumps(report,indent=2))
if __name__=='__main__':main()
