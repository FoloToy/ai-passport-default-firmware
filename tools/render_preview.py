"""Export only this release's native LVGL RGB565 framebuffer captures."""
from pathlib import Path
import argparse
from PIL import Image,ImageDraw,ImageFont
ROOT=Path(__file__).resolve().parents[1]
def main():
    args=argparse.ArgumentParser(description=__doc__)
    args.add_argument('--build-dir',type=Path,default=ROOT/'build-host')
    build=args.parse_args().build_dir
    out=ROOT/'assets/screens-motion';out.mkdir(exist_ok=True)
    for p in sorted((build/'screens-motion').glob('*.ppm')):
        if p.stem.startswith('qa-'):continue
        Image.open(p).save(out/(p.stem+'.png'))
    def sheet(name,items,cols):
        rows=(len(items)+cols-1)//cols
        im=Image.new('RGB',(cols*258+16,rows*374+10),'#070b17');d=ImageDraw.Draw(im)
        font=ImageFont.truetype(str(ROOT/'assets/fonts/SourceHanSansSC-Medium.otf'),20)
        for i,(n,label) in enumerate(items):
            x=16+(i%cols)*258;y=8+(i//cols)*374
            d.text((x+2,y),label,font=font,fill='#a8cedd')
            im.paste(Image.open(out/(n+'.png')),(x,y+32))
        im.save(out/(name+'.png'))
    sheet('motion-preview',[('theme-0-fortune-prompt','赛博朋克 · 摇签'),('theme-2-fortune-revealed','少女粉 · 签文'),('theme-0-pad-score','体感手柄 · 潮汐羽球'),('25-duel-rules','西部牛仔博博 · 对决'),('28b-duel-win','博博跳起来了'),('29b-duel-kneel','博博认输')],3)
    if (out/'installer-0-wait.png').is_file():
        sheet('phone-install-preview',[('installer-0-choose','选择安装方式'),('installer-0-wait','微信 · 先连接设备'),('installer-0-app-wait','App · 先连接设备')],3)
    sheet('controller-preview',[('theme-0-controller-home','首页 · 体感手柄'),('theme-0-pad-pair','球场配对'),('theme-0-pad-score','比赛中的手柄')],3)
    sheet('race-and-update',[('theme-0-race-pair','海湾竞速 · 配对'),('installer-0-update-wifi','固件更新 · 手机配网'),('installer-0-update-offer','固件更新 · 确认新版')],3)
    sheet('themes-home',[(f'theme-{i}-01-home',label) for i,label in enumerate(['赛博朋克','科技绿','少女粉'])],3)
    sheet('first-boot-preview',[('theme-0-first-shaking','首次摇动 · 进度条'),('theme-0-first-result','出签后 · 进入首页'),('theme-0-first-standard','普通版 · 自动跳过')],3)
    for theme in range(3):
        frames=[Image.open(out/(f'theme-{theme}-fortune-prompt.png'))]+[Image.open(out/(f'theme-{theme}-shake-{i}.png')) for i in range(7)]+[Image.open(out/(f'theme-{theme}-fortune-revealed.png'))]
        frames[0].save(out/f'fortune-{theme}.gif',save_all=True,append_images=frames[1:],duration=[550]+[140]*7+[1000],loop=0,disposal=2)
    print('Exported native RGB565 motion screens and previews.')
if __name__=='__main__':main()
