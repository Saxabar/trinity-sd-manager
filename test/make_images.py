# Creates good and bad disk images for the format tests: make_images.py path\to\SAMdisk.exe
# Copyright (c) 2026 Giuseppe Papa
import zipfile,gzip,random,subprocess,sys,os
X=os.path.join(os.path.dirname(os.path.abspath(__file__)),'data','');SD=sys.argv[1];os.makedirs(X,exist_ok=True);random.seed(3)
m=bytearray(random.randbytes(819200));m[0]=19;m[1:11]=b'HELLO     '
open(X+'a.mgt','wb').write(m)
for o in('a.dsk','a.sad'):subprocess.run([SD,'a.mgt',o],cwd=X,capture_output=True,check=True)
d=open(X+'a.dsk','rb').read()
def z(n,*e):
    with zipfile.ZipFile(X+n,'w',8) as q:
        for k,v in e:q.writestr(k,v)
z('a.zip',('readme.txt',b'x'),('d/a.dsk',d));z('az.dsk',('a.dsk',d));z('none.zip',('a.txt',b'x'));z('two.zip',('a.dsk',d),('b.dsk',d))
open(X+'ag.dsk','wb').write(gzip.compress(d));open(X+'fake.zip','wb').write(b'junk'*200)
b=open(X+'a.zip','rb').read();open(X+'broken.zip','wb').write(b[:len(b)//2]);open(X+'trunc.dsk','wb').write(d[:200000]);open(X+'dos.img','wb').write(bytes(737280))
with zipfile.ZipFile(X+'stored.zip','w',0) as q:q.writestr('a.dsk',d)
b=bytearray(open(X+'stored.zip','rb').read());b[5000]^=1;open(X+'crc.zip','wb').write(b)
b=bytearray(gzip.compress(d));b[-6]^=1;open(X+'brokeng.dsk','wb').write(b)
b=bytearray(d);b[256+0x1b]=3;open(X+'prot.dsk','wb').write(b)
