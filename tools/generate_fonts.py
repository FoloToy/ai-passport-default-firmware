"""Native Source Han Sans SC: fixed UI20/24, answer32, broad20px Chinese card fallback."""
from pathlib import Path
import argparse
import hashlib
import json
import re
import subprocess
import tempfile

ROOT=Path(__file__).resolve().parents[1]


def strings(path):
    result=[]
    for raw in re.findall(r'"((?:\\.|[^"\\])*)"',path.read_text(encoding='utf-8')):
        try:result.append(json.loads('"'+raw+'"'))
        except json.JSONDecodeError:pass
    return ''.join(result)


def codepoints(text):
    return {ord(ch) for ch in text if ord(ch)>=32 and ord(ch)!=127}


def gb2312_codepoints():
    chars=set()
    for lead in range(0xa1,0xf8):
        for trail in range(0xa1,0xff):
            try:chars.add(ord(bytes([lead,trail]).decode('gb2312')))
            except UnicodeDecodeError:pass
    return chars


def visible_sources(root):
    # Include new card/profile defaults and every actual UI copy automatically.
    # Exclude generated imagery/fonts/audio byte arrays and generated answers.
    excluded={'passport_content.c','passport_art.c','passport_play_art.c','passport_book_art.c','passport_theme_art.c',
              'passport_chime_data.c','passport_boot_audio_data.c','passport_cues_data.c','passport_motion_art.c'}
    return sorted(p for p in (root/'main').glob('*') if p.suffix in ('.c','.h')
                  and not p.name.startswith('p_font_') and p.name not in excluded)


def build_plan(root=ROOT,fallback_bpp=2):
    root=Path(root)
    ui=codepoints(''.join(strings(p) for p in visible_sources(root)))|set(range(32,127))
    # A readable native-size marker is available for unsupported uploaded codepoints.
    answer_chars=codepoints(''.join(json.loads((root/'assets/content/answers.json').read_text(encoding='utf-8'))))
    compat=root/'assets/fonts/body20-compat.txt'
    body=ui|answer_chars|codepoints('□？')|(codepoints(compat.read_text()) if compat.exists() else set())
    dynamic=(gb2312_codepoints()|codepoints((root/'assets/fonts/mini-program-accepted.txt').read_text(encoding='utf-8')))-body
    return {
      'p_font_16':{'native_px':16,'bpp':4,'codepoints':ui,'role':'辅助页脚和徽标'},
      'p_font_card_20':{'native_px':20,'bpp':fallback_bpp,'codepoints':dynamic,'role':'GB2312动态名片补充字库'},
      'p_font_20':{'native_px':20,'bpp':4,'codepoints':body,'fallback':'p_font_card_20','role':'主操作与业务文本'},
      'p_font_24':{'native_px':24,'bpp':4,'codepoints':ui,'role':'标题和固定内容'},
      'p_font_answers_32':{'native_px':32,'bpp':4,'codepoints':answer_chars|set(range(32,127)),'role':'幸运签签文大字'},
      'p_font_40':{'native_px':40,'bpp':4,'codepoints':codepoints('? '),'role':'书本问号'},
      'p_font_64':{'native_px':64,'bpp':4,'codepoints':codepoints('0123456789: '),'role':'计时数字'},
    }


def validate_coverage(plan,source_codepoints):
    actual=set().union(*(spec['codepoints'] for spec in plan.values()))
    missing=sorted(actual-set(source_codepoints))
    if missing:raise ValueError('Source font lacks shipped glyphs: '+''.join(map(chr,missing)))


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--fallback-bpp',type=int,choices=(2,4),default=2)
    parser.add_argument('--plan-only',action='store_true')
    args=parser.parse_args()
    plan=build_plan(ROOT,args.fallback_bpp)
    if args.plan_only:
        print(json.dumps({name:{k:(len(v) if k=='codepoints' else v) for k,v in spec.items()}
                          for name,spec in plan.items()},ensure_ascii=False,indent=2));return
    from fontTools.ttLib import TTFont
    source=ROOT/'assets/fonts/SourceHanSansSC-Medium.otf'
    validate_coverage(plan,TTFont(source).getBestCmap())
    converter=ROOT/'tools/node_modules/lv_font_conv/lv_font_conv.js'
    license=(ROOT/'assets/fonts/SourceHanSansSC-v2.005-OFL.txt').read_text(encoding='utf-8')
    manifest={'source':'Source Han Sans SC Medium v2.005','derivative_family':'Passport Sans',
      'source_sha256':hashlib.sha256(source.read_bytes()).hexdigest(),
      'policy':'Fixed UI native20/24px4bpp; answer-only native32px4bpp; helper16px4bpp; dynamic GB2312 native20px fallback.',
      'dynamic_character_set':'GB2312,7445 characters; no assumption that uploaded names match built-in examples.',
      'unsupported_dynamic_characters':'Original data retained; UI may use native20px □ marker. No tiny fallback.',
      'audited_sources':{str(p.relative_to(ROOT)):hashlib.sha256(p.read_bytes()).hexdigest() for p in visible_sources(ROOT)},
      'fonts':{}}
    ROOT.joinpath('.cache').mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='font-build-',dir=ROOT/'.cache') as temporary:
        stage=Path(temporary)
        for name,spec in plan.items():
            dest=stage/(name+'.c')
            command=['node',str(converter),'--font',str(source),'--symbols',''.join(map(chr,sorted(spec['codepoints']))),
                     '--size',str(spec['native_px']),'--bpp',str(spec['bpp']),'--format','lvgl','--lv-include','lvgl.h',
                     '--no-kerning','--lv-font-name',name,'-o',str(dest)]
            if spec.get('fallback'):command+=['--lv-fallback',spec['fallback']]
            subprocess.run(command,check=True)
            combined=f'/* {name}, derived from Source Han Sans SC Medium.\nSPDX-License-Identifier: OFL-1.1\n'+license+'\n*/\n'+dest.read_text(encoding='utf-8')
            dest.write_text('\n'.join(line.rstrip() for line in combined.splitlines() if not line.startswith(' * Opts:')).rstrip()+'\n',encoding='utf-8')
            key='card_20' if name=='p_font_card_20' else str(spec['native_px'])
            manifest['fonts'][key]={**{k:v for k,v in spec.items() if k!='codepoints'},
               'codepoints':sorted(spec['codepoints']),'glyphs':len(spec['codepoints']),
               'sha256':hashlib.sha256(dest.read_bytes()).hexdigest()}
            print(name,len(spec['codepoints']),'glyphs',spec['bpp'],'bpp')
        for name in plan:(ROOT/'main'/(name+'.c')).write_bytes((stage/(name+'.c')).read_bytes())
    # Font14 is retired; old release archives are never touched.
    old=ROOT/'main/p_font_14.c'
    if old.exists():old.unlink()
    (ROOT/'assets/fonts/coverage.json').write_text(json.dumps(manifest,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    (ROOT/'main/passport_fonts.h').write_text('#pragma once\n#include "lvgl.h"\n'+''.join(f'LV_FONT_DECLARE({name});\n' for name in plan),encoding='utf-8')

if __name__=='__main__':main()
