#!/usr/bin/env python3
"""Host-only R21 tests: original composition, opcode compatibility, synthetic OTA routing."""
from __future__ import annotations
import hashlib,pathlib,sys,struct,zlib
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parent))
import generate_afterglow_relay as music
import build_demo_playlist as embed
from safe_app_flash import choose_ota,partition_entries
EXPECTED_DEMO_SHA256='28556185ddaf4a4e7820c812349ea59da4f230d0081b2bcf311e3e5768777746'
def check(c,msg):
    assert c,msg
    print('PASS',msg)
def run():
    d,meta=music.song()
    check(meta['bars']==40 and 54<meta['seconds']<56,'174 BPM original duration')
    check(all(n>80 for n in meta['changes']),'all four SN lanes exercised')
    check(hashlib.sha256(d).hexdigest()==EXPECTED_DEMO_SHA256,'original demo pinned SHA256')
    check(embed.inspect(d)==d,'VGM header/EOF accepted by embedder')
    check(d[:4]==b'Vgm ' and struct.unpack_from('<I',d,4)[0]+4==len(d),'VGM size match')
    p=0x40;ops={};ending=False
    while p<len(d):
        cmd=d[p];ops[cmd]=ops.get(cmd,0)+1;p+=1
        if cmd==0x50:p+=1
        elif cmd==0x61:p+=2
        elif cmd==0x66:ending=True;break
        else:raise AssertionError('R21 would reject opcode %02x'%cmd)
    check(ending and p==len(d),'R21 supported opcodes only')
    check(ops[0x50]>300 and ops[0x61]==640,'register events and 44.1kHz waits')
    part=bytearray(b'\xff'*0x1000)
    plist=[(0,0x10,0x10000,0x330000,'app0'),(0,0x11,0x340000,0x330000,'app1'),
           (1,0x82,0x670000,0x180000,'spiffs'),(1,0x03,0x7f0000,0x10000,'coredump'),
           (1,0,0xe000,0x2000,'otadata')]
    for n,(typ,sub,off,sz,name) in enumerate(plist):
        struct.pack_into('<HBBII16sI',part,n*32,0x50aa,typ,sub,off,sz,name.encode(),0)
    parsed=partition_entries(bytes(part))
    check(len(parsed)==5,'synthetic partition decoder')
    ota=bytearray(b'\xff'*0x2000)
    seq=4;crc=zlib.crc32(struct.pack('<I',seq),0xffffffff)
    struct.pack_into('<I20sII',ota,0,seq,b'\x00'*20,2,crc)
    target,reason=choose_ota(parsed,bytes(ota))
    check(target['name']=='app1' and reason['slot']==1,'synthetic OTA seq4 maps to app1')
    try:choose_ota(parsed,b'\xff'*0x2000)
    except ValueError:check(True,'no OTA selection -> stop')
    else:raise AssertionError('missing OTA selector allowed')
    ota[24:28]=struct.pack('<I',1)
    try:choose_ota(parsed,bytes(ota))
    except ValueError:check(True,'pending OTA state -> stop')
    else:raise AssertionError('pending OTA allowed')
    print('HOST_TESTS_PASS')
if __name__=='__main__':run()
