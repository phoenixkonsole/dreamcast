"""Export a single id Tech 4 portal area for the Dreamcast geometry viewer."""
import argparse
from pathlib import Path
import struct
import numpy as np
from d3dc.proc import parse_proc


def encode(data, number=0, origin=(0, 0, 0)):
    model = next((m for m in parse_proc(data).areas() if m.name == f"_area{number}"), None)
    return encode_model(model, origin)


def encode_model(model, origin=(0, 0, 0)):
    """Pack a parsed area so multi-area exporters only parse a map once."""
    if not model or not 1 <= model.num_tris <= 2400:
        raise ValueError("Select an existing area containing 1 to 2400 triangles")
    output = bytearray(struct.pack("<4sI", b"DCA1", model.num_tris))
    for surface in model.surfaces:
        idx = surface.indexes
        if len(idx) % 3 or np.any(idx < 0) or np.any(idx >= len(surface.verts)):
            raise ValueError("Invalid triangle indexes")
        points = surface.verts[:, :3] - np.asarray(origin)
        if not np.all(np.abs(points) <= 65536):
            raise ValueError("Invalid coordinate or camera origin")
        # Custom test maps can supply a flat RGB material. Shade other surfaces
        # according to their normals until the texture pipeline is connected.
        for tri in idx.reshape(-1, 3):
            if surface.material.startswith("rgb/"):
                color = int(surface.material[4:], 16)
                if not 0 <= color <= 0xffffff:
                    raise ValueError("Invalid RGB material")
            else:
                normal = surface.verts[tri, 5:].mean(axis=0)
                brightness = np.clip(0.55 + normal @ [0.19, 0.24, 0.38], 0.15, 1)
                r, g, b = (np.array([192, 212, 224])*brightness).astype(int)
                color = int((r << 16) | (g << 8) | b)
            output.extend(struct.pack("<9fI", *points[tri].flat, 0xff000000 | color))
    return output


def test_hall(bay=False):
    """An original calibration hall, passed through the same .proc parser."""
    surfaces = []

    def panel(a, b, d, color):
        c = tuple(x+y-z for x, y, z in zip(b, d, a))
        verts = " ".join(f"({x} {y} {z} 0 0 0 0 1)" for x, y, z in (a, b, c, d))
        surfaces.append(f'{{ "rgb/{color}" 4 6 {verts} 0 1 2 0 2 3 }}')

    def end(x, y, z, w, h, color):
        panel((x,y,z), (x,y+w,z), (x,y,z+h), color)

    if bay:
        # Wide cargo bay with staggered crates and an illuminated landing pad.
        for x in range(-128, 512, 64):
            for y in range(-320, 320, 64):
                panel((x,y,-64),(x+64,y,-64),(x,y+64,-64),"445065")
            for y in (-320,320):
                panel((x,y,-64),(x+64,y,-64),(x,y,192),"532b34")
            panel((x,-320,192),(x+64,-320,192),(x,320,192),"342c3b")
        for x in (-128,512):
            end(x,-320,-64,640,256,"472638")
        for y in range(-288,320,64):
            end(509,y,-60,12,238,"ff5834")
        for x in (104,168,296,360):
            for y in (-248,-180,116,184):
                h = 132 if (x+y)%3 == 0 else 64
                end(x,y,-64,62,h,"995437")
                end(x+62,y,-64,62,h,"995437")
                for side in (y,y+62):
                    panel((x,side,-64),(x+62,side,-64),(x,side,h-64),"714234")
                panel((x,y,h-64),(x+62,y,h-64),(x,y+62,h-64),"c48855")
                end(x-1,y+5,h-78,52,5,"ffad43")
        for y in (-96,96):
            panel((70,y,-63),(420,y,-63),(70,y+5,-63),"ff8728")
        for x in (70,420):
            panel((x,-96,-63),(x+5,-96,-63),(x,101,-63),"ff8728")
        return ('mapProcFile003 model { "_area0" %d ' % len(surfaces) + ' '.join(surfaces) + ' }').encode()

    for x in range(-128, 640, 64):
        for y in range(-192, 192, 64):
            col = "273540" if abs(y+32) < 70 else "364651"
            panel((x,y,-65),(x+64,y,-65),(x,y+64,-65),"101a24")
            panel((x,y,-64),(x+62,y,-64),(x,y+62,-64),col)
        panel((x,-192,112),(x+64,-192,112),(x,192,112),"17232e")
        for s in (-1, 1):
            y = s*192
            panel((x,y,-65),(x+64,y,-65),(x,y,112),"405567")
            panel((x+3,y-s,-34),(x+60,y-s,-34),(x+3,y-s,64),"20313f")
            panel((x,s*84,-63),(x+58,s*84,-63),(x,s*88,-63),"57cacf")
            panel((x,s*63,110),(x+52,s*63,110),(x,s*82,110),"bef8f2")
    for x in range(64,640,128):
        end(x,-192,88,384,24,"101b28")
        end(x-1,-85,91,170,4,"9cf4f4")
        for s in (-1,1):
            end(x,s*192,-64,-s*36,155,"12202d")
            end(x-1,s*165,-40,s*5,110,"ff8339")
            panel((x,s*156,-64),(x+20,s*156,-64),(x,s*156,88),"293848")
            panel((x-2,s*156,36),(x-2,s*192,36),(x-2,s*104,88),"223746")
    for x in (-128,640):
        end(x,-192,-65,384,177,"324756")
    end(635,-90,-64,180,146,"111d29")
    for s in (-1,1):
        end(634,s*2,-64,s*72,128,"a74c26")
        end(633,s*75,-64,s*4,131,"ffc763")
        end(633,s*4,12,s*63,23,"283644")
    end(633,-79,66,158,5,"ffc763")
    return ('mapProcFile003 model { "_area0" %d ' % len(surfaces) + ' '.join(surfaces) + ' }').encode()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--proc", type=Path)
    source.add_argument("--test-hall", action="store_true")
    source.add_argument("--test-bay", action="store_true")
    parser.add_argument("--area", type=int, default=0)
    parser.add_argument("--origin", nargs=3, type=float, default=(0,0,0))
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    blob = encode(args.proc.read_bytes() if args.proc else test_hall(args.test_bay),
                  args.area, args.origin)
    if not args.proc:
        if any(args.origin):
            parser.error("The test route requires the default origin")
        blob[:4] = b"DCB1" if args.test_bay else b"DCH1"
    args.output.write_bytes(blob)
