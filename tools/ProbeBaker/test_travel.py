import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch
from contextlib import redirect_stdout
import io
import session as runner

from travel import CHARACTER, Ready, Trace, Lighting, positions, SMOKE, STAGES, staging


def event(ms, scene=20, group="Group4", mask=0, kind="tick"):
    return f"{ms},{kind},1200,-1,-1,{group},10,{mask},"+"0,"*12+f"{scene},-1,-1,-1,-1,0"


class TravelTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.run = Path(folder.name)
        self.keys = positions(Path(__file__).resolve().parents[2]/"probes.ini")
        self.light = Lighting(self.keys)

    def test_authored_stages(self):
        for key in SMOKE: self.assertIn(key,self.keys)
        self.assertNotEqual(STAGES["1200.Group3"],self.keys["1200.Group4"])
        for key,point in STAGES.items():
            self.assertEqual(staging(key,self.keys[key]),point)
            self.assertEqual(staging(key,(1,2,3)),(1,2,3))
        self.assertEqual(staging("1900",self.keys["1200.Group4"]),self.keys["1200.Group4"])

    def test_change_after_idle(self):
        feed = lambda ms, **kw: self.light.feed(event(ms,**kw),"1200.Group4")
        self.assertFalse(feed(0))
        self.assertFalse(feed(1999))
        self.assertTrue(feed(2000))
        self.assertFalse(feed(2400,mask=2))
        self.assertFalse(feed(3000))
        self.assertFalse(feed(4000,kind='scene'))
        self.assertFalse(feed(5000))
        self.assertFalse(feed(6000,group='Group3'))
        self.assertFalse(feed(7000))
        self.assertTrue(feed(9000))

    def test_override_wins(self):
        for ms in [0,2500]:
            self.assertFalse(self.light.feed(event(ms,11),'1200.Group4'))
        for ms in [3000,5500]:
            ok = self.light.feed(event(ms,11),'1200.Scene11')
        self.assertTrue(ok)

    def test_incomplete_record(self):
        path = self.run/'events'
        trace = Trace(path)
        path.write_bytes(b'a\nb')
        self.assertEqual(trace.lines(),['a'])
        with path.open('ab') as f: f.write(b'c\n')
        self.assertEqual(trace.lines(),['bc'])
        self.assertEqual(trace.lines(),[])

    def test_authorization_and_position(self):
        path = self.run/'ready'
        path.write_text('1200 3 0 1 10 20 30')
        with self.assertRaises(ValueError): Ready.read(path)
        path.write_text(f'1200 3 {CHARACTER} 1 10 20 30')
        ready = Ready.read(path)
        self.assertFalse(ready.arrived(2,(10,20,30)))
        self.assertFalse(ready.arrived(1,(10,-100,30)))
        self.assertTrue(ready.arrived(1,(10,22.2,30)))
        ready.request(self.run,2,1100,(1,2,3))
        self.assertEqual((self.run/'request').read_text(),f'2 1200 3 {CHARACTER} 1100 1 2 3')

    def test_transfer_with_new_world_and_stale_ack(self):
        run = self.run
        commands = []
        frames = iter([
            (1200,2,0,0,'Group4'),       # source ready
            (1200,2,1,1000,'Group4'),    # transfer sent, still in source
            (1100,3,0,2000,'Group4'),    # destination ready
            (1100,3,1,3000,'SEN_Camp'),  # stale acknowledgement
            (1100,3,2,5000,'SEN_Camp'),  # arrival, drain old events
            (1100,3,2,5500,'SEN_Camp'),
            (1100,3,2,7500,'SEN_Camp'),
            (1100,3,2,15500,'SEN_Camp'), # zero mask during the loading tunnel
        ])
        class FakeJob:
            def check(self):
                if (run/'request').exists():
                    fields = (run/'request').read_text().split()
                    commands.append(tuple(map(int,fields[:3])))
                world,instance,seq,ms,group = next(frames)
                (run/'ready').write_text(f'{world} {instance} {CHARACTER} {seq} 1 2 3')
                with (run/'events').open('a') as trace:
                    print(event(ms,12,group).replace(',1200,',f',{world},'),file=trace)

        key = '1100.SEN_Camp'
        calls=[]
        with patch.object(runner.time,'sleep'), redirect_stdout(io.StringIO()):
            runner.drive(FakeJob(),run,Trace(run/'events'),{key:(1,2,3)},[key],
                         warmup=lambda *args:calls.append('warmup'),settled=lambda *args:calls.append('save'))
        self.assertEqual(calls,['warmup','save'])
        self.assertEqual(commands,[(1,1200,2)]*2+[(2,1100,3)]*5)
        self.assertIn('Settled '+key,(run/'travel.log').read_text())

    def test_confirm_arrival_before_spawn_pad_settling(self):
        run=self.run
        result=[]
        frames=iter([(0,0),(1000,12),(4000,12),(5000,0),(5500,11),(6000,11),(8000,11)])
        class Spawning:
            def check(self):
                ms,x=next(frames)
                (run/'ready').write_text(f'1200 2 {CHARACTER} {int(ms>0)} {x} 2 3')
                with (run/'events').open('a') as trace: print(event(ms),file=trace)
        key='1200.Group4'
        with patch.object(runner.time,'sleep'), redirect_stdout(io.StringIO()):
            runner.drive(Spawning(),run,Trace(run/'events'),{key:(0,2,3)},[key],
                         settled=lambda k,s,r:result.append(r.xyz))
        self.assertEqual(result,[(11,2,3)])
        self.assertEqual(list(frames),[])

    def test_locked_login_file_is_retried_without_hiding_login_failures(self):
        with patch.object(runner.time,'sleep'), patch.object(Path,'read_text',
                side_effect=[PermissionError(),'login failed']) as read:
            with self.assertRaisesRegex(RuntimeError,'login.txt'):
                runner.drive(unittest.mock.Mock(),self.run,Trace(self.run/'events'),
                             {'1200':(0,0,0)},['1200'])
            self.assertEqual(read.call_count,2)

    def test_failed_lighting_never_passes(self):
        run = self.run
        clock = [0]
        def advance(_):
            clock[0] += 5
        class WrongScene:
            def check(self):
                seq = (run/'request').read_text().split()[0] if (run/'request').exists() else 0
                (run/'ready').write_text(f'1200 2 {CHARACTER} {seq} 1 2 3')
                with (run/'events').open('a') as trace:
                    print(event(clock[0]*1000,2,'Group3'),file=trace)
        key = '1200.Group4'
        with patch.object(runner.time,'sleep',advance), patch.object(runner.time,'monotonic',lambda:clock[0]), redirect_stdout(io.StringIO()):
            with self.assertRaisesRegex(RuntimeError,'Unresolved'):
                runner.drive(WrongScene(),run,Trace(run/'events'),{key:(1,2,3)},[key])
        log = (run/'travel.log').read_text()
        self.assertEqual(log.count('Retrying'),1)
        self.assertNotIn('Settled',log)

    def test_world_only_sections(self):
        path = self.run/'probes.ini'
        path.write_text('[1800]\nPosition=1,2,3\n[1800.Scene1]\nPosition=4,5,6')
        light = Lighting(positions(path))
        for ms in (0,2500):
            ok = light.feed(event(ms,5,'').replace(',1200,',',1800,'),'1800')
        self.assertTrue(ok)
        self.assertFalse(light.feed(event(3000,1,'').replace(',1200,',',1800,'),'1800'))
        self.assertEqual(light.latest[0],'1800.Scene1')
        self.assertFalse(light.feed(event(4000,5,'Named').replace(',1200,',',1800,'),'1800'))

    def test_invalid_lens(self):
        path = self.run/'probes.ini'
        path.write_text('[1200.A]\nPosition=0,nan,1')
        with self.assertRaises(ValueError): positions(path)


if __name__=='__main__':
    unittest.main()
