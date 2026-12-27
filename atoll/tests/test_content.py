"""Readers for models, tools and logic, with files made here; CRY_FILES=folder tries them on a game you have as well"""
import os
import struct
import subprocess
import sys

import numpy as np
import pytest
from PIL import Image

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))
from atoll import cgf, content, flow, paks, tools_  # noqa: E402


def model(shift=0., index=None):
    """a pyramid 2 m wide and 3 m high, as the engine writes it"""
    p = np.array([[-1, -1, 0], [1, -1, 0], [1, 1, 0], [-1, 1, 0], [0, 0, 3]], "<f4")
    i = np.array([0, 1, 4, 1, 2, 4, 2, 3, 4, 3, 0, 4, 0, 2, 1, 0, 3, 2] if index is None else index, "<u2")
    m = np.eye(4, dtype="<f4")
    m[3, :3] = shift * 100, 0, 0
    ids = [-1] * 16
    ids[0], ids[1], ids[5] = 2, 3, 4
    chunks = {
        1: (cgf.MESH, 0x800, struct.pack("<7i16i", 0, 0, 5, len(i), 2, 5, -1, *ids) + bytes(200)),
        2: (cgf.STREAM, 0x800, struct.pack("<6i", 0, 0, 5, 12, 0, 0) + p.tobytes()),
        3: (cgf.STREAM, 0x800, struct.pack("<6i", 0, 1, 5, 12, 0, 0) + np.tile(np.array([0, 0, 1], "<f4"), (5, 1)).tobytes()),
        4: (cgf.STREAM, 0x800, struct.pack("<6i", 0, 5, len(i), 2, 0, 0) + i.tobytes()),
        5: (cgf.SUBSETS, 0x800, struct.pack("<4i", 0, 2, 0, 0) + struct.pack("<5i4f", 0, 12, 0, 5, 0, *[0] * 4) + struct.pack("<5i4f", 12, 6, 0, 5, 1, *[0] * 4)),
        6: (cgf.NODE, 0x823, b"thing".ljust(64, b"\0") + struct.pack("<4i4x", 1, -1, 0, 7) + m.tobytes() + bytes(60)),
        7: (cgf.MATERIAL, 0x800, struct.pack("<2i", 0, 0) + b"stone".ljust(128, b"\0") + bytes(200))}
    b, table = b"CryTek\0\0" + struct.pack("<3I", 0xFFFF0000, 0x744, 20), struct.pack("<I", len(chunks))
    at = 20 + 4 + 16 * len(chunks)
    body = b""
    for key, (kind, v, data) in chunks.items():
        head = struct.pack("<4I", kind, v, at + len(body), key)
        table += head
        body += head + data
    return b + table + body


MTL = b'<Material><SubMaterials><Material Diffuse="1,0,0"/><Material Shader="Nodraw" Diffuse="0,1,0"/></SubMaterials></Material>'


def test_model(tmp_path):
    m = cgf.read(model(shift=2))
    assert m.uv.shape == (6, 2) and m.p.min(0).tolist() == [1, 0, -1] and m.p.max(0).tolist() == [3, 3, 1]          # metres, y up
    assert m.n[0].tolist() == [0, 1, 0] and m.material == "stone" and m.mat.tolist() == [0] * 4 + [1] * 2
    (tmp_path / "Objects").mkdir()
    (tmp_path / "Objects" / "a.cgf").write_bytes(model())
    (tmp_path / "Objects" / "stone.mtl").write_bytes(MTL)
    files = paks.Files(str(tmp_path))
    m = content.load_model(files, "objects/a.cgf")
    assert len(m.tri) == 4 and m.colours.tolist() == [[1, 0, 0]] * 4                        # the floor is not to be seen
    b = cgf.pack("a", m)
    name, corners, tris, scale, radius = cgf.MODEL.unpack_from(b)
    v = np.frombuffer(b, "<i2", corners * 6, 36).reshape(-1, 6)[:, :3] * scale
    assert (corners, tris) == (5, 4) and np.allclose(v[:, 1].max(), 3, atol=.001) and abs(radius - 2 ** .5) < 1e-3


def test_colour_from_picture(tmp_path):
    (tmp_path / "a.mtl").write_bytes(b'<Material Diffuse="1,1,1"><Textures><Texture Map="Diffuse" File="p.tif"/></Textures></Material>')
    im = np.zeros((64, 64, 3), "u1")
    im[:32] = 0, 100, 0                            # the first row of the picture is v = 0
    Image.fromarray(im).save(tmp_path / "p.tif")
    m = cgf.read(model())
    m.uv[:] = [.5, .25]
    m.uv[0] = .5, 1.75                             # pictures go on beyond their edge
    cgf.paint(m, "a.cgf", paks.Files(str(tmp_path)))
    assert m.colours[0].tolist() == [0, 0, 0] and abs(m.colours[1][1] - 1.4 * 100 / 255) < 1e-6 and m.colours[1][0] == 0


def test_damaged_models():
    good, rng = model(), np.random.default_rng(2)
    with pytest.raises(cgf.FormatError):
        cgf.read(model(index=[0, 1, 9]))
    for k in range(600):
        b = bytearray(good)
        for i in rng.integers(0, len(b), 5):
            b[i] = rng.integers(256)
        try:
            cgf.read(bytes(b[:rng.integers(len(b))] if k % 3 == 0 else b))
        except cgf.FormatError:
            pass


def test_simpler():
    n = 60
    y, x = np.mgrid[0:n, 0:n] / 10.
    p = np.stack([x, np.sin(x), y], 2).reshape(-1, 3)
    q = (np.arange(n - 1)[:, None] * n + np.arange(n - 1)).ravel()
    tri = np.concatenate([np.stack([q, q + 1, q + n], 1), np.stack([q + 1, q + n + 1, q + n], 1)])
    m = cgf.simpler(cgf.Model(p, np.zeros_like(p) + (0, 1, 0), tri, np.zeros(len(tri), int), "", np.ones((len(tri), 3))), 200)
    assert 40 < len(m.tri) <= 200 and np.all(np.ptp(m.p, axis=0)[[0, 2]] > 4.5)


def test_tools():
    raw = b"""<item name="X"><firemodes><firemode name="default"><fire><param name="ammo_type" value="nail"/><param name="clip_size" value="7"/></fire></firemode>
      <firemode type="Rapid"><fire><param name="rate" value="600"/><param name="damage" value="25"/></fire></firemode></firemodes></item>"""
    t = tools_.weapon(raw, {"nail": {"speed": 50., "gravity": 2., "damage": 0.}}.get)
    assert (t["rate"], t["damage"], t["speed"], t["gravity"], t["clip"], t["auto"]) == (10, 25, 50, 2, 7, 1)
    assert tools_.weapon(b"<item><firemodes><firemode type='Melee'><melee/></firemode></firemodes></item>") is None
    t = tools_.weapon(b"""<item><firemodes><firemode type="default"><fire><param name="clip_size" value="8"/></fire></firemode>
      <firemode type="Shotgun"><shotgun><param name="pellets" value="9"/><param name="pelletdamage" value="4"/></shotgun></firemode></firemodes></item>""")
    assert (t["clip"], t["shots"], t["damage"], t["auto"]) == (8, 9, 4, 0)
    with pytest.raises(tools_.FormatError):
        tools_.weapon(b"<item")
    assert tools_.ammo(b"<ammo><whiz><param name='speed' value='22'/></whiz><physics><param name='speed' value='900'/></physics></ammo>")["speed"] == 900


def test_logic_and_names():
    b, unknown = flow.compile_xml(b"""<M><FlowGraph><Nodes><Node Id='4' Class='Start'/><Node Id='5' Class='Logic:Any'/><Node Id='6' Class='AI:Strange'/></Nodes>
      <Edges><Edge nodeOut='4' portOut='output' nodeIn='5' portIn='in1'/><Edge nodeOut='5' portOut='out' nodeIn='6' portIn='in'/></Edges></FlowGraph></M>""")
    assert struct.unpack_from("<3I", b, 4) == (3, 0, 1) and unknown == {"AI:Strange": 1}
    with open(os.path.join(os.path.dirname(__file__), "..", "src", "flow_names.h")) as f:
        assert f.read() == flow.header()


def test_own_content_alone():
    lines = []
    data = content.make(say=lines.append)
    assert not lines and struct.unpack_from("<2I", data["MODELS.BIN"], 4) == (7, 5) and struct.unpack_from("<I", data["TOOLS.BIN"], 4) == (3,)


@pytest.mark.skipif("CRY_FILES" not in os.environ, reason="CRY_FILES: folder with files of a game")
def test_real_files():
    here = os.path.dirname(__file__)
    out = subprocess.run([sys.executable, os.path.join(here, "..", "tools", "inspect_.py"), os.environ["CRY_FILES"]], capture_output=True, text=True, check=True).stdout
    print(out)
    assert "models: 0 of" not in out
