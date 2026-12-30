# mk.py elf outfolder [folder with SATURN.*]
import sys,subprocess,os
sys.path.insert(0,__import__('os').path.join(__import__('os').path.dirname(__import__('os').path.abspath(__file__)),'../../../tools/gdicreator'))
from creator import image
elf,out=sys.argv[1:3]; os.makedirs(out,exist_ok=True)
subprocess.check_call([os.environ['KOS_OBJCOPY'],'-O','binary','-R','.stack',elf,out+'/1ST'])
subprocess.check_call([os.environ['KOS_BASE']+'/utils/makeip/makeip','-f','-g','SATURN EMULATOR','-c','TEST',out+'/IP'])
f={n:os.path.join(sys.argv[3],n) for n in('SATURN.TOC','SATURN.DAT')} if len(sys.argv)>3 else {}
import json; from creator import saturn
music=[]
if len(sys.argv)>3 and os.path.exists(sys.argv[3]+'/MUSIC'):
    music=[tuple(t) for t in json.load(open(sys.argv[3]+'/MUSIC'))]
    open(out+'/TOC','wb').write(saturn.native(open(f['SATURN.TOC'],'rb').read(),4)); f['SATURN.TOC']=out+'/TOC'
print(image.write_gdi(out,f,open(out+'/1ST','rb').read(),open(out+'/IP','rb').read(),None,'SATURN',music=music))
