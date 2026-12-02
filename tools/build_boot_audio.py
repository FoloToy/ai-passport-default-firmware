"""Embed the exact pinned FoloToy startup ADPCM; no MP3 conversion or re-encoding.

The upstream decoder is retained as an independent offline reproduction oracle.
Run with --check to verify generated C/data/provenance; --wav writes a host preview.
"""
from pathlib import Path
import argparse
import hashlib
import importlib.util
import json
import struct
import sys
import wave

sys.dont_write_bytecode = True

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'assets/source/audio/boot'
OUTPUT = ROOT / 'main/passport_boot_audio_data.c'
ENCODED_SHA = '371746ec480327a1dc7af3c80be6757b6eefb532a9d01006695caf35f29c4b67'
MP3_SHA = '929469f31ae572ce42e70ec177f6edd41da52b6eb54049f11f8f9dbe23a2686e'
DECODED_SHA = 'bb12b55d538703b423cffa57dcc2a08643dac5dbb4f53cea505b5647c83023ba'

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--check', action='store_true')
    parser.add_argument('--wav', type=Path)
    args = parser.parse_args()
    data = (SOURCE / 'startup_magicbox.adpcm').read_bytes()
    assert len(data) == 25251 and hashlib.sha256(data).hexdigest() == ENCODED_SHA
    assert hashlib.sha256((SOURCE / 'magicbox-open.mp3').read_bytes()).hexdigest() == MP3_SHA
    spec = importlib.util.spec_from_file_location('pinned_adpcm', SOURCE / 'adpcm_codec-reference.py')
    codec = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(codec)
    samples = codec.decode(data)
    pcm = struct.pack('<' + 'h' * len(samples), *samples)
    assert len(samples) == 50502 and hashlib.sha256(pcm).hexdigest() == DECODED_SHA
    provenance = json.loads((SOURCE / 'provenance.json').read_text())
    assert provenance['encoded_sha256'] == ENCODED_SHA
    assert provenance['decoded_pcm_sha256'] == DECODED_SHA
    assert provenance['original_mp3_sha256'] == MP3_SHA
    assert provenance['commit'] == 'd531746c7cf0d5053f774e014f67568e6fde884a'
    generated = ('/* Exact pinned FoloToy startup stream; see assets/source/audio/boot/provenance.json. */\n'
                 '#include "passport_boot_audio.h"\n'
                 'const uint8_t p_boot_audio_data[P_BOOT_AUDIO_BYTES] = {\n' +
                 '\n'.join('    ' + ','.join(f'0x{b:02x}' for b in data[i:i+24]) + ','
                           for i in range(0, len(data), 24)) + '\n};\n')
    if args.check:
        assert OUTPUT.read_text() == generated, 'Run python3 tools/build_boot_audio.py'
    else:
        OUTPUT.write_text(generated)
    if args.wav:
        args.wav.parent.mkdir(parents=True, exist_ok=True)
        with wave.open(str(args.wav), 'wb') as out:
            out.setparams((1, 2, 16000, 0, 'NONE', 'not compressed'))
            out.writeframes(pcm)
    print(f'boot asset verified: {len(data)} Flash bytes, {len(samples)} mono samples, '
          f'{len(samples)/16000:.6f} s; PCM SHA-256 {DECODED_SHA}')

if __name__ == '__main__':
    main()
