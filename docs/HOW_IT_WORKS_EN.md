# Making VGM music with four M5Stack Chain Buzzers

December 1, 2026 — ChainBuzz R21 source/build preview (not a production firmware release).

**Architecture.** ChainBuzz interprets VGM PSG register writes and sends buzzer frequency, duty, ON/OFF, and LED commands to physical M5Stack U224 nodes, instead of synthesizing PSG audio on a speaker.

**Hardware.** Atom VoiceS3R Grove RX GPIO1 / TX GPIO2, UART 115200bps 8N1 → first Buzzer IN → subsequent OUT to IN. Earlier R18 was tested with four real Buzzers. The R21 source published here has not yet passed that physical test. The 16-node array limit is not a power or bandwidth guarantee.

**Official protocol.** ChainBuzz uses the frame format described in [Chain Bus](https://docs.m5stack.com/en/arduino/projects/chain/chain_bus) and the [U224 UART V1 documentation](https://docs.m5stack.com/en/protocol/U224/UART), but implements its own packet/ACK logic rather than calling M5Chain directly:

    AA 55 | length LE16 | node ID | command | payload | 8-bit sum | 55 AA

Example: node 1, set frequency to 440Hz (0x33):

    AA 55 05 00 01 33 B8 01 ED 55 AA

Frequency is 0x33; duty 0x35; ON/OFF 0x37; LED 0x20; count 0xFE; type 0xFB. Sum8 is the sum of node ID, command and data modulo 256. ACK and explicit note-off sequencing prevent short rests from being silently skipped.

**PSG translation.** SN76489 VGM opcode 0x50 (second chip 0x30) updates latch/register state, and the frequency is approximately clock/(32*period). Three tones are sent at 40% duty, and the fourth lane uses an approximate 440Hz/25ms/20% noise pulse. VGM wait commands express 44.1kHz samples. AY8910/YM2149 is parsed too: in R21 **AY also plays on physical Buzzers**, not the Echo speaker.

**Original test composition.** Afterglow Relay: 174BPM, ~55 seconds, F# minor, new high hook, fast arpeggio, rolling bass and syncopated noise. No third-party recordings or melodies are included.

Build from Python-generated VGM:

    python tools/generate_afterglow_relay.py music/Afterglow_Relay.vgm
    python tools/build_playlist.py music src/song_data.h
    pio run -e atom-voices3r

**Safety.** The public R21 is source/build-only; no finished USB music drive or release firmware. The separate Windows test package builds by default and only permits explicitly requested APP-only programming after verifying the actual connected ESP32-S3, partition table, OTA boot selection, and image bounds. No backup, factory format, mass erase or changes to bootloader, partitions, NVS, otadata, or music data. Physical results must not be confused with earlier R18 success.