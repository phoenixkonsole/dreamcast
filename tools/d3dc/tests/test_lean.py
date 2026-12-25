import zipfile

from d3dc import lean
from d3dc.vfs import GameVFS


def test_lean_keeps_what_is_not_converted(tmp_path):
    src = tmp_path / "base"
    src.mkdir()
    with zipfile.ZipFile(src / "a.pk4", "w") as z:
        for n in ("def/x.def", "textures/a.tga", "dds/b.dds", "maps/m.map", "maps/m.aas48", "maps/m.script",
                  "maps/m.cm", "models/m.cm",
                  "fonts/english/fontImage_12.dat", "sound/s.ogg", "sound/s.sndshd"):
            z.writestr(n, n)
    with zipfile.ZipFile(src / "b.pk4", "w") as z:
        z.writestr("def/x.def", "newer")
    out = tmp_path / "lean.pk4"
    st = lean.write(GameVFS(str(src)), str(out))
    with zipfile.ZipFile(out) as z:
        assert sorted(z.namelist()) == ["def/x.def", "fonts/english/fontImage_12.dat", "maps/m.script", "models/m.cm", "sound/s.sndshd"]
        assert z.read("def/x.def") == b"newer"
    assert st["files"] == 5
    first = out.read_bytes()
    lean.write(GameVFS(str(src)), str(out))
    assert out.read_bytes() == first


def test_declarations_once_more_unpacked(tmp_path):
    pack = tmp_path / "p.pk4"
    with zipfile.ZipFile(pack, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("Materials/A.mtr", "a" * 5000)
        z.writestr("guis/b.gui", "b")
        z.writestr("../evil.def", "c")
    assert lean.texts(str(pack), str(tmp_path / "o")) == 5000
    assert [f.relative_to(tmp_path / "o").as_posix() for f in (tmp_path / "o").rglob("*.*")] == ["dctext/materials/a.mtr"]
    assert (tmp_path / "o/dctext/materials/a.mtr").read_bytes() == b"a" * 5000
