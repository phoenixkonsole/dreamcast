import numpy as np

from d3dc import md5mesh, viewmodels


def tube(shader, sides=8, length=4):
    """an open tube around x, one joint"""
    pos, st, tris = [], [], []
    for k in range(length):
        for i in range(sides + 1):          # the seam is there twice
            a = 2 * np.pi * (i % sides) / sides
            pos.append((k * 3.0, 3 * np.cos(a), 3 * np.sin(a)))
            st.append((i / sides, k / (length - 1)))
    for k in range(length - 1):
        for i in range(sides):
            a, b = k * (sides + 1) + i, (k + 1) * (sides + 1) + i
            tris += [(a, a + 1, b), (a + 1, b + 1, b)]
    n = len(pos)
    scaled = np.concatenate([np.array(pos), np.ones((n, 1))], 1).astype(np.float32)
    me = md5mesh.Mesh(shader, np.array(st, np.float32), np.ones(n, np.uint16), np.array(tris, np.uint32), scaled,
                      np.zeros(n, np.uint16))
    return md5mesh.MD5Mesh([("origin", -1, (0, 0, 0), (0, 0, 0))], [me])


def radius(m):
    p = viewmodels.positions(m.meshes[0], viewmodels.matrices([(t, q) for _, _, t, q in m.joints]))
    return np.hypot(p[:, 1], p[:, 2]), p


def test_skin_gets_round():
    old = tube("models/weapons/berserk/fist")
    new = viewmodels.smooth_skin(old, "models/md5/weapons/fists_view/fists.md5mesh")
    r, p = radius(new)
    a, b = old.meshes[0], new.meshes[0]
    assert len(b.tris) > len(a.tris) and np.array_equal(b.scaled[:len(a.scaled)], a.scaled)
    assert r[len(a.st):].min() > 2.9 and r.max() < 3.05       # flat middle: 2.77
    # no cracks: inner edges have two sides, also along the seam
    _, same = np.unique(np.round(p, 2), axis=0, return_inverse=True)
    sides = {}
    for t in same.reshape(-1)[b.tris.astype(int)]:
        assert len(set(t)) == 3
        for x, y in ((0, 1), (1, 2), (2, 0)):
            assert (t[x], t[y]) not in sides
            sides[t[x], t[y]] = 1
    open_edges = [e for e in sides if (e[1], e[0]) not in sides]
    assert len(open_edges) == 16
    # weapons keep their edges
    metal = tube("models/weapons/pistol/pistol")
    assert viewmodels.smooth_skin(metal, "models/md5/weapons/pistol_view/p.md5mesh").meshes[0] is metal.meshes[0]


def test_relief():
    m = tube("x").meshes[0]
    pos = viewmodels.positions(m, viewmodels.matrices([((0, 0, 0), (0, 0, 0))]))
    size = viewmodels.SIZE
    grey = np.full((size, size, 4), 100, np.float32)
    flat = np.empty((size, size, 4), np.float32)
    flat[:] = (128, 128, 255, 255)
    parts = [(pos, m.tris.astype(np.int64), m.st)]
    assert np.abs(viewmodels.light_image(grey, flat, None, parts)[:, :, :3] - 100).max() < 2
    flat[200:220, :, 1] = 220               # a groove along the tube
    out = viewmodels.light_image(grey, flat, None, parts)[:, :, 0]
    assert abs(out[100].mean() - out[210].mean()) > 5


def test_fill():
    img = np.zeros((8, 8, 4))
    img[2:4, 2:4] = 80
    used = img[:, :, 0] > 0
    assert (viewmodels.fill(img, used) == 80).all()


def test_first_frame():
    from d3dc import anims
    a = anims.MD5Anim(24, [(b"origin", -1, 0, 0), (b"a", 0, 1, 0), (b"b", 1, 0, 1)], np.zeros((1, 6), np.float32),
                      np.array([[0] * 6, [0] * 6, [0, 2, 0, 0, 0, 0]], np.float32), np.array([[5]], np.float32))
    assert np.allclose(viewmodels.first_frame(a)[2, :, 3], (5, 2, 0))


def test_people_and_skins():
    class Files:
        def files(self, prefix, ext):
            return [type("E", (), {"name": "skins/a.skin"})]

        def read(self, name):
            return b'skin a { // text\n model "x"\n a/b "a/c"\n } skin b { a/b a/d /* no */ }'

    assert viewmodels.skins(Files()) == {"a/b": {"a/c", "a/d"}}
    assert viewmodels.is_person("models/md5/monsters/imp/imp.md5mesh")
    assert not viewmodels.is_person("models/md5/props/pistol.md5mesh")
    head = tube("models/characters/x/face", sides=10, length=12)
    assert len(viewmodels.smooth_skin(head, "models/md5/heads/x/x.md5mesh").meshes[0].tris) > len(head.meshes[0].tris)
    assert viewmodels.smooth_skin(head, "models/md5/monsters/x/x.md5mesh") is head


def test_people_look_the_same_from_both_sides():
    assert viewmodels.PEOPLE.light[1] == viewmodels.PEOPLE.eye[1] == 0
