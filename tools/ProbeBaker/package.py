"""Build private candidates from an explicit file list. No personal client config or DB."""
from pathlib import Path
import argparse,hashlib,json,shutil,re,sys,subprocess,os,zipfile
from build import MOD,HERE,OUT,compiler

def runtimes(files):
    vswhere=Path(os.environ['ProgramFiles(x86)'])/'Microsoft Visual Studio/Installer/vswhere.exe'
    vs=Path(subprocess.check_output([vswhere,'-latest','-products','*','-requires',
        'Microsoft.VisualStudio.Component.VC.Tools.x86.x64','-property','installationPath'],text=True).strip())
    for arch,target in [('x86','Client'),('x64','Server')]:
        folder=sorted((vs/'VC/Redist/MSVC').glob('*/'+arch+'/Microsoft.VC*.CRT'))[-1]
        for name in ['msvcp140.dll','vcruntime140.dll']+(['vcruntime140_1.dll'] if arch=='x64' else []):
            copy(folder/name,files/target/name)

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
    copy(HERE/'AUTHOR.md',root/'README.md')
    copy(HERE/'DISTRIBUTION.md',root/'DISTRIBUTION.md')
    for name in ('bake.py','gui.py','pack.py','session.py','provision.py','travel.py','workspace.py','server/character.xml'):
        copy(HERE/name,root/'app'/name)
    run=compiler('x64')
    for name,flags in [('ProbeBaker.exe',[]),('LU Probe Baker.exe',['/DBAKER_GUI'])]:
        run('cl','/nologo','/MT','/O2','/std:c++20','/EHsc',*flags,HERE/'launcher.cpp','user32.lib','/Fe'+str(root/name))

def copy(src,dst):
    dst.parent.mkdir(exist_ok=True,parents=True)
    shutil.copy2(src,dst)

def payload(root,server,stage,clients):
    files=root/'payload'
    runtimes(files)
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
        src=OUT/name if name=='WorldServer.exe' else stage/'Server'/name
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

def archive(root,target):
    with zipfile.ZipFile(target,'x',compression=zipfile.ZIP_DEFLATED) as z:
        for p in sorted(root.rglob('*')):
            if not p.is_file(): continue
            name=p.relative_to(root).as_posix()
            if p.name.lower() in ('legouniverse.exe','boot.cfg','lwo.xml') or p.suffix.lower() in (
                    '.fdb','.sqlite','.db','.bmp','.pdb','.pyc','.log','.csv','.cpp','.h','.obj','.lib'):
                raise ValueError('Unexpected author file '+name)
            z.write(p,name)
    with zipfile.ZipFile(target) as z:
        if z.testzip(): raise RuntimeError('Archive verification failed')

if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--server',required=True,type=Path)
    parser.add_argument('--stage',type=Path,default=OUT)
    parser.add_argument('--client',required=True,type=Path,action='append')
    parser.add_argument('--candidate',type=Path,help='New empty author candidate directory to archive')
    args=parser.parse_args()
    root=args.candidate.resolve() if args.candidate else OUT/'release'
    if args.candidate: root.mkdir(parents=True)
    payload(root,args.server,args.stage,args.client)
    application(root)
    if args.candidate: archive(root,root.with_name(root.name+'.zip'))
