#!/usr/bin/env python3
# Pretends to be SAMdisk: works on the simulated card in test/data and logs every call.
# Options in cfg.json make it misbehave. Image conversions go to the real SAMdisk.
# Copyright (c) 2026 Giuseppe Papa
import sys,os,re,json
D=os.path.join(os.path.dirname(os.path.abspath(__file__)),'data','');A=sys.argv[1:];REC=819200
cfg=json.load(open(D+'cfg.json'));open(D+'calls.log','a').write(' '.join(A)+'\n')
B=cfg.get('card','card.bin')
def names():return json.load(open(D+B+'.names'))
def rd(r):
    f=open(D+B,'rb');f.seek(1024+(r-1)*REC);return f.read(REC).ljust(REC,b'\0')
def die(m):print(m,file=sys.stderr);sys.exit(1)
if A==['list']:
    for n,m,b in[(0,'WDC WDS100T2B0A',1000204886016),(1,'ST4000DM004-2CV104',4000787030016),(2,'WDC WD20EARS-00MVWB0',2000398934016),(3,'Samsung SSD 970 EVO Plus 1TB',1000204886016)]:
        print(f'{n}:\n Name:      {m}\n Capacity:  {b} bytes = {b//512} sectors = 1TB')
        if n in cfg.get('fake',[]):print(' Format:    BDOS (Atom Lite), 22 records')
    if not cfg.get('gone'):print('7:\n Name:      GenericMassStorageClass\n Capacity:  17825792 bytes = 34816 sectors = 18MB\n Format:    BDOS (Atom Lite), \x1b[32m22 records\x1b[0m')
elif A[0]=='list':
    m=re.fullmatch(r'7:(\d*)',A[1]) or die('bad')
    if not m[1]:
        print('Atom Lite, 22 records:\n');[print('%5s : %s'%(k,v)) for k,v in names().items()]
    else:
        d=rd(int(m[1]))
        if d[232:236]!=b'BDOS':
            die(cfg.get('unf','record %s is not formatted'%m[1]))
        n=sum(1 for i in range(80) if d[i*256] ) 
        print(f' Record {m[1]}: x\n\n  1  PRINCE  22 CODE\n\n {n} files, {80-n} free slots,  1K used, 779K free' if n else ' 0 files, 80 free slots')
else:
    s,t=A;m=re.fullmatch(r'7:(\d+)',s);w=re.fullmatch(r'7:(\d+)',t)
    if m:
        d=rd(int(m[1]))
        if d[232:236]!=b'BDOS':die('record %s is not formatted'%m[1])
        open(t,'wb').write(d)
    elif w:
        d=bytearray(open(s,'rb').read());r=int(w[1])
        if cfg.get('corrupt'):d[5000]^=255
        if cfg.get('nowrite'):sys.exit(1)
        d[232:236]=b'BDOS';lab=(d[210:220]+d[250:256]).strip(b'\0 ').decode('latin1')
        f=open(D+B,'r+b');f.seek(1024+(r-1)*REC);f.write(d);f.close()
        n=names();n.pop(str(r),None)
        if lab:n[str(r)]=lab
        json.dump(n,open(D+B+'.names','w'));print('80 cyls, 2 heads\rdone')
    elif re.match(r'^\d+:',t):die('DANGEROUS')
    else:import subprocess;sys.exit(subprocess.run([os.environ['SAMDISK'],s,t]).returncode)
