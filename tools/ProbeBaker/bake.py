"""Unattended jobs. Only a complete validated cube replaces an existing output."""
import argparse, configparser, json, os, shutil, subprocess, sys, tempfile, time, zipfile
from pathlib import Path
import pack, session as runner, workspace
from travel import Ready, Lighting, positions, read_probes

def heartbeat(path):
    deadline=time.monotonic()+2
    while time.monotonic()<deadline:
        try:
            frame=Ready.read(path)
            if time.time()-path.stat().st_mtime<=2: return frame
        except (PermissionError,FileNotFoundError):
            pass
        time.sleep(.025)
    raise TimeoutError('Lost player heartbeat')

def capture(job,run,trace,keys,key,scene,ready,seq):
    request=run/'capture.tmp'
    request.write_text(' '.join(map(str,(seq,key.replace(' ','|'),scene,*keys[key]))),encoding='ascii')
    request.replace(run/'capture')
    done=run/f'capture-{seq}.done'
    deadline=time.monotonic()+35
    lighting=Lighting(keys)
    while True:
        job.check()
        if time.monotonic()>deadline: raise TimeoutError('Camera timeout')
        for line in trace.lines():
            lighting.feed(line,key)
            if lighting.latest and lighting.latest!=(key,scene,0):
                raise RuntimeError(f'Lighting changed {lighting.latest}')
        frame=heartbeat(run/'ready')
        if ((frame.world,frame.instance)!=(ready.world,ready.instance) or
                not frame.arrived(ready.ack,ready.xyz)):
            raise RuntimeError('Player moved during capture')
        if done.exists(): break
        time.sleep(.1)
    result=done.read_text().strip()
    if result!='ok': raise RuntimeError(result)
    return run/f'cube-{seq}'

def publish(path,obj):
    tmp=path.with_suffix('.tmp')
    tmp.write_text(json.dumps(obj,indent=2,sort_keys=True)+'\n',encoding='utf-8')
    tmp.replace(path)

def reusable(output,key,record,source,lens,strength=1.0):
    if record.get('strength',1.0)!=strength: return False
    if record.get('source')!=source or record.get('position')!=list(lens) or record.get('format')!=pack.FORMAT:
        return False
    try: return pack.validate((output/pack.filename(key)).read_bytes())==record.get('sha256')
    except (OSError,ValueError): return False

def select(keys,world=None,probe=None):
    if probe and probe not in keys: raise ValueError('Unknown section '+probe)
    result=[key for key in keys if (not probe or key==probe) and (not world or key.partition('.')[0]==str(world))]
    if not result: raise ValueError('No authored sections selected')
    if len(set(k.casefold() for k in keys))!=len(keys): raise ValueError('Duplicate probe filename')
    for key in keys:
        pack.filename(key)
        if not key.isascii() or len(key)>95: raise ValueError('Unsupported section '+key)
    return result

def export(output,target,keys,route,strengths=None):
    if target.suffix.lower()!='.zip': raise ValueError('Choose a .zip filename')
    records=json.loads((output/'manifest.json').read_text(encoding='utf-8'))
    sources=set()
    with tempfile.TemporaryDirectory(dir=target.parent) as folder:
        temp=Path(folder)/'export.zip'
        with zipfile.ZipFile(temp,'w',compression=zipfile.ZIP_DEFLATED) as archive:
            for key in route:
                record=records.get(key,{})
                if record.get('strength',1.0)!=(strengths or {}).get(key,1.0):
                    raise ValueError('Rebake after changing strength for '+key)
                if not record.get('source') or record.get('position')!=list(keys[key]) or record.get('format')!=pack.FORMAT:
                    raise ValueError('Missing or outdated bake for '+key)
                sources.add(record['source'])
                if len(sources)>1: raise ValueError('Rebake selection with a single client and renderer')
                name=pack.filename(key)
                data=(output/name).read_bytes()
                if pack.validate(data)!=record.get('sha256'): raise ValueError('Checksum failed for '+key)
                archive.writestr('mods/LUGraphics/probes/local/'+name,data)
        os.replace(temp,target)
    print('Exported',len(route),'probes to',target)

def run_job(args):
    ini=args.ini.resolve()
    keys,strengths=read_probes(ini)
    route=select(keys,args.world,args.probe)
    if args.export:
        export(args.output.resolve(),args.export.resolve(),keys,route,strengths)
        return 0
    if args.plan:
        for key in route: print(key,*keys[key],'Strength='+str(strengths[key]))
        return 0
    if not args.client: raise ValueError('Select a client folder')
    source=args.client.resolve()
    output=args.output.resolve()
    if output.is_relative_to(source): raise ValueError('Bake outside your game folder, then export the pack')
    identity,tag=workspace.fingerprint(source)
    work=workspace.private_folder(args.work.resolve(),identity)
    if len(str(work))>170: raise ValueError('Choose a shorter working folder path')
    output.mkdir(exist_ok=True,parents=True)
    path=output/'manifest.json'
    records=json.loads(path.read_text(encoding='utf-8')) if path.exists() else {}
    pending=[key for key in route if args.force or not reusable(output,key,records.get(key,{}),tag,keys[key],strengths[key])]
    print(f'{len(route)-len(pending)} current, {len(pending)} pending',flush=True)
    if not pending: return 0
    if any(p in workspace.PORTS for _,p,_ in runner.sockets()): raise RuntimeError('Baker ports in use')
    print('Preparing private client',flush=True)
    workspace.stage_client(source,work,ini,lambda:None,identity)
    report=output/'failures.json'
    failures=json.loads(report.read_text(encoding='utf-8')) if report.exists() else {}
    for key in route: failures.pop(key,None)
    attempts={}
    while pending:
        run=Path(tempfile.mkdtemp(prefix='trip-',dir=work))
        print('Run',run,flush=True)
        job=runner.Processes()
        sequence=0
        def failed(key,why):
            failures[key]=str(why)
            pending.remove(key)
            publish(output/'failures.json',failures)
            print('Failed',key,why,flush=True)
        def sweep(key,scene,ready):
            nonlocal sequence
            sequence+=1
            return capture(job,run,trace,keys,key,scene,ready,sequence)
        def warmup(key,scene,ready):
            # The loading tunnel can finish partway through the first sweep
            # even with a matching idle environment. Never publish that sweep.
            prefix=sweep(key,scene,ready)
            for f in pack.FACES: Path(f'{prefix}-{f}.bmp').unlink(missing_ok=True)
        def settled(key,scene,ready):
            prefix=sweep(key,scene,ready)
            try:
                digest=pack.encode(workspace.PAYLOAD/'ProbeEncode.exe',prefix,output,key,strengths[key])
            except (ValueError,subprocess.SubprocessError) as exc:
                raise RuntimeError('Encoding failed for '+key+' '+str(exc)) from exc
            records[key]=dict(position=list(keys[key]),strength=strengths[key],source=tag,sha256=digest,scene=scene,format=pack.FORMAT)
            publish(path,records)
            if args.raw:
                folder=output/'raw'/key
                folder.mkdir(exist_ok=True,parents=True)
                for f in pack.FACES: shutil.copyfile(f'{prefix}-{f}.bmp',folder/(f+'.bmp'))
            for f in pack.FACES: Path(f'{prefix}-{f}.bmp').unlink(missing_ok=True)
            pending.remove(key)
            print('Saved',key,len(route)-len(pending),'of',len(route),flush=True)
        try:
            trace=workspace.launch(job,work,run,pending)
            runner.drive(job,run,trace,keys,pending.copy(),settled=settled,failed=failed,warmup=warmup)
        except (TimeoutError,RuntimeError) as exc:
            if not pending: raise
            key=pending[0]
            if attempts.get(key):
                if not (run/'ready').exists(): raise RuntimeError('Startup failed twice. '+str(exc)) from exc
                failed(key,exc)
            else:
                attempts[key]=1
                print('Restarting after',key,str(exc),flush=True)
        finally:
            job.close()
        if pending: time.sleep(2)
    publish(report,failures)
    count=sum(key in failures for key in route)
    print('Finished',len(route)-count,'of',len(route),flush=True)
    return int(count>0)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--client',type=Path)
    parser.add_argument('--ini',type=Path,default=workspace.ROOT/'probes.ini')
    parser.add_argument('--output',type=Path,default=Path.home()/'LU Probes')
    parser.add_argument('--work',type=Path,default=Path(os.environ['LOCALAPPDATA'])/'LUProbeBaker')
    group=parser.add_mutually_exclusive_group(required=True)
    group.add_argument('--all',action='store_true')
    group.add_argument('--world',type=int)
    group.add_argument('--probe')
    parser.add_argument('--force',action='store_true',help='Recapture selected sections even when up to date')
    parser.add_argument('--export',type=Path,help='Verify and export selection to a ZIP instead of baking')
    parser.add_argument('--plan',action='store_true')
    parser.add_argument('--raw',action='store_true',help='Copy source BMPs to the review directory')
    args=parser.parse_args()
    if args.plan or args.export: return run_job(args)
    with workspace.exclusive(): return run_job(args)

if __name__=='__main__':
    try: sys.exit(main())
    except (OSError,ValueError,RuntimeError,configparser.Error,subprocess.SubprocessError,KeyError) as exc:
        print('Stopped:',exc,file=sys.stderr)
        sys.exit(2)
