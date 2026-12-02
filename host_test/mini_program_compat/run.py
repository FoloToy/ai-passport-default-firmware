#!/usr/bin/env python3
"""Build and run real-client/production-receiver host compatibility checks."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

HERE=Path(__file__).resolve().parent
ROOT=HERE.parents[1]
SOURCES=['passport_card_protocol.c','passport_card_receiver.c','passport_card_store.c',
         'passport_card_images.c','passport_card_avatars.c']

def hashes():
    return {name:hashlib.sha256((ROOT/'main'/name).read_bytes()).hexdigest() for name in SOURCES}

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build-dir',type=Path,default=ROOT/'.cache/mini-program-compat-build')
    args=parser.parse_args()
    manifest=json.loads((HERE/'client/SOURCE.json').read_text())
    missing=[name for name in manifest['copied_files'] if not (HERE/'client'/Path(name).name).is_file()]
    if missing:
        parser.exit(2,'The optional client roundtrip needs the pinned local fixtures. See host_test/mini_program_compat/README.md.\n')
    before=hashes()
    command=['cmake','-S',str(HERE),'-B',str(args.build_dir)]
    if Path('/opt/homebrew/opt/jpeg-turbo').is_dir():command+=['-DCMAKE_PREFIX_PATH=/opt/homebrew/opt/jpeg-turbo']
    subprocess.run(command,check=True)
    subprocess.run(['cmake','--build',str(args.build_dir),'-j','4'],check=True)
    if before!=hashes():raise RuntimeError('Production receiver sources changed during build; rerun once edits settle')
    subprocess.run(['ctest','--test-dir',str(args.build_dir),'--output-on-failure'],check=True)
    report=json.loads((args.build_dir/'results/report.json').read_text())
    report['production_receiver_sha256']=before
    (args.build_dir/'results/report.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n')
    print('Verified report:',args.build_dir/'results/report.json')

if __name__=='__main__':main()
