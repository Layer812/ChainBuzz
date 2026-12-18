#!/usr/bin/env python3
"""Pinned-source ChainBuzz R21 builder, optional safe APP-only flash. Never backup/erase/write data regions."""
from __future__ import annotations
import argparse,hashlib,json,os,pathlib,shutil,subprocess,sys,urllib.request,zipfile,traceback
from datetime import datetime,timezone
ROOT=pathlib.Path(__file__).resolve().parent.parent
MAIN=ROOT/'src'/'main.cpp'
R21_SHA='349dcda873a435cb4c9a5cd56bcf94a84edaa873'
R21_URL='https://raw.githubusercontent.com/Layer812/ChainBuzz/a150efdea8c164910f96afd9eb42bc718d75cfc3/src/main.cpp'
DEMO_SHA256='28556185ddaf4a4e7820c812349ea59da4f230d0081b2bcf311e3e5768777746'
RESULT=ROOT.parent/'CHAINBUZZ_R21_RESULT.zip'
LOG=[]
def line(s):
    s=str(s);print(s,flush=True);LOG.append(s)
def git_blob_sha(raw):
    return hashlib.sha1(b'blob '+str(len(raw)).encode()+b'\x00'+raw).hexdigest()
def fetch_source():
    if MAIN.exists():
        actual=git_blob_sha(MAIN.read_bytes())
        if actual!=R21_SHA:raise RuntimeError('SAFE_STOP: src/main.cpp exists but source hash is not pinned R21: '+actual)
        line('SOURCE_LOCK PASS present R21 '+actual)
        return
    line('Fetching exact upstream ChainBuzz R21 src/main.cpp (pinned commit)...')
    with urllib.request.urlopen(R21_URL,timeout=45) as r:raw=r.read(300000)
    sha=git_blob_sha(raw)
    if sha!=R21_SHA:raise RuntimeError('SAFE_STOP: R21 source sha mismatch: '+sha)
    MAIN.parent.mkdir(parents=True,exist_ok=True)
    MAIN.write_bytes(raw)
    line('SOURCE_LOCK PASS fetched R21 '+sha)
def run_cmd(cmd, cwd=ROOT):
    line('CMD '+' '.join(map(str,cmd)))
    p=subprocess.Popen(cmd,cwd=cwd,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,
                       text=True,encoding='utf-8',errors='replace',bufsize=1)
    for s in p.stdout:line(s.rstrip('\r\n'))
    rc=p.wait();line('EXIT '+str(rc))
    if rc:raise RuntimeError('command failed, exit '+str(rc))
def build():
    fetch_source()
    demo=ROOT/'music'/'Afterglow_Relay.vgm'
    if not demo.exists():
        run_cmd([sys.executable,str(ROOT/'tools'/'generate_afterglow_relay.py'),str(demo)])
    digest=hashlib.sha256(demo.read_bytes()).hexdigest()
    if digest!=DEMO_SHA256:raise RuntimeError('SAFE_STOP: original demo hash changed: '+digest)
    line('DEMO original='+digest)
    run_cmd([sys.executable,str(ROOT/'tools'/'build_demo_playlist.py'),str(demo),str(ROOT/'src'/'song_data.h')])
    # Avoid Windows WinError 193 from a broken pio.EXE launcher: invoke the PlatformIO Python module.
    pio_exe=shutil.which('pio') or shutil.which('platformio')
    platformio_core=pathlib.Path(os.environ.get('PLATFORMIO_CORE_DIR') or
                                  (pathlib.Path.home()/'.platformio'))
    candidates=[]
    if os.name=='nt':
        if pio_exe:candidates.append(pathlib.Path(pio_exe).parent/'python.exe')
        candidates.append(platformio_core/'penv'/'Scripts'/'python.exe')
        candidates.append(platformio_core/'penv'/'Scripts'/'python3.exe')
    else:candidates.append(platformio_core/'penv'/'bin'/'python')
    python_exe=next((str(p) for p in candidates if p.is_file()),sys.executable)
    run_cmd([python_exe,'-m','platformio','run','-e','atom-voices3r'])
    fw=ROOT/'.pio'/'build'/'atom-voices3r'/'firmware.bin'
    if not fw.exists():raise RuntimeError('Build returned 0 but firmware.bin not found')
    line('NATIVE_BUILD PASS firmware_bytes='+str(fw.stat().st_size)+' sha256='+hashlib.sha256(fw.read_bytes()).hexdigest())
    return fw
def write_result(status,firmware=None):
    m={'status':status,'utc':datetime.now(timezone.utc).isoformat(),'project':'ChainBuzz',
       'source':'ChainBuzz independent R21 pinned a150efdea8c164910f96afd9eb42bc718d75cfc3',
       'source_git_blob':R21_SHA,'backup_generated':False,'partition_table_modified':False,
       'storage_partition_modified':False,'flash_requested': '--flash' in sys.argv}
    if firmware and firmware.is_file():m['firmware_sha256']=hashlib.sha256(firmware.read_bytes()).hexdigest()
    with zipfile.ZipFile(RESULT,'w',zipfile.ZIP_DEFLATED) as z:
        z.writestr('build_and_flash.log','\n'.join(LOG)+'\n')
        z.writestr('manifest.json',json.dumps(m,indent=2,ensure_ascii=False))
    line('RESULT_ZIP '+str(RESULT))
def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--flash',metavar='COMx',help='Optional APP-only flash after live chip, partition and OTA target verification')
    a=ap.parse_args()
    status='ERROR';fw=None
    try:
        fw=build()
        if a.flash:
            import safe_app_flash
            safe_app_flash.flash(fw,a.flash,log=line)
            status='APP_ONLY_FLASH_PASS'
        else:status='BUILD_ONLY_PASS'
        line(status)
    except Exception as ex:
        status='SAFE_STOP_OR_BUILD_FAIL'
        line(status+': '+str(ex))
        traceback.print_exc()
    finally:write_result(status,fw)
    if status not in ('BUILD_ONLY_PASS','APP_ONLY_FLASH_PASS'):sys.exit(1)
if __name__=='__main__':main()
