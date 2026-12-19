"""Build only the developer plugin and a separate loopback WorldServer."""
import os
import shutil
from pathlib import Path
import subprocess as sp
import xml.etree.ElementTree as ET

HERE = Path(__file__).resolve().parent
MOD = HERE.parents[1]
LOCAL = Path(os.environ.get('WONDERLAND_HOME', r'V:\LEGO Universe\Workspaces\Wonderland'))
OUT = MOD/'build/ProbeBaker'
CACHE = LOCAL/'Cache/Build'


def compiler(arch):
    vswhere = Path(os.environ['ProgramFiles(x86)'])/'Microsoft Visual Studio/Installer/vswhere.exe'
    vs = sp.check_output([vswhere, '-latest', '-products', '*', '-requires',
                          'Microsoft.VisualStudio.Component.VC.Tools.x86.x64',
                          '-property', 'installationPath'], text=True).strip()
    # Only retain compiler search paths. Never log the environment.
    output = sp.check_output(['cmd.exe', '/d', '/c', f'VsDevCmd.bat -no_logo -arch={arch} -host_arch=x64 >nul && set'],
                             cwd=Path(vs)/'Common7/Tools', text=True, errors='replace')
    env = os.environ.copy()
    for line in output.splitlines():
        key, _, value = line.partition('=')
        if key.upper() in ('PATH','INCLUDE','LIB','LIBPATH'):
            env[key.upper()] = value
    def run(*args):
        sp.run([shutil.which(args[0], path=env["PATH"]), *args[1:]], cwd=OUT, env=env, check=True)
    return run


def server():
    # Reuse the local Release build's exact dependencies without rebuilding it.
    project = ET.parse(CACHE/'dWorldServer/WorldServer.vcxproj')
    group, = [g for g in project.findall('{*}ItemDefinitionGroup') if 'Release|x64' in g.get('Condition','')]
    def field(name):
        return group.find('.//{*}'+name).text
    includes = ['/I'+p for p in field('AdditionalIncludeDirectories').split(';') if p and not p.startswith('%')]
    libs = [str((CACHE/'dWorldServer'/p).resolve()) if '\\' in p else p
            for p in field('AdditionalDependencies').split(';') if p and not p.startswith('%')]
    objects = [obj.get('Include').replace('$(Configuration)','Release') for obj in project.findall('.//{*}Object') if obj.get('Include')]
    (OUT/'objects.rsp').write_text('\n'.join('"'+p+'"' for p in objects if p not in libs))
    code = (CACHE/'LocalWorld.cpp').read_text()
    tick = 'Game::zoneManager->Update(deltaTime);'
    main = 'int main(int argc, char** argv)'
    if code.count(main)!=1 or code.count(tick)!=1 or 'ourPort + 2), "127.0.0.1"' not in code:
        raise RuntimeError('Expected Wonderland loopback build')
    if (CACHE/'Loopback.cpp').read_text().count('"127.0.0.1"') < 2:
        raise RuntimeError('Check Cache/Local.cmake network binding')
    code = code.replace(main, '#include "travel.h"\n'+main).replace(tick,tick+'\n            BakerTick();')
    (OUT/'BakerWorld.cpp').write_text(code)
    (OUT/'includes.rsp').write_text(field('AdditionalOptions').replace('%(AdditionalOptions)',''))
    run = compiler('x64')
    run('cl','/c','/nologo','/std:c++20','/EHsc','/MD','/O2','/DNDEBUG','/DWIN32',
                    '/external:W0','/D_WINDOWS','/DWorldServer','/DRC_DISABLE_ASSERTS','/DPROJECT_VERSION="3.0.0"',
                    '/I'+str(HERE/'server'),*includes,'@includes.rsp','BakerWorld.cpp')
    run('link','/nologo','/out:WorldServer.exe','BakerWorld.obj','@objects.rsp',*libs)


def client():
    sdk = Path(os.environ.get('LU_SDK',MOD/'build/lucurate-sdk'))/'Core/lucurate'
    run = compiler('x86')
    defs = (MOD/'companion/lucurate.def').read_text()
    (OUT/'imports.def').write_text(defs+'\n    ?_request_vftable_patch@Lucurate@@YAXPBDHPAX@Z\n')
    run('lib','/nologo','/machine:x86','/def:imports.def','/out:lucurate.lib')
    run('cl','/nologo','/std:c++20','/EHsc','/MD','/LD','/O2','/DNDEBUG','/DWIN32_LEAN_AND_MEAN',
        '/DNOMINMAX','/DPRIVATE_MEMBERS_PUBLIC_FOR_TESTING=private','/DPROTECTED_MEMBERS_PUBLIC_FOR_TESTING=protected',
        '/I'+str(sdk/'include'),'/I'+str(sdk/'include/Game'), HERE/'client/login.cpp',
        sdk/'lib/Game/LwoNetClient/LwoNetClient.cpp',sdk/'lib/Game/LWOInterfaceManager.cpp',
        'lucurate.lib','/FeProbeTravel.dll')


def encoder():
    compiler('x64')('cl','/nologo','/MT','/O2','/std:c++20','/EHsc',HERE/'encode.cpp','/FeProbeEncode.exe')


if __name__ == '__main__':
    OUT.mkdir(parents=True,exist_ok=True)
    server()
    client()
    encoder()
