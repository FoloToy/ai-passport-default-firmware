"""Real binary/ZIP fixtures cover release corruption and protected flash bounds."""
import hashlib
import importlib.util
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT/'scripts'))


def load(name):
    path=ROOT/'scripts'/f'{name}.py'
    if not path.exists(): return None
    spec=importlib.util.spec_from_file_location(name,path)
    module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
    return module

verify=load('verify_web_image')
release=load('release')


def esp_image(payload=b'\x10\x20\x30\x40', digest=True, chip=5):
    header=bytearray(struct.pack('<BBBBI',0xe9,1,2,0x30,0x40380000)+b'\0'*16)
    struct.pack_into('<H',header,12,chip);header[23]=int(digest)
    image=header+struct.pack('<II',0x3fc80000,len(payload))+payload
    checksum=0xef
    for value in payload:checksum^=value
    image+=b'\0'*((15-len(image)%16)%16)+bytes([checksum])
    if digest:image+=hashlib.sha256(image).digest()
    return bytes(image)


ENTRIES=[('nvs',1,2,0x9000,0x6000),('phy_init',1,1,0xf000,0x1000),
         ('factory',0,0,0x10000,0x300000),('legacy_cardid',1,2,0x356000,0x4000),
         ('reserved',1,0x40,0x360000,0x358000),('netcfg',1,2,0x6bc000,0x4000),('recovery',0,0x20,0x6c0000,0x140000)]


def partition_table(entries=ENTRIES):
    raw=b''.join(struct.pack('<2sBBII16sI',b'\xaa\x50',t,st,o,n,name.encode(),0)
                 for name,t,st,o,n in entries)
    raw+=b'\xeb\xeb'+b'\xff'*14+hashlib.md5(raw).digest()
    return raw+b'\xff'*(0xc00-len(raw))


def web_image(table=None,app=None,boot=None):
    table=partition_table() if table is None else table
    app=esp_image() if app is None else app
    boot=esp_image() if boot is None else boot
    raw=bytearray(b'\xff'*(0x10000+len(app)))
    raw[:len(boot)]=boot;raw[0x8000:0x8000+len(table)]=table;raw[0x10000:]=app
    return bytes(raw)


class ImageVerifierTests(unittest.TestCase):
    def setUp(self):
        self.assertTrue(verify and hasattr(verify,'verify_web_image'),'missing verifier')
        self.temp=tempfile.TemporaryDirectory();self.addCleanup(self.temp.cleanup)
        self.path=Path(self.temp.name)/'web.bin'

    def check(self,raw):
        self.path.write_bytes(raw);return verify.verify_web_image(self.path)

    def test_valid_real_format_images_and_protected_partition_are_reported(self):
        result=self.check(web_image())
        self.assertEqual(result['size'],0x10050)
        self.assertEqual(result['app']['chip'],'esp32c3')
        self.assertTrue(result['app']['sha256_appended'])
        self.assertEqual(result['identity_start'],0x356000)
        self.assertEqual([x['name'] for x in result['partitions']], [x[0] for x in ENTRIES])

    def test_app_only_and_wrong_offset_magics_are_rejected(self):
        for raw in [esp_image(),b'', b'\0'+web_image()[1:],
                    web_image()[:0x8000]+b'\0\0'+web_image()[0x8002:],
                    web_image()[:0x10000]+b'\0'+web_image()[0x10001:]]:
            with self.subTest(length=len(raw)),self.assertRaises(ValueError):self.check(raw)

    def test_segment_checksum_sha_and_truncation_corruption_are_rejected(self):
        bad_checksum=bytearray(esp_image(digest=False));bad_checksum[32]^=1
        bad_hash=bytearray(esp_image());bad_hash[-1]^=1
        for app in [bad_checksum,bad_hash,esp_image()[:-1],esp_image(chip=0),b'\xe9'+b'\0'*23]:
            with self.subTest(app=bytes(app).hex()),self.assertRaises(ValueError):self.check(web_image(app=app))

    def test_partition_md5_overlap_protection_and_flash_end_are_checked(self):
        bad_md5=bytearray(partition_table());bad_md5[8]^=1
        cases=[bad_md5]
        for index,replacement in [
            (3,('legacy_cardid',1,2,0x355000,0x4000)),
            (3,('legacy_cardid',1,2,0x356000,0x3000)),
            (1,('phy_init',1,1,0xa000,0x1000)),
            (4,('reserved',1,0x40,0x360000,0x4a1000)),
            (2,('factory',0,0,0x10000,0x350000)),
        ]:
            entries=list(ENTRIES);entries[index]=replacement;cases.append(partition_table(entries))
        cases.append(partition_table(ENTRIES+[ENTRIES[3]]))
        for table in cases:
            with self.subTest(table=bytes(table).hex()[:100]),self.assertRaises(ValueError):self.check(web_image(table=table))
        with self.assertRaises(ValueError):self.check(web_image()+b'\xff'*0x356000)


class ReleaseTests(unittest.TestCase):
    def setUp(self):
        self.assertTrue(release and hasattr(release,'build_release'),'missing release builder')
        self.temp=tempfile.TemporaryDirectory();self.addCleanup(self.temp.cleanup)
        self.root=Path(self.temp.name)/'project';self.root.mkdir()
        files={
            'build/flasher_args.json':json.dumps({'flash_settings':{'flash_mode':'dio','flash_size':'8MB','flash_freq':'80m'},
                'extra_esptool_args':{'chip':'esp32c3','before':'default_reset','after':'hard_reset','stub':True},
                'flash_files':{'0x0':'bootloader/bootloader.bin','0x8000':'partition_table/partition-table.bin','0x10000':'AI-PASSPORT-Offline.bin','0x6c0000':'installer/Passport-Play-Installer.bin'}}).encode(),
            'build/bootloader/bootloader.bin':esp_image(),
            'build/installer/Passport-Play-Installer.bin':esp_image(b'recovery'),
            'build/partition_table/partition-table.bin':partition_table(),
            'build/AI-PASSPORT-Offline.bin':esp_image(b'test-app'),
            'assets/content/provenance.json':json.dumps({'metrics':{'word_count':0,'answer_count':384},'catalog_id':'0x00000000'}).encode(),
            'assets/art/manifest.json':b'{"images":{},"source_sha256":"test"}',
            'assets/fonts/coverage.json':b'{"fonts":{},"derivative_family":"Passport Text"}',
            'LICENSE':b'Project MIT test fixture',
            'assets/content/ECDICT-LICENSE.txt':b'ECDICT MIT test fixture',
            'assets/fonts/LXGW-v1.522-OFL.txt':b'Font OFL test fixture',
            'main/main.c':b'int main(void) {return 0;}\n',
            'assets/source/audio/boot/startup_magicbox.adpcm':b'compressed source fixture',
            'assets/source/audio/boot/magicbox-open.mp3':b'original source fixture',
            'assets/audio/chime.pcm':b'synthetic bell',
            '.cache/upstream.csv':b'huge private cache',
            'host_test/mini_program_compat/client/traeCardBle.js':b'local-only client fixture',
            '.venv/private.txt':b'private',
            'tools/node_modules/private.txt':b'private',
            '.git/config':b'private',
            '.DS_Store':b'private',
            'build-host/renderer':b'compiled',
            'main/main.o':b'compiled',
            'sdkconfig':b'machine config',
        }
        component=Path(self.temp.name)/'idf/components/fixture';component.mkdir(parents=True)
        (component/'LICENSE').write_text('IDF component Apache fixture')
        idf=component.parents[1];(idf/'LICENSE').write_text('IDF Apache fixture')
        files['build/project_description.json']=json.dumps({'idf_path':str(idf),'build_component_paths':[str(component),'']}).encode()
        for name,data in files.items():
            p=self.root/name;p.parent.mkdir(parents=True,exist_ok=True);p.write_bytes(data)

    def test_refuses_stale_app_despite_valid_segment_hash(self):
        path=self.root/'build/project_description.json'
        d=json.loads(path.read_text());d['project_version']=release.VERSION;d['target']='esp32c3';path.write_text(json.dumps(d))
        with self.assertRaisesRegex(ValueError,'嵌入的版本'):release.build_release(self.root,output_dir=self.root/'release')

    def test_default_version_matches_artifact_and_manifest(self):
        result=release.build_release(self.root)
        out=self.root/'release'
        manifest=json.loads((out/'manifest.json').read_text())
        self.assertEqual(manifest['version'],release.VERSION)
        self.assertEqual(result['phone_update'],'ai-passport-offline-v'+release.VERSION+'-miniapp.bin')
        self.assertTrue((out/result['phone_update']).is_file())
        self.assertIn('版本 '+release.VERSION,(out/'INSTALL.md').read_text())

    def test_build_is_deterministic_contains_exact_bytes_and_no_machine_artifacts(self):
        result=release.build_release(self.root,version="0.1.0-preview.1")
        out=self.root/'release'
        web=out/'ai-passport-offline-v0.1.0-preview.1-miniapp.bin'
        self.assertEqual(web.read_bytes(),web_image(app=esp_image(b'test-app')))
        manifest=json.loads((out/'manifest.json').read_text())
        self.assertEqual(manifest['chip'],'esp32c3')
        self.assertEqual([s['address'] for s in manifest['segments']],[0,0x8000,0x10000,0x6c0000])
        self.assertFalse(manifest['device_flashing_performed'])
        split=out/'ai-passport-offline-v0.1.0-preview.1-split.zip'
        with zipfile.ZipFile(split) as z:
            self.assertEqual(z.read(web.name),web.read_bytes())
            self.assertEqual(z.read('manifest.json'),(out/'manifest.json').read_bytes())
            for s in manifest['segments']:self.assertEqual(z.read(s['file']),(out/s['file']).read_bytes())
            self.assertEqual(manifest['card_album']['photo_capacity'],1)
            self.assertEqual(manifest['content']['answer_count'],384)
            self.assertTrue(any('OFL' in n for n in z.namelist()))
            self.assertTrue(any('components/fixture/LICENSE' in n for n in z.namelist()))
        source=out/'ai-passport-offline-v0.1.0-preview.1-source.zip'
        with zipfile.ZipFile(source) as z:
            names=z.namelist()
            self.assertTrue(any(n.endswith('/main/main.c') for n in names))
            self.assertTrue(any(n.endswith('/assets/source/audio/boot/startup_magicbox.adpcm') for n in names))
            self.assertTrue(any(n.endswith('/assets/source/audio/boot/magicbox-open.mp3') for n in names))
            self.assertFalse(any(n.endswith('/client/traeCardBle.js') for n in names))
            self.assertTrue(any(n.endswith('/assets/audio/chime.pcm') for n in names))
            for forbidden in ['/.cache/','/.venv/','/node_modules/','/.git/','/.DS_Store','/build/','/build-host/','main.o','/sdkconfig']:
                self.assertFalse(any(forbidden in n for n in names), forbidden)
        first={p.name:p.read_bytes() for p in out.iterdir() if p.is_file()}
        release.build_release(self.root,version="0.1.0-preview.1")
        self.assertEqual(first,{p.name:p.read_bytes() for p in out.iterdir() if p.is_file()})
        self.assertTrue(result['verified'])
        with zipfile.ZipFile(split) as archive:
            self.assertFalse(any('/external//' in n for n in archive.namelist()))

    def test_split_validation_rejects_tampering_and_extra_flash_segment(self):
        release.build_release(self.root,version="0.1.0-preview.1")
        out=self.root/'release';split=out/'ai-passport-offline-v0.1.0-preview.1-split.zip'
        manifest=json.loads((out/'manifest.json').read_text())
        with zipfile.ZipFile(split) as z:files={n:z.read(n) for n in z.namelist()}
        files[manifest['segments'][2]['file']]=b'tampered'
        with zipfile.ZipFile(split,'w') as z:
            for name,data in files.items():z.writestr(name,data)
        with self.assertRaises(ValueError):release.verify_split_zip(split,out,manifest)
        manifest['segments'].append({'address':0x356000,'file':'identity.bin','size':1,'sha256':hashlib.sha256(b'x').hexdigest()})
        with self.assertRaises(ValueError):release.validate_segments(manifest['segments'])

    def test_zip_rejects_false_segment_and_web_descriptor_hashes(self):
        release.build_release(self.root,version="0.1.0-preview.1")
        out=self.root/'release';split=out/'ai-passport-offline-v0.1.0-preview.1-split.zip'
        original=json.loads((out/'manifest.json').read_text())
        for descriptor in ('segment','web'):
            manifest=json.loads(json.dumps(original))
            target=manifest['segments'][2] if descriptor=='segment' else manifest['phone_update']
            target['sha256']='0'*64
            with zipfile.ZipFile(split) as archive:files={n:archive.read(n) for n in archive.namelist()}
            text=json.dumps(manifest).encode();files['manifest.json']=text
            (out/'manifest.json').write_bytes(text)
            with zipfile.ZipFile(split,'w') as archive:
                for name,data in files.items():archive.writestr(name,data)
            with self.subTest(descriptor=descriptor),self.assertRaises(ValueError):
                release.verify_split_zip(split,out,manifest)

    def test_segment_ranges_cannot_touch_nvs_or_identity_and_corruption_aborts(self):
        for address,size in [(0,0x9001),(0x8000,0x1001),(0x10000,0x350000),(0x6c0000,0x140001)]:
            entries=[{'address':0,'size':80},{'address':0x8000,'size':0xc00},{'address':0x10000,'size':80},{'address':0x6c0000,'size':80}]
            for entry in entries:
                if entry['address']==address:entry['size']=size
            with self.subTest(address=address),self.assertRaises(ValueError):release.validate_segments(entries)
        p=self.root/'build/AI-PASSPORT-Offline.bin';raw=bytearray(p.read_bytes());raw[-1]^=1;p.write_bytes(raw)
        with self.assertRaises(ValueError):release.build_release(self.root,version="0.1.0-preview.1")
        self.assertFalse((self.root/'release/ai-passport-offline-v0.1.0-preview.1-miniapp.bin').exists())

if __name__=='__main__':unittest.main()
