import tempfile,unittest,struct,subprocess
from pathlib import Path
import pack

EXE=Path(__file__).resolve().parents[2]/'build/ProbeBaker/ProbeEncode.exe'
class Pack(unittest.TestCase):
    def setUp(self):
        tmp=tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root=Path(tmp.name)
        self.source=self.root/'cube'
        for i,face in enumerate(pack.FACES):
            header=struct.pack('<2sI4xIIiiHHI20x',b'BM',65590,54,40,128,-128,1,32,0)
            (self.root/f'cube-{face}.bmp').write_bytes(header+bytes([0,0,40*i,255])*16384)

    def test_roundtrip(self):
        digest=pack.encode(EXE,self.source,self.root,'1200.Group7 1')
        file=self.root/'1200.Group7 1.dds'
        data=file.read_bytes()
        self.assertEqual(len(data),65744)
        self.assertEqual(pack.validate(data),digest)
        for i in range(6):
            for level in range(8):
                pixels=pack.decode(data,i,level).split(b'\n',3)[3]
                self.assertEqual(len(pixels),3*(128>>level)**2)
                if level==0: self.assertLessEqual(abs(pixels[0]-i*40),5)
        self.assertGreater(pack.decode(data,0,7)[-3],0)
        for corrupted in (data[:-1],bytes(128)+data[128:],data[:128]+bytes(len(data)-128)):
            with self.assertRaises(ValueError): pack.validate(corrupted)
        self.assertNotEqual(subprocess.run([EXE,self.source,file]).returncode,0)
        (self.root/'cube-nz.bmp').write_bytes(b'')
        with self.assertRaises(ValueError): pack.encode(EXE,self.source,self.root,'1200.Group7 1')
        self.assertEqual(file.read_bytes(),data)

    def test_paths(self):
        for key in ('','../x','1200.abc/def','1200.abc:abc','1200.abc\\bar','1200.*'):
            with self.assertRaises(ValueError): pack.filename(key)

if __name__=='__main__': unittest.main()
