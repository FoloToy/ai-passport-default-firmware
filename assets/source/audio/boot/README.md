# FoloToy brand startup sound reference

Requested reference release:
https://github.com/arraylee/ai-passport-xiaozhi-custom/releases/tag/v2.1.0-xiaozhi.14

Pinned commit: `d531746c7cf0d5053f774e014f67568e6fde884a`.
The exact existing compressed stream was retrieved from:
https://raw.githubusercontent.com/arraylee/ai-passport-xiaozhi-custom/d531746c7cf0d5053f774e014f67568e6fde884a/components/platform/xiaozhi/startup_magicbox.adpcm

The original source is FoloToy/folotoy-firmware-idf,
`main/assets/audio/default/open.mp3` (Git blob
`c6d69646fc7ff9fb3885f543c1287ac47c0969c0`). Its original MP3 and the upstream
attribution note are preserved here. This is the FoloToy product startup sound,
reused at the user's explicit request. The reference supplied no separate sound
license; attribution is not a new license grant. FoloToy's marks remain their
owner's marks. This audio change imports no Nintendo audio/graphics.

`startup_magicbox.adpcm` is copied byte-for-byte; no transcoding, level changes,
re-encoding, added melody or trimming is performed. At 16 kHz mono, its 50,502
samples last 3.156375 seconds, including the reference's 1,600-sample silent tail.
Encoding is continuous IMA ADPCM with initial predictor/index zero and low nibble
first. This differs from the independent 164-byte radio audio packet format.

`adpcm_codec-reference.py` is the pinned upstream codec used as the independent
host verification oracle. `prepare_boot_assets-reference.py`,
`prepared-reference.json` and `BOOT-SOURCE-reference.txt` preserve the supplied
reference conversion/attribution evidence. The prepared JSON's `pcm_sha256`
identifies pre-encoding PCM; `provenance.json` separately records the decoded
lossy-reference PCM hash and exact encoded/source hashes.

Reproduction (offline): `python3 tools/build_boot_audio.py --check`.
Regenerate the C initializer: `python3 tools/build_boot_audio.py`.
Generate a listenable decoded preview:
`python3 tools/build_boot_audio.py --wav assets/audio/boot-startup-reference.wav`.
The MP3 and WAV are source/preview files; firmware embeds only the 25,251-byte
compressed initializer in `main/passport_boot_audio_data.c`.
