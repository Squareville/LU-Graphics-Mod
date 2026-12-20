import hashlib
import json
from pathlib import Path
import unittest
from unittest.mock import patch, Mock
from types import SimpleNamespace
from zipfile import ZipFile
import bake, pack, session as runner, travel, workspace
import test_pack, player

class Jobs(unittest.TestCase):
    setUp=test_pack.Pack.setUp

    def test_baked_strength(self):
        key='1900.Scene1'
        ini=self.root/'test.ini'
        ini.write_text('[1900]\nPosition=0,0,0\n[1900.Scene1]\nPosition=1,2,3\nStrength=0.5')
        keys,strengths=travel.read_probes(ini)
        self.assertEqual(strengths,{'1900':1.0,key:0.5})
        original=(self.root/'cube-nz.bmp').read_bytes()
        digest=pack.encode(test_pack.EXE,self.source,self.root,key,strengths[key])
        data=(self.root/pack.filename(key)).read_bytes()
        self.assertAlmostEqual((pack.decode(data,5)[-3]/200)**2,0.5,delta=0.04)
        self.assertEqual(original,(self.root/'cube-nz.bmp').read_bytes())
        record=dict(source='vanilla',format=pack.FORMAT,position=[1,2,3],sha256=digest,strength=0.5)
        bake.publish(self.root/'manifest.json',{key:record})
        self.assertTrue(bake.reusable(self.root,key,record,'vanilla',keys[key],0.5))
        self.assertFalse(bake.reusable(self.root,key,record,'vanilla',keys[key],1))
        bake.export(self.root,self.root/'ok.zip',keys,[key],strengths)
        with self.assertRaises(ValueError): bake.export(self.root,self.root/'bad.zip',keys,[key],{key:1})
        for bad in ('nan','inf','-1'):
            ini.write_text('[1900]\nPosition=0,0,0\nStrength='+bad)
            with self.assertRaises(ValueError): travel.read_probes(ini)
        _,all_strengths=travel.read_probes(Path(__file__).resolve().parents[2]/'probes.ini')
        for name,s in all_strengths.items():
            self.assertEqual(s,0.5 if name.partition('.')[0]=='1900' else 1.0)

    def test_selection(self):
        keys=travel.positions(Path(__file__).resolve().parents[2]/'probes.ini')
        self.assertIn('1200.Group7 1',bake.select(keys,1200))
        self.assertEqual(bake.select(keys,probe='1200.Group4'),['1200.Group4'])
        self.assertEqual(travel.staging('1200.Group4',(5,6,7)),(5,6,7))
        self.assertNotEqual(travel.staging('1200.Group4',keys['1200.Group4']),keys['1200.Group4'])
        for args in [({},),({'1200.A':0,'1200.a':0},),(keys,65535),(keys,None,'other')]:
            with self.assertRaises(ValueError): bake.select(*args)
        self.assertTrue(travel.Ready(1250,6,11,(-19.466,432.886,-79.443)).arrived(11,(-16.8,435.16,-80.8)))

    def test_resume_and_safe_export(self):
        key='1200.Group7 1'
        file=self.root/pack.filename(key)
        from test_pack import EXE
        digest=pack.encode(EXE,self.source,self.root,key)
        record=dict(source='vanilla',format=pack.FORMAT,position=[1,2,3],sha256=digest)
        bake.publish(self.root/'manifest.json',{key:record})
        self.assertTrue(bake.reusable(self.root,key,record,'vanilla',(1,2,3)))
        self.assertFalse(bake.reusable(self.root,key,record,'vanilla',(1,2,4)))
        self.assertFalse(bake.reusable(self.root,key,record,'custom',(1,2,3)))
        archive=self.root/'pack.zip'
        bake.export(self.root,archive,{key:(1,2,3)},[key])
        saved=archive.read_bytes()
        with ZipFile(archive) as z:
            self.assertEqual(z.namelist(),['mods/LUGraphics/probes/local/'+file.name])
            self.assertEqual(z.read(z.namelist()[0]),file.read_bytes())
        file.write_bytes(file.read_bytes()[:-1])
        self.assertFalse(bake.reusable(self.root,key,record,'vanilla',(1,2,3)))
        with self.assertRaises(ValueError): bake.export(self.root,archive,{key:(1,2,3)},[key])
        self.assertEqual(archive.read_bytes(),saved)

    def test_resource_refresh(self):
        def state():
            tag=hashlib.sha256()
            return workspace.assets(self.root,tag),tag.digest()
        path=self.root/'res/example.nif'
        path.parent.mkdir()
        baseline=state()
        path.write_bytes(b'one')
        original=state()
        path.write_bytes(b'changed')
        later=state()
        self.assertEqual(original[0],later[0])
        self.assertNotEqual(original[1],later[1])
        self.assertNotEqual(original[0],baseline[0])
        self.assertEqual(later,state())

    def test_player_release(self):
        ini=self.root/'probes.ini'
        ini.write_text('[1000]\nPosition=1,2,3\n[1001]\nPosition=0,0,0')
        base=self.root/'dev.zip'
        target=self.root/'player.zip'
        with ZipFile(base,'w') as z:
            for name in ['d3d9.dll','mods/','mods/lugraphics/','mods/lugraphics/lugraphics.dll']:
                z.writestr(name,b'')
            z.write(ini,'mods/lugraphics/probes.ini')
        record=dict(source='stock',format=pack.FORMAT,position=[1,2,3],
                    sha256=pack.encode(test_pack.EXE,self.source,self.root,'1000'))
        bake.publish(self.root/'manifest.json',{'1000':record})
        player.assemble(base,self.root,target,ini,{'1001'})
        with ZipFile(target) as z:
            self.assertEqual(pack.validate(z.read('mods/lugraphics/probes/1000.dds')),record['sha256'])
        original=target.read_bytes()
        with self.assertRaises(ValueError): player.assemble(base,self.root,target,ini,set())
        with ZipFile(base,'a') as z: z.writestr('mods/lugraphics/WorldServer.exe',b'')
        with self.assertRaises(ValueError): player.assemble(base,self.root,target,ini,{'1001'})
        self.assertEqual(target.read_bytes(),original)

    def test_interrupted_job(self):
        ini=self.root/'probes.ini'
        ini.write_text('[1100.A]\nPosition=1,2,3\n[1100.B]\nPosition=4,5,6\n')
        args=SimpleNamespace(ini=ini,world=None,probe=None,plan=False,export=None,raw=False,
            output=self.root/'pack',work=self.root/'work',client=self.root/'game',force=False)
        args.work.mkdir()
        jobs=[]
        def create():
            job=Mock()
            jobs.append(job)
            return job
        def drive(job,run,trace,keys,route,settled,failed,warmup):
            if len(jobs)==1:
                settled(route[0],1,None)
                raise RuntimeError('simulated exit')
            self.assertEqual(route,['1100.B'])
            raise RuntimeError('repeat failure')
        def launch(_,work,run,route): (run/'ready').touch()
        with patch.object(workspace,'fingerprint',return_value=('id','test')), \
             patch.object(workspace,'private_folder',return_value=args.work), \
             patch.object(workspace,'stage_client'), patch.object(workspace,'launch',launch), \
             patch.object(runner,'sockets',return_value=[]), patch.object(runner,'Processes',create), \
             patch.object(runner,'drive',drive), patch.object(bake.time,'sleep'), \
             patch.object(bake,'capture',return_value=args.work/'mock'), patch.object(pack,'encode',return_value='test'):
            self.assertEqual(bake.run_job(args),1)
        self.assertEqual(len(jobs),2)
        for job in jobs: job.close.assert_called_once()
        self.assertEqual(list(json.loads((args.output/'manifest.json').read_text())),['1100.A'])
        self.assertEqual(list(json.loads((args.output/'failures.json').read_text())),['1100.B'])

if __name__=='__main__': unittest.main()
