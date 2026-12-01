#!/usr/bin/env python3
"""Original 174 BPM four-voice SN76489 VGM demo by ChatGPT for Layer812 ChainBuzz.
No third-party audio, melody, or recordings are included.
"""
from __future__ import annotations
import argparse, math, pathlib, struct
BPM=174
SN_CLOCK=3579545
BAR_STEPS=16
BARS=40
NAME='Afterglow Relay'
# Original 8-bar high-register hook, in F# minor. Each (start, pitch, duration).
HOOK=[(0, 'C#5', 2),(3,'E5',1),(4,'F#5',3),(8,'A5',2),(11,'G#5',1),(12,'E5',2),(14,'C#5',1),
      (16,'B4',2),(19,'C#5',1),(20,'E5',2),(23,'F#5',1),(24,'E5',2),(27,'C#5',1),(28,'B4',2),
      (32,'A4',2),(35,'C#5',1),(36,'D5',2),(39,'F#5',1),(40,'E5',2),(43,'C#5',1),(44,'A4',3),
      (48,'G#4',2),(51,'B4',1),(52,'C#5',2),(55,'E5',1),(56,'F#5',3),(60,'E5',2),(63,'C#5',1),
      (64,'C#5',2),(67,'E5',1),(68,'F#5',2),(71,'A5',1),(72,'B5',2),(75,'A5',1),(76,'F#5',2),(79,'E5',1),
      (80,'D5',2),(83,'C#5',1),(84,'B4',2),(87,'A4',1),(88,'C#5',2),(91,'E5',1),(92,'D5',2),(95,'B4',1),
      (96,'C#5',2),(99,'D5',1),(100,'F#5',2),(103,'E5',1),(104,'C#5',2),(107,'A4',1),(108,'B4',3),
      (112,'A4',2),(115,'B4',1),(116,'C#5',2),(119,'E5',1),(120,'F#5',3),(124,'E5',1),(126,'C#5',2)]
# Original 2-bar bass phrase, played on the third tone output.
BASS=[(0,'F#3',3),(4,'F#3',2),(7,'C#3',1),(8,'D3',3),(12,'E3',2),(15,'C#3',1),
      (16,'F#3',3),(20,'A3',2),(23,'E3',1),(24,'D3',3),(28,'C#3',2),(31,'E3',1)]
ARP=['F#4','C#5','A4','E5','F#4','C#5','B4','E5',
     'D4','A4','F#4','C#5','D4','A4','E4','C#5']
NOTES={'C':0,'C#':1,'D':2,'D#':3,'E':4,'F':5,'F#':6,'G':7,'G#':8,'A':9,'A#':10,'B':11}
def hz(name:str)->float:
    if len(name)>=3 and name[1]=='#': key=name[:2];octave=int(name[2:])
    else:key=name[0];octave=int(name[1:])
    midi=12*(octave+1)+NOTES[key]
    return 440*2**((midi-69)/12)
def period(name:str)->int:
    return max(1,min(1023,round(SN_CLOCK/(32*hz(name)))))
def song() -> tuple[bytes,dict]:
    events=bytearray()
    old=[None]*4
    total_sample=0
    last_quantized=0
    changes=[0,0,0,0]
    def write(b:int):events.extend([0x50,b]);
    def tone(channel:int,pitch:str|None,att:int):
        state=(pitch,att) if pitch else (None,15)
        if old[channel]==state:return
        old[channel]=state
        if pitch is not None:
            p=period(pitch)
            write(0x80|(channel<<5)|(p&15))
            write((p>>4)&0x3f)
        write(0x90|(channel<<5)|(att&15))
        changes[channel]+=1
    def noise(att:int):
        state=(None,att)
        if old[3]==state:return
        old[3]=state
        if att<15:write(0xE4)
        write(0xF0|(att&15))
        changes[3]+=1
    hookmap={}
    for start,pitch,dur in HOOK:
        for d in range(dur):hookmap[start+d]=pitch
    bassmap={}
    for start,pitch,dur in BASS:
        for d in range(dur):bassmap[start+d]=pitch
    for step in range(BAR_STEPS*BARS):
        bar=step//16;sub=step%16
        phase=bar%8;phrase=phase*16+sub
        intro=bar<4
        bridge=32<=bar<36
        motif=hookmap.get(phrase)
        lead=motif if (not intro and not bridge) else (motif if not bridge and (sub%4==0) else None)
        if bridge:lead=(['F#5',None,None,None,'E5',None,None,None,'C#5',None,None,None,'B4',None,None,None][sub])
        tone(0,lead,3 if bar>=16 else 5)
        arp_index=(step + 4*(bar//4))%16
        arpn=ARP[arp_index] if (sub%2==0 and not bridge) else None
        if intro and sub not in (2,6,10,14):arpn=None
        if bridge and sub not in (7,15):arpn=None
        tone(1,arpn,8 if intro else (7 if bar<16 else 5))
        bpos=(bar%2)*16+sub
        bass=bassmap.get(bpos)
        if bridge and sub not in (0,8,12):bass=None
        tone(2,bass,3 if bar<16 else 2)
        hit=(sub in (0,4,8,12)) or (not intro and sub in (3,10,14))
        if bridge:hit=sub in (0,7,8,15)
        noise(5 if hit and sub in (4,12) else 8 if hit else 15)
        next_sample=round((step+1)*44100*60/(BPM*4))
        span=next_sample-last_quantized
        if not (0<span<=65535):raise AssertionError(span)
        events.extend([0x61,span&255,span>>8])
        last_quantized=next_sample
        total_sample+=span
    for channel in range(3):tone(channel,None,15)
    noise(15)
    events.append(0x66)
    header=bytearray(0x40)
    header[:4]=b'Vgm '
    struct.pack_into('<I',header,4,len(header)+len(events)-4)
    struct.pack_into('<I',header,8,0x00000150)
    struct.pack_into('<I',header,0x0C,SN_CLOCK)
    struct.pack_into('<I',header,0x18,total_sample)
    blob=bytes(header+events)
    return blob,{'title':NAME,'bpm':BPM,'bars':BARS,'seconds':round(total_sample/44100,3),
                 'bytes':len(blob),'changes':changes,'events':len(events)}
def main():
    ap=argparse.ArgumentParser()
    ap.add_argument('output', nargs='?',default='music/Afterglow_Relay.vgm')
    args=ap.parse_args();target=pathlib.Path(args.output)
    target.parent.mkdir(parents=True, exist_ok=True)
    data,meta=song();target.write_bytes(data)
    print('GENERATED ORIGINAL VGM',target,meta)
if __name__=='__main__':main()
