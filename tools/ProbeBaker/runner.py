"""Launch and contain only the private server tree and baker client."""
import argparse
import ctypes as ct
from ctypes import wintypes as wt
import os
from pathlib import Path
import subprocess as sp
import tempfile
import time

from stage import OUT, MOD, SERVER, MASTER, CLIENT, LOGS, provision, stage
from travel import SMOKE, staging, Ready, Trace, Lighting, positions


class Processes:
    # Windows job with KILL_ON_JOB_CLOSE, including child WorldServers on timeout.
    def __init__(self):
        self.k = k = ct.WinDLL('kernel32',use_last_error=True)
        k.CreateJobObjectW.restype = wt.HANDLE
        k.SetInformationJobObject.argtypes = [wt.HANDLE,wt.DWORD,ct.c_void_p,wt.DWORD]
        k.AssignProcessToJobObject.argtypes = [wt.HANDLE,wt.HANDLE]
        k.CloseHandle.argtypes = [wt.HANDLE]
        k.OpenProcess.argtypes = [wt.DWORD,wt.BOOL,wt.DWORD]
        k.OpenProcess.restype = wt.HANDLE
        k.IsProcessInJob.argtypes = [wt.HANDLE,wt.HANDLE,ct.POINTER(wt.BOOL)]
        self.job = k.CreateJobObjectW(None,None)
        if ct.sizeof(ct.c_void_p)!=8: raise RuntimeError('Use 64-bit Python')
        # JOBOBJECT_EXTENDED_LIMIT_INFORMATION on x64, BasicLimitInformation.LimitFlags
        limits = (wt.DWORD*36)()
        limits[4] = 0x2000
        if not k.SetInformationJobObject(self.job,9,ct.byref(limits),ct.sizeof(limits)):
            raise ct.WinError(ct.get_last_error())
        self.children = []

    def start(self, exe, **extra):
        p = sp.Popen([exe],cwd=exe.parent,env={**os.environ,**extra},stdin=sp.DEVNULL,
                     stdout=sp.DEVNULL,stderr=sp.DEVNULL,creationflags=sp.CREATE_NO_WINDOW)
        if not self.k.AssignProcessToJobObject(self.job,int(p._handle)):
            p.kill()
            raise ct.WinError(ct.get_last_error())
        self.children.append(p)
        return p

    def owns(self,pid):
        handle = self.k.OpenProcess(0x1000,False,pid)
        if not handle: return False
        try:
            result = wt.BOOL()
            return self.k.IsProcessInJob(handle,self.job,ct.byref(result)) and result.value
        finally:
            self.k.CloseHandle(handle)

    def check(self):
        for p in self.children:
            if p.poll() is not None:
                raise RuntimeError(f'{Path(p.args[0]).name} exited ({p.returncode})')

    def close(self):
        self.k.CloseHandle(self.job)
        for p in self.children: p.wait(timeout=10)


def sockets():
    output = sp.check_output(['netstat','-ano','-p','udp'],text=True,errors='replace')
    for line in output.splitlines():
        cols = line.split()
        if cols and cols[0]=='UDP':
            host,port = cols[1].rsplit(':',1)
            yield host,int(port),int(cols[-1])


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


def drive(job, run, trace, keys, route, *, settled=None, failed=None, start_seq=0):
    seq = start_seq
    lighting = Lighting(keys)
    def log(message):
        print(message,flush=True)
        with (run/'travel.log').open('a') as file: print(message,file=file)
    failures = []
    for key in route:
        retries = 0
        lighting.reset()
        lighting.latest = None
        world = int(key.split('.')[0])
        xyz = staging(key,keys[key])
        phase = 'login'
        deadline = time.monotonic()+120
        previous = None
        while True:
            job.check()
            time.sleep(.25)
            if time.monotonic()>=deadline:
                reason = f'{key} waiting for {phase}, last lighting {lighting.latest}'
                if phase in ('login','transfer') or time.time()-(run/'ready').stat().st_mtime>2:
                    raise TimeoutError(reason)
                if retries:
                    log(f'Failed {reason}')
                    if failed: failed(key,reason)
                    else: failures.append(key)
                    break
                log(f'Retrying {reason}')
                retries += 1
                phase = 'login'
                lighting.reset()
                deadline = time.monotonic()+120
            if phase=='login' and (run/'login.txt').exists():
                if any(s in (run/'login.txt').read_text() for s in ['failed','unexpected','unsupported']):
                    raise RuntimeError('See login.txt for client failure')
            try:
                if time.time()-(run/'ready').stat().st_mtime>2:
                    lighting.reset()
                    continue
                ready = Ready.read(run/'ready')
            except (FileNotFoundError,PermissionError):
                continue
            if phase=='login' or (phase=='transfer' and ready.world==world):
                seq += 1
                phase = 'transfer' if ready.world!=world else 'teleport'
                log(f'{seq} {phase} from {ready.world}/{ready.instance} to {key} {xyz}')
                ready.request(run,seq,world,xyz)
                deadline = time.monotonic()+(120 if phase=='transfer' else 35)
            lines = trace.lines()
            if phase=='transfer' or ready.world!=world or not ready.arrived(seq,xyz):
                lighting.reset()
                continue
            if phase=='teleport':
                log(f'Arrived {ready.world}/{ready.instance} at {ready.xyz}')
                phase = 'lighting'
                continue  # only use subsequent observations
            stable = False
            for line in lines:
                stable = lighting.feed(line,key)
                if previous!=lighting.latest:
                    log(f'Observed {lighting.latest}')
                    previous = lighting.latest
            if stable:
                log(f'Settled {key} at {ready.xyz} scene {lighting.latest[1]}')
                if settled: settled(key,lighting.latest[1],ready)
                break
    if failures:
        raise RuntimeError('Unresolved sections: '+', '.join(failures))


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
