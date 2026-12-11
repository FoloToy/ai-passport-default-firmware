#!/usr/bin/env python3
"""构建离线固件交付包并校验；此工具从不连接或写入设备。"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import tempfile
import zipfile

from production import production_package, LIMITS
from verify_web_image import (APP_OFFSET, IDENTITY_START, IDENTITY_SIZE, FLASH_BYTES,
                              parse_partitions, verify_esp_image, verify_web_image)

ROOT=Path(__file__).resolve().parents[1]
VERSION=(ROOT/'version.txt').read_text().strip()
SEGMENT_FILES=[(0,'bootloader.bin','bootloader/bootloader.bin'),
               (0x8000,'partition-table.bin','partition_table/partition-table.bin'),
               (0x10000,'AI-PASSPORT-Offline.bin','AI-PASSPORT-Offline.bin'),
               (0x6c0000,'Passport-Play-Installer.bin','installer/Passport-Play-Installer.bin')]
FIXED_TIME=(1980,1,1,0,0,0)
EXCLUDED_DIRS={'.git','.venv','.cache','node_modules','managed_components','release',
               'build','build-host','word_voice','__pycache__','.pytest_cache','.mypy_cache','.idea','.vscode'}
EXCLUDED_SUFFIXES={'.o','.obj','.a','.so','.dylib','.dll','.exe','.elf','.bin','.map','.pyc',
                   '.pyo','.log','.tmp','.bak','.zip','.tar','.gz','.d','.ninja'}
ALLOWED_SUFFIXES={'.c','.h','.cpp','.hpp','.py','.txt','.md','.json','.yml','.yaml','.csv',
                  '.ttf','.otf','.png','.jpg','.jpeg','.lock','.toml','.cmake','.sh','.js',
                  '.ts','.html','.svg','.wav','.mp3','.adpcm','.rgb565','.ini','.in','.inc','.gif','.hex','.mjs','.cjs','.cmake','.webp'}


def sha(data):return hashlib.sha256(data).hexdigest()


def json_bytes(value):
    return (json.dumps(value,ensure_ascii=False,indent=2,sort_keys=True)+'\n').encode('utf-8')


def validate_segments(segments):
    if [s['address'] for s in segments]!=list(LIMITS):
        raise ValueError('完整固件需要引导、分区表、默认玩法和常驻安装器四段')
    for segment in segments:
        start=segment['address'];size=segment['size']
        if not isinstance(size,int) or size<=0 or start+((size+4095)//4096)*4096>LIMITS[start]:
            raise ValueError('固件段超出自身分区')
    return True


def write_zip(path,files):
    """Stable names, ordering, timestamps and Unix permissions; never symlinks."""
    with zipfile.ZipFile(path,'w',compression=zipfile.ZIP_DEFLATED,compresslevel=9) as archive:
        for name,data in sorted(files.items()):
            info=zipfile.ZipInfo(name,FIXED_TIME);info.create_system=3
            info.external_attr=0o100644<<16;info.compress_type=zipfile.ZIP_DEFLATED
            archive.writestr(info,data,compress_type=zipfile.ZIP_DEFLATED,compresslevel=9)


def verify_split_zip(path,standalone_dir,manifest):
    validate_segments(manifest['segments'])
    standalone_dir=Path(standalone_dir)
    expected=set(manifest['files'])|{'manifest.json'}
    with zipfile.ZipFile(path) as archive:
        names=archive.namelist()
        if len(names)!=len(set(names)) or set(names)!=expected:
            raise ValueError('ZIP 文件集合不匹配，含重复、遗漏或额外项目')
        if json.loads(archive.read('manifest.json'))!=manifest:
            raise ValueError('ZIP 清单与已验证清单不一致')
        for name in names:
            disk=standalone_dir/name
            if not disk.is_file() or archive.read(name)!=disk.read_bytes():
                raise ValueError(f'ZIP 与独立文件字节不一致：{name}')
            if name!='manifest.json':
                descriptor=manifest['files'][name];data=archive.read(name)
                if len(data)!=descriptor['size'] or sha(data)!=descriptor['sha256']:
                    raise ValueError(f'ZIP 大小/SHA256 与清单不符：{name}')
        web=manifest['phone_update']['file']
        web_data=archive.read(web)
        web_descriptor=manifest['phone_update']
        if web_descriptor['address']!=0 or len(web_data)!=web_descriptor['size'] or sha(web_data)!=web_descriptor['sha256']:
            raise ValueError('Web 镜像描述中的地址/大小/SHA256 不匹配')
        for segment in manifest['segments']:
            data=archive.read(segment['file']);start=segment['address']
            if len(data)!=segment['size'] or sha(data)!=segment['sha256']:
                raise ValueError('分段描述中的大小/SHA256 不匹配')
            if start<IDENTITY_START and web_data[start:start+len(data)]!=data:
                raise ValueError('Web 合并段与分段包内容不相等')
    verify_web_image(standalone_dir/manifest['phone_update']['file'])
    return True


def notice_candidate(path):
    upper=path.name.upper()
    return (any(token in upper for token in ('LICENSE','COPYING','COPYRIGHT','NOTICE','OFL'))
            and path.suffix.lower() not in {'.c','.h','.py','.js','.cmake','.json','.html'}
            and path.stat().st_size<2_000_000)


def collect_notices(root,description):
    files={}
    def scan(base,prefix):
        if not base.is_dir():return
        for current,dirs,names in os.walk(base,followlinks=False):
            dirs[:]=sorted(d for d in dirs if d not in EXCLUDED_DIRS and not d.startswith('.'))
            for name in sorted(names):
                path=Path(current)/name
                if path.is_symlink() or not notice_candidate(path):continue
                files[prefix+'/'+path.relative_to(base).as_posix()]=path.read_bytes()
    # Project/BSP/content/font notices, then actual IDF/component dependencies.
    scan(root/'assets','NOTICES/project/assets')
    scan(root/'components','NOTICES/project/components')
    scan(root/'docs','NOTICES/project/docs')
    scan(root/'recovery/components','NOTICES/installer/components')
    if not (root/'LICENSE').is_file():raise ValueError('缺少项目许可证')
    files['NOTICES/project/LICENSE']=(root/'LICENSE').read_bytes()
    idf=Path(description['idf_path'])
    if not (idf/'LICENSE').is_file():raise ValueError('缺少 ESP-IDF 许可证')
    files['NOTICES/esp-idf/LICENSE']=(idf/'LICENSE').read_bytes()
    for component in sorted({Path(x) for x in description.get('build_component_paths',[]) if x}):
        if not component.is_dir():raise ValueError(f'构建组件路径不存在：{component.name}')
        if component==root/'main':continue
        if component.is_relative_to(idf):prefix='NOTICES/esp-idf/'+component.relative_to(idf).as_posix()
        elif component.is_relative_to(root):prefix='NOTICES/project/'+component.relative_to(root).as_posix()
        else:prefix='NOTICES/external/'+component.name
        scan(component,prefix)
    if not any('OFL' in p for p in files):raise ValueError('缺少字体 OFL 许可证')
    files['NOTICES/README.md']=('''# 许可与素材来源

本包保留项目、实际构建组件和字体的许可证原文。
Source Han Sans SC (思源黑体) 衍生字体 Passport Sans 使用 OFL 1.1。
字体衍生名称与逐字形覆盖信息见 manifest.json；原始字体许可见对应 OFL 文件。
插画使用内置图像生成工具制作，并沿用用户指定宠物项目的角色；来源见 artwork 和 launcher_artwork。
FoloToy 品牌开机音乐沿用用户指定小智 .14 版本，统一开机动画已与指定仓库的固定提交逐字节核对；来源与哈希见包内来源说明。
第三方许可证分别适用于对应组件；不能将所有组件统称为项目 MIT 许可证。
''').encode('utf-8')
    return files


def source_files(root,prefix,output_dir):
    files={}
    for current,dirs,names in os.walk(root,followlinks=False):
        dirs[:]=sorted(d for d in dirs if d not in EXCLUDED_DIRS and not d.startswith('.')
                       and not d.startswith('build-') and not (Path(current)/d).is_symlink()
                       and (Path(current)/d).resolve()!=output_dir.resolve())
        for name in sorted(names):
            path=Path(current)/name
            rel=path.relative_to(root).as_posix()
            if rel.startswith(('assets/screens/','docs/superpowers/')):continue
            # The upstream mini-program client is a private test fixture.
            if rel.startswith('host_test/mini_program_compat/client/') and path.suffix=='.js':continue
            if rel.startswith('assets/screens-v'):continue
            if rel.startswith('docs/evidence/') and not ('v0.6.2' in rel or 'v062' in rel or name in {'answer-microphone.md','answer-book-restoration.md','mini-program-v0.4.md'}):continue
            if rel.startswith('assets/art/') and (name.startswith(('words_','nav_words.')) or name=='words.png'):continue
            if path.is_symlink() or name in {'sdkconfig','sdkconfig.old','.DS_Store'}:continue
            if name.startswith('.') and name!='.gitignore':continue
            # Explicit binary fixtures used by the public regression suite.
            if rel in {'host_test/card_fixtures/identity.bin','assets/audio/chime.pcm'}:
                files[prefix+'/'+rel]=path.read_bytes();continue
            if path.suffix.lower() in EXCLUDED_SUFFIXES:continue
            if (path.suffix.lower() not in ALLOWED_SUFFIXES and
                name not in {'LICENSE','COPYING','NOTICE','.gitignore','sdkconfig.defaults','CMakeLists.txt','Makefile'}):continue
            files[prefix+'/'+path.relative_to(root).as_posix()]=path.read_bytes()
    return files


def install_text(web_name, version):
    return f'''# AI PASSPORT 体感默认固件与手机安装器

版本 {version}。初次安装请解压完整的 -partitions.zip，在[官网网页刷机工具](https://ai-passport.folotoy.cn/tools/web-flasher/)选择四个 BIN，并逐一核对地址。添加第四个文件后，手动将它的地址设为 0x6C0000。

| 文件 | 写入地址 |
| --- | --- |
| bootloader/bootloader.bin | 0x0 |
| partition_table/partition-table.bin | 0x8000 |
| AI-PASSPORT-Offline.bin | 0x10000 |
| installer/Passport-Play-Installer.bin | 0x6C0000 |

也可将上述四段按 flasher_args.json 中的地址交给 ESP-IDF 或 esptool 写入。保留设备身份、名片照片、设置和已保存的安装网络。不要全片擦除。

打开「更多玩法 → 通过 APP/小程序换一个玩法」。确认页提示新玩法会完全覆盖现在的全部功能，选「继续换玩法」进入安装页。小程序和 App 共用一屏：微信扫设备上的小程序码，或直接打开 App，都先在手机「设备」里按屏幕尾号连接。设备会尝试已保存的 Wi-Fi，尚未联网时再选 2.4 GHz Wi-Fi 并连接。联网后去玩法社区选玩法、确认安装，等设备自动重启。支持「扫一扫安装」的 App 可在连接后选用此入口。想换回本固件，再用 APP/小程序安装「默认固件」。换成其他玩法后，关机并同时按住开机键与上键可再次进入安装器。

没有体感传感器的普通版也可以刷本包：首页标题显示「即刻开玩」，摇一摇抽签和体感手柄提示「需要 Motion 版」，其余功能照常使用。

「更多玩法 → 固件更新」可连接已保存的 Wi-Fi。首次使用，手机连接设备屏幕上带密码的热点，打开 `192.168.4.1` 后选择 2.4 GHz Wi-Fi 并输入密码。设备发现更高版本后，选择「安装新版」，等待重启。旧版首次获得自更新功能需要完整四段包。后续兼容更新保留名片、照片和设置。

{web_name} 是已配套本版常驻安装器设备的手机玩法更新包，只含应用侧内容。首次安装或更新设备上的扫码安装页面，都用上表四段。官网网页刷机及安卓 App 下载入口为 https://ai-passport.folotoy.cn/tools/web-flasher/ 。
'''


def build_release(project_root=ROOT,build_dir=None,output_dir=None,version=VERSION):
    root=Path(project_root).resolve();build=Path(build_dir) if build_dir else root/'build'
    output=Path(output_dir) if output_dir else root/'release'
    if not re.fullmatch(r'\d+\.\d+\.\d+(?:-[A-Za-z0-9.]+)?',version):raise ValueError('版本格式无效')
    stem='ai-passport-offline-v'+version
    raw_segments=[];descriptors=[]
    for address,name,relative in SEGMENT_FILES:
        data=(build/relative).read_bytes()
        raw_segments.append((address,name,data))
        descriptors.append({'address':address,'address_hex':hex(address),'file':name,
                            'size':len(data),'sha256':sha(data)})
    validate_segments(descriptors)
    verify_esp_image(raw_segments[0][2],'引导程序')
    parse_partitions(raw_segments[1][2])
    verify_esp_image(raw_segments[2][2],'应用')
    verify_esp_image(raw_segments[3][2],'常驻安装器')
    phone_segments=raw_segments[:3]
    end=max(address+len(data) for address,_,data in phone_segments)
    merged=bytearray(b'\xff'*end)
    for address,_,data in phone_segments:merged[address:address+len(data)]=data
    content=json.loads((root/'assets/content/provenance.json').read_text(encoding='utf-8'))
    art=json.loads((root/'assets/art/manifest.json').read_text(encoding='utf-8'))
    fonts=json.loads((root/'assets/fonts/coverage.json').read_text(encoding='utf-8'))
    description=json.loads((build/'project_description.json').read_text(encoding='utf-8'))
    app=raw_segments[2][2]
    # Verify the artifact itself, not just the caller's version label. ESP-IDF
    # puts esp_app_desc_t at the beginning of the first load segment (offset 32).
    if 'project_version' in description:
        if description['project_version']!=version or description.get('target')!='esp32c3':
            raise ValueError('构建版本/目标与待交付清单不一致')
        if len(app)<80 or int.from_bytes(app[32:36],'little')!=0xabcd5432 or app[48:80].split(b'\0',1)[0].decode('ascii')!=version:
            raise ValueError('应用镜像中嵌入的版本与交付清单不一致')
    notices=collect_notices(root,description)
    if (root/'main/tideline/LICENSE').exists():notices['NOTICES/tideline/LICENSE']=(root/'main/tideline/LICENSE').read_bytes()
    if (root/'recovery/LICENSE').exists():notices['NOTICES/installer/LICENSE']=(root/'recovery/LICENSE').read_bytes()
    web_name=stem+'-miniapp.bin'
    files={name:data for _,name,data in raw_segments}
    files[web_name]=bytes(merged)
    files['INSTALL.md']=install_text(web_name,version).encode('utf-8')
    for relative in ('README.md','assets/audio/pomodoro-chime.wav','assets/audio/fortune-shake.wav','assets/source/audio/duel/countdown-preview.wav',
                     'assets/source/audio/boot/README.md','assets/source/audio/duel/README.md','assets/art/guide_qr.png','docs/room-and-power.md',
                     'assets/card/provenance.json','assets/card/connection-code.md','assets/fonts/README.md','recovery/UPSTREAM.md','docs/motion-controller.md'):
        if (root/relative).is_file():files[relative]=(root/relative).read_bytes()
    for path in sorted((root/'assets/screens-motion').glob('*')):
        if path.suffix in {'.png','.gif'}:files[path.relative_to(root).as_posix()]=path.read_bytes()
    files.update(notices)
    # Stage and verify everything before replacing any released file.
    output.parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='.release-stage-',dir=output.parent) as temporary:
        stage=Path(temporary)
        for name,data in files.items():
            path=stage/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(data)
        report=verify_web_image(stage/web_name)
        metrics=content['metrics']
        manifest={
            'product':'AI PASSPORT 即玩默认固件','version':version,'chip':'esp32c3',
            'flash_bytes':FLASH_BYTES,'flash_size':'8MB',
            'protected_identity':{'start':IDENTITY_START,'size':IDENTITY_SIZE,'end_inclusive':IDENTITY_START+IDENTITY_SIZE-1},
            'segments':descriptors,
            'phone_update':{'requires_bundled_recovery':True,'file':web_name,'address':0,'size':len(merged),'sha256':sha(merged),'verification':report},
            'content':{'answer_count':metrics['answer_count'],'recent_exclusion':6,'active_shake_ms':2000,'first_visit_pool':115,'home_action_after_reveal':True,'progress_display':'bar without digits','shake_sound':'assets/audio/fortune-shake.wav','normal_pool':'all equally weighted','sensor':'QMI8658A','max_answer_characters':7,'provenance':content},
            'installer':{'upstream':'https://github.com/FoloToy/ai-passport-miniapp-installer','commit':'127c56bc97b7ea85bf4bfd2b52ce4e2d80a30566','protocol':4,'address':0x6c0000,'download_page':'https://ai-passport.folotoy.cn/tools/web-flasher/','app_scan_url':'https://ai-passport.folotoy.cn/tools/web-flasher/#install=<12 lowercase hex>','wechat_code':'official AI Passport mini program'},
            'card_album':{'service_uuid':'54524145-4341-5244-0000-000000000000','offline_view':True,'ble_only_on_card_or_album':True,'entry_points':['修改名片','电子相册'],'qr':'official per-device binding route; generic official Mini Program code without valid identity','photo_fullscreen_without_controls':True,'first_photo_key_reveals_return':True,'photo_controls_autohide_ms':5000,'connected_dialog_actions':['返回名片','取消'],'connected_return_destination':'名片页','photo_capacity':1,'max_jpeg_bytes':126976,'max_photo_px':[240,320],'standard_avatar_png_px':[96,156],'builtin_avatars':8,'image_storage_banks':['0x600000','0x650000'],'bank_bytes':0x50000},
            'buttons':{'top':'previous','middle':'next','bottom':'confirm'},
            'timer':{'focus_range_minutes':[1,120],'rest_range_minutes':[1,60],'defaults':[25,5],'active_round_keeps_duration':True},
            'guide_qr':art.get('qr_payload'),'guide_qr_standard':art.get('qr_payload_standard'),'guide_label':'新手教程',
            'editions':{'probe':'QMI8658A WHO_AM_I at boot','motion':'all entries','standard':{'home_title':'即刻开玩','motion_only':['摇一摇抽签','体感手柄'],'notice':'需要 Motion 版','imu_and_pad_ble':False}},
            'themes':{'names':['赛博朋克','科技绿','少女粉'],'default':'赛博朋克','save_version':6,'migration_versions':[1,2,3,4,5],'persists_on_reboot':True},
            'artwork':art,'fonts':fonts,
            'motion_artwork':{'source':['assets/source/motion/fortune.png','assets/source/motion/duel.png'],'themes':3,'actor_poses':4},
            'launcher_artwork':json.loads((root/'assets/art/boot-and-dodge/manifest.json').read_text()) if (root/'assets/art/boot-and-dodge/manifest.json').is_file() else None,
            'audio':json.loads((root/'assets/audio/manifest.json').read_text()) if (root/'assets/audio/manifest.json').is_file() else None,
            'boot_audio':json.loads((root/'assets/source/audio/boot/provenance.json').read_text()) if (root/'assets/source/audio/boot/provenance.json').is_file() else None,
            'boot':{'cold_boot_only':True,'first_frame_starts_clock':True,'duration_ms':3300,'wordmark_entry_ms':2600,'reference_commit':'057bc9cf76e492e2f481a1b32738d8f70ee49c8d','theme_independent':True,'background':'#000000','wordmark_color':'#f2006f','runtime_wordmark':'144x31 A4 mask in main/passport_boot_art.inc','any_key_skips_after_tutorial':True,'default_volume_percent':95,'saved_volume_and_mute':True},
            'controller':{'supported_games':['潮汐羽球','海湾竞速'],'race_modes':['single-axis','dual-axis'],'race_reference_commit':'d2570cc2c518990e68f2c8703a4e9c5ffdce40ff','version':1,'requires_motion':True,'transport':'encrypted BLE GATT','service_uuid':'97c10001-46f9-4b71-b6df-0c6cde4117a0','slots':[1,2],'upstream_commit':'1f9717a6e2e683e86a041968e39532b4c34e4bcd'},
            'wifi_self_update':{'community_project_id':2270,'requires_recovery':'4.0-default.4','manual_install_confirmation':True,'write_target':'factory app only','sha256':True},
            'device_flashing_performed':False,'hardware_acceptance':'待真实设备验收',
            'hardware_acceptance_pending':['小程序真实手机改名与头像/照片同步','真实摇签与提起阈值','开机动画与音乐同步','潮汐羽球实机蓝牙配对、双手柄比分、挥拍延迟及断线重连','海湾竞速真实蓝牙配对与转向、加减速','手机热点配网、真机 Wi-Fi 更新和断电恢复','双机对讲、口令同步和动作对决','RSSI远中近','深睡电流和GPIO0唤醒','按键手感','电池与背光','扬声器响度','并发堆余量','长时间运行与看门狗'],
            'duel':{'protocol':'APD2','cue':['三','二','一','拔枪'],'timeout_ms':5000,'tie_window_ms':40},
            'room':{'protocol':'APW2','channel':6,'max_devices':6,'encrypted':False,'requires_router_or_bluetooth':False,'legacy_hsw2_compatible':False},
            'power':{'dim_ms':120000,'display_off_ms':300000,'idle_sleep_ms':1200000,'wake_gpio':0,'wake_level':'low','running_timer_prevents_sleep':True},
            'storage':{'phone_update':'由内置安装器校验后写入应用及分区表','split':'按四段地址写入，保留设备身份、NVS 和 PHY 字节'},
            'files':{name:{'size':len(data),'sha256':sha(data)} for name,data in sorted(files.items())},
        }
        files['manifest.json']=json_bytes(manifest);(stage/'manifest.json').write_bytes(files['manifest.json'])
        split_name=stem+'-split.zip';write_zip(stage/split_name,files)
        verify_split_zip(stage/split_name,stage,manifest)
        source_name=stem+'-source.zip'
        sources=source_files(root,stem+'-source',output)
        sources.update({stem+'-source/'+name:data for name,data in notices.items()})
        write_zip(stage/source_name,sources)
        with zipfile.ZipFile(stage/source_name) as archive:
            if set(archive.namelist())!=set(sources):raise ValueError('源码 ZIP 文件集合不符')
            for name,data in sources.items():
                if archive.read(name)!=data:raise ValueError('源码 ZIP 字节不一致')
        factory_guide=files['INSTALL.md']
        for license_path in ('NOTICES/installer/LICENSE','NOTICES/installer/components/installer_qr/LICENSE','NOTICES/tideline/LICENSE'):
            if license_path in notices:
                factory_guide+=b'\n\n## '+license_path.encode()+b'\n\n'+notices[license_path]
        production_package(build,stage/(stem+'-partitions.zip'),version,write_zip,factory_guide)
        checksums=[]
        for path in sorted(p for p in stage.rglob('*') if p.is_file()):
            checksums.append(sha(path.read_bytes())+'  '+path.relative_to(stage).as_posix())
        (stage/'SHA256SUMS').write_text('\n'.join(checksums)+'\n',encoding='utf-8')
        output.mkdir(parents=True,exist_ok=True)
        for path in sorted(p for p in stage.rglob('*') if p.is_file()):
            target=output/path.relative_to(stage);target.parent.mkdir(parents=True,exist_ok=True)
            os.replace(path,target)
    return {'verified':True,'production':stem+'-partitions.zip','output_dir':str(output),'phone_update':web_name,'split':split_name,'source':source_name,
            'sha256':sha(merged),'web_size':len(merged)}


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--project-root',type=Path,default=ROOT)
    parser.add_argument('--build-dir',type=Path)
    parser.add_argument('--output-dir',type=Path)
    parser.add_argument('--version',default=VERSION)
    args=parser.parse_args()
    try:result=build_release(args.project_root,args.build_dir,args.output_dir,args.version)
    except (OSError,ValueError,KeyError) as error:parser.error(str(error))
    print(json.dumps(result,ensure_ascii=False,indent=2,sort_keys=True))

if __name__=='__main__':main()
