"""World travel and environment checks, independent of camera capture."""
import configparser
import math
from dataclasses import dataclass
from pathlib import Path

CHARACTER = (1 << 60) | 900001
SMOKE = ('1200.Group4','1200.Group3','1100.SEN_Camp','1200.Group4')
# Separate trigger points only for known lenses that resolve to a different
# environment. Custom coordinates always stage at their own lens.
STAGES = {'1200.Group3': (244.0,258.72,-524.0), '1200.Group4': (231.561,262.25,-572.217),
          '1900': (-149.6,1182.99,-652.0)}

def staging(key,lens):
    original=(-143.2,1182.99,-648.8) if key=='1900' else (243.561,264.451,-572.217)
    return STAGES.get(key,lens) if lens==original else lens


def positions(path):
    return read_probes(path)[0]

def read_probes(path):
    ini = configparser.ConfigParser(interpolation=None)
    with path.open(encoding='utf-8-sig') as file:
        ini.read_file(file)
    results = {}
    strengths = {}
    for key in ini.sections():
        world, separator, label = key.partition('.')
        xyz = tuple(map(float,ini[key]['Position'].split(',')))
        if (not world.isascii() or not world.isdecimal() or not 1000<=int(world)<65535
                or world.startswith('0') or (separator and not label.strip()) or len(xyz)!=3
                or not all(math.isfinite(x) and abs(x)<4096 for x in xyz)):
            raise ValueError('Invalid probe '+key)
        results[key] = xyz
        strength=ini.getfloat(key,'Strength',fallback=1.0)
        if not math.isfinite(strength) or strength<0:
            raise ValueError('Invalid probe strength for '+key)
        strengths[key]=strength
    return results,strengths


@dataclass(frozen=True)
class Ready:
    world: int
    instance: int
    ack: int
    xyz: tuple

    @classmethod
    def read(cls, path):
        world, instance, who, seq, *xyz = path.read_text().split()
        if int(who)!=CHARACTER or len(xyz)!=3: raise ValueError('Unexpected character')
        return cls(int(world),int(instance),int(seq),tuple(map(float,xyz)))

    def request(self, run, seq, world, xyz):
        tmp = run/'request.tmp'
        tmp.write_text(' '.join(map(str,(seq,self.world,self.instance,CHARACTER,world,*xyz))))
        tmp.replace(run/'request')

    def arrived(self, seq, target):
        x,y,z = self.xyz
        a,b,c = target
        # Collision can also push the character sideways (e.g. Nimbus Rock).
        return self.ack==seq and math.hypot(x-a,z-c)<=5 and abs(y-b)<=5


class Lighting:
    """Consume complete environment events in order, including transient changes."""
    def __init__(self, keys, *, transferred=False):
        self.keys = keys
        self.transferred=transferred
        self.first=None
        self.reset()
        self.latest = None

    def reset(self):
        self.since = None

    def feed(self, line, expected):
        if line.startswith('# unsupported') or line.startswith('# invalid'):
            raise RuntimeError('Environment diagnostics unavailable')
        cols = line.rstrip().split(',')
        if len(cols)<21 or not cols[0].isdigit(): return False
        ms,world,mask,scene = map(int,(cols[0],cols[2],cols[7],cols[20]))
        override = f'{world}.Scene{scene}'
        actual = f'{world}.{cols[5]}' if cols[5] else str(world)
        if override in self.keys: actual = override
        self.latest = (actual, scene, mask)
        # A transfer can report no animated channels during the warp effect.
        # Allow LU's full transition interval once after a world transfer.
        if self.transferred and actual==expected and self.first is None:
            self.first=ms
        if actual!=expected or mask or scene<0 or cols[1]!='tick':
            self.reset()
            return False
        if self.since is None: self.since = ms
        return ms-self.since>=2000 and (not self.transferred or ms-self.first>=float(cols[6])*1000)


class Trace:
    def __init__(self, path):
        self.path = path
        self.offset = 0

    def lines(self):
        if not self.path.exists(): return []
        with self.path.open('rb') as log:
            log.seek(self.offset)
            data = log.read()
        complete = data[:data.rfind(b'\n')+1]
        self.offset += len(complete)
        return complete.decode('ascii',errors='replace').splitlines()

