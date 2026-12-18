#!/usr/bin/env python3
"""Validate original generated VGM and embedded song header, without touching device."""
from pathlib import Path
import hashlib,sys
sys.path.insert(0,str(Path(__file__).resolve().parent))
from generate_afterglow_relay import song
root=Path(__file__).resolve().parent.parent
original,meta=song()
actual=(root/'music'/'Afterglow_Relay.vgm').read_bytes()
assert original==actual
header=(root/'src'/'song_data.h').read_text('ascii')
assert 'Afterglow Relay (original, 174 BPM)' in header
assert header.count('0x')==len(original)
print('LOCAL_PACKAGE_PASS',meta,'sha256',hashlib.sha256(original).hexdigest())
