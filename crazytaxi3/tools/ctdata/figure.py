"""How the 21 parts of a figure move together. (c) 2026 Pascal Papara, GPL v3.

Parts: 0 hips, 1 2 3 thigh shin foot (x < 0), 4 5 6 the other leg, 7 chest, 8 9 10..13 arm, forearm, hands (x < 0), 14 15 16..19 the other arm, 20 head.
A bone points along its x. Curves of a movement by threes: 0 place, 1 turn of all, 2 chest, 3 head on the chest, 4 5 6 elbow's side, wrist, hand,
7 8 9 the other arm, 10 hips, 11 12 13 knee's side, ankle, foot, 14 15 16 the other leg. A figure looks to -z."""
import numpy as np

THIGH, SHIN, ARM, FORE = 4.1, 5.0, 2.5, 2.6             # where the last ring of corners of a part is the first of the next
NECK, SHOULDER, HIP = (4.3, .1, 0), (3.7, .15, 2.1), (.3, 0, 1.1)       # on the chest and the hips
PARTS = (0, 4, 5, 6, 1, 2, 3, 7, 14, 15, 16, 8, 9, 10, 20)     # the model of each: those of the one side hang at x > 0


def turn(degrees):
    x, y, z = np.radians(degrees)
    cx, sx, cy, sy, cz, sz = np.cos(x), np.sin(x), np.cos(y), np.sin(y), np.cos(z), np.sin(z)
    return (np.array([[cz, -sz, 0], [sz, cz, 0], [0, 0, 1]]) @ np.array([[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]])
            @ np.array([[1, 0, 0], [0, cx, -sx], [0, sx, cx]]))


def limb(at, side, end, one, two, bend):
    """two bones from at to end, the joint towards side; bend 1: the y of a bone points to that side (knees), -1: away (elbows)"""
    way = end - at
    far = max(np.linalg.norm(way), 1e-6)
    x = way / far
    far = min(far, (one + two) * .9999)
    y = side - at - x * ((side - at) @ x)
    if np.linalg.norm(y) < 1e-6:
        y = np.cross(x, [1, 0, 0])
    y /= np.linalg.norm(y)
    along = (one * one - two * two + far * far) / (2 * far)
    joint = at + x * along + y * np.sqrt(max(one * one - along * along, 0))
    z = np.cross(x, y) * bend
    out = []
    for a, b in ((at, joint), (joint, at + x * far)):
        d = (b - a) / np.linalg.norm(b - a)
        out.append((np.stack((d, np.cross(z, d), z), 1), a))
    return out, at + x * far


def pose(v):
    """v: the 51 values; for each of PARTS a turn (3 x 3) and a place"""
    v = np.asarray(v, float).reshape(-1, 3)
    root, whole = v[0], turn(v[1])
    chest, hips = whole @ turn(v[2]), whole @ turn(v[10])

    out = [(hips, root)]
    for k, s in ((11, -1), (14, 1)):
        bones, ankle = limb(root + hips @ (HIP[0], HIP[1], s * HIP[2]), v[k], v[k + 1], THIGH, SHIN, 1)
        out += bones + [(bones[1][0] @ turn(v[k + 2]), ankle)]
    out.append((chest, root))
    for k, s in ((4, -1), (7, 1)):
        bones, wrist = limb(root + chest @ (SHOULDER[0], SHOULDER[1], s * SHOULDER[2]), v[k], v[k + 1], ARM, FORE, -1)
        out += bones + [(bones[1][0] @ turn(v[k + 2]), wrist)]
    return out + [(chest @ turn(v[3]), root + chest @ NECK)]
