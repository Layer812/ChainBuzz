#!/usr/bin/env python3
"""Safe SN76489 x2 / AY8910 x2 / mixed VGM/VGZ embedder, no input mutation."""
import gzip,pathlib,sys,struct
MAX_TOTAL=600*1024
MAX_FILE=400*1024
SUPPORTED_AY={0,1,2,0x10,0x11,0x12,0x13}

def inspect(data):
    if len(data)<0x40 or data[:4]!=b'Vgm ':raise ValueError('not VGM')
    u32=lambda off:struct.unpack_from('<I',data,off)[0]
    end=u32(4)+4
    if end<0x40 or end>len(data):raise ValueError('invalid EOF')
    version=u32(8)
    start=(0x34+u32(0x34)) if version>=0x150 and u32(0x34) else 0x40
    if start<0x40 or start>=end:raise ValueError('invalid data start')
    sn_raw=u32(0x0C)
    ay_raw=u32(0x74) if version>=0x151 and start>=0x80 and end>=0x80 else 0
    sn=(1+bool(sn_raw&0x40000000)) if sn_raw&0x3FFFFFFF else 0
    ay=(1+bool(ay_raw&0x40000000)) if ay_raw&0x3FFFFFFF else 0
    if not sn and not ay:raise ValueError('no SN/AY clock')
    if ay and data[0x78] not in SUPPORTED_AY:raise ValueError('unsupported AY model')
    p=start;ended=False;boundaries=set()
    while p<end:
        boundaries.add(p)
        op=data[p];p+=1
        if op in (0x50,0x4F) and sn:need=1
        elif op in (0x30,0x3F) and sn==2:need=1
        elif op==0xA0 and ay:
            need=2
            if p+2<=end:
                r=data[p];slot=r>>7
                if (r&0x7F)>=16 or slot>=ay:raise ValueError('bad AY bank or register')
        elif op==0x31 and ay:
            need=1
            if p<end and data[p]>>7>=ay:raise ValueError('bad AY stereo bank')
        elif op==0x61:need=2
        elif op in (0x62,0x63) or 0x70<=op<=0x7F:need=0
        elif op==0x66:ended=True;break
        else:raise ValueError('unsupported opcode %02X at 0x%X'%(op,p-1))
        if p+need>end:raise ValueError('truncated VGM')
        p+=need
    if not ended:raise ValueError('no end command 66')
    loop=u32(0x1C)
    if loop and 0x1C+loop not in boundaries:raise ValueError('invalid loop offset')
    if end>MAX_FILE:raise ValueError('file exceeds 400KiB')
    return data[:end],{'sn':sn,'ay':ay,'channels':4*(sn+ay)}

def cstr(s):return '"'+''.join(chr(x) if 32<=x<=126 and x not in (34,92) else '\\%03o'%x for x in s.encode('utf8'))+'"'

def build(folder,dest):
    folder=pathlib.Path(folder)
    if not folder.exists():raise ValueError('music folder missing')
    files=sorted([x for x in folder.iterdir() if x.is_file() and x.suffix.lower() in ('.vgm','.vgz')],key=lambda x:x.name.casefold())
    if not files:raise ValueError('no VGM/VGZ in music folder')
    songs=[];errors=[];total=0
    for f in files:
        try:
            if f.suffix.lower()=='.vgz':
                with gzip.open(f,'rb') as g:d=g.read(MAX_FILE+1)
            else:d=f.read_bytes()
            if len(d)>MAX_FILE:raise ValueError('over 400KiB uncompressed')
            d,meta=inspect(d)
            if total+len(d)>MAX_TOTAL:raise ValueError('playlist would exceed 600KiB')
            songs.append((f.name,d,meta));total+=len(d)
        except Exception as e:errors.append((f.name,str(e)))
    if not songs:raise ValueError('no supported songs: '+str(errors))
    out=['// Generated from G:\\ChainVGM4_MUSIC by R21; source songs remain untouched.','#pragma once','#include <stdint.h>',
         'struct ChainSong { const char* name; const uint8_t* data; uint32_t size; };']
    for i,(name,data,meta) in enumerate(songs):
        out.append('static const uint8_t chain_song_%d[] = {'%i)
        for j in range(0,len(data),20):out.append(' '+','.join('0x%02X'%x for x in data[j:j+20])+',')
        out.append('};')
    out.append('static const ChainSong SONG_CATALOG[] = {')
    for i,(name,data,meta) in enumerate(songs):out.append(' {%s,chain_song_%d,sizeof(chain_song_%d)},'%(cstr(name),i,i))
    out+=['};','static constexpr uint16_t SONG_COUNT = sizeof(SONG_CATALOG)/sizeof(SONG_CATALOG[0]);']
    pathlib.Path(dest).write_text('\n'.join(out)+'\n',encoding='ascii')
    return songs,errors,total
if __name__=='__main__':
    a,b,c=build(sys.argv[1],sys.argv[2]);print('PASS PLAYLIST',len(a),'total',c)
    for name,data,m in a:print('SONG',name,len(data),m)
    for name,why in b:print('SKIPPED',name,why)
