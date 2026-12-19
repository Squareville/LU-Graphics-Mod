"""Windows author application. Baking and export use the same CLI as automation."""
import configparser
import os
from pathlib import Path
import queue
import re
import subprocess
import sys
import threading
import tkinter as tk
from tkinter import filedialog, messagebox, ttk
import bake, pack, session, workspace


class Baker:
    def __init__(self, root):
        self.root=root
        self.worker=None
        self.events=queue.Queue()
        self.client=tk.StringVar()
        self.ini=tk.StringVar(value=str(workspace.ROOT/'probes.ini'))
        self.output=tk.StringVar(value=str(Path.home()/'LU Probes'))
        self.world=tk.StringVar(value='All worlds')
        self.search=tk.StringVar()
        self.force=tk.BooleanVar()
        self.raw=tk.BooleanVar()
        self.status=tk.StringVar()
        self.preview=tk.StringVar()
        self.keys={}
        root.title('LU Probe Baker')
        root.minsize(830,650)
        root.geometry('960x740')
        root.protocol('WM_DELETE_WINDOW',self.close)
        root.columnconfigure(0,weight=1)
        root.rowconfigure(0,weight=1)
        style=ttk.Style()
        style.theme_use('clam')
        bg,card,ink,accent='#16212f','#0c1622','#e7eef7','#61dfca'
        style.configure('.',font=('Segoe UI',10),background=bg,foreground=ink,
                        fieldbackground=card,bordercolor=bg,lightcolor=bg,darkcolor=bg)
        style.configure('Title.TLabel',font=('Segoe UI Semibold',18))
        style.configure('TEntry',padding=5,insertcolor=ink)
        style.configure('TCombobox',padding=5)
        style.map('TCombobox',fieldbackground=[('readonly',card)],foreground=[('readonly',ink)])
        style.configure('TButton',background='#304961',padding=(12,6))
        style.map('TButton',background=[('active','#47657e')])
        style.configure('Bake.TButton',foreground=card,background=accent,font=('Segoe UI Semibold',10))
        style.map('Bake.TButton',background=[('active','#a0f4de')])
        style.configure('Horizontal.TProgressbar',background=accent,troughcolor=card)
        panel=ttk.Frame(root,padding=18)
        panel.grid(sticky='nsew')
        panel.columnconfigure(1,weight=1)
        panel.rowconfigure(5,weight=1)
        ttk.Label(panel,text='LU Probe Baker',style='Title.TLabel').grid(row=0,column=0,columnspan=3,sticky='w',pady=(0,10))
        for i,(label,var) in enumerate([('Unpacked client',self.client),('Probe file',self.ini),('Output folder',self.output)],1):
            ttk.Label(panel,text=label).grid(row=i,column=0,sticky='w')
            entry=ttk.Entry(panel,textvariable=var,state='readonly' if var is self.ini else 'normal')
            entry.grid(row=i,column=1,sticky='ew',padx=10,pady=2)
            ttk.Button(panel,text='Browse…',command=lambda v=var:self.browse(v)).grid(row=i,column=2,sticky='ew')
        filters=ttk.Frame(panel)
        filters.grid(row=4,column=0,columnspan=3,sticky='ew',pady=10)
        self.combo=ttk.Combobox(filters,textvariable=self.world,state='readonly',width=14)
        self.combo.pack(side='left')
        self.combo.bind('<<ComboboxSelected>>',self.refresh)
        ttk.Label(filters,text='Find section').pack(side='left',padx=(15,6))
        ttk.Entry(filters,textvariable=self.search,width=19).pack(side='left')
        self.search.trace_add('write',self.refresh)
        for label,flag in [('Keep raw faces',self.raw),('Rebake current',self.force)]:
            ttk.Checkbutton(filters,text=label,variable=flag).pack(side='right',padx=5)
        body=ttk.Frame(panel)
        body.grid(row=5,column=0,columnspan=3,sticky='nsew')
        body.columnconfigure(0,weight=1)
        body.rowconfigure(0,weight=1)
        self.list=tk.Listbox(body,height=10,font=('Consolas',11),bg=card,fg=ink,bd=0,
                             selectbackground='#255369',highlightthickness=0,exportselection=False)
        self.list.grid(row=0,column=0,sticky='nsew')
        bar=ttk.Scrollbar(body,command=self.list.yview)
        bar.grid(row=0,column=1,sticky='ns')
        self.list.configure(yscrollcommand=bar.set)
        self.list.bind('<<ListboxSelect>>',self.review)
        review=ttk.Frame(body)
        review.grid(row=0,column=2,padx=(16,0))
        ttk.Label(review,textvariable=self.preview,wraplength=410).grid(row=0,columnspan=3,sticky='w')
        self.faces=[]
        for i,name in enumerate(('+X','−X','+Y','−Y','+Z','−Z')):
            face=tk.Label(review,text=name,compound='bottom',width=128,height=150,bg=card,fg=ink,
                          image=tk.PhotoImage(width=1,height=1))
            face.grid(row=i//3+1,column=i%3,padx=2,pady=2)
            self.faces.append(face)
        buttons=ttk.Frame(panel)
        buttons.grid(row=6,column=0,columnspan=3,sticky='ew',pady=10)
        for label,fn in [('Bake selected',lambda:self.start(True)),('Bake world / all',lambda:self.start(False)),
                         ('Export world / all…',lambda:self.start(False,True)),('Open output',self.open_output)]:
            ttk.Button(buttons,text=label,command=fn,style='Bake.TButton' if label=='Bake selected' else 'TButton').pack(side='left',padx=(0,6))
        ttk.Button(buttons,text='Stop',command=self.stop).pack(side='right')
        self.progress=ttk.Progressbar(panel)
        self.progress.grid(row=7,column=0,columnspan=3,sticky='ew')
        ttk.Label(panel,textvariable=self.status).grid(row=8,column=0,columnspan=3,sticky='w',pady=4)
        self.log=tk.Text(panel,height=4,bg=card,fg=ink,font=('Consolas',9),bd=0,state='disabled')
        self.log.grid(row=9,column=0,columnspan=3,sticky='ew')
        self.load(self.ini.get())
        root.after(100,self.poll)

    def browse(self,var):
        if self.worker: return
        if var is self.ini:
            name=filedialog.askopenfilename(filetypes=[('Probe files','*.ini')])
            if name: self.load(name)
        else:
            name=filedialog.askdirectory()
            if name: var.set(name); self.refresh()

    def load(self,name):
        try:
            keys=bake.positions(Path(name))
            bake.select(keys)
        except (OSError,ValueError,KeyError,configparser.Error) as e:
            messagebox.showerror('Probe file',str(e))
            return
        self.ini.set(name)
        self.keys=keys
        self.combo['values']=['All worlds']+sorted({k.partition('.')[0] for k in keys})
        self.world.set('All worlds')
        self.refresh()
        self.status.set(f'{len(keys)} sections loaded. Existing verified probes resume automatically.')

    def refresh(self,*_):
        world=self.world.get()
        self.list.delete(0,'end')
        for k in self.keys:
            if world!='All worlds' and k.partition('.')[0]!=world: continue
            if self.search.get().casefold() in k.casefold(): self.list.insert('end',k)
        self.list.selection_set(0)
        self.review()

    def selected(self):
        index=self.list.curselection()
        return self.list.get(index[0]) if index else None

    def review(self,*_):
        key=self.selected()
        data=None
        self.preview.set('No match')
        if key:
            try:
                blob=(Path(self.output.get())/pack.filename(key)).read_bytes()
                pack.validate(blob)
                data=blob
                self.preview.set(key+'   ·   BC1   /   128 × 128   /   8 mips')
            except FileNotFoundError: self.preview.set(key+'   ·   Awaiting bake')
            except (OSError,ValueError) as e: self.preview.set(str(e))
        for i,face in enumerate(self.faces):
            face.image=tk.PhotoImage(data=pack.decode(data,i),format='PPM') if data else tk.PhotoImage(width=1,height=1)
            face.configure(image=face.image)

    def open_output(self):
        if Path(self.output.get()).is_dir(): os.startfile(Path(self.output.get()).resolve())

    def start(self,single,export=False):
        if self.worker: return
        if not self.output.get() or (not export and not self.client.get()):
            messagebox.showinfo('Folders','Choose a client and output folder first.')
            return
        args=[sys.executable,'-B','-u','-X','utf8',str(workspace.APP/'bake.py'),'--ini',self.ini.get(),'--output',self.output.get()]
        if single:
            if not self.selected(): return
            args+=['--probe',self.selected()]
        elif self.world.get()=='All worlds': args+=['--all']
        else: args+=['--world',self.world.get()]
        if export:
            target=filedialog.asksaveasfilename(defaultextension='.zip',filetypes=[('Probe pack','*.zip')])
            if not target: return
            args+=['--export',target]
        else:
            args+=['--client',self.client.get()]
            if self.raw.get(): args.append('--raw')
            if self.force.get(): args.append('--force')
        self.status.set('Preparing…')
        self.progress['value']=0
        # Include staging helpers in the outer job. The CLI owns a nested
        # job for each game session so it can restart without closing the GUI.
        self.job=session.Processes()
        try:
            self.worker=subprocess.Popen(args,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,
                creationflags=subprocess.CREATE_NO_WINDOW,text=True,encoding='utf-8',errors='replace')
            self.job.attach(self.worker)
        except OSError as exc:
            self.job.close()
            self.worker=None
            messagebox.showerror('Launch failed',str(exc))
            return
        def read(proc):
            with proc.stdout:
                for line in proc.stdout: self.events.put(line)
            self.events.put(proc.wait())
        threading.Thread(target=read,args=(self.worker,),daemon=True).start()

    def poll(self):
        while not self.events.empty():
            line=self.events.get()
            if isinstance(line,int):
                self.job.close()
                self.worker=None
                self.status.set({0:'Complete',1:'Some sections failed. See failures.json.'}.get(line,'Stopped. See log below.'))
                self.review()
                continue
            self.log.configure(state='normal')
            self.log.insert('end',line)
            self.log.see('end')
            self.log.configure(state='disabled')
            self.status.set(line.strip()[:95])
            match=re.match(r'(\d+) current, (\d+) pending',line)
            if match:
                n,m=map(int,match.groups())
                self.progress.configure(maximum=n+m,value=n)
            if match:=re.match(r'Saved (.+) (\d+) of (\d+)',line):
                self.progress.configure(value=int(match[2]),maximum=int(match[3]))
                if self.selected()==match[1]: self.review()
        self.root.after(100,self.poll)

    def stop(self):
        if self.worker: self.job.close()

    def close(self):
        self.stop()
        self.root.destroy()


if __name__=='__main__':
    root=tk.Tk()
    if '--self-test' in sys.argv: root.withdraw()
    app=Baker(root)
    if '--self-test' in sys.argv:
        if len(sys.argv)>2:
            app.output.set(sys.argv[2])
            app.review()
            assert app.faces[0].image.width()==128
        root.update()
        assert app.keys
        root.destroy()
    else: root.mainloop()
