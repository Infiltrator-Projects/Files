# SPDX-License-Identifier: GPL-3.0-or-later
"""Tiny binary format fixtures, generated independently of the reader."""
from pathlib import Path
import os
import gzip
import struct
import subprocess
import sys
import tempfile
import zlib
import zipfile

exe = Path(sys.argv[1]).resolve(strict=True)

# When building the original, also check the same image loader and scale
# request as ThumbnailCache. Only this test process loads desktop libraries.
matched=[]
def compare_desktop(path, left, right):
    if not os.environ.get('FILES_COMPARE_PREVIEWS'):
        return
    import ctypes as c
    gdk=c.CDLL('libgdk_pixbuf-2.0.so.0')
    load=gdk.gdk_pixbuf_new_from_file_at_scale
    load.restype=c.c_void_p
    load.argtypes=[c.c_char_p,c.c_int,c.c_int,c.c_int,c.c_void_p]
    img=load(os.fsencode(path),192,144,1,None)
    if not img:
        print('Original loader declined', path.suffix)
        return
    def info(field,kind=c.c_int):
        method=getattr(gdk,'gdk_pixbuf_get_'+field)
        method.restype=kind
        method.argtypes=[c.c_void_p]
        return method(img)
    try:
        w,h=info('width'),info('height')
        raw=info('pixels',c.c_void_p)
        for x,expected in [(w//4,left),(3*w//4,right)]:
            sample=c.string_at(raw+(h//2)*info('rowstride')+min(w-1,x)*info('n_channels'),3)
            assert all(abs(a-b)<=2 for a,b in zip(sample,expected)),(path.suffix,w,h,sample,expected)
        matched.append(path.suffix)
        print('Matched original loader', path.suffix)
    finally:
        gdk.g_object_unref(c.c_void_p(img))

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
    cur = struct.pack('<HHHBBBBHHII',0,2,1,2,1,0,0,0,0,len(icon_bitmap),22)+icon_bitmap
    def block(tag, data):
        return tag+struct.pack('<I',len(data))+data+b'\0'*(len(data)%2)
    ani = block(b'RIFF', b'ACON'+block(b'anih',struct.pack('<9I',36,2,2,0,0,0,0,12,1))+
                block(b'LIST',b'fram'+block(b'icon',cur)*2))
    def atom(tag, data, mac=False):
        size=struct.pack('>I',len(data)+8)
        return (tag+size if mac else size+tag)+data
    qtif=atom(b'idsc',bytes(86))+atom(b'idat',samples[0])
    xpm=b'/* XPM */\nstatic const char *pix[]={\n"2 1 2 2",\n"  \tc #f00",\n"aa m black c blue",\n"  aa"};\n'
    xpm2=b'! XPM2\n2 1 2 1\n+ c red\n- c #00000000ffff\n+-\n'
    codes = ''.join(f'{v:09b}' for v in [256,*red,*blue,257])
    for suffix, data in [('cur',cur),('ani',ani),('qtif',qtif),('xpm',xpm),('xpm',xpm2),
                         ('bmp', indexed_bmp),('tiff',tiff(1,red+blue,'>')),
                         ('tif',tiff(32773,b'\x05'+red+blue)),('tiff',tiff(8,zlib.compress(red+blue))),
                         ('tif',tiff(5,int(codes,2).to_bytes(len(codes)//8,'big'))),
                         ('ico',ico(samples[0],32)),('ico',ico(icon_bitmap,32)),('tga',tga),
                         ('ppm',b'P6\n2 1\n255\n'+red+blue),
                         ('pnm',b'P3\n# palette\n2 1\n15\n15 0 0 0 0 15\n')]:
        path=Path(root,'matrix.'+suffix)
        path.write_bytes(data)
        actual=subprocess.check_output([exe,'--thumbnail',path],timeout=8)
        assert actual==b'P6\n192 96\n255\n'+(red*96+blue*96)*96, suffix
        compare_desktop(path,red,blue)
        path.write_bytes(data[:len(data)//2])
        assert subprocess.run([exe,'--thumbnail',path],capture_output=True,timeout=8).returncode==1
    square=png(128,128,2,(b'\0'+red*64+blue*64)*128)
    icns=atom(b'icns',atom(b'ic07',square,True),True)
    path=Path(root,'sample.icns')
    path.write_bytes(icns)
    compare_desktop(path,red,blue)
    assert subprocess.check_output([exe,'--thumbnail',path],timeout=8)==b'P6\n144 144\n255\n'+(red*72+blue*72)*144
    for tag,n in [(b"is32",16),(b"il32",32),(b"ih32",48),(b"it32",128)]:
        mask=atom(tag[1:2]+b'8mk',b'\xff'*(n*n),True)
        raw=((b"\0"+red)*(n//2)+(b"\0"+blue)*(n//2))*n
        packed=(b'\0'*4 if n==128 else b'')+b''.join(
            (bytes((125+n//2,a,125+n//2,b))*n) for a,b in zip(red,blue))
        for image in [raw,packed]:
            path.write_bytes(atom(b"icns",mask+atom(tag,image,True),True))
            actual=subprocess.check_output([exe,'--thumbnail',path],timeout=8)
            assert actual==b'P6\n144 144\n255\n'+(red*72+blue*72)*144
            compare_desktop(path,red,blue)
    xbm=b'#define x_width 2\n#define x_height 1\nstatic unsigned char x_bits[] = {\n 0x01 };\n'
    path=Path(root,'sample.xbm')
    path.write_bytes(xbm)
    compare_desktop(path,bytes(3),b'\xff'*3)
    assert subprocess.check_output([exe,'--thumbnail',path],timeout=8)==b'P6\n192 96\n255\n'+(b'\0'*288+b'\xff'*288)*96
    for suffix,data in [('xbm',xbm[:-5]),('icns',icns[:-1]),('xpm',xpm.replace(b'  aa',b'  ab')),
                        ('ani',ani[:-1]),('qtif',qtif[:-1])]:
        path=Path(root,'broken.'+suffix)
        path.write_bytes(data)
        assert subprocess.run([exe,'--thumbnail',path],capture_output=True,timeout=8).returncode==1
    path=Path(root,'shape.svg')
    document=b'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 20 10">%s</svg>'
    for shape in (
            b'<rect width="50%" height="100%" fill="red"/><rect x="10" width="10" height="10" fill="#00f"/>',
            b'<title>Sample</title><path d="M0 0H10v10H0z" fill="#ff0000"/>'
            b'<g transform="translate(10 0) scale(2)" style="fill: rgb(0,0,255);"><polygon points="0,0 5,0 5,5 0,5"/></g>',
            b'<path d="M0,0 Q5 0 10 0L10 10C6 10 3 10 0 10Z" fill="red"/>'
            b'<path fill="blue" d="m10 0 l10 0 0 10 -10 0z"/>'):
        path.write_bytes(document % shape)
        actual=subprocess.check_output([exe,'--thumbnail',path],timeout=8)
        assert actual==b'P6\n192 96\n255\n'+(red*96+blue*96)*96,shape
        compare_desktop(path,red,blue)
    path.write_bytes(document % (b'<circle cx="5" cy="5" r="4" fill="red"/>'
                    b'<ellipse cx="15" cy="5" rx="4" ry="3" fill="blue"/>'
                    b'<line x1="10" y1="0" x2="10" y2="10" stroke="#0f0" stroke-width="1"/>'))
    actual=subprocess.check_output([exe,'--thumbnail',path],timeout=8).split(b'\n',3)[3]
    for x,colour in ((48,red),(96,b'\0\xff\0'),(144,blue)):
        k=3*(48*192+x)
        assert actual[k:k+3]==colour
    compare_desktop(path,red,blue)
    def check_centres(shape):
        path.write_bytes(document % shape)
        rgb=subprocess.check_output([exe,'--thumbnail',path],timeout=8).split(b'\n',3)[3]
        for x,colour in ((48,red),(144,blue)):
            j=3*(48*192+x)
            assert rgb[j:j+3]==colour,(shape,x,rgb[j:j+3])
        compare_desktop(path,red,blue)
        return rgb

    gradient=(b'<linearGradient id="paint" x1="0" y1="0" x2="20" y2="0" gradientUnits="userSpaceOnUse">'
              b'<stop class="hot" offset="0" stop-color="currentColor"/>'
              b'<stop offset=".5" stop-color="red"/><stop offset=".5" stop-color="#00f"/>'
              b'<stop offset="1" stop-color="blue"/></linearGradient>')
    colours=b'<defs><style type="text/css">.hot { color: #f00; } .cold {color:blue;}</style></defs>'
    check_centres(colours+gradient+b'<rect width="20" height="10" fill="url(#paint)"/>')
    check_centres(colours+gradient+b'<path d="M0,5 H20" stroke-width="3" stroke="url(#paint)"/>')
    check_centres(colours+b'<g transform="rotate(180 10 5)"><path d="M15 1a4 4 0 100 8 A4 4 0 0015 1Z" '
                  b'class="hot" fill="currentColor"/><circle cx="5" cy="5" r="4" class="cold" '
                  b'style="fill:currentColor"/></g>')
    check_centres(b'<defs><rect id="tile" width="10" height="10"/></defs>'
                  b'<g xmlns:xlink="http://www.w3.org/1999/xlink"><use xlink:href="#tile" fill="red"/>'
                  b'<use xlink:href="#tile" x="10" fill="blue"/></g>')
    actual=check_centres(b'<clipPath id="left"><path d="M0 0H10V10H0Z"/></clipPath>'
                  b'<clipPath id="band"><rect width="20" height="4" y="3"/></clipPath>'
                  b'<rect width="20" height="10" fill="blue"/><g clip-path="url(#left)">'
                  b'<g clip-path="url(#band)"><rect width="20" height="10" fill="red"/></g></g>')
    assert actual[:3]==blue
    # The mask converts the source alpha to luminance before compositing.
    actual=check_centres(b'<filter id="white"><feColorMatrix type="matrix" in="SourceGraphic" '
                  b'values="0 0 0 0 1 0 0 0 0 1 0 0 0 0 1 0 0 0 1 0"/></filter>'
                  b'<mask id="side"><g filter="url(#white)"><rect width="10" height="10"/></g></mask>'
                  b'<rect width="20" height="10" fill="blue"/><rect width="20" height="10" '
                  b'fill="red" mask="url(#side)"/>')
    zipped=Path(root,'shape.svgz')
    wire=gzip.compress(path.read_bytes())
    zipped.write_bytes(wire)
    assert subprocess.check_output([exe,'--thumbnail',zipped],timeout=8).split(b'\n',3)[3]==actual
    zipped.write_bytes(wire[:-8]+b'\0'*8)
    assert subprocess.run([exe,'--thumbnail',zipped],capture_output=True,timeout=8).returncode==1
    for bad in (b'<use href="https://example.invalid/remote.svg#tile"/>',
                b'<linearGradient id="a" href="#a"/><rect width="10" height="10" fill="url(#a)"/>',
                b'<script/>',b'<image href="file:///unreadable"/>',b'<path d="M 1e999 0z"/>',
                b'<g>'*40+b'</g>'*40,b'<path d="M0,0 L0,1z" fill="url(test)"/>',b'<g></svg>'):
        path.write_bytes(document % (b'<rect width="1" height="1"/>'+bad))
        assert subprocess.run([exe,'--thumbnail',path],capture_output=True,timeout=8).returncode==1
    print("Passed static SVG geometry, curves, transformations, dimensions and unsupported resource refusal")
    path=Path(root,'boundary.bmp')
    for size in (32*1024*1024,32*1024*1024+1):
        with path.open('wb') as out:
            out.write(b'BM'+struct.pack('<I',size)+bitmap[6:])
            out.truncate(size)
        p=subprocess.run([exe,'--thumbnail',path],capture_output=True,timeout=8)
        assert p.returncode==(size&1)
        if not (size&1): assert p.stdout==b'P6\n192 96\n255\n'+(red*96+blue*96)*96
    if os.environ.get("FILES_COMPARE_PREVIEWS"):
        assert {".bmp",".xpm",".xbm",".tif",".ico",".ppm",".cur",".ani",".qtif"} <= set(matched), matched
        assert matched.count(".icns") >= 8 and matched.count(".svg") == 10, matched
        print("Matched all 10 required SVG fixtures and 8 classic ICNS fixtures with the original loader")
    print('Passed TIFF, BMP through 32 MB, ICO, CUR, ANI, ICNS, QTIF, XPM, XBM, TGA and PNM')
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
