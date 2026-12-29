"""Makes the Saturn test disc (CUE/BIN) from a program, and the font it prints with."""
import struct, subprocess, sys, math
from pathlib import Path


def font():
    from PIL import Image, ImageDraw, ImageFont
    f = ImageFont.load_default_imagefont() if hasattr(ImageFont, "load_default_imagefont") else ImageFont.load_default()
    print("static const u8 font[96][8] = {")
    for c in range(32, 128):
        im = Image.new("1", (8, 11))
        ImageDraw.Draw(im).text((1, 0), chr(c) if c < 127 else " ", fill=1, font=f)
        rows = [sum(im.getpixel((x, y)) and 128 >> x for x in range(8)) for y in range(2, 10)]
        print("{" + ",".join(map(str, rows)) + "},")
    print("};")


def edc_table():
    t = []
    for i in range(256):
        e = i
        for _ in range(8):
            e = e >> 1 ^ (0xD8018001 if e & 1 else 0)
        t.append(e)
    return t


def main(out, program, cue):
    out = Path(out)
    boot = bytearray(0x8000)
    boot[0:16] = b"SEGA SEGASATURN "
    boot[0x10:0x20] = b"SEGA TP T-000   "
    boot[0x20:0x30] = b"TEST-0001 V1.000"
    boot[0x30:0x40] = b"20260101CD-1/1  "
    boot[0x40:0x50] = b"JTUBKAEL        "
    boot[0x50:0x60] = b"J               "
    boot[0x60:0xD0] = b"SATURN TEST DISC".ljust(0x70)
    struct.pack_into(">IIIIIIII", boot, 0xE0, 0x1000, 0, 0, 0, 0x06004000, 0, 0, 0)
    # at 0xE00: mov.l @(4,pc),r0 / jmp @r0 / nop / nop / .long 0x06004000
    boot[0xE00:0xE0C] = struct.pack(">HHHHI", 0xD001, 0x402B, 0x0009, 0x0009, 0x06004000)
    (out / "boot.bin").write_bytes(boot)
    subprocess.run(["genisoimage", "-quiet", "-G", str(out / "boot.bin"), "-V", "TEST", "-o", str(out / "test.iso"), str(program)], check=True)
    iso = (out / "test.iso").read_bytes()
    iso += bytes(150 * 2048)
    bcd = lambda n: n // 10 * 16 + n % 10
    with open(out / "test.bin", "wb") as f:                    # 2352 bytes a sector, no error correction in it
        for n in range(len(iso) // 2048):
            m = n + 150
            f.write(b"\0" + b"\xff" * 10 + b"\0" + bytes((bcd(m // 4500), bcd(m // 75 % 60), bcd(m % 75), 1)) + iso[n * 2048:n * 2048 + 2048] + bytes(288))
    with open(out / "test02.bin", "wb") as f:                  # a CD track, 6 seconds
        f.write(b"".join(struct.pack("<hh", int(6000 * math.sin(i * .05)), int(6000 * math.sin(i * .063))) for i in range(588 * 450)))
    Path(cue).write_text('FILE "test.bin" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\nFILE "test02.bin" BINARY\n  TRACK 02 AUDIO\n    INDEX 00 00:00:00\n    INDEX 01 00:02:00\n')


font() if sys.argv[1] == "font" else main(*sys.argv[1:])
