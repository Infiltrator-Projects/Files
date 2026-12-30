# SPDX-License-Identifier: GPL-3.0-or-later
"""Tiny binary format fixtures, generated independently of the reader."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib

exe = Path(sys.argv[1]).resolve(strict=True)

def chunk(tag, data):
    return struct.pack('>I', len(data)) + tag + data + struct.pack('>I', zlib.crc32(tag + data))

def png(w, h, kind, raw, metadata=b''):
    header = struct.pack('>IIBBBBB', w, h, 8, kind, 0, 0, 0)
    stream = zlib.compress(raw)
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', header) + metadata +
            chunk(b'IDAT', stream[:2]) + chunk(b'IDAT', stream[2:]) + chunk(b'IEND', b''))

red = bytes((255,0,0))
blue = bytes((0,0,255))
samples = [
    png(2,1,2,b'\0'+red+blue),
    png(2,1,2,b'\1'+red+b'\1\0\xff'),
    png(2,1,3,b'\0\0\1',chunk(b'PLTE',red+blue)),
    png(2,1,6,b'\0'+red+b'\xff'+blue+b'\xff')
]
bitmap = (struct.pack('<2sI4xI', b'BM', 62, 54) +
          struct.pack('<IiiHHII16x', 40,2,1,1,24,0,8) + red[::-1]+blue[::-1]+b'\0\0')
if len(sys.argv)==3:
    Path(sys.argv[2]).write_bytes(samples[0])
    sys.exit(0)
with tempfile.TemporaryDirectory() as root:
    for i, data in enumerate(samples + [bitmap]):
        path = Path(root, 'test.bmp' if data==bitmap else 'test.png')
        path.write_bytes(data)
        p = subprocess.run([exe, '--thumbnail', path], capture_output=True, timeout=8)
        assert p.returncode == 0, (i,p.stderr)
        assert p.stdout == b'P6\n192 96\n255\n' + (red*96+blue*96)*96
    for data in (samples[0][:-2], samples[0][:-1]+b'x',
                 png(2,1,3,b'\0\0\1',chunk(b'PLTE',red)),
                 png(2,1,2,b'\5'+red+blue),png(65536,1000,2,b'\0')):
        path = Path(root,'test.png')
        path.write_bytes(data)
        p = subprocess.run([exe,'--thumbnail',path],capture_output=True,timeout=8)
        assert p.returncode == 1 and not p.stdout
    print('Passed isolated PNG, indexed PNG, alpha, filtering, BMP and invalid image tests')
