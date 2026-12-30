#!/usr/bin/env python3
"""apfs-extract.py APFS_TOOL IMAGE DIR: the port's own ramdisk image back into a directory, for mkapfs.py
(tools/metal/test-ramdisk.sh). Only images whose files are all root's, as mkapfs.py makes them without a manifest."""
import subprocess,sys,os,pathlib
tool,img,out=sys.argv[1:4]; out=pathlib.Path(out); out.mkdir()
links=[]
for line in subprocess.run([tool,'census',img,'--meta'],capture_output=True,text=True,check=True).stdout.splitlines():
    f=line.split('\t')
    if len(f)<6 or not f[0].startswith('/'): continue
    path,kind,mode=f[0],int(f[1]),int(f[2],8); p=out/path.lstrip('/')
    assert '..' not in p.parts and f[3]=='0' and f[4]=='0',line
    if kind==4: p.mkdir(parents=True,exist_ok=True)
    elif kind==8:
        p.write_bytes(subprocess.run([tool,'cat',img,path],capture_output=True,check=True).stdout)
        assert p.stat().st_size==int(f[5]),line
    elif kind==10:
        target=subprocess.run([tool,'cat',img,path],capture_output=True).stdout.rstrip(b'\0').decode()
        if not target:
            st=subprocess.run([tool,'stat',img,path],capture_output=True,text=True).stdout; print('LINK?',path,st)
        links.append((p,target,mode))
    else: raise SystemExit('unknown '+line)
    if kind!=10: os.chmod(p,mode&0o7777)
for p,t,m in links:
    os.symlink(t,p)
    if hasattr(os,'lchmod'): os.lchmod(p,m&0o7777)  # Linux has no lchmod; mkapfs.py does not read link modes
    print('link',p.relative_to(out),'->',t)
