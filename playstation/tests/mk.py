"""mk.py ELF OUT SOURCE [KEYS]: a GDI in the folder OUT with this program and what the creator finds in SOURCE.
KEYS, only with STATS=1: "60:start 300:a:20", buttons that are pressed in picture 60 and for 20 pictures from 300 on."""
import os, subprocess, sys, tempfile
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../tools/gdicreator"))
from creator import image, playstation as ps
elf, out, source, keys = (sys.argv[1:] + [""])[:4]
os.makedirs(out, exist_ok=True)
image.COMPACT = True
with tempfile.TemporaryDirectory(dir=out) as t:
    subprocess.check_call([os.environ["KOS_OBJCOPY"], "-O", "binary", "-R", ".stack", elf, t + "/1ST"])
    subprocess.check_call([os.environ["KOS_BASE"] + "/utils/makeip/makeip", "-f", "-g", "PS EMULATOR", "-c", "TEST", t + "/IP"], stdout=subprocess.DEVNULL)
    files, music = {}, []
    if source:
        blocks, music = ps.convert(ps.discs(source), t)
        toc = bytearray(ps.toc(blocks, 4))
        toc[48:48 + len(keys)] = keys.encode()
        files = {"PS1.DAT": t + "/PS1.DAT", "PS1.TOC": bytes(toc)}
    print(image.write_gdi(out, files, open(t + "/1ST", "rb").read(), open(t + "/IP", "rb").read(), None, "PLAYSTATION", music=music))
