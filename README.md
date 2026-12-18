# ChainBuzz

VGM music performed by real M5Stack Chain Buzzer (U224) modules.

日本語: Atom VoiceS3RとChain BuzzerをUARTで連結し、VGM/VGZの音源レジスタを物理ブザーの音程、ON/OFF、LED制御へ変換する独立プレイヤーです。

Status (2026-12-18): **R21 native ESP32-S3 build SUCCESS (user-provided Windows log on 2026-12-01), but physical R21 playback is NOT YET VERIFIED.** Earlier R18 played four Buzzers; this is not R21 acceptance. No production firmware release is claimed.

### Development handoff / 他の開発ツールへの引き継ぎ

**Start by reading [rule.txt](rule.txt) and [chainbuzz.txt](chainbuzz.txt).** They contain development rules, source inventory, exact build hashes, historical results, unresolved issues, and next actions. [SOURCE_LOCK_MANIFEST.json](SOURCE_LOCK_MANIFEST.json) holds the pinned R21 source and original demo hashes.

**他のAI・開発ツールは必ず [rule.txt](rule.txt) と [chainbuzz.txt](chainbuzz.txt) を読んでください。** 開発完了時に実測・未確認・コミット・次工程を記録します。バックアップ、全消去、無断のFlash保存領域変更、未検証BINの完成品扱いは禁止です。

### Read the articles / 技術解説

- [作り方とChain Busプロトコル（日本語）](docs/HOW_IT_WORKS_JA.md)
- [How it works (English)](docs/HOW_IT_WORKS_EN.md)

### Sound chips / 音源

SN76489/96 and AY-3-8910/YM2149 register events. In R21 **both SN and AY output to physical buzzers**. The AY→Echo speaker hybrid concept is not included. Up to 16 Buzzers is a software limit only; four were validated on R18.

### Original demo

**Afterglow Relay** — an original 174 BPM, ~55-second F# minor four-voice buzzer test track, with rolling bass, fast arpeggios, an original high hook and syncopated noise. No external samples or existing song melody.

### Windows / PlatformIO build

Clone or download this repository to `F:\\build\\tmp\\ChainBuzz`, then run `RUN_THIS_R21.cmd` (or `RUN_BUILD_ONLY.cmd`).

The runner generates the original `music/Afterglow_Relay.vgm` and `src/song_data.h` from published Python source, verifies their hashes, and builds using **PlatformIO's Python module** to avoid the Windows `pio.EXE` WinError 193 problem. It produces `F:\\build\\tmp\\CHAINBUZZ_R21_RESULT.zip`. The generated VGM and header are **not omitted source code**; they are reproducible build outputs, deliberately kept out of Git.

Host-only tests (no device): `python tools/test_host.py`. See `chainbuzz.txt` for the user-confirmed 344,496-byte firmware SHA256 and limitations.

An explicit `RUN_THIS_R21.cmd --flash COMx` option exists in the development runner. Its target-selection code has only passed synthetic host tests, **not an actual R21 device flash**. Do not treat a build success as proof of flashing or audible playback.

R21 **does not have a working USB music drive**. Do not erase/format the Flash or change the bootloader, partition table, NVS, otadata, or existing data. No prebuilt release firmware is published.

### References

- [Official M5Stack Chain Bus](https://docs.m5stack.com/en/arduino/projects/chain/chain_bus)
- [Official U224 UART protocol](https://docs.m5stack.com/en/protocol/U224/UART)
- [vgmM5](https://github.com/Layer812/vgmM5)
- [Prior BuzzChain implementation](https://github.com/Layer812/BuzzChain)

Code license: MIT, © Layer812.