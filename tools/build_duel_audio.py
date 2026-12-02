"""Embed the four offline Mandarin cues. Sources are 16 kHz mono PCM WAVs."""
from pathlib import Path
import argparse, struct, wave, importlib.util

ROOT=Path(__file__).resolve().parents[1]
SOURCE=ROOT/'assets/source/audio'
spec=importlib.util.spec_from_file_location('ima',SOURCE/'boot/adpcm_codec-reference.py')
ima=importlib.util.module_from_spec(spec)
spec.loader.exec_module(ima)
def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check',action='store_true')
    parser.add_argument('--preview',type=Path)
    args=parser.parse_args()
    arrays=[];sizes=[];preview=[]
    for i,name in enumerate(['three','two','one','go']):
        with wave.open(str(SOURCE/'duel'/(name+'.wav')),'rb') as file:
            assert (file.getframerate(),file.getnchannels(),file.getsampwidth())==(16000,1,2)
            pcm=[v[0] for v in struct.iter_unpack('<h',file.readframes(file.getnframes()))]
        assert 2000<len(pcm)<15000 and max(map(abs,pcm[:320]))>250
        if name=="go":assert max(map(abs,pcm[:320]))>5000
        sizes.append(len(pcm));data=ima.encode(pcm)
        decoded=ima.decode(data)[:len(pcm)]
        assert 11000<max(map(abs,decoded))<26000
        preview.extend(decoded+[0]*(16000-len(pcm)))
        lines=[','.join(map(str,data[j:j+22])) for j in range(0,len(data),22)]
        arrays.append('static const uint8_t clip%d[]={\n'%i+',\n'.join(lines)+'\n};')
    source='#include <stdint.h>\n'+'\n'.join(arrays)+'\nconst uint8_t *const p_duel_clip[4]={clip0,clip1,clip2,clip3};\nconst unsigned p_duel_clip_samples[4]={'+','.join(map(str,sizes))+'};\n'
    out=ROOT/'main/passport_cues_data.c'
    if args.check:
        assert out.read_text()==source
    else:out.write_text(source)
    if args.preview:
        with wave.open(str(args.preview),'wb') as wav:
            wav.setparams((1,2,16000,0,'NONE',''));wav.writeframes(struct.pack('<%dh'%len(preview),*preview))
    print('Verified Mandarin clips in order, samples:',sizes)
if __name__=='__main__':main()
