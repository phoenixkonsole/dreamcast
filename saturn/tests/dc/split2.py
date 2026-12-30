"""split2.py SRC PREFIX : every folder X with a file X_IP.BIN as a disc that starts there. Only the head differs: hard links are not possible, so whole copies"""
import os,sys,struct,shutil,re
S=os.environ['LAB']+'/discs/conv/'; src,pre=sys.argv[1:3]
f=open(S+src+'/SATURN.DAT','rb')
def rd(l,z): f.seek(l*2048); return f.read(z)
r=rd(16,2048)[156:190]; b=rd(struct.unpack('<I',r[2:6])[0],struct.unpack('<I',r[10:14])[0]); D={};I={}; i=0
while i<len(b):
    n=b[i]
    if not n: i=(i//2048+1)*2048; continue
    e=b[i:i+n]; nm=e[33:33+e[32]].decode('latin1'); v=(struct.unpack('<I',e[2:6])[0],struct.unpack('<I',e[10:14])[0]); i+=n
    if e[25]&2 and len(nm)>1: D[nm]=v
    m=re.match(r'(\w+)_IP\.BIN',nm)
    if m: I[m[1]]=v
print('folders',sorted(D),'starts',sorted(I))
for n,g in enumerate(sorted(set(D)&set(I)),1):
    o=S+f'{pre}{n}'
    if os.path.lexists(o): sys.exit('exists '+o)
    os.mkdir(o); shutil.copy(S+src+'/SATURN.TOC',o); shutil.copyfile(S+src+'/SATURN.DAT',o+'/SATURN.DAT')
    (l,s),(ip,il)=D[g],I[g]; h=bytearray(rd(0,20*2048)); h[:16*2048]=rd(ip,min(il,32768)).ljust(32768,b'\0'); p=16*2048+156
    h[p+2:p+10]=struct.pack('<I',l)+struct.pack('>I',l); h[p+10:p+18]=struct.pack('<I',s)+struct.pack('>I',s)
    with open(o+'/SATURN.DAT','r+b') as w: w.write(h)
    print(pre+str(n),g,h[0x60:0xd0].decode('latin1').split('  ')[0])
