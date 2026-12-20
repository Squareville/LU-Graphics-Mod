"""Verify the stock player ZIP and attach reviewed baseline cubes."""
import argparse
import json
from pathlib import Path
import os
import tempfile
from zipfile import ZipFile, ZIP_DEFLATED
from travel import read_probes
import pack


def assemble(player,folder,target,ini,omit):
    keys,strengths=read_probes(ini)
    records=json.loads((folder/'manifest.json').read_text(encoding='utf-8'))
    if omit-keys.keys(): raise ValueError('Unexpected omitted section')
    sources=set()
    selected={}
    with tempfile.TemporaryDirectory(dir=target.parent) as scratch:
        path=Path(scratch)/'player.zip'
        with ZipFile(player) as src, ZipFile(path,'w',compression=ZIP_DEFLATED) as dest:
            names={x.lower() for x in src.namelist()}
            if not {'d3d9.dll','mods/lugraphics/lugraphics.dll','mods/lugraphics/probes.ini'}<=names or (
                len(names)!=len(src.namelist()) or any(n not in ('install.txt','d3d9.dll','mods/') and
                not n.startswith('mods/lugraphics/') for n in names)):
                raise ValueError('Use the checked CPack player archive')
            for item in src.infolist():
                name=item.filename
                data=src.read(item)
                if name.lower()=='mods/lugraphics/probes.ini' and data.splitlines()!=ini.read_bytes().splitlines():
                    raise ValueError('Player sections differ from authoring file')
                if '..' in name or name.lower().endswith(('.dds','.exe','.py','.pdb','.bmp','.log','.sqlite')):
                    raise ValueError('Unexpected payload '+name)
                dest.writestr(name,data)
            for key,lens in keys.items():
                if key in omit: continue
                record=records.get(key,{})
                if (record.get('format')!=pack.FORMAT or record.get('position')!=list(lens)
                        or record.get('strength',1.0)!=strengths[key]
                        or not record.get('source')):
                    raise ValueError('Missing or outdated bake '+key)
                name=pack.filename(key)
                cube=(folder/name).read_bytes()
                if pack.validate(cube)!=record.get('sha256'): raise ValueError('Changed cube '+key)
                sources.add(record['source'])
                selected[key]=record
                dest.writestr('mods/lugraphics/probes/'+name,cube)
            if len(sources)!=1: raise ValueError('Expected a single baseline build')
            dest.writestr('mods/lugraphics/probes/manifest.json',json.dumps(selected,indent=2,sort_keys=True))
        with ZipFile(path) as archive:
            if archive.testzip(): raise RuntimeError('Invalid player ZIP')
        os.replace(path,target)
    print('Verified',len(selected),'baseline probes. Omitted',sorted(omit))


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('player',type=Path)
    parser.add_argument('folder',type=Path)
    parser.add_argument('target',type=Path)
    parser.add_argument('--omit',action='append',default=[])
    args=parser.parse_args()
    if args.target.suffix.lower()!='.zip' or args.target.resolve()==args.player.resolve():
        parser.error('Choose a separate output ZIP')
    assemble(args.player,args.folder,args.target,Path(__file__).resolve().parents[2]/'probes.ini',set(args.omit))
