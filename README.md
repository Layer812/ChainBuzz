# ChainBuzz

VGM music performed by real M5Stack Chain Buzzer (U224) modules.

日本語: Atom VoiceS3RとChain BuzzerをUARTで連結し、VGM/VGZの音源レジスタを物理ブザーの音程、ON/OFF、LED制御へ変換する独立プレイヤーです。

Status (2026-12-01): **R21 source/build preview; not a verified production firmware release.** Four-buzzer physical performance was demonstrated by the earlier R18, not yet the exact published R21 build.

### Read the articles / 技術解説

- [作り方とChain Busプロトコル（日本語）](docs/HOW_IT_WORKS_JA.md)
- [How it works (English)](docs/HOW_IT_WORKS_EN.md)

### Sound chips / 音源

SN76489/96 and AY-3-8910/YM2149 register events. In R21 **both SN and AY output to physical buzzers**. The AY→Echo speaker hybrid concept is not included. Up to 16 Buzzers is a software limit only; four were validated on R18.

### Original demo

**Afterglow Relay** — an original 174 BPM, ~55-second F# minor four-voice buzzer test track, with rolling bass, fast arpeggios, an original high hook and syncopated noise. No external samples or existing song melody.

### Windows / PlatformIO build

Run RUN_BUILD_ONLY.cmd once the repo is cloned. It generates the original track and song_data.h before building the R21 app. A separate safety-checked Windows test ZIP is also available from this project’s development conversation; it builds by default, and offers explicit APP-only flashing only after live boot target validation.

R21 **does not have a working USB music drive**. Do not erase/format the Flash or change the bootloader, partition table, NVS, otadata, or existing data. No prebuilt release firmware is published.

### References

- [Official M5Stack Chain Bus](https://docs.m5stack.com/en/arduino/projects/chain/chain_bus)
- [Official U224 UART protocol](https://docs.m5stack.com/en/protocol/U224/UART)
- [vgmM5](https://github.com/Layer812/vgmM5)
- [Prior BuzzChain implementation](https://github.com/Layer812/BuzzChain)

Code license: MIT, © Layer812.