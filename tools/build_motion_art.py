"""Convert the two approved ImageGen atlases into native-size LVGL indexed images."""
from pathlib import Path
from PIL import Image, ImageOps

ROOT = Path(__file__).resolve().parents[1]
ART = ROOT / 'assets/source/motion'
out = ['#include "passport_motion_art.h"']
def sprites(name, count):
    src=Image.open(ART / (name+'.png')).convert('RGBA')
    alpha=src.getchannel('A')
    mask=alpha.point(lambda a: 255 if a>145 else 0)
    w,h=src.size
    bounds=[0]
    for i in range(1,count):
        middle=w*i//count
        bounds.append(min(range(middle-w//(count*7),middle+w//(count*7)),
                          key=lambda x: (mask.crop((x,0,x+1,h)).histogram()[255],abs(x-middle))))
    bounds.append(w)
    for x,r in zip(bounds,bounds[1:]):
        bounds_cell=mask.crop((x,0,r,h)).getbbox()
        yield src.crop((x,0,r,h)).crop(bounds_cell)
def series(name, images, size, same_scale=False):
    images=list(images)
    scale=min(size[0]/max(i.width for i in images),size[1]/max(i.height for i in images))
    descriptors=[]
    for i,src in enumerate(images):
        canvas=Image.new('RGBA',size)
        if same_scale:
            im=src.resize((round(src.width*scale),round(src.height*scale)),Image.Resampling.LANCZOS)
        else:
            im=ImageOps.contain(src,size,method=Image.Resampling.LANCZOS)
        canvas.alpha_composite(im,((size[0]-im.width)//2,size[1]-im.height))
        # Reserve transparent index zero. Remaining entries have real RGBA,
        # preserving antialiased edges against all three theme backgrounds.
        indexed=canvas.quantize(colors=120,method=Image.Quantize.FASTOCTREE)
        rgba=indexed.convert('RGBA');palette={};ind=bytearray();colors=[]
        for pixel in rgba.getdata():
            if pixel[3]<24: ind.append(0);continue
            if pixel not in palette:
                palette[pixel]=len(colors)+1;colors.append(pixel)
            ind.append(palette[pixel])
        payload=bytearray(1024)
        for j,(r,g,b,a) in enumerate(colors,1):payload[j*4:j*4+4]=bytes((b,g,r,a))
        payload.extend(ind)
        var=f'{name}_{i}'
        out.append('static const uint8_t '+var+'[]={\n'+',\n'.join(','.join(map(str,payload[j:j+28])) for j in range(0,len(payload),28))+'\n};')
        descriptors.append('{.header={.magic=LV_IMAGE_HEADER_MAGIC,.cf=LV_COLOR_FORMAT_I8,.w=%d,.h=%d,.stride=%d},.data_size=sizeof %s,.data=%s}'%(size[0],size[1],size[0],var,var))
    out.append('const lv_image_dsc_t '+name+'[]={\n'+',\n'.join(descriptors)+'\n};')
jars=list(sprites('fortune',3))
series('p_fortune_jar',jars,(100,145))
series('p_fortune_icon',jars,(40,41))
actors=list(sprites('duel',4))
series('p_duel_actor',actors,(112,109),same_scale=True)
series('p_duel_badge',actors[:1],(52,57))
(ROOT/'main/passport_motion_art.c').write_text('\n'.join(out)+'\n')
