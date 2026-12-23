import struct

from d3dc import sounds

STEP = [230, 230, 230, 230, 307, 409, 512, 614]


def decode(data, samples):
    """as the AICA does it"""
    out, value, step = [], 0, 127
    for i in range(samples):
        n = data[i // 2] >> (i % 2 * 4) & 15
        d = step * ((n & 7) * 2 + 1) // 8
        value = max(-32768, min(32767, value - d if n & 8 else value + d))
        step = max(127, min(24576, step * STEP[n & 7] // 256))
        out.append(value)
    return out


class Files:
    def __init__(self, files):
        self.data = files

    def files(self, prefix, ext):
        return [type("E", (), {"name": n}) for n in self.data]

    def read(self, name):
        return self.data[name]


def test_bank(tmp_path):
    wave = sounds.test_wave()
    long = wave[:40] + struct.pack("<I", 44100 * 2 * 8) + wave[44:] * 16
    path = str(tmp_path / "a.bnk")
    st = sounds.write_bank(Files({"sound/B.wav": wave, "sound/a.wav": long, "sound/bad.ogg": b"no sound"}), path)
    assert (st["sounds"], st["long"], st["failed"]) == (2, 1, ["sound/bad.ogg"])
    bank = open(path, "rb").read()
    magic, count = struct.unpack_from("<4sI", bank)
    entries = [struct.unpack_from("<4I", bank, 8 + 16 * i) for i in range(count)]
    assert magic == b"DCB1" and entries == sorted(entries) and len(bank) == st["bytes"]
    at = {e[0]: e[1:] for e in entries}
    # a in front of B
    assert at[sounds.name_hash("sound/a")][0] < at[sounds.name_hash("sound/b.wav")][0]
    sector, samples, rate = at[sounds.name_hash("SOUND\\b")]
    assert (samples, rate) == (11025, 22050)
    start = sector * 2048
    curve = bank[start:start + 22]
    assert all(60 <= c <= 75 for c in curve[1:21]), list(curve)     # 18000 / 256
    pcm = decode(bank[start + 32:start + 32 + 5513], samples)
    assert 8400 < max(pcm[2000:9000]) < 9600 and -9600 < min(pcm[2000:9000]) < -8400
    ups = sum(a < 0 <= b for a, b in zip(pcm[1000:10000], pcm[1001:10001]))
    assert abs(ups - 9000 * .0627 * 2 / 6.2832) < 3
