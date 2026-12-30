# Creates app.ico: an SD card with five coloured bars
import struct,zlib,os
C=[(220,40,40),(240,170,30),(60,180,75),(50,130,230),(150,70,200)]
def px(x,y,n):
    x,y=(x+.5)/n*32,(y+.5)/n*32
    if not(5<=x<27 and 2<=y<30) or x-5>22-(6-(y-2)) and y<8: return 0,0,0,0
    if 6<=y-0<9 and 8<=x<20 and int(x-8)%3<2: return 225,195,90,255
    if 14<=y<26 and 8<=x<24: return (*C[min(4,int((x-8)/3.2))],255)
    return 45,55,72,255
def img(n):
    s=4; o=b''
    for y in range(n):
        o+=b'\0'
        for x in range(n):
            q=[px(x*s+i,y*s+j,n*s) for i in range(s) for j in range(s)]; a=sum(p[3] for p in q)
            o+=bytes(sum(p[k]*p[3] for p in q)//a if a else 0 for k in range(3))+bytes([a//(s*s)])
    ch=lambda t,d:struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d))
    return b'\x89PNG\r\n\x1a\n'+ch(b'IHDR',struct.pack('>IIBBBBB',n,n,8,6,0,0,0))+ch(b'IDAT',zlib.compress(o,9))+ch(b'IEND',b'')
S=[16,20,24,32,48,256]; P=[img(n) for n in S]; off=6+16*len(S); h=struct.pack('<HHH',0,1,len(S))
for n,p in zip(S,P): h+=struct.pack('<BBBBHHII',n&255,n&255,0,0,1,32,len(p),off); off+=len(p)
open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'app.ico'),'wb').write(h+b''.join(P))
