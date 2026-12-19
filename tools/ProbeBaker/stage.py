"""Stage a private copy. No dependency on the operator's local player database."""
import re
import secrets
import shutil
import sqlite3
import subprocess as sp
from contextlib import closing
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


def provision(run, *, server=None, cache=None, out=None, reduced=False):
    server,cache,out=server or SERVER,cache or CACHE,out or OUT
    # A fresh database and random local password per invocation.
    db = run/'baker.sqlite'
    if db.exists(): raise RuntimeError('Expected a fresh run')
    settings = dict(auth_server_port='21001',master_server_port='22000',chat_server_port='22005',
                    world_port_start='23000',external_ip='127.0.0.1',master_ip='127.0.0.1',client_location='../Client',
                    sqlite_database_path=db.relative_to(out).as_posix(),database_type='sqlite',
                    web_server_enabled='0',prestart_servers='1',client_net_version='171024')
    settings['sqlite_database_path'] = '../'+settings['sqlite_database_path']
    if reduced:
        settings.update(disable_chat='1',prestart_servers='0',auth_server_port='31001',
                        master_server_port='32000',chat_server_port='32005',world_port_start='33000')
    for f in cache.glob('*config.ini'):
        text = f.read_text(encoding='utf-8-sig')
        for key,value in list(settings.items()):
            text,n = re.subn('(?m)^'+key+'=.*$',key+'='+value,text)
            if n==1: del settings[key]
        (server/f.name).write_text(text)
    if settings: raise RuntimeError('Unexpected server config keys')
    secret = secrets.token_hex(10)
    result = sp.run([server/'MasterServer.exe','-a'],cwd=server,input=f'probebaker\n{secret}\n0\n'.encode(),
                    stdout=sp.DEVNULL,stderr=sp.DEVNULL,creationflags=sp.CREATE_NO_WINDOW,timeout=90)
    # This revision exits 1 on -a because the instance manager was never started.
    # Verify creation against the new DB before accepting that exit.
    if result.returncode not in (0,1) or not db.is_file(): raise RuntimeError('Local account creation failed')
    with closing(sqlite3.connect(db)) as cx, cx:
        rows = cx.execute("SELECT id FROM accounts WHERE name='probebaker' AND gm_level=0").fetchall()
        if len(rows)!=1 or cx.execute('PRAGMA quick_check').fetchone()!=('ok',):
            raise RuntimeError('Invalid disposable database')
        account = rows[0][0]
        key = cx.execute("INSERT INTO play_keys(key_string,key_uses,active) VALUES(?,0,1)",(secrets.token_hex(8),))
        cx.execute("UPDATE accounts SET play_key_id=? WHERE id=?",(key.lastrowid,account))
        cx.execute("INSERT INTO charinfo(id,account_id,name,pending_name,needs_rename,last_login,prop_clone_id) VALUES(900001,?,'ProbeBaker','',0,0,1)",(account,))
        xml = (Path(__file__).parent/'server/character.xml').read_text().replace('{account}',str(account))
        cx.execute('INSERT INTO charxml(id,xml_data) VALUES(900001,?)',(xml,))
    return secret
