"""All movements of the figures in one file: anims.dat, as sys/moh_anim.h describes it.

The same as build/mohaa/bake/mohbake, which uses the engine to read them, but
without a compiler. The .skc files are either the ones of the animators
("SKAN") or, below newanim/, packed ones that are already sorted by channel."""
import functools
import re
import struct

import numpy as np

# channels the engine never uses, from skeletor/bonetable.cpp
UNUSED = {name.lower() for name in [f'Bip01 {bone} pos' for bone in (
    'Spine', 'Spine1', 'Spine2', 'Neck', 'Head',
    *(f'{side} {part}' for side in 'RL' for part in ('Clavicle', 'UpperArm', 'Forearm', 'Hand', 'Toe0', *(
        f'Finger{finger}{joint}' for finger in range(5) for joint in ('', '1', '2')))))]
    + [f'{bone} {kind}' for kind in ('pos', 'rot') for bone in (
        'helmet bone', 'buckle bone', 'belt attachments bone', 'backpack bone', 'target_left_hand', 'target_right_hand', 'JAW open-closed',
        *('helper ' + joint for joint in ('Lelbow', 'Lshoulder', 'Lshoulder01', 'Rshoulder', 'Lshoulder02', 'Relbow', 'Lankle', 'Lknee',
                                          'Rankle', 'Rknee', 'Lhip', 'Lhip01', 'Rhip', 'Rhip01')))]
    + ['BROW_worry$', 'EYES_down$', 'EYES_Excited_$', 'EYES_L_squint$', 'EYES_left$', 'EYES_right$', 'EYES_smile$', 'EYES_up_$',
       'JAW_open-open$', 'MOUTH_L_smile_open$', 'VISEME_Eat$']}
MORPH = {name.lower() for name in '''VISEME_Bump VISME_Cage_ VISME_Earth VISME_Fave VISME_If VISME_New VISME_Ox VISME_Roar VISME_Size VISME_Though
    VISME_Told VISME_Wet BROW_frown BROW_R_lift BROW_lift BROW_worry EYE_blink EYES_Excited__ EYES_L_squint EYES_narrow__ EYES_down EYES_left
    EYES_right EYES_smile EYES_up__ JAW_open-closed JAW_open-open LIPS_compressed MOUTH_L_smile_closed MOUTH_L_smile_open MOUTH_L_snarl_closed_
    MOUTH_L_snarl_open MOUTH_grimace MOUTH_smile_closed MOUTH_smile_open MOUTH_Snarl_closed MOUTH_Snarl_open'''.split()}
ROTATION, POSITION, VALUE = 0, 1, 2
KEY = np.dtype([('frame', '<i2'), ('before', '<i2'), ('value', '<f4', 4)])


# The packing of the network messages, from qcommon/msg.cpp: the leaves of the tree
# from left to right (0 is left) and their depths. The second leaf is never used.
LEAVES = bytes.fromhex(
    'd000f7f3469275c3064165475af12d127e02695bfbf57ded6c11dbf95fb0a8c72fdfe31343223e6b8dff2bb9a028d9d7c01f098b182e6e7182a3c9500f29b503'
    '68613dbbb34200868ed3bd66ddefa5b14404a9eb377905e13be745e0a7f49de99035e52c554b39c8c4e8810a77e2b73a740ed5fc9fd17399faa125f8ee5d70ca'
    '9b95abb4f2cd24107f0836d426bffd19da8fafcead23d6270dcff6cca651bc4cc2d2a414de97b2486ad8dc83cbbac1851d31e4ec3c177a49be911b9aaa56b60c'
    '3421e654b82a57a24f6f7b603f150b78ae598c94169c981a4d6296ac52535e1c9e0138eac687725c4ec53088897664338a584af09320846d631e6740fe7c3280'
    '07')
DEPTHS = (
    '9bba997677799aa97789aa7889aa89988aa9799996aa99aa887899887aa99aa7689aa7289aa8aaaa88aa9889aa89aaaa98aaaa9977778aa978aaaa8aaaaaa98a'
    'aaaaaaa7759aaaaaa9aaaaaa6aaaaaa98aaaaaa99aa7aa9888aaaa8aaaaaaaa78aaaaaaaa889aa78aa9aaaaaa9aaaa9aa59aa889aa7888998aaaa68999987886'
    '6')


@functools.cache
def codes():
    """for the next 16 bits: the bytes in them, and how many bits these take"""
    single, code, before = [None] * 65536, 0, 0
    for i, (byte, depth) in enumerate(zip(LEAVES, (int(d, 16) for d in DEPTHS))):
        code = (code + 1 << depth) >> before if before else 0
        before = depth
        if i != 1:
            low = int(f'{code:0{depth}b}'[::-1], 2)     # the first bit is the lowest one
            for high in range(low, 65536, 1 << depth):
                single[high] = byte, depth
    table = []
    for bits in range(65536):
        out, used = bytearray(), 0
        while (one := single[bits >> used]) and used + one[1] <= 16:
            out.append(one[0])
            used += one[1]
        table.append((bytes(out), used))
    return table


def unpacked(data):
    table, out = codes(), []
    data = data + bytes(8)
    end = 8 * (len(data) - 8)
    at = 0
    while at < end:
        # 32 bytes at a time, longer numbers are slow
        block, bit = int.from_bytes(data[at >> 3:(at >> 3) + 34], 'little') >> (at & 7), 0
        while bit < 240:
            some, used = table[block >> bit & 65535]
            out.append(some)
            bit += used
        at += bit
    return b''.join(out)


def kind(name):
    """what a channel of this name holds, None: nothing"""
    if name is None or name.endswith(' rotFK'):
        return None
    return ROTATION if name.endswith(' rot') else POSITION if name.endswith(' pos') else VALUE


def hash_of(path):
    h = 2166136261
    for c in path.replace('\\', '/').lower().encode('latin1'):
        h = (h ^ c) * 16777619 & 0xffffffff
    return h


class Names:
    """The channels of all movements, numbered as they appear"""

    def __init__(self):
        self.names, self.numbers = [], {}

    def add(self, name):
        low = name.lower()
        if low in UNUSED or 'Bip0' in name and 'Bip01' not in name and 'Footsteps' not in name:
            return -1
        if low not in self.numbers:
            self.numbers[low] = len(self.names)
            self.names.append(name)
        return self.numbers[low]


class Movement:
    def __init__(self, data, names):
        """data: of a file"""
        self.locals = []                    # number of the name of every channel, -1: unused
        if data[:8] == b'SKAN\x0e\0\0\0':    # of Spearhead: a packed one behind a name and a version
            self.spearhead(unpacked(data[8:]), names)
        elif data[:4] == b'SKAN':
            self.animator(data, names)
        else:
            self.sorted(unpacked(data), names)

    def name(self, names, number):
        known = set(self.locals)
        if number not in known:             # a name that comes twice counts once, as in the engine
            self.locals.append(number)
        elif number < 0:
            self.locals.append(-1)

    def animator(self, data, names):
        version, self.flags, _, self.time, *delta, turn, channels, at, frames = struct.unpack_from('<iiifffffiii', data, 4)
        if version != 13:
            raise ValueError(f'version {version} of a movement')
        self.delta, self.turn, self.frames = delta, turn, frames
        table = np.frombuffer(data, '<f4', frames * 12, 48).reshape(-1, 12)
        self.steps = table[:, [6, 7, 8, 9, 10]]
        self.bounds = np.concatenate([table[:, :3].min(0), table[:, 3:6].max(0)])
        for i in range(channels):
            self.name(names, names.add(data[at + 32 * i:at + 32 * i + 32].split(b'\0')[0].decode('latin1')))
        values = np.frombuffer(data, '<f4', frames * channels * 4, 48 + 48 * frames).reshape(frames, channels, 4)
        self.keys = [(np.arange(frames), values[:, i]) for i in range(channels)]
        has = [names.names[n].lower() for n in self.locals if n >= 0]
        self.has = (all(f'bip01{part} pos' in has for part in ('', ' r foot', ' l foot')), not MORPH.isdisjoint(has),
                    'bip01 spine rot' in has and 'bip01 spine1 rot' in has)

    def sorted(self, data, names):
        _, self.flags, self.time, *delta, turn, frames, _, has_delta, has_upper, has_morph = struct.unpack_from('<iifffffih3B', data)
        self.delta, self.turn, self.has = delta, turn, (has_delta != 0, has_morph != 0, has_upper != 0)
        table = np.frombuffer(data, '<f4', frames * 11 + 6, 37)
        self.steps = table[:-6].reshape(-1, 11)[:, 6:]
        self.bounds = table[-6:]
        at = 37 + 4 * len(table)
        self.frames, channels = struct.unpack_from('<ih', data, at)
        at += 6
        self.keys = []
        for _ in range(channels):
            count, = struct.unpack_from('<h', data, at)
            keys = np.frombuffer(data, KEY, count, at + 2)
            self.keys.append((keys['frame'], keys['value']))
            at += 2 + KEY.itemsize * count
        count, = struct.unpack_from('<i', data, at + 4)
        at += 8
        for _ in range(count):
            end = data.index(b'\0', at)
            self.name(names, names.add(data[at:end].decode('latin1')))
            at = end + 1

    def spearhead(self, data, names):
        channels, self.flags, self.time, *delta, turn, frames, has_delta, has_upper, has_morph = struct.unpack_from('<hi5fi3B', data)
        self.delta, self.turn, self.frames, self.has = delta, turn, frames, (has_delta != 0, has_morph != 0, has_upper != 0)
        at, own = 33, []
        for _ in range(channels):
            end = data.index(b'\0', at)
            own.append(data[at:end].decode('latin1'))
            self.name(names, names.add(own[-1]))
            at = end + 1
        table = np.frombuffer(data, '<f4', frames * 11 + 6, at)
        self.steps, self.bounds = table[:-6].reshape(-1, 11)[:, 6:], table[-6:]
        at += 4 * len(table)
        self.keys = []
        for name in own:
            count, = struct.unpack_from('<h', data, at)
            at += 2
            form = kind(name)
            if form is None:                # only the number is there
                self.keys.append((np.zeros(0, '<i2'), np.zeros((0, 4), '<f4')))
                continue
            row = np.dtype([('frame', '<i2'), ('before', '<i2'), ('value', '<f4', ((4, 3, 1)[form],))])
            keys = np.frombuffer(data, row, count, at)
            self.keys.append((keys['frame'], keys['value']))
            at += row.itemsize * count
        if len(data) - at > 32:
            raise ValueError(f'{len(data) - at} bytes too many in a movement')

    def pack(self, names):
        """bytes and number of channels"""
        numbers, table, values = [], [], bytearray()
        for number, local in sorted((n, i) for i, n in enumerate(self.locals) if n >= 0):
            form = kind(names.names[number])
            if local >= len(self.keys) or form is None or not len(self.keys[local][0]):
                continue
            frames, value = self.keys[local]
            value = value[:, :(4, 3, 1)[form]].astype(np.float32)
            scale = np.float32(max(np.float32(1e-6), np.abs(value).max())) / np.float32(32767)
            numbers.append(number)
            table.append((len(values), len(frames), form, scale))
            values += frames.astype('<u2').tobytes()
            values += bytes(-len(values) % 4)
            if form == VALUE:
                values += value.astype('<f4').tobytes()
            else:
                value = np.clip(value, -1, 1) * np.float32(32767) if form == ROTATION else value / scale
                values += np.rint(value).astype('<i2').tobytes()
            values += bytes(-len(values) % 4)
        head = self.steps.astype('<f4').tobytes() + np.array(numbers, '<u2').tobytes()
        head += bytes(-len(head) % 4)
        start = len(head) + 12 * len(table)
        return head + b''.join(struct.pack('<IHHf', at + start, *rest) for at, *rest in table) + bytes(values), len(table)


def build(files, progress=lambda done, total: None):
    """the content of anims.dat"""
    names, moves = Names(), {}
    paths = files.newest_first('.skc')
    for i, path in enumerate(paths):
        progress(i, 2 * len(paths))
        path = re.sub('^newanim/', '', path)
        h = hash_of(path)
        if h in moves:
            if moves[h][0] != path:
                raise ValueError(f'same hash: {path} and {moves[h][0]}')
            continue
        sorted_one = 'newanim/' + path
        moves[h] = path, Movement(files.read(sorted_one if sorted_one in files else path), names)
    order = sorted(moves)
    at = 12 + 32 * len(names.names) + len(order) * (4 + 64)
    entries, body = b'', []
    for i, h in enumerate(order):
        progress(len(order) + i, 2 * len(order))
        m = moves[h][1]
        data, channels = m.pack(names)
        entries += struct.pack('<i11f2h4B2I', m.flags, m.time, *m.delta, m.turn, *m.bounds, m.frames, channels, *m.has, 0, at, len(data))
        at += len(data)
        body.append(data)
    head = struct.pack('<4s2I', b'MOHA', len(names.names), len(order)) + b''.join(n.encode('latin1')[:31].ljust(32, b'\0') for n in names.names)
    return head + np.array(order, '<u4').tobytes() + entries + b''.join(body)

