"""Initialize disposable accounts and the loopback server configuration."""
import re
import secrets
import sqlite3
import subprocess as sp
from contextlib import closing
from pathlib import Path


def provision(run, *, server, cache, out, reduced):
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
