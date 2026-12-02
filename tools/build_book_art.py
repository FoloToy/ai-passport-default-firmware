"""Pose the page of the existing ImageGen book around its spine at native LCD size."""
import math
from pathlib import Path
from PIL import Image, ImageDraw

ROOT=Path(__file__).resolve().parents[1]
W,H=168,144

def pose(atlas, tile, angle=None):
    n=atlas.width//4
    x,y=(tile%4)*n,(tile//4)*n
    pic=atlas.crop((x,y,x+n,y+n)).resize((448,448),Image.Resampling.LANCZOS)
    if angle is not None:
        a=math.radians(angle); pen=ImageDraw.Draw(pic)
        # Both ends stay pinned to the same spine. A lifted right leaf narrows
        # to its edge, exposes its back, then settles on the left page.
        def leaf(u,v):
            return (round(4*(56+u*((30+5*v)*math.cos(a)))),
                    round(4*(37+34*v-8*u-24*math.sin(a)*u+2*u*u)))
        outline=[leaf(i/12,0) for i in range(13)]+[leaf(i/12,1) for i in range(12,-1,-1)]
        pen.polygon(outline, fill=(13,92,124) if angle<90 else (20,150,174))
        pen.line(outline+[outline[0]],fill=(101,252,250),width=5)
        for v in (.23,.46,.70):
            pen.line([leaf(i/12,v) for i in range(2,11)],fill=(50,219,231),width=4)
    return pic.crop((3*4,11*4,108*4,101*4)).resize((W,H),Image.Resampling.LANCZOS)

def main():
    atlas=Image.open(ROOT/'assets/art/cyber-atlas-source.png').convert('RGB')
    poses=[pose(atlas,0)]+[pose(atlas,6,a) for a in (None,34,72,110,150)]
    rows=['/* Generated from the shipped cyber atlas by tools/build_book_art.py. */',
          '#include "passport_book_art.h"']
    desc=[]
    for i,im in enumerate(poses):
        q=im.quantize(colors=16,method=Image.Quantize.MEDIANCUT,dither=Image.Dither.NONE)
        pal=q.getpalette(); data=bytearray()
        for k in range(16):
            r,g,b=pal[3*k:3*k+3]
            data.extend((b,g,r,0 if max(r,g,b)<32 else 255))
        px=q.tobytes(); data.extend((px[j]<<4)|px[j+1] for j in range(0,len(px),2))
        rows.append(f'static const LV_ATTRIBUTE_MEM_ALIGN uint8_t frame{i}[]={{')
        rows.extend(','.join(f'0x{b:02x}' for b in data[j:j+32])+',' for j in range(0,len(data),32))
        rows.append('};')
        desc.append(f'{{.header={{.magic=LV_IMAGE_HEADER_MAGIC,.cf=LV_COLOR_FORMAT_I4,.w={W},.h={H},.stride={W//2}}},.data_size=sizeof frame{i},.data=frame{i}}},')
    rows+=['const lv_image_dsc_t p_book_frames[6]={']+desc+['};']
    (ROOT/'main/passport_book_art.c').write_text('\n'.join(rows)+'\n')
if __name__=='__main__':main()
