"""Reproduce the reference's whole-wordmark A4 mask, without a PNG decoder at boot."""
from pathlib import Path
import argparse, hashlib, json, re
from PIL import Image
import sys
sys.dont_write_bytecode=True
ROOT=Path(__file__).resolve().parents[1]
def main():
 p=argparse.ArgumentParser();p.add_argument('--check',action='store_true');args=p.parse_args()
 source=ROOT/'assets/art/boot-and-dodge/folotoy-logo-source.png'
 assert hashlib.sha256(source.read_bytes()).hexdigest()=='d0d687e56f286300f75b05cf49ea9947b574b86aca5b6362e4e1eff09d97c2a9'
 alpha=Image.open(source).convert('RGBA').getchannel('A').resize((144,31),Image.Resampling.LANCZOS)
 values=[max(0,min(15,round(v/17))) for v in alpha.tobytes()]
 mask=bytes((values[i]<<4)|values[i+1] for i in range(0,len(values),2));assert len(mask)==2232
 reference=ROOT/'assets/source/boot-reference-v061/boot_logo.inc'
 pinned=json.loads((reference.parent/'provenance.json').read_text())
 assert hashlib.sha256(reference.read_bytes()).hexdigest()==pinned['files']['components/ui/presentation/src/boot_logo.inc']['sha256']
 upstream=bytes(map(int,re.findall(r'\d+',reference.read_text().split('= {',1)[1].split('}',1)[0])))
 assert mask==upstream,'Generated mask must exactly match the pinned upstream wordmark'
 out=('/* Original FoloToy wordmark, byte-identical to assets/source/boot-reference-v061/boot_logo.inc. */\n'
      'static const uint8_t p_boot_wordmark_pixels[] = {\n'+
      '\n'.join(' '+','.join(str(v) for v in mask[i:i+32])+',' for i in range(0,len(mask),32))+ '\n};\n'
      'static const lv_image_dsc_t p_boot_wordmark = {.header={.magic=LV_IMAGE_HEADER_MAGIC,.cf=LV_COLOR_FORMAT_A4,.w=144,.h=31,.stride=72},.data_size=sizeof p_boot_wordmark_pixels,.data=p_boot_wordmark_pixels};\n')
 dest=ROOT/'main/passport_boot_art.inc'
 if args.check:assert dest.read_text()==out
 else:dest.write_text(out)
 print(json.dumps({'mask_bytes':len(mask),'sha256':hashlib.sha256(mask).hexdigest()}))
if __name__=='__main__':main()
