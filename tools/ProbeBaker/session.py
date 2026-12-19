"""Private process lifetime and destination state machine."""
import ctypes as ct
from ctypes import wintypes as wt
import os
from pathlib import Path
import subprocess as sp
import time
from travel import staging, Ready, Lighting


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
        self.attach(p)
        return p

    def attach(self,p):
        if not self.k.AssignProcessToJobObject(self.job,int(p._handle)):
            error=ct.get_last_error()
            p.kill()
            p.wait()
            raise ct.WinError(error)
        self.children.append(p)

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
        if self.job:
            self.k.CloseHandle(self.job)
            self.job=None
        for p in self.children: p.wait(timeout=10)


def sockets():
    output = sp.check_output([Path(os.environ['SystemRoot'])/'System32/netstat.exe','-ano','-p','udp'],
                             text=True,errors='replace',creationflags=sp.CREATE_NO_WINDOW)
    for line in output.splitlines():
        cols = line.split()
        if cols and cols[0]=='UDP':
            host,port = cols[1].rsplit(':',1)
            yield host,int(port),int(cols[-1])


def drive(job, run, trace, keys, route, *, settled=None, failed=None, start_seq=0, warmup=None):
    seq = start_seq
    def log(message):
        print(message,flush=True)
        with (run/'travel.log').open('a') as file: print(message,file=file)
    failures = []
    for key in route:
        retries = 0
        lighting = Lighting(keys)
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
            if phase=='login':
                # LU can still have the progress file open for exclusive writing.
                try: status=(run/'login.txt').read_text()
                except (FileNotFoundError,PermissionError): status=''
                if any(s in status for s in ['failed','unexpected','unsupported']):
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
                if phase=='transfer': lighting=Lighting(keys,transferred=True)
                log(f'{seq} {phase} from {ready.world}/{ready.instance} to {key} {xyz}')
                ready.request(run,seq,world,xyz)
                deadline = time.monotonic()+(120 if phase=='transfer' else 35)
            lines = trace.lines()
            if phase=='transfer' or ready.world!=world or ready.ack!=seq:
                lighting.reset()
                continue
            if phase=='teleport':
                if not ready.arrived(seq,xyz): continue
                log(f'Arrived {ready.world}/{ready.instance} at {ready.xyz}')
                anchor=ready
                phase = 'lighting'
                continue  # only use subsequent observations
            # Instances can move a player to a spawn pad after a confirmed
            # arrival. Restart settling there. The camera stays at the lens.
            if anchor.instance!=ready.instance:
                raise RuntimeError('Changed instance during lighting transition')
            if not ready.arrived(seq,anchor.xyz):
                lighting.reset()
                anchor=ready
                continue
            stable = False
            for line in lines:
                stable = lighting.feed(line,key)
                if previous!=lighting.latest:
                    log(f'Observed {lighting.latest}')
                    previous = lighting.latest
            if stable:
                log(f'Settled {key} at {ready.xyz} scene {lighting.latest[1]}')
                if warmup and lighting.transferred: warmup(key,lighting.latest[1],ready)
                if settled: settled(key,lighting.latest[1],ready)
                break
    if failures:
        raise RuntimeError('Unresolved sections: '+', '.join(failures))
