# SPDX-License-Identifier: GPL-3.0-or-later
"""Tiny binary format fixtures, generated independently of the reader."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib
import zipfile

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
    def special(depth, kind, interlace, rows, meta=b''):
        return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR',struct.pack('>IIBBBBB',2,1,depth,kind,0,0,interlace)) +
                meta + chunk(b'IDAT',zlib.compress(rows)) + chunk(b'IEND',b''))
    gif = (b'GIF89a\x02\0\1\0\x80\0\0'+red+blue+b',\0\0\0\0\2\0\1\0\x40\x02\x02\x44\x0a\0;')
    for suffix,data in [('gif',gif),
                        ('png',special(1,3,0,b'\0\x40',chunk(b'PLTE',red+blue))),
                        ('png',special(8,2,1,b'\0'+red+b'\0'+blue)),
                        ('png',special(16,2,0,b'\0'+b''.join(bytes([c,c]) for c in red+blue)))]:
        path=Path(root,'special.'+suffix)
        path.write_bytes(data)
        actual=subprocess.check_output([exe,'--thumbnail',path],timeout=8)
        assert actual==b'P6\n192 96\n255\n'+(red*96+blue*96)*96
    print('Passed GIF, packed palette, Adam7 and 16-bit PNG')
    def ico(image, depth):
        return struct.pack('<HHHBBBBHHII',0,1,1,2,1,0,0,1,depth,len(image),22)+image
    def tiff(method, strip, order='<'):
        fields = [(256,2),(257,1),(258,0),(259,method),(262,2),(273,0),(277,3),(278,1),(279,len(strip))]
        offset = 8+2+len(fields)*12+4
        body = struct.pack(order+'H',len(fields))
        for tag,value in fields:
            if tag==258:
                body += struct.pack(order+'HHII',tag,3,3,offset)
            else:
                body += struct.pack(order+'HHII',tag,4,1,offset+6 if tag==273 else value)
        return ((b'II' if order=='<' else b'MM')+struct.pack(order+'HI',42,8)+body+
                struct.pack(order+'IHHH',0,8,8,8)+strip)
    tga = struct.pack('<BBB9xHHBB',0,0,10,2,1,24,32)+b'\x01'+red[::-1]+blue[::-1]
    icon_bitmap=struct.pack('<IiiHHII16x',40,2,2,1,32,0,8)+red[::-1]+b'\xff'+blue[::-1]+b'\xff'
    indexed_bmp=(struct.pack('<2sI4xI', b'BM',66,62)+struct.pack('<IiiHHII16x',40,2,1,1,1,0,4)+
                  red[::-1]+b'\0'+blue[::-1]+b'\0\x40\0\0\0')
    codes = ''.join(f'{v:09b}' for v in [256,*red,*blue,257])
    for suffix, data in [('bmp', indexed_bmp),('tiff',tiff(1,red+blue,'>')),
                         ('tif',tiff(32773,b'\x05'+red+blue)),('tiff',tiff(8,zlib.compress(red+blue))),
                         ('tif',tiff(5,int(codes,2).to_bytes(len(codes)//8,'big'))),
                         ('ico',ico(samples[0],32)),('ico',ico(icon_bitmap,32)),('tga',tga),
                         ('ppm',b'P6\n2 1\n255\n'+red+blue),
                         ('pnm',b'P3\n# palette\n2 1\n15\n15 0 0 0 0 15\n')]:
        path=Path(root,'matrix.'+suffix)
        path.write_bytes(data)
        actual=subprocess.check_output([exe,'--thumbnail',path],timeout=8)
        assert actual==b'P6\n192 96\n255\n'+(red*96+blue*96)*96, suffix
        path.write_bytes(data[:len(data)//2])
        assert subprocess.run([exe,'--thumbnail',path],capture_output=True,timeout=8).returncode==1
    print('Passed TIFF strips, packed BMP, embedded icons, TGA RLE, ASCII and binary PNM')
    for data in (samples[0][:-2], samples[0][:-1]+b'x',
                 png(2,1,3,b'\0\0\1',chunk(b'PLTE',red)),
                 png(2,1,2,b'\5'+red+blue),png(65536,1000,2,b'\0')):
        path = Path(root,'test.png')
        path.write_bytes(data)
        p = subprocess.run([exe,'--thumbnail',path],capture_output=True,timeout=8)
        assert p.returncode == 1 and not p.stdout
    print('Passed isolated PNG, indexed PNG, alpha, filtering, BMP and invalid image tests')

# Encode a short baseline JPEG scan without a codec library. The DC code
# selects one of 12 magnitude lengths. AC code zero terminates a flat block.
def jpeg_segment(tag, data):
    return bytes((255, tag)) + struct.pack('>H', len(data) + 2) + data

def jpeg(blocks, components, restart=False):
    q = jpeg_segment(0xdb, b'\0' + b'\1' * 64)
    dc = b'\0' + bytes([0,0,0,12] + [0]*12) + bytes(range(12))
    ac = b'\x10\1' + bytes(16)
    tables = jpeg_segment(0xc4, dc + ac)
    ids = range(1, components + 1)
    frame = struct.pack('>BHHB', 8, 8, len(blocks)*8, components)
    frame += b''.join(bytes((i,17,0)) for i in ids)
    scan = bytes([components]) + b''.join(bytes((i,0)) for i in ids) + b'\0\x3f\0'
    out = b'\xff\xd8' + q + tables + jpeg_segment(0xc0,frame)
    if restart:
        out += jpeg_segment(0xdd,b'\0\1')
    out += jpeg_segment(0xda,scan)
    def pack(bits):
        bits += '1'*(-len(bits)%8)
        return bytes(int(bits[i:i+8],2) for i in range(0,len(bits),8)).replace(b'\xff',b'\xff\0')
    bits = ''
    last = [0]*components
    for i, block in enumerate(blocks):
        if restart and i:
            out += pack(bits) + bytes([255, 0xd0+(i-1)%8])
            bits = ''
            last = [0]*components
        for j, value in enumerate(block):
            coefficient = (value-128)*8
            delta = coefficient - last[j]
            last[j] = coefficient
            n = abs(delta).bit_length()
            bits += format(n, '04b')
            if n:
                bits += format(delta if delta > 0 else delta+(1<<n)-1, f'0{n}b')
            bits += '0'
    return out + pack(bits) + b'\xff\xd9'

with tempfile.TemporaryDirectory() as tmp:
    target = Path(tmp,'fixture.JpEg')
    for restart in (False, True):
        for components, blocks in ((1,[(24,), (200,)]), (3, [(24,128,128),(200,128,128)])):
            sample = jpeg(blocks, components, restart)
            target.write_bytes(sample)
            actual = subprocess.run([exe,'--thumbnail',target], check=True, capture_output=True, timeout=8)
            assert actual.stdout == b'P6\n192 96\n255\n'+(bytes([24])*288+bytes([200])*288)*96
    # Reuse the DCT tables, then encode DC and AC as two distinct progressive scans.
    header=jpeg([(128,),(128,)],1).split(b'\xff\xda')[0].replace(b'\xff\xc0',b'\xff\xc2')
    progressive=(header+jpeg_segment(0xda,b'\1\1\0\0\0\0')+b'\0'+
                 jpeg_segment(0xda,b'\1\1\0\1\x3f\0')+b'\x3f\xff\xd9')
    target.write_bytes(progressive)
    assert subprocess.check_output([exe,'--thumbnail',target])==b'P6\n192 96\n255\n'+b'\x80'*(192*96*3)
    print("Passed progressive JPEG DC and AC scans")
    for malformed in (sample[:-3], sample.replace(b'\xff\xd0', b'\xff\xd2'),
                      sample.replace(b'\xff\xc0', b'\xff\xc2'), sample[:48]+bytes(64)):
        target.write_bytes(malformed)
        result = subprocess.run([exe,'--thumbnail',target],capture_output=True, timeout=8)
        assert result.returncode == 1 and not result.stdout
    print("Passed baseline JPEG, grayscale, restart markers and malformed input checks")

    def riff(tag, payload):
        return tag + struct.pack("<I", len(payload)) + payload + b'\0' * (len(payload)%2)

    def video(codec, frame):
        header = riff(b"strh", codec + bytes(48))
        tracks = riff(b"LIST", b"hdrl" + riff(b"LIST", b"strl" + header))
        return riff(b"RIFF", b"AVI " + tracks + riff(b"LIST", b"movi" + frame))

    def render(path, ok=True):
        p = subprocess.run([exe, "--thumbnail", path], timeout=8, capture_output=True)
        assert p.returncode == (0 if ok else 1), (path, p.returncode, p.stderr)
        if not ok:
            assert not p.stdout
        return p.stdout

    movie = Path(tmp, "clip.avi")
    chunk0 = riff(b"00dc", sample)
    good = video(b"vidsMJPG", chunk0 + riff(b"00dc", jpeg([(0,)],1)))
    movie.write_bytes(good)
    assert render(movie) == actual.stdout
    for invalid in (good[:-4], video(b"vidsDIVX",chunk0), video(b"vidsMJPG", riff(b"01dc", sample)),
                    video(b"vidsMJPG",chunk0[:20]), sample):
        movie.write_bytes(invalid)
        render(movie, False)
    print("Passed MJPEG stream, first frame, different stream, length and codec checks")
    for suffix, member, picture, result in (
            ("odt","Thumbnails/thumbnail.png",samples[0],b'P6\n192 96\n255\n'+(red*96+blue*96)*96),
            ("pptx","docProps/thumbnail.jpeg",sample,actual.stdout)):
        document = Path(tmp, "fixture."+suffix)
        for key, data, ok in [(member, picture, True), ("../cover",picture,False),
                              (member, b"malformed",False), (member,b"a"*1048577,False)]:
            with zipfile.ZipFile(document,"w",compression=zipfile.ZIP_DEFLATED) as z:
                z.writestr(key, data)
            assert render(document,ok) == (result if ok else b'')
    print("Passed embedded ODF and Office previews, expansion limits and bad packages")

    # Make page order differ from object order. Only page one is allowed
    # to supply the preview, even if the other image looks usable.
    def pdf(image, codec=b"", trailer=b"", thumb=b"7 0 R", kids=b"4 0 R 3 0 R",
            width=b"2", height=b"1", extra=b""):
        def picture(payload, attrs):
            return (b"<< /Type /XObject /Subtype /Image /ColorSpace /DeviceRGB "
                    b"/BitsPerComponent 8 " + attrs + b" >>\nstream\n" +
                    payload + b"\nendstream")
        objects = [
            b"<< /Type /Catalog /Pages 2 0 R >>",
            b"<< /Type /Pages /Count 2 /MediaBox [0 0 400 200] /Kids ["+kids+b"] >>",
            b"<< /Type /Page /Parent 2 0 R /Resources << >> /Thumb 5 0 R >>",
            b"<< /Type /Page /Parent 2 0 R /Resources << >> /Thumb "+thumb+b" >>",
            picture(blue, b"/Width 1 /Height 1 /Length 3"),
            str(len(image)).encode(),
            picture(image, b"/Length 6 0 R /Width "+width+b" /Height "+height+b" "+codec+extra),
        ]
        data = bytearray(b"%PDF-1.4\n%\xf0\xf1\xf2\xf3\n")
        rows = bytearray(b"0000000000 65535 f \n")
        for i, obj in enumerate(objects, 1):
            rows.extend(b"%010d 00000 n \n" % len(data))
            data.extend(b"%d 0 obj\n" % i + obj + b"\nendobj\n")
        offset = len(data)
        data.extend(b"xref\n0 8\n"+rows+b"trailer\n<< /Root 1 0 R /Size 8 "+
                    trailer+b" >>\nstartxref\n%d\n" % offset + b"%%EOF\n")
        return bytes(data)

    cover = Path(tmp, "document.pdf")
    pixels = red+blue
    for blob, expected in [
            (pdf(pixels), b'P6\n192 96\n255\n'+(red*96+blue*96)*96),
            (pdf(zlib.compress(pixels), b"/Filter /FlateDecode"),
             b'P6\n192 96\n255\n'+(red*96+blue*96)*96),
            (pdf(sample, b"/Filter /DCTDecode", width=b"16", height=b"8"), actual.stdout)]:
        cover.write_bytes(blob)
        assert render(cover) == expected
    for blob in (pdf(pixels)[:-10], pdf(pixels, thumb=b"null"),
                 pdf(pixels, trailer=b"/Encrypt 9 0 R"), pdf(pixels, trailer=b"/Prev 64"),
                 pdf(pixels, kids=b"2 0 R"), pdf(pixels, extra=b" /Length 3"),
                 pdf(pixels, width=b"4294967297"), pdf(pixels, b"/Filter /FlateDecode"),
                 pdf(pixels, b"/Filter /JPXDecode"), pdf(pixels, thumb=b"99 0 R"),
                 pdf(pixels).replace(b"00000 n ", b"00000 f ")):
        cover.write_bytes(blob)
        render(cover, False)
    print("Passed first-page PDF thumbnails, page order, raw RGB, Flate and JPEG, limits and refusals")
