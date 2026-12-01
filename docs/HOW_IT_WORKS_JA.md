# 技術解説：4台のChain BuzzerでVGMを鳴らす

2026-12-01 / ChainBuzz R21 ソースプレビュー

## どんな仕組み？

一般的なVGMプレイヤーが音源をソフトウェアで合成するのに対し、ChainBuzzはPSGレジスタの値をブザーの周波数・ON/OFF・LEDに変換します。音色は原音源と異なりますが、3つのToneと簡易Noiseを4つの物理スピーカーで演奏する点が特徴です。

## 1. ハードウェアと配線

Atom VoiceS3R Grove（RX=GPIO1、TX=GPIO2）から最初のChain Buzzer U224のINへ接続し、次はOUT→INで連結します。UARTは115200bps / 8N1です。実機での4台演奏実績は先行するR18で得られました。掲載R21そのものの実機合格はまだ確認されていません。16台はソフトウェア上限で、供給電力とリアルタイム性能の保証ではありません。

## 2. Chain Busのパケット

M5Stackの[Chain Bus公式資料](https://docs.m5stack.com/en/arduino/projects/chain/chain_bus)と[U224 UART仕様](https://docs.m5stack.com/en/protocol/U224/UART)に基づいています。M5Chainライブラリを呼ぶのではなく、同じワイヤプロトコルをR21で独自実装します。

送信形式：AA 55 | Length(LE16) | NodeID | CMD | Data... | Sum8 | 55 AA

ノード1を440Hzにする実際の送信バイト列：

    AA 55 05 00 01 33 B8 01 ED 55 AA

0x33=周波数、0x35=Duty、0x37=ブザーON/OFF、0x20=RGB、0xFE=台数列挙、0xFB=機種識別です。Sum8はNodeID+CMD+Dataの8bit加算和。ACK、再送、休符時のOFFを管理します。

## 3. PSGを物理音に変換する

SN76489のVGM命令0x50（2基目0x30）のラッチと10bit周期値を解析し、およそ周波数＝クロック／(32×周期)で実ブザーの設定へ変換します。Tone Dutyは40%。NoiseはLFSR原音でなく440Hz・25ms・Duty20%の短音で近似します。VGMのwaitは44100Hzのサンプル数として処理します。

AY-3-8910/YM2149の0xA0も解析しますが、**R21ではAYもブザーへ出力**します。Echoスピーカーを使う後続のハイブリッド企画と混同しません。

## 4. オリジナル曲 Afterglow Relay

174BPM・約55秒・F# minor。新しく作ったメロディー、16分アルペジオ、転がるベースとブレイクビート風Noiseにより、ブザー4台の独立制御を確認できます。第三者の楽曲やサンプルは同梱しません。

PythonでVGMを生成し、R21のsong_data.hへ変換してからPlatformIOビルドします。

    python tools/generate_afterglow_relay.py music/Afterglow_Relay.vgm
    python tools/build_playlist.py music src/song_data.h
    pio run -e atom-voices3r

## 5. 安全に試す

R21はUSB曲転送・FFat保存の完成版ではありません。公開したWindowsテスト用CMDの通常動作はビルドのみ。実機書込はESP32-S3、実パーティション、次回起動APP領域、BIN適合性が一意に確認できた場合のAPP-onlyに限ります。バックアップ・全消去・パーティション/otadata/NVS変更を行いません。実機結果が揃うまでリリースBINは提供しません。