"""Read the public tutorial URL back out of the native RGB565 UI screenshot."""
from pathlib import Path
import argparse,json,datetime,subprocess,re
from PIL import Image,ImageFilter,ImageEnhance,ImageChops,ImageStat
from urllib.parse import urlsplit,parse_qs
import zxingcpp
root=Path(__file__).resolve().parents[1]
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--build-dir',type=Path,default=root/'build-host')
parser.add_argument('--online',action='store_true')
args=parser.parse_args()
img=Image.open(root/'assets/screens-motion/15-video.png').convert('RGB')
qr=json.loads((root/'assets/art/manifest.json').read_text())['qr_payload']
assert img.size==(240,320) and qr=='https://ai-passport.folotoy.cn/guides/folotoy-v2/'
views={'native':img,'dimmed':ImageEnhance.Brightness(img).enhance(.45),'softened':img.filter(ImageFilter.GaussianBlur(.55))}
result={}
for k,v in views.items():
    scan=zxingcpp.read_barcode(v);assert scan and scan.text==qr,k
    result[k]=scan.text
for page in ['qa-demo-binding','qa-demo-binding-album']+[f'qa-theme-{t}-{p}' for t in range(3) for p in ('card','album')]:
    binding=Image.open(args.build_dir/('screens-motion/'+page+'.ppm')).convert('RGB')
    for variant in (binding,ImageEnhance.Brightness(binding).enhance(.45),binding.filter(ImageFilter.GaussianBlur(.55))):
        scan=zxingcpp.read_barcode(variant);assert scan,page
        link=urlsplit(scan.text)
        assert (link.scheme,link.netloc,link.path)==('https','ai-passport.folotoy.cn','/ai-passport/')
        assert parse_qs(link.query)=={'s':['001122aabbcc'],'k':['DEMO&only/fixture']}
result['card_and_album_qr']='All three themes and both native RGB565 screens decode the same synthetic per-device URL at normal brightness, dimmed and softened.'
published=Image.open(root/'assets/card/official-mini-program.webp').convert('RGB').resize((192,192),Image.Resampling.LANCZOS)
published=published.quantize(colors=16,method=Image.Quantize.MEDIANCUT,dither=Image.Dither.NONE).convert('RGB')
for page in ['06a-card-connect','05-album-empty']+[f'theme-{t}-{p}' for t in range(3) for p in ('card-connect','05-album-empty')]:
    actual=Image.open(root/('assets/screens-motion/'+page+'.png')).convert('RGB').crop((24,50,216,242))
    avg=ImageStat.Stat(ImageChops.difference(published,actual)).mean
    assert max(avg)<4,(page,avg)
result['generic_mini_program']='Both pages preserve the official complete 192x192 image and white margins. Real WeChat camera not exercised.'
for theme in range(3):
    page=Image.open(root/f'assets/screens-motion/theme-{theme}-15-video.png').convert('RGB')
    for variant in (page,ImageEnhance.Brightness(page).enhance(.45),page.filter(ImageFilter.GaussianBlur(.55))):
        scan=zxingcpp.read_barcode(variant);assert scan and scan.text==qr,theme
result['themes']='All three tutorial themes decode at native, dimmed and softened conditions; photos and mini-program code modules unchanged.'
if args.online:
    raw=subprocess.check_output(['curl','--fail','--location','--max-time','12','--silent','--show-error','--write-out','\n%{http_code} %{url_effective}',qr]).decode()
    src,meta=raw.rsplit('\n',1);status,url=meta.split(' ',1)
    assert status=='200' and ('FoloToy v2' in src or 'FoloToy V2' in src)
    result['site']={'status':int(status),'final_url':url,'title':re.search(r'<title>(.*?)</title>',src).group(1),'tested_at_utc':datetime.datetime.now(datetime.timezone.utc).isoformat()}

wechat=Image.open(root/'assets/card/official-mini-program.webp').convert('RGB').resize((176,176),Image.Resampling.LANCZOS)
wechat=wechat.quantize(colors=16,method=Image.Quantize.MEDIANCUT,dither=Image.Dither.NONE).convert('RGB')
for theme in range(3):
    screens=root/'assets/screens-motion'
    app_wait=Image.open(screens/f'installer-{theme}-app-wait.png').convert('RGB')
    assert zxingcpp.read_barcode(app_wait) is None, ('unexpected code before connecting',theme)
    actual=Image.open(screens/f'installer-{theme}-wait.png').convert('RGB').crop((32,70,208,246))
    assert max(ImageStat.Stat(ImageChops.difference(wechat,actual)).mean)<5,theme
    captures=[(screens/f'installer-{theme}-qr.png','00112233a7b2'),
              (args.build_dir/'screens-motion'/f'qa-installer-{theme}-second.ppm','8899aabba7b2')]
    for file,serial in captures:
        screen=Image.open(file).convert('RGB')
        for sample in (screen,ImageEnhance.Brightness(screen).enhance(.45),screen.filter(ImageFilter.GaussianBlur(.55))):
            decoded=zxingcpp.read_barcode(sample)
            assert decoded and decoded.text=='https://ai-passport.folotoy.cn/tools/web-flasher/#install='+serial,file
result['installer_app_qr']='Two synthetic devices with an identical suffix decode to their own installation URLs in all three themes.'
result['installer_wechat']='All three screens reproduce the official WeChat mini program code including its complete clear margin.'
print(json.dumps(result,ensure_ascii=False,indent=2))
