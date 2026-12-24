import struct

import numpy as np

from d3dc import md5mesh, world


def test_joint_longer_than_one():
    # x*x + y*y + z*z > 1: the rotation makes normals longer
    joints = [("origin", -1, (0.0, 0.0, 0.0), (0.0, 0.0, 1.03))]
    pos = np.array([[0, 0, 0, 1], [0, 8, 0, 1], [0, 0, 8, 1]], np.float32)
    me = md5mesh.Mesh("textures/test", np.zeros((3, 2), np.float32), np.ones(3, np.uint16),
                      np.array([[0, 1, 2]], np.uint32), pos, np.zeros(3, np.uint16))
    mats = world._joint_mats(md5mesh.MD5Mesh(joints, [me]))
    assert np.linalg.norm(mats[0, :, :3], axis=0).max() > 1.05
    blob = world.skin_blob(md5mesh.MD5Mesh(joints, [me]), {})
    chunks, = struct.unpack_from("<i", blob)
    assert chunks == 1
    head = struct.unpack_from("<4H4If", blob, 32)
    n = np.array(struct.unpack_from("<3b", blob, head[4] + 4), float)
    assert 125 < np.linalg.norm(n) < 129


def test_numbers_as_the_engine_reads_them():
    assert world.number("1-1.11022e-16") == 1
    assert world.number("-.5x") == -0.5
    assert world.number("") == world.number("abc") == 0
    assert world.number("2e3") == 2000
