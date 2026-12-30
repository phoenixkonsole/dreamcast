import sys; sys.path.insert(0,__import__('os').path.join(__import__('os').path.dirname(__import__('os').path.abspath(__file__)),'../../../tools/gdicreator'))
from creator import saturn
for src,dst in zip(sys.argv[1::2],sys.argv[2::2]):
    f=saturn.find(src); print(f); 
    if not f:
        try: saturn.read(src)
        except Exception as e: print(repr(e))
        continue
    r=saturn.convert(f,dst); print(saturn.title(r[2]),r[2][0x40:0x50],len(r[1]),'audio')
