"""Build and independently verify the factory's explicit-address flash package."""
import hashlib
import json
from pathlib import Path, PurePosixPath
from zipfile import ZipFile
from verify_web_image import parse_partitions, verify_esp_image

SECTOR=0x1000
LIMITS={0:0x8000,0x8000:0x9000,0x10000:0x310000,0x6c0000:0x800000}
SETTINGS={'flash_mode':'dio','flash_size':'8MB','flash_freq':'80m'}
def digest(data):
    return hashlib.sha256(data).hexdigest()
def unique(pairs):
    result={}
    for k,v in pairs:
        if k in result:raise ValueError('duplicate JSON key')
        result[k]=v
    return result
def parse(data):
    return json.loads(data,object_pairs_hook=unique)
def layout(args):
    if args['flash_settings']!=SETTINGS or args['extra_esptool_args']['chip']!='esp32c3':
        raise ValueError('wrong factory hardware settings')
    paths={}
    for key,value in args['flash_files'].items():
        address=int(key,0);path=PurePosixPath(value)
        if address not in LIMITS or address in paths or address%SECTOR or path.is_absolute() or '..' in path.parts or str(path)!=value:
            raise ValueError('unsafe or duplicated flash address/path')
        paths[address]=value
    if paths.keys()!=LIMITS.keys() or len(set(paths.values()))!=len(paths):raise ValueError('incomplete segment list')
    return paths
def describe(address,name,data):
    end=address+(len(data)+SECTOR-1)//SECTOR*SECTOR
    if not data or end>LIMITS[address]:raise ValueError('sector erase crosses partition boundary')
    return dict(address=address,file=name,size=len(data),erase_start=address,erase_end_exclusive=end,sha256=digest(data))
def production_package(build,output,version,write_zip,instructions):
    build=Path(build)
    args=(build/'flasher_args.json').read_bytes()
    paths=layout(parse(args))
    parts={name:(build/name).read_bytes() for name in paths.values()}
    segments=[describe(a,n,parts[n]) for a,n in sorted(paths.items())]
    files={**parts,'INSTALL.md':instructions,'flasher_args.json':args,'firmware-manifest.json':json.dumps(dict(version=version,chip='esp32c3',segments=segments),indent=2).encode()}
    files['SHA256SUMS']=''.join(digest(data)+'  '+name+'\n' for name,data in sorted(files.items())).encode()
    write_zip(output,files)
    verify_production(output,build,version)
def verify_production(archive,build,version):
    build=Path(build)
    with ZipFile(archive) as z:
        args_data=z.read('flasher_args.json')
        if args_data!=(build/'flasher_args.json').read_bytes():raise ValueError('build args differ')
        paths=layout(parse(args_data))
        expected=set(paths.values())|{'INSTALL.md','flasher_args.json','firmware-manifest.json','SHA256SUMS'}
        if len(z.namelist())!=len(expected) or set(z.namelist())!=expected:raise ValueError('archive inventory mismatch')
        instructions=z.read('INSTALL.md').decode('utf-8')
        if version not in instructions or any(name not in instructions for name in paths.values()):raise ValueError('factory installation guide is incomplete')
        segments=[]
        for address,name in sorted(paths.items()):
            data=z.read(name)
            if data!=(build/name).read_bytes():raise ValueError('image differs from build')
            if address==0x8000:parse_partitions(data)
            else:verify_esp_image(data,name)
            segments.append(describe(address,name,data))
        if parse(z.read('firmware-manifest.json'))!=dict(version=version,chip='esp32c3',segments=segments):
            raise ValueError('factory segment manifest differs')
        sums=''.join(digest(z.read(name))+'  '+name+'\n' for name in sorted(expected-{'SHA256SUMS'}))
        if z.read('SHA256SUMS')!=sums.encode():raise ValueError('factory checksums differ')
    return digest(Path(archive).read_bytes())
