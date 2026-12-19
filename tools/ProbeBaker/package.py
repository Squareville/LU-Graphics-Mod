"""Build private candidates from an explicit file list. No personal client config or DB."""
from pathlib import Path
import argparse,hashlib,json,shutil,re,sys
from build import MOD,HERE,OUT,compiler

def application(root):
    runtime=root/'runtime'
    src=Path(sys.base_prefix)
    if sys.version_info[:2]!=(3,14): raise RuntimeError('Package with Windows Python 3.14 x64')
    for name in ('python.exe','pythonw.exe','python3.dll','python314.dll','vcruntime140.dll','vcruntime140_1.dll','LICENSE.txt'):
        copy(src/name,runtime/name)
    for name in ('_bz2.pyd','_ctypes.pyd','_elementtree.pyd','_hashlib.pyd','_lzma.pyd','_queue.pyd',
                 '_sqlite3.pyd','_tkinter.pyd','_zstd.pyd','libcrypto-3.dll','libffi-8.dll','libtommath.dll',
                 'pyexpat.pyd','sqlite3.dll','tcl90.dll','tcl9tk90.dll','unicodedata.pyd','zlib1.dll'):
        copy(src/'DLLs'/name,runtime/'DLLs'/name)
    for name in ('Lib','tcl'):
        shutil.copytree(src/name,runtime/name,dirs_exist_ok=True,ignore=shutil.ignore_patterns(
            'site-packages','__pycache__','*.pyc','*.lib','*.sh','test','tests','idlelib','ensurepip','venv','turtledemo'))
    (runtime/'python314._pth').write_text('.\nLib\nDLLs\n../app\n')
    for name in ('build.py','bake.py','gui.py','pack.py','runner.py','stage.py','travel.py','workspace.py','server/character.xml'):
        copy(HERE/name,root/'app'/name)
    run=compiler('x64')
    for name,flags in [('ProbeBaker.exe',[]),('LU Probe Baker.exe',['/DBAKER_GUI'])]:
        run('cl','/nologo','/MT','/O2','/std:c++20','/EHsc',*flags,HERE/'launcher.cpp','user32.lib','/Fe'+str(root/name))

def copy(src,dst):
    dst.parent.mkdir(exist_ok=True,parents=True)
    shutil.copy2(src,dst)

def payload(root,server,stage,clients):
    files=root/'payload'
    assets=files/'Client'
    mods=assets/'mods'
    config=mods/'LUGraphics'
    versions={hashlib.sha256((client/'legouniverse.exe').read_bytes()).hexdigest() for client in clients}
    copy(OUT/'ProbeEncode.exe',files/'ProbeEncode.exe')
    (files/'clients.json').write_text(json.dumps(sorted(versions)))
    copy(MOD/'build/author/Release/d3d9.dll',assets/'d3d9.dll')
    copy(OUT/'ProbeTravel.dll',mods/'ProbeTravel/ProbeTravel.dll')
    # Local-only review build. Loader binaries are kept apart from all sources.
    for name in ('dinput8.dll','mods/Lucurate/Lucurate.dll','mods/lucuratethirdparty/lucuratethirdparty.dll',
                 'mods/GameVersionChanger/GameVersionChanger.dll','mods/GameVersionChanger/gameversion.luc',
                 'mods/GameVersionChanger/netversion.luc','mods/LUGraphics/LUGraphics.dll',
                 'mods/LUGraphics/Data/Objects.tsv','mods/LUGraphics/Data/Emitters.tsv'):
        copy(stage/'Client'/name,assets/name)
    (assets/'lucurateloadorder.luc').write_text('Lucurate\nGameVersionChanger\nLUGraphics\nProbeTravel\n')
    for name in ('lights.ini','shadowcasters.ini'): copy(MOD/name,config/name)
    copy(MOD/'probes.ini',root/'probes.ini')
    profile=(MOD/'graphics.ini').read_text()
    for key,value in [('PBR',1),('SSR',0),('Bloom',0),('Bokeh',0)]:
        profile,n=re.subn(r'(?ms)(^\['+key+r'\]\n[^\[]*?^Enabled=)\d+',lambda m:m[1]+str(value),profile)
        if n!=1: raise ValueError(key)
    (config/'graphics.ini').write_text(profile)
    (config/'debug.ini').write_text('[Logging]\nLogEnvironment=1\nCaptureFace=1\n')
    srv=files/'Server'
    for name in ('MasterServer.exe','AuthServer.exe','WorldServer.exe','libmariadb.dll','mariadbcpp.dll','z.dll'):
        src=stage/name if name=='WorldServer.exe' else stage/'Server'/name
        if name=='WorldServer.exe' and 'LU_BAKER_WORLDS'.encode('utf-16le') not in src.read_bytes():
            raise ValueError('Rebuild the travel server before packaging')
        copy(src,srv/name)
    for name in ('authconfig.ini','masterconfig.ini','chatconfig.ini','sharedconfig.ini','worldconfig.ini','blocklist.dcf'):
        copy(server/'resources'/name,srv/name)
    shutil.copytree(stage/'Server/migrations',srv/'migrations',dirs_exist_ok=True)
    copy(server/'LICENSE',root/'licenses/Server.txt')
    copy(MOD/'LICENSE',root/'licenses/LUGraphics.txt')
    copy(MOD/'third_party/ltc/LICENSE',root/'licenses/LTC.txt')
    copy(MOD/'third_party/ltc/source.txt',root/'licenses/LTC-source.txt')
    copy(MOD/'third_party/stlport/LICENSE',root/'licenses/STLport.txt')
    (root/'LOCAL-ONLY.txt').write_text('Private test build. Third party redistribution and corresponding server source review pending. Do not publish.\n')

if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--server',required=True,type=Path)
    parser.add_argument('--stage',type=Path,default=OUT)
    parser.add_argument('--client',required=True,type=Path,action='append')
    args=parser.parse_args()
    payload(OUT/'release',args.server,args.stage,args.client)
    application(OUT/'release')
