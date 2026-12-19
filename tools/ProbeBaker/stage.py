"""Stage a private copy. No dependency on the operator's local player database."""
import re
import shutil
import subprocess as sp
import provision as accounts
from pathlib import Path
from build import OUT, MOD, CACHE, LOCAL

SERVER = OUT/'Server'
CLIENT = OUT/'Client'
LOGS = CLIENT/'mods/LUGraphics/logs'
MASTER = SERVER/'MasterServer.exe'


def mirror_inputs(src,dest):
    result = sp.run(['robocopy', src, dest, '/E','/XJ','/MT:8','/R:1','/W:1','/NFL','/NDL','/NP'],
                    stdout=sp.DEVNULL)
    if result.returncode >= 8:
        raise RuntimeError(f'Could not stage {src}')


def stage():
    source = LOCAL/'Client'
    if not (CLIENT/'res').exists() and shutil.disk_usage(OUT).free < 20*1024**3:
        raise RuntimeError('Allow space for a separate unpacked client')
    for folder in ['res','locales','locale']:
        mirror_inputs(source/folder,CLIENT/folder)
    for folder in ['navmeshes','migrations','qbs','vanity']:
        mirror_inputs(LOCAL/'Server'/folder,SERVER/folder)
    for pattern in ['*.dll','legouniverse.exe','awesomiumprocess.exe','lwo.cfg.default']:
        for f in source.glob(pattern):
            shutil.copyfile(f,CLIENT/f.name)
    boot = (source/'boot.cfg').read_bytes()
    if re.findall(rb'AUTHSERVERIP=\d+:([^,\s]+)',boot)!=[b'127.0.0.1']:
        raise RuntimeError('Expected Wonderland Local boot.cfg')
    boot = re.sub(rb'(?i)(?:AUTOLOGIN\w*|LOGIN_NAME)=[^,\r\n]*,?',b'',boot)
    (CLIENT/'boot.cfg').write_bytes(boot)
    for pattern in ['*.dll','*.luc','*.tsv']:
        for f in (source/'mods').rglob(pattern):
            if 'logs' in f.parts: continue
            target = CLIENT/f.relative_to(source)
            target.parent.mkdir(parents=True,exist_ok=True)
            shutil.copyfile(f,target)
    plugin = CLIENT/'mods/ProbeTravel'
    plugin.mkdir(exist_ok=True)
    shutil.copyfile(OUT/'ProbeTravel.dll',plugin/'ProbeTravel.dll')
    order = (source/'lucurateloadorder.luc').read_text().rstrip()
    order = '\n'.join(line for line in order.splitlines() if line.strip().lower()!='charactersaver')
    (CLIENT/'lucurateloadorder.luc').write_text(order+'\nProbeTravel\n')
    LOGS.mkdir(exist_ok=True,parents=True)
    for name in ['graphics.ini','probes.ini','lights.ini','shadowcasters.ini']:
        shutil.copyfile(MOD/name,LOGS.parent/name)
    (LOGS.parent/'debug.ini').write_text('[Logging]\nLogEnvironment=1\nCaptureFace=0\n')
    for pattern in ['*.dll','MasterServer.exe','ChatServer.exe','AuthServer.exe','blocklist.dcf']:
        for f in CACHE.glob(pattern): shutil.copyfile(f,SERVER/f.name)
    shutil.copyfile(OUT/'WorldServer.exe',SERVER/'WorldServer.exe')
    (SERVER/'logs').mkdir(exist_ok=True)
    (SERVER/'resServer').mkdir(exist_ok=True)
    shutil.copyfile(LOCAL/'Cache/source.sqlite',SERVER/'resServer/CDServer.sqlite')


def provision(run):
    return accounts.provision(run,server=SERVER,cache=CACHE,out=OUT,reduced=False)
