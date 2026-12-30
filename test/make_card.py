# Creates the simulated card used by the safety tests
# Copyright (c) 2026 Giuseppe Papa
import json,os
D=os.path.join(os.path.dirname(os.path.abspath(__file__)),'data','')
def rec(lab,files):
    b=bytearray(819200)
    for i in range(files):b[i*256]=19;b[i*256+1:i*256+11]=b'FILE%-6d'%i
    b[210:220]=lab[:10].ljust(10).encode();b[250:256]=lab[10:16].ljust(6).encode();b[232:236]=b'BDOS';return b
for f,o in(('card.bin',{}),('other.bin',{'3':'Other'})):
    c=bytearray(17825792);c[1024:1024+819200]=rec('Trinity Software',18);c[1024+819200:1024+1638400]=rec('Trinity Autoboot',2)
    open(D+f,'wb').write(c);json.dump({'1':'Trinity Software','2':'Trinity Autoboot',**o},open(D+f+'.names','w'))
import random;random.seed(1)
b=bytearray(random.randbytes(819200));b[:20480]=bytes(20480);b[0]=19;b[1:11]=b'AUTOgame  ';b[11]=0;b[12]=10;b[13]=4;b[14]=1;b[15]=255;b[16]=3
open(D+'Test game (1990).dsk','wb').write(b);open(D+'short.dsk','wb').write(b[:300000]);open(D+'x.hdf','wb').write(b'x')
open(D+'calls.log','w').close()
