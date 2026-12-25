#!/usr/bin/env python3
"""Check only a temporary RAM test image; no proprietary input."""
import hashlib
import pathlib
import struct
import sys
image=pathlib.Path(sys.argv[1]).read_bytes()
symbols={}
for line in pathlib.Path(sys.argv[2]).read_text().splitlines():
    p=line.split()
    if len(p)==3:
        symbols[p[2]]=int(p[0],16)
assert 1024 < len(image) <= 0x1b40 and len(image)%4==0
assert not pathlib.Path(sys.argv[3]).read_text().strip()
assert 'R_ARM_' not in pathlib.Path(sys.argv[4]).read_text()
vectors=struct.unpack_from('<256I',image)
assert vectors[0]==0x20050000
assert symbols['core_ram_start'] & ~1 == 0x1c400
for i in range(1,256):
    name={1:'core_ram_start',72:'core_ram_sai1_irq'}.get(i,'core_ram_fault')
    address=symbols[name]|1
    assert 0x1c400 <= address < 0x1c000+len(image)
    assert vectors[i]==address,(i,hex(vectors[i]),hex(address))
off=(symbols['core_dsp_sai_irq'] & ~1)-0x1c000
assert 1024<=off and off+356<=len(image)
assert hashlib.sha256(image[off:off+356]).hexdigest()=='f205f0af49c7a47fb25d570927a0178aee13c60cf4f78093f83cf92a6e96ec81'
print(f'CORE_RAM_RUNTIME_BYTES={len(image)} SHA256={hashlib.sha256(image).hexdigest()}')
print('CORE_RAM_RUNTIME_HEX='+image.hex())
