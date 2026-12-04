# Kernel lab experiment (README.md, "Experiments"): compares two dumps of
# rows_dump case by case and prints the cases whose coverage differs.

import struct, sys
def read(path):
    f=open(path,'rb').read(); i=0; out=[]
    while i<len(f):
        n=struct.unpack_from('<I',f,i)[0]; i+=4; text=f[i:i+n].decode(); i+=n
        w,h=struct.unpack_from('<ii',f,i); i+=8; st=f[i]; i+=1
        data=b''
        if st==0: data=f[i:i+w*h]; i+=w*h
        out.append((text,w,h,st,data))
    return out
a=read(sys.argv[1]); b=read(sys.argv[2]); shown=0; bad=0; worst=0
for x,y in zip(a,b):
    if x[3]!=y[3] or x[4]!=y[4]:
        bad+=1
        if x[3]!=y[3]:
            if shown<12: print('STATUS', x[0], x[3], y[3]); shown+=1
            continue
        w=x[1]; diffs=[(k%w,k//w,x[4][k],y[4][k]) for k in range(len(x[4])) if x[4][k]!=y[4][k]]
        m=max(abs(p[2]-p[3]) for p in diffs); worst=max(worst,m)
        if shown<12: print(x[0], 'n=%d max=%d'%(len(diffs),m), diffs[:6]); shown+=1
print('cases',len(a),'differing',bad,'worst',worst)
