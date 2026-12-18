#!/usr/bin/env python3
"""Conservative ESP32-S3 APP-only flashing with live partition + OTA selector verification.
Historical R21 tool; host selection tests exist, actual target flashing NOT verified here.
Read-only transient metadata is deleted; no backup/erase/data-region writes.
"""
from __future__ import annotations
import pathlib,struct,subprocess,sys,tempfile,zlib,re,shutil
FLASH_CAP=8*1024*1024
def partition_entries(data:bytes):
    if len(data)!=0x1000:raise ValueError('Partition table read length mismatch')
    entries=[]
    for pos in range(0,len(data),32):
        if data[pos:pos+2]==b'\xff\xff':break
        if data[pos:pos+2]==b'\xeb\xeb':break
        if data[pos:pos+2]!=b'\xaa\x50':raise ValueError('Unknown partition entry format at +0x%x'%pos)
        t,sub,off,size=struct.unpack_from('<BBII',data,pos+2)
        label=data[pos+12:pos+28].split(b'\x00')[0].decode('ascii','strict')
        if off+size>FLASH_CAP or off%0x1000 or size%0x1000:raise ValueError('Partition outside/alignment '+label)
        entries.append(dict(name=label,type=t,subtype=sub,offset=off,size=size))
    if not entries:raise ValueError('Empty partition table')
    for a in entries:
        for b in entries:
            if a is b:continue
            if max(a['offset'],b['offset'])<min(a['offset']+a['size'],b['offset']+b['size']):
                raise ValueError('Overlapping partitions '+a['name']+'/'+b['name'])
    return entries
def choose_ota(entries,raw:bytes):
    if len(raw)!=0x2000:raise ValueError('otadata must be two 4KB sectors')
    slots={x['subtype']-0x10:x for x in entries if x['type']==0 and 0x10<=x['subtype']<=0x1F}
    if len(slots)!=2 or 0 not in slots or 1 not in slots:raise ValueError('Requires exactly ota_0 and ota_1 slots')
    c=[]
    for i in (0,1):
        seq=struct.unpack_from('<I',raw,i*0x1000)[0]
        state,crc=struct.unpack_from('<II',raw,i*0x1000+24)
        if seq in (0,0xffffffff):continue
        expect=zlib.crc32(struct.pack('<I',seq),0xffffffff)&0xffffffff
        if crc!=expect or state in (3,4):continue
        if state not in (0xffffffff,2):raise ValueError('OTA state is pending/not confirmed; safe stop')
        c.append((seq,i))
    if not c:raise ValueError('No valid OTA selection record. Refuse to guess startup slot.')
    c.sort(reverse=True)
    if len(c)>1 and c[0][0]==c[1][0]:raise ValueError('Ambiguous OTA selector')
    seq,i=c[0];active=(seq-1)%len(slots)
    return slots[active],{'slot':active,'seq':seq,'otadata_record':i}
def flash(firmware:pathlib.Path,port:str,log=print):
    if not re.fullmatch(r'COM\d{1,3}',port,re.IGNORECASE):raise ValueError('Specify explicit Windows port e.g. COM7')
    raw=firmware.read_bytes()
    if len(raw)<0x1000 or raw[:1]!=b'\xe9':raise ValueError('Not an ESP application image')
    esptool=shutil.which('esptool')
    if esptool:engine=[esptool]
    else:
        probe=subprocess.run([sys.executable,'-c','import esptool'],capture_output=True)
        if probe.returncode!=0:raise RuntimeError('SAFE_STOP: esptool not on PATH or in Python.')
        engine=[sys.executable,'-m','esptool']
    base=engine+['--chip','esp32s3','--port',port]
    def call(cmd):
        log('CMD '+' '.join(cmd))
        p=subprocess.run(cmd,capture_output=True,text=True,encoding='utf-8',errors='replace')
        log(p.stdout+('\n'+p.stderr if p.stderr else ''))
        if p.returncode:raise RuntimeError('esptool command failed: '+str(p.returncode))
        return p.stdout+'\n'+p.stderr
    check=call(base+['flash_id'])
    if not re.search(r'ESP32-S3',check,re.I):raise ValueError('Target chip not positively identified as ESP32-S3')
    image_info=call(engine+['--chip','esp32s3','image_info',str(firmware)])
    if not re.search(r'ESP32-S3|chip id:\s*9\b',image_info,re.I):
        raise ValueError('Compiled image chip ID not positively identified; safe stop')
    with tempfile.TemporaryDirectory(prefix='chainbuzz_r21_metadata_') as t:
        part=pathlib.Path(t)/'partition_table_readonly.bin'
        call(base+['read_flash','0x8000','0x1000',str(part)])
        entries=partition_entries(part.read_bytes())
        otas=[x for x in entries if x['type']==1 and x['subtype']==0]
        if len(otas)!=1 or otas[0]['size']!=0x2000:raise ValueError('No exact single 0x2000 otadata partition')
        ot=pathlib.Path(t)/'otadata_readonly.bin'
        call(base+['read_flash',hex(otas[0]['offset']),hex(otas[0]['size']),str(ot)])
        target,why=choose_ota(entries,ot.read_bytes())
        if len(raw)>target['size']:raise ValueError('Firmware does not fit active APP partition')
        if target['offset']<0x10000:raise ValueError('Invalid APP starting location')
        log('LIVE_PARTITIONS '+str(entries))
        log('ACTIVE_BOOT_SLOT '+str(why)+' target='+str(target))
    log('SAFETY_PASS: APP ONLY '+hex(target['offset'])+' bytes='+str(len(raw))+'; no erase_flash, no otadata, no partition writes')
    call(base+['write_flash',hex(target['offset']),str(firmware)])
    log('APP_ONLY_WRITE_PASS offset='+hex(target['offset']))
