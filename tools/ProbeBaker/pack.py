"""Offline cube validation, encoding and atomic per-section publication."""
from pathlib import Path
import hashlib, os, struct, subprocess, tempfile

FACES=('px','nx','py','ny','pz','nz')
MIPS=tuple(max(1,32>>m)**2*8 for m in range(8))
SIZE=128+6*sum(MIPS)
FORMAT='LU-BC1-GGX-1'

def filename(section):
    if (not section or not section[0].isdigit() or section[-1] in ' .' or
            any(ord(c)<32 or c in '<>:"/\\|?*' for c in section)):
        raise ValueError('Unsafe probe section')
    return section+'.dds'

def validate(data):
    if len(data)!=SIZE: raise ValueError('Incorrect DDS file size')
    fields=struct.unpack_from('<32I',data)
    if fields!=(0x20534444,124,0xa1007,128,128,MIPS[0],0,8,*([0]*11),
                32,4,0x31545844,*([0]*5),0x401008,0xfe00,0,0,0):
        raise ValueError('Unsupported DDS layout')
    if any(a<=b for a,b in struct.iter_unpack('<HH4x',data[128:])):
        raise ValueError('Expected opaque BC1 blocks')
    return hashlib.sha256(data).hexdigest()

def verify_raw(prefix):
    hashes=set()
    for face in FACES:
        file=Path(f'{prefix}-{face}.bmp')
        if file.stat().st_size!=65590: raise ValueError(f'Incomplete {face}')
        data=file.read_bytes()
        if (data[:2]!=b'BM' or struct.unpack_from('<IIiiHHI',data,10)!=(54,40,128,-128,1,32,0)):
            raise ValueError(f'Invalid BMP layout on {face}')
        hashes.add(hashlib.sha256(data[54:]).digest())
    if len(hashes)==1: raise ValueError('All six faces are identical')

def encode(exe,prefix,directory,section,strength=1.0):
    target=directory/filename(section)
    verify_raw(prefix)
    directory.mkdir(exist_ok=True,parents=True)
    with tempfile.TemporaryDirectory(dir=directory) as tmp:
        candidate=Path(tmp)/'candidate.dds'
        if strength!=1.0:
            # EnvironmentSpecular decodes RGB by squaring it. Scale linear
            # radiance before GGX filtering and BC1 compression, leaving raw
            # captures, alpha and the independent SSR path untouched.
            gain=strength**0.5
            lut=bytes(min(255,round(i*gain)) for i in range(256))
            adjusted=Path(tmp)/'scaled'
            for face in FACES:
                bmp=bytearray(Path(f'{prefix}-{face}.bmp').read_bytes())
                for channel in range(3):
                    bmp[54+channel::4]=bmp[54+channel::4].translate(lut)
                Path(f'{adjusted}-{face}.bmp').write_bytes(bmp)
            prefix=adjusted
        subprocess.run([exe,prefix,candidate],check=True,timeout=60,
                       creationflags=subprocess.CREATE_NO_WINDOW)
        digest=validate(candidate.read_bytes())
        os.replace(candidate,target)
    return digest

def decode(data,face,mip=0):
    """Opaque BC1 to PPM for native Tk review, including 2x2 and 1x1 mips."""
    if not 0<=face<6 or not 0<=mip<8: raise ValueError('Invalid cube coordinates')
    edge=128>>mip
    offset=128+face*sum(MIPS)+sum(MIPS[:mip])
    out=bytearray(3*edge*edge)
    def rgb(n):
        r,g,b=n>>11,n>>5&63,n&31
        return (r*8+(r>>2),g*4+(g>>4),b*8+(b>>2))
    for y in range(0,edge,4):
        for x in range(0,edge,4):
            a,b,bits=struct.unpack_from('<HHI',data,offset)
            offset+=8
            u,v=rgb(a),rgb(b)
            palette=[bytes(u),bytes(v)]+[bytes((k*i+(3-k)*j)//3 for i,j in zip(u,v)) for k in (2,1)]
            for j in range(min(edge,4)):
                for i in range(min(edge,4)):
                    at=3*((y+j)*edge+x+i)
                    out[at:at+3]=palette[bits>>(8*j+2*i)&3]
    return f'P6\n{edge} {edge}\n255\n'.encode()+out
