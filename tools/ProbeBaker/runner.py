"""Developer travel smoke test with the local development workspace."""
import argparse
import tempfile
import time
from pathlib import Path
from stage import OUT, MOD, SERVER, MASTER, CLIENT, LOGS, provision, stage
from travel import SMOKE, staging, Ready, Trace, Lighting, positions
from session import Processes, sockets, drive


def await_server(job):
    for _ in range(90):
        job.check()
        ports = set()
        for host,port,pid in sockets():
            if job.owns(pid):
                if host!='127.0.0.1': raise RuntimeError('Unexpected server binding')
                ports.add(port)
        if {21001,22000,22005}<=ports: return
        time.sleep(0.5)
    raise TimeoutError('Local stack failed to bind')


def main():
    ap = argparse.ArgumentParser()
    group = ap.add_mutually_exclusive_group()
    group.add_argument('--all',action='store_true')
    group.add_argument('--world',type=int)
    group.add_argument('--probe')
    ap.add_argument('--plan',action='store_true')
    args = ap.parse_args()
    keys = positions(MOD/'probes.ini')
    route = list(keys) if args.all else SMOKE
    if args.world: route = [k for k in keys if k.partition('.')[0]==str(args.world)]
    if args.probe: route = [args.probe]
    if not route or any(key not in keys for key in route):
        ap.error('Route has missing or unauthored sections')
    if args.plan:
        for key in route: print(key,staging(key,keys[key]))
        return
    if any(port in (21001,22000,22005,23000,23001,23002) for _,port,_ in sockets()):
        raise RuntimeError('Local server ports busy. Leave the existing server untouched.')
    run = Path(tempfile.mkdtemp(prefix='trip-',dir=OUT))
    print(run,flush=True)
    stage()
    secret = provision(run)
    job = Processes()
    try:
        worlds = sorted({key.partition('.')[0] for key in route})
        job.start(MASTER,LU_BAKER_RUN=str(run),LU_BAKER_WORLDS=','+','.join(worlds)+',')
        await_server(job)
        print('Local servers ready',flush=True)
        client = job.start(CLIENT/'legouniverse.exe',LU_BAKER_RUN=str(run),LU_BAKER_LOGIN=secret)
        print('Baker client',client.pid,flush=True)
        for _ in range(120):
            job.check()
            files = list(LOGS.glob(f'LU-env-{client.pid}-*.csv'))
            if files: break
            time.sleep(.5)
        if not files: raise TimeoutError('No environment diagnostics')
        drive(job,run,Trace(max(files,key=lambda f:f.stat().st_mtime_ns)),keys,route)
        print('Travel complete')
    finally:
        job.close()


if __name__=='__main__':
    main()
