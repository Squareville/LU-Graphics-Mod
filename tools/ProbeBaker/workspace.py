"""Stage selected game resources privately. Never reuse a play account or profile."""
from contextlib import closing
from pathlib import Path
import hashlib, json, os, re, shutil, sqlite3, subprocess, tempfile, time
import runner, stage

APP=Path(__file__).resolve().parent
ROOT=APP.parent if (APP.parent/'payload').is_dir() else APP.parents[1]/'build/ProbeBaker/release'
PAYLOAD=ROOT/'payload'
PORTS={31001,31002,32000,32005,*range(33000,33100)}
CLIENT_FILES=('legouniverse.exe','awesomiumprocess.exe','lwo.cfg.default','awesomium.dll',
              'binkw32.dll','cop.dll','d3dx9_34.dll','fmodex.dll','fmod_event.dll',
              'icudt42.dll','stlport.5.2.dll','xinput1_3.dll')

def fingerprint(source):
    if not (source/'res/cdclient.fdb').is_file():
        raise ValueError('Select an unpacked LU client folder containing res/cdclient.fdb')
    required=[source/name for name in CLIENT_FILES]
    missing=[p.name for p in required if not p.is_file()]
    if missing: raise ValueError('Missing client files '+', '.join(missing))
    version=hashlib.sha256(required[0].read_bytes()).hexdigest()
    supported=json.loads((PAYLOAD/'clients.json').read_text())
    if version not in supported:
        raise ValueError('Unverified game executable. Select a supported 1.10.64 client.')
    tag=hashlib.sha256(str(source).casefold().encode())
    tag.update(version.encode())
    with (source/'res/cdclient.fdb').open('rb') as stream:
        tag.update(hashlib.file_digest(stream,'sha256').digest())
    identity=tag.hexdigest()
    for file in (PAYLOAD/'Client/d3d9.dll',PAYLOAD/'ProbeEncode.exe',PAYLOAD/'Client/mods/LUGraphics/lights.ini'):
        with file.open('rb') as stream: tag.update(hashlib.file_digest(stream,'sha256').digest())
    return identity,tag.hexdigest()

def private_folder(base,identity):
    if base.is_dir():
        for marker in base.glob('*/baker-owned'):
            if marker.read_text()==identity: return marker.parent
    return base/identity[:12]

def stage_client(source,work,ini,check):
    client=work/'Client'
    if work.exists() and not (work/'baker-owned').is_file():
        raise RuntimeError('Choose a new scratch directory. Existing files are not owned by the baker.')
    if work.is_relative_to(source) or source.is_relative_to(work):
        raise ValueError('Game and scratch directories must be separate')
    work.mkdir(exist_ok=True,parents=True)
    (work/'baker-owned').touch()
    client.mkdir(exist_ok=True)
    if not (client/'res').exists() and shutil.disk_usage(work).free<20*1024**3:
        raise RuntimeError('Allow 20 GiB for a private client copy')
    for name in CLIENT_FILES: shutil.copy2(source/name,client/name)
    for name in ('res','locales','locale'):
        check()
        src=source/name
        if not src.is_dir(): continue
        # Only immutable resources. Keep server SQLite and profile data out.
        proc=subprocess.Popen(['robocopy',src,client/name,'/E','/XJ','/MT:8','/R:1','/W:1',
                               '/NFL','/NDL','/NP','/XF','CDServer.sqlite*'],
                              stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,
                              creationflags=subprocess.CREATE_NO_WINDOW)
        try:
            while proc.poll() is None:
                check()
                time.sleep(.25)
        finally:
            if proc.poll() is None: proc.terminate(); proc.wait()
        if proc.returncode>=8: raise RuntimeError('Failed to copy '+name)
    if (client/'res/CDServer.sqlite').exists(): raise RuntimeError('Unexpected server database in client copy')
    # No saved user boot.cfg, login, third-party plugins or client settings are copied.
    (client/'boot.cfg').write_text('SERVERNAME=0:ProbeBaker,AUTHSERVERIP=0:127.0.0.1,PATCHSERVERIP=0:127.0.0.1,'
        'PATCHSERVERPORT=1:80,LOCALE=0:en_US,LOGGING=1:0,UGCUSE3DSERVICES=7:0,')
    shutil.copytree(PAYLOAD/'Client',client,dirs_exist_ok=True)
    config=client/'mods/LUGraphics'
    shutil.copyfile(ini,config/'probes.ini')
    (config/'logs').mkdir(exist_ok=True)
    return client

def server_session(work,run):
    # Reuse the converted content DB only inside a workspace fingerprinted by FDB.
    srv=work/'Server'
    shutil.copytree(PAYLOAD/'Server',srv,dirs_exist_ok=True)
    for folder in ('logs','resServer','navmeshes','qbs','vanity'):
        (srv/folder).mkdir(exist_ok=True)
    login=stage.provision(run,server=srv,cache=PAYLOAD/'Server',out=work,reduced=True)
    db=srv/'resServer/CDServer.sqlite'
    if not db.is_file(): raise RuntimeError('Server did not convert client data')
    with closing(sqlite3.connect(db)) as con, con:
        con.execute('CREATE TABLE IF NOT EXISTS mapFacesAndHair(id INTEGER, eyes INTEGER, eyebrows INTEGER, mouths INTEGER, haircolor INTEGER, hairstyle INTEGER)')
    return srv,login

def launch(job,work,run,route):
    if any(port in PORTS for _,port,_ in runner.sockets()):
        raise RuntimeError('Private baker ports busy. No processes were closed.')
    srv,secret=server_session(work,run)
    worlds=sorted({k.partition('.')[0] for k in route})
    job.start(srv/'MasterServer.exe',LU_BAKER_RUN=str(run),LU_BAKER_WORLDS=','+','.join(worlds)+',')
    auth=False
    deadline=time.monotonic()+60
    while True:
        job.check()
        ports=set()
        for host,port,pid in runner.sockets():
            if not job.owns(pid): continue
            if host!='127.0.0.1': raise RuntimeError('Unexpected nonlocal server socket')
            ports.add(port)
        if 32000 in ports and not auth:
            time.sleep(1)
            job.start(srv/'AuthServer.exe')
            auth=True
        if {32000,31001}<=ports: break
        if time.monotonic()>deadline: raise TimeoutError('Private server startup')
        time.sleep(.4)
    client=work/'Client'
    logs=client/'mods/LUGraphics/logs'
    old=set(logs.glob('LU-env-*.csv'))
    game=job.start(client/'legouniverse.exe',LU_BAKER_RUN=str(run),LU_BAKER_LOGIN=secret,LU_BAKER_PRIVATE='1')
    for _ in range(120):
        job.check()
        files=set(logs.glob(f'LU-env-{game.pid}-*.csv'))-old
        if files: return runner.Trace(max(files,key=lambda p:p.stat().st_mtime_ns))
        time.sleep(.5)
    raise TimeoutError('Missing camera trace')
