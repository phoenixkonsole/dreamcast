#!/usr/bin/env python3
"""Makes a file for descent3/sys/dc_overlay.cpp: overlay.py PROGRAM.elf MODULE.o OUT PREFIX FUNCTION...

The module is linked twice against the program, at two addresses. Where the
results differ is an address of the module itself, everything else is final."""
import os
import struct
import subprocess
import sys
import tempfile

SCRIPT = """ENTRY(ov_functions)
SECTIONS {
  . = BASE;
  .image : {
    ov_functions = .;
    %s
    *(.text .text.* .rodata .rodata.* .gnu.linkonce.*)
    . = ALIGN(4);
    *(.data .data.*)
    . = ALIGN(4);
    ov_ctors = .;
    KEEP(*(.ctors .ctors.* .init_array .init_array.*))
    ov_ctors_end = .;
    . = ALIGN(32);
  }
  .bss : { ov_bss = .; *(.bss .bss.* COMMON) . = ALIGN(32); ov_end = .; }
  /DISCARD/ : { *(.eh_frame .eh_frame.* .gcc_except_table* .comment .dtors .dtors.* .fini_array* .stack) }
}
"""
BASES = 0x10000, 0x5010000


def main(program, module, out, prefix, *functions):
    cc = os.environ.get("KOS_CC_PREFIX", "sh-elf")
    images, symbols = [], {}
    with tempfile.TemporaryDirectory() as tmp:
        script, elf, raw = (os.path.join(tmp, n) for n in ("ld", "elf", "bin"))
        with open(script, "w") as f:
            f.write(SCRIPT % " ".join(f"LONG({prefix}{name})" for name in functions))
        for base in BASES:
            subprocess.run([cc + "-ld", "-m", "shlelf", "-T", script, "--defsym", f"BASE={base}", "--just-symbols", program,
                            "-o", elf, module], check=True)
            subprocess.run([cc + "-objcopy", "-O", "binary", "-j", ".image", elf, raw], check=True)
            images.append(open(raw, "rb").read())
        for line in subprocess.run([cc + "-nm", elf], check=True, capture_output=True, text=True).stdout.splitlines():
            value, _, name = line.split(" ", 2)
            symbols[name.lstrip("_")] = value and int(value, 16)
    a, b = images
    assert len(a) == len(b) and len(a) % 4 == 0
    a, b = (list(struct.unpack(f"<{len(i) // 4}I", i)) for i in images)
    relocs = [n for n in range(len(a)) if a[n] != b[n]]
    for n in relocs:
        assert b[n] - a[n] == BASES[1] - BASES[0], f"not an address at {n * 4:#x}"
        a[n] = a[n] - BASES[0] & 0xffffffff
    at = lambda name: symbols[name] - BASES[1]
    header = struct.pack("<4s7I", b"D3OV", symbols["etext"] + symbols["end"] & 0xffffffff, len(a) * 4,
                         at("ov_end") - len(a) * 4, len(relocs), at("ov_ctors"),
                         (at("ov_ctors_end") - at("ov_ctors")) // 4, len(functions))
    with open(out, "wb") as f:
        f.write(header + struct.pack(f"<{len(relocs)}I", *(n * 4 for n in relocs)) + struct.pack(f"<{len(a)}I", *a))


if __name__ == "__main__":
    main(*sys.argv[1:])
