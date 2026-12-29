#!/usr/bin/env python3
"""SDFX R16: every picture a scene of the 32X's picture mode showed, drawn again from its own list of calls (KP_LIST in
the frame buffer, cd32x/engine/plat_mars.cpp KeepPic) and compared pixel for pixel.
Usage: kept_check.py <prefix> <from> <to> <sheet.gif> - <prefix><frame>.fb: the displayed frame buffer, 128 KB, a file a
frame. For scenes with one sprite sheet (the Time Attack menu: Data/Sprites/TAttack/TimeAttack.gif)."""
import numpy as np,sys,hashlib,struct
from PIL import Image
t,a,b=sys.argv[1],int(sys.argv[2]),int(sys.argv[3])   # <prefix> <from> <to> <the scene's sprite sheet, a .gif>
G=np.array(Image.open(sys.argv[4]))
bay=[[0,8,2,10],[12,4,14,6],[3,11,1,9],[15,7,13,5]]; B=np.array(bay)
AT=0x1EB00; sheets={}
def s16(v): return v-65536 if v&0x8000 else v
prev=None; n=0; bad=[]; nolist=0; ws=0
for f in range(a,b+1):
    d=open('%s%d.fb'%(t,f),'rb').read(); pic=d[0x200:0x200+328*224]
    h=hashlib.md5(pic).digest()
    if h==prev: continue
    prev=h; hd=struct.unpack('>8H',d[AT:AT+16])
    if not hd[0]&0x8000 or not 0<hd[1]<=128: nolist+=1; continue
    P=np.frombuffer(pic,np.uint8).reshape(224,328); R=np.zeros((224,328),np.uint8); W=np.zeros((224,328),bool)
    for i in range(hd[1]):
        c0,c1,c2,c3=struct.unpack('>4I',d[AT+32+hd[2]*2048+i*16:][:16])
        x,y,w,hh=s16(c0>>16),s16(c0&0xffff),s16(c1>>16),s16(c1&0xffff); k=c3>>12&7; al=c3&255; dr=c3>>16&3
        x0,y0,x1,y1=max(x,0),max(y,0),min(x+w,328),min(y+hh,224)
        if x0>=x1 or y0>=y1: continue
        yy,xx=np.mgrid[y0:y1,x0:x1]; m=np.ones(yy.shape,bool)
        if al<255: m=B[yy&3,xx&3]<((al+8)>>4)
        if k==1: src=np.full(yy.shape,c2&255,np.uint8)
        else:
            sheets[c3>>24]=1
            sx,sy=s16(c2>>16),s16(c2&0xffff)
            u=sx+(x+w-1-xx if dr&1 else xx-x); v=sy+(y+hh-1-yy if dr&2 else yy-y)
            src=G[v,u]; m=m&((src!=0)|(k==2))
        R[y0:y1,x0:x1][m]=src[m]; W[y0:y1,x0:x1]|=m
    e=((R!=P)&W); n+=1
    if e.any():
        ys,xs=np.nonzero(e); bad.append((f,int(e.sum()),xs.min(),ys.min(),xs.max(),ys.max()))
print('pictures checked',n,'with wrong pixels',len(bad),'without a list',nolist,'sheets',list(sheets)); print(bad[:12])
