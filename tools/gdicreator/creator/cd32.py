"""Amiga software for the CD32 emulator (cd32/): a CD that boots.

The emulator starts CDs. What was made for a hard disk (an archive from Aminet, a folder, a ZIP) gets a CD
here: its files, the few libraries and commands of AROS programs expect on a system disk, and a
startup sequence that starts the program."""
from __future__ import annotations

import configparser
import os
import re
import shutil
import struct
import tempfile
import unicodedata
import urllib.request
import wave
import zipfile

from . import image, lha
from .build import FORMATS, RESOURCES, Cancelled, DataError
from .lang import tr
from .saturn import Track, _ccd, _cue, _plain, _single, _user

NAME = "Amiga CD32"
FOLDER = os.path.join(RESOURCES, "cd32")
SYSTEM = os.path.join(FOLDER, "system.zip")      # what AROS keeps on its disk; the rest is in its ROM
HUNK = b"\0\0\3\xf3"
NOT_HERE = {"libs", "devs", "c", "l", "fonts", "prefs", "classes", "utils", "tools", "install", "source", "sources", "src", "locale", "wbstartup", "expansion", "docs"}
NEVER = re.compile(r"\.(library|device|datatype|handler|resource|class|gadget|image|font|catalog|o|obj|lib|info|mod|driver|module|plugin|so|elf|wos)$", re.I)
WORSE = re.compile(r"install|setup|config|prefs|convert|uninst|patch|train|cheat|edit|ppc|warp|wos|_?os4|mos$|morphos|060|040|fpu|rtg|cgx|p96|gfxcard|picasso|warning|readme|help|intro|register|keyfile|player|test|030", re.I)
BETTER = re.compile(r"aga|020|1200|cd32|start|play|run|demo|game|main", re.I)


# C:OpenWB opens the screen of the Workbench: programs of Blitz Basic look for it and stop when it is not there
#   move.l 4.w,a6; OldOpenLibrary("intuition.library"); OpenWorkBench(); CloseLibrary()
_OPEN_WB = bytes.fromhex(
    "2c78000443fa002070004eaefdd84a8067102c404eaeff2e224e2c7800044eaefe6270004e75696e74756974696f6e2e"
    "6c69627261727900")
OPEN_WB = HUNK + struct.pack(">7I", 0, 1, 0, 0, len(_OPEN_WB) // 4, 0x3E9, len(_OPEN_WB) // 4) + _OPEN_WB + struct.pack(">I", 0x3F2)
DEVICES = {"sys", "c", "l", "s", "libs", "devs", "fonts", "ram", "t", "env", "envarc", "con", "raw", "nil", "ser", "par", "prt", "pipe", "clips", "locale", "progdir", "rexx",
           "df0", "df1", "df2", "df3", "dh0", "dh1", "hd0", "hd1", "cd0", "http", "ftp", "mailto", "economy"}


def _assigns(files: dict[str, bytes], start: str) -> list[tuple[str, str]]:
    """volumes the program asks for, "Galax:sprites/bullet.dat", and where their files are"""
    lower = {p.lower(): p for p in files}
    folders = {"/".join(p.split("/")[:i]) for p in files for i in range(p.count("/") + 1)}
    out: dict[str, str] = {}
    home = "/".join(start.split("/")[:-1])
    for name, rest in re.findall(rb"([A-Za-z][A-Za-z0-9_.\- ]{1,30}):([A-Za-z0-9_.!\-/ ]{2,80})", files[start]):
        name, rest = name.decode("latin-1").strip(), rest.decode("latin-1").strip("/ ").lower()
        if name.lower() in DEVICES or name in out or len(rest) < 3:
            continue
        for f in sorted(folders, key=lambda f: (f != home, len(f), f)):
            full = (f + "/" + rest).strip("/").lower()
            if full in lower or any(g.lower() == full for g in folders):
                out[name] = f
                break
    return list(out.items())[:12]


def program(files: dict[str, bytes], name: str = "") -> str | None:
    """the file to start"""
    lower = {p.lower() for p in files}
    want = re.sub(r"[^a-z0-9]", "", name.lower())
    best = None
    for path, data in files.items():
        if data[:4] != HUNK or NEVER.search(path):
            continue
        *folders, file = path.split("/")
        if NOT_HERE & {f.lower() for f in folders}:
            continue
        plain = re.sub(r"[^a-z0-9]", "", re.sub(r"\.exe$", "", file.lower()))
        score = min(len(data), 400000) / 40000 - 4 * len(folders)
        icon = files.get(path + ".info")
        if icon is None and path.lower() + ".info" in lower:
            icon = next(files[p] for p in files if p.lower() == path.lower() + ".info")
        if icon and len(icon) > 48 and icon[48] == 3:           # the icon of a tool
            score += 8
        if want and plain and (plain in want or want in plain):
            score += 8
        if folders and plain and plain in re.sub(r"[^a-z0-9]", "", folders[-1].lower()):
            score += 6
        if file.lower().endswith(".exe"):
            score += 3
        if WORSE.search(file):
            score -= 9
        if BETTER.search(file):
            score += 3
        if best is None or score > best[0]:
            best = score, path
    return best[1] if best else None


def _dos(text: str) -> str:
    return '"' + text.replace("*", "**").replace('"', '*"') + '"'


def startup(files: dict[str, bytes], start: str, workbench: bool = False) -> bytes:
    *folders, file = start.split("/")
    folder = "/".join(folders)
    lines = ["FailAt 30", 'MakeDir "RAM:T" "RAM:ENV" "RAM:Clipboards"', 'Assign "T:" "RAM:T"', 'Assign "ENV:" "RAM:ENV"', 'Assign "CLIPS:" "RAM:Clipboards"']
    seen = {"/".join(p.split("/")[:i]).lower(): "/".join(p.split("/")[:i]) for p in files for i in range(1, p.count("/") + 1)}
    for place in ("Libs", "Fonts", "Devs", "C", "L"):
        own = seen.get((folder + "/" + place).lstrip("/").lower())
        if own and folder:
            lines.append(f"Assign {_dos(place + ':')} {_dos('SYS:' + own)} ADD")
    for name, where in _assigns(files, start):
        lines.append(f"Assign {_dos(name + ':')} {_dos('SYS:' + where)}")
    if b"bLtZ" in files[start]:
        lines.append("C:OpenWB")
    lines += ["Stack 100000", f"CD {_dos('SYS:' + folder)}", ("WBRun " if workbench else "") + _dos(file)]
    return ("\n".join(lines) + "\n").encode("latin-1", "replace")


def system() -> dict[str, bytes]:
    with zipfile.ZipFile(SYSTEM) as z:
        return {n: z.read(n) for n in z.namelist() if not n.endswith("/")}


def unpack(path: str) -> dict[str, bytes]:
    """the files of an archive or a folder"""
    if os.path.isdir(path):
        out = {}
        for root, _, names in os.walk(path):
            for n in names:
                full = os.path.join(root, n)
                with open(full, "rb") as f:
                    out[os.path.relpath(full, path).replace(os.sep, "/")] = f.read()
        return out
    with open(path, "rb") as f:
        data = f.read()
    if data[:2] == b"PK":
        with zipfile.ZipFile(path) as z:
            return {n: z.read(n) for n in z.namelist() if not n.endswith("/")}
    try:
        return lha.unpack(data)
    except (lha.LhaError, struct.error) as e:
        raise DataError(f"{os.path.basename(path)}: {e}") from None


def same_case(files: dict[str, bytes]) -> dict[str, bytes]:
    """an Amiga does not tell A from a: a folder that is spelled in two ways is one, of two files with one name the last counts"""
    names: dict[str, str] = {}
    out = {}
    for path, data in files.items():
        parts, place = [], ""
        for part in path.split("/"):
            place += "/" + part.lower()
            parts.append(names.setdefault(place, part))
        out["/".join(parts)] = data
    return out


# ---- WHDLoad: games and demos of floppies, installed on a hard disk. A "slave" says how one is started, WHDLoad by Bert Jahn starts it
WHDLOAD = "WHDLoad_usr.lha"                                 # nothing of it lies here: its author allows private use, not that others pass it on
WHDLOAD_URL = "https://www.whdload.de/whdload/" + WHDLOAD
WHDLOAD_SIZE = 1000, 8 << 20
OPTIONS_WHD = {"data", "custom", "custom1", "custom2", "custom3", "custom4", "custom5", "buttonwait", "quitkey", "ntsc", "pal", "novbrmove", "nocache", "cache",
               "branchcache", "dcache", "storebuffer", "superscalar", "chipnocache", "noautovec", "noresint", "nofilter", "expchip", "readdelay", "writedelay", "memconfig", "nowritecache"}


class Slave:
    """what stands at the beginning of a slave"""
    def __init__(self, data: bytes):
        at = data.find(b"WHDLOADS") - 4
        if at < 0 or len(data) < at + 52:
            raise DataError(tr("This is no slave of WHDLoad."))
        head = data[at:] + bytes(64)
        self.version, self.flags, self.chip, _, _, self.folder, _ = struct.unpack_from(">HHIIHHH", head, 12)
        self.extra = struct.unpack_from(">i", head, 32)[0] if self.version >= 8 else 0

        def text(offset):
            return head[offset:head.index(b"\0", offset)].decode("latin-1").strip() if 0 < offset < len(head) - 64 else ""
        self.folder = text(self.folder)
        self.title = text(struct.unpack_from(">H", head, 36)[0]) if self.version >= 10 else ""
        name, size, crc = struct.unpack_from(">HIH", head, 42) if self.version >= 16 else (0, 0, 0)
        if crc == 0xFFFF and name:                          # several are possible: a table with their names
            name = struct.unpack_from(">H", head, name + 2)[0]
        self.kickstart = text(name)
        if not self.kickstart:                              # older ones load it themselves
            found = re.search(rb"\d{5}\.a\d{3,4}", data, re.I)
            self.kickstart = found[0].decode() if found else ""


def slaves(files: dict[str, bytes]) -> list[str]:
    return sorted((p for p, d in files.items() if p.lower().endswith(".slave") and b"WHDLOADS" in d[:400]), key=lambda p: (p.count("/"), len(p), p))


def tooltypes(icon: bytes) -> list[str]:
    """the lines of an icon, each behind its length and with a zero at its end"""
    out, i = [], 78
    while i + 4 < len(icon):
        n = struct.unpack_from(">I", icon, i)[0]
        line = icon[i + 4:i + 4 + n]
        if 2 <= n <= 200 and len(line) == n and line[-1] == 0 and all(32 <= c < 127 or c >= 160 for c in line[:-1]):
            out.append(line[:-1].decode("latin-1").strip())
            i += 4 + n
        else:
            i += 1
    return out


def whd_start(files: dict[str, bytes], start: str | None = None) -> tuple[str, list[str]]:
    """the slave, and the options its icon gives"""
    there = slaves(files)
    wanted = [p for p in there if start and p.lower() == start.lower()]
    best = None
    for path in sorted(p for p in files if p.lower().endswith(".info")):
        lines = tooltypes(files[path])
        said = dict((k.strip().lower(), v.strip()) for k, _, v in (t.partition("=") for t in lines))
        home = path.rpartition("/")[0]
        slave = next((p for p in there if p.lower() == (home + "/" + said.get("slave", "?")).lstrip("/").lower()), None)
        if slave and (not wanted or slave == wanted[0]):
            options = [f'{k}={_dos(v)}' if v else k for k, v in said.items() if k in OPTIONS_WHD]
            if best is None or slave == there[0]:
                best = slave, options
            if slave == there[0] or wanted:
                break
    return best or ((wanted or there)[0], [])


def whd_disc(files: dict[str, bytes], tool: bytes, start: str | None = None) -> dict[str, bytes]:
    """the files of a CD that starts a slave"""
    path, options = whd_start(files, start)
    home, _, file = path.rpartition("/")
    slave = Slave(files[path])
    if slave.kickstart:
        raise DataError(tr("{} needs a Kickstart of Commodore ({}). Nothing free takes its place.", slave.title or file, slave.kickstart))
    data = "/".join(x for x in (home, slave.folder.strip("/")) if x)
    lower = {p.lower() for p in files}
    if (data + "/disk.1").lstrip("/").lower() not in lower:  # floppies beside the slave, as they come: they get the names it looks for
        images = sorted((p for p in files if p.lower().endswith(".adf") and p.rpartition("/")[0].lower() in (home.lower(), data.lower())), key=str.lower)
        for n, p in enumerate(images, 1):
            files[(data + f"/Disk.{n}").lstrip("/")] = files.pop(p)
    lines = ["FailAt 30", 'MakeDir "RAM:T" "RAM:ENV" "RAM:Saves"', 'Assign "T:" "RAM:T"', 'Assign "ENV:" "RAM:ENV"', "Stack 100000", f"CD {_dos('SYS:' + home)}",
             " ".join(["C:WHDLoad", _dos(file), "PRELOAD", "SPLASHDELAY=50", 'SAVEPATH="RAM:Saves"', *options])]
    files["S/Startup-Sequence"] = ("\n".join(lines) + "\n").encode("latin-1", "replace")
    files["S/WHDLoad.prefs"] = b""
    files["C/WHDLoad"] = tool
    return files


def _whd_tool(data: bytes) -> bytes:
    try:
        return next(d for p, d in lha.unpack(data).items() if p.lower().endswith("c/whdload") and d[:4] == HUNK)
    except (lha.LhaError, struct.error, StopIteration):
        raise DataError(tr("{} cannot be read.", WHDLOAD)) from None


def whdload(places: list[str], keep: str, line=print, cancelled=lambda: False) -> bytes:
    """WHDLoad itself: of an archive that lies in one of these folders already, else of its author's page; it stays in the folder keep"""
    for place in [*places, keep]:
        path = os.path.join(place, WHDLOAD)
        if os.path.isfile(path):
            with open(path, "rb") as f:
                return _whd_tool(f.read())
    line(tr("WHDLoad by Bert Jahn starts this. It is free for private use and comes from {}", WHDLOAD_URL))
    try:
        from .demo import _context
        request = urllib.request.Request(WHDLOAD_URL, headers={"User-Agent": "Doom3DC-Creator"})
        with urllib.request.urlopen(request, timeout=30, context=_context()) as answer:
            data = b""
            while block := answer.read(1 << 16):
                data += block
                if cancelled():
                    raise Cancelled()
                if len(data) > WHDLOAD_SIZE[1]:
                    raise ValueError(tr("the checksum is wrong"))
    except (OSError, ValueError) as e:
        raise DataError(tr("WHDLoad could not be downloaded: {}. Put {} beside your files.", getattr(e, "reason", "") or e, WHDLOAD)) from None
    tool = _whd_tool(data)
    with open(os.path.join(keep, WHDLOAD), "wb") as f:
        f.write(data)
    return tool


def boots(files: dict[str, bytes]) -> bool:
    return any(p.lower() == "s/startup-sequence" for p in files)


def make_disc(files: dict[str, bytes], target: str, name: str, start: str | None = None, workbench: bool = False, tool=None) -> str:
    """writes the CD; returns the program it starts. tool() gives WHDLoad when it is needed"""
    files = same_case({p.strip("/"): d for p, d in files.items() if p.strip("/") and ".." not in p.split("/")})
    if not boots(files) and slaves(files) and tool and (not start or start.lower().endswith(".slave")):
        start = whd_start(files, start)[0]
        for p, d in system().items():
            files.setdefault(p, d)
        files = same_case(whd_disc(files, tool(), start))
    elif not boots(files):
        start = start or program(files, name)
        if not start or start not in files:
            raise DataError(tr("{}: there is no Amiga program in it.", name))
        lower = {p.lower() for p in files}
        script = startup(files, start, workbench)
        for p, d in system().items():
            if p.lower() not in lower:
                files[p] = d
        files["C/OpenWB"] = OPEN_WB
        files["S/Startup-Sequence"] = script
    label = re.sub(r"[^A-Z0-9_]", "_", name.upper())[:30] or "AMIGA"
    with open(target, "wb") as f:
        image.Iso(files, 0, label).write(f)
    return start or "S/Startup-Sequence"


# ---- the disc for the Dreamcast
NOTE = b"Amiga CD32 emulator for Dreamcast with software of the player. Do not distribute what you may not.\r\n"
MANY = 999
PAGE = 13                                       # so many titles the menu shows at once
PAD, MIXED, MOUSE = range(3)                    # how the buttons lie, see cd32/sys/dcmain.c


def _order(title: str):
    """by the alphabet, with what does not begin with a letter in front; see letter() in cd32/sys/dcmain.c"""
    plain = "".join(c for c in unicodedata.normalize("NFKD", title) if not unicodedata.combining(c)).casefold()
    return "a" <= plain[:1] <= "z", plain


class Disc:
    """one CD for the emulator"""
    def __init__(self, tracks: list[Track], title: str, hands: int = PAD, fast: int = 3, ntsc: bool = False):
        self.tracks, self.title, self.hands, self.fast, self.ntsc = tracks, title, hands, fast, ntsc


def read(path: str) -> list[Track]:
    """the tracks of an image of a CD the emulator can start; DataError when it is none"""
    ext = os.path.splitext(path)[1].lower()
    try:
        tracks = {".cue": _cue, ".ccd": _ccd}.get(ext, _single)(path)
    except (KeyError, IndexError, ValueError, UnboundLocalError, wave.Error, EOFError):
        raise DataError(tr("{} cannot be read.", os.path.basename(path)))
    t = tracks[0] if tracks else None
    if t and t.mode and t.sectors > 16:
        with open(t.path, "rb") as f:
            f.seek(t.offset + 16 * t.size + _user(t))
            if f.read(6)[1:] == b"CD001":
                return tracks
    raise DataError(tr("{} is not the image of a CD for the Amiga.", os.path.basename(path)))


def _title(path: str) -> str:
    name = os.path.basename(os.path.normpath(path))
    if os.path.isfile(path):
        name = os.path.splitext(name)[0]
    return re.sub(r"[ _|/]+", " ", name).strip().encode("latin-1", "replace").decode("latin-1")[:47] or "?"


IMAGES = (".cue", ".ccd", ".iso", ".bin", ".img")
ARCHIVES = (".lha", ".lzh", ".zip")
ROOT = {"s", "cd32.tm", "cdtv.tm", "cd32.man"}          # one of them lies on every CD an Amiga starts


def _starts(tracks: list[Track]) -> bool:
    """is it a CD for the Amiga: what lies in its first folder?"""
    t = tracks[0]

    def sector(n):
        f.seek(t.offset + n * t.size + _user(t))
        return f.read(2048)
    with open(t.path, "rb") as f:
        head = sector(16)
        at, size = struct.unpack_from("<I", head, 158)[0] - (t.fad - 150), struct.unpack_from("<I", head, 166)[0]
        for n in range(min((size + 2047) // 2048, 64)):
            block, i = sector(at + n), 0
            while i < len(block) and block[i]:
                name = block[i + 33:i + 33 + block[i + 32]].decode("latin-1").split(";")[0].lower().rstrip(".")
                if name in ROOT:
                    return True
                i += block[i]
    return False


def _packed(path: str) -> bool:
    """an archive with a program for the Amiga"""
    try:
        if path.lower().endswith(".zip"):
            with zipfile.ZipFile(path) as z:
                for i in z.infolist():
                    if i.file_size > 64 and not NEVER.search(i.filename):
                        with z.open(i) as f:
                            if f.read(4) == HUNK:
                                return True
            return False
        return any(d[:4] == HUNK for d in unpack(path).values())
    except (DataError, OSError, RuntimeError, NotImplementedError, zipfile.BadZipFile):
        return False


def sources(path: str) -> list[str]:
    """What there is to play in it: images, archives, or the folder itself when an Amiga program lies there. Sheets count for the files they name"""
    if os.path.isfile(path):
        if path.lower().endswith(IMAGES):
            try:
                return [path] if _starts(read(path)) else []
            except (DataError, OSError):
                return []
        return [path] if path.lower().endswith(ARCHIVES) and _packed(path) else []
    if not os.path.isdir(path):
        return []
    names = [os.path.join(path, n) for n in sorted(os.listdir(path), key=str.lower)]
    out, taken = [], set()
    for ext in IMAGES:
        for n in names:
            if n.lower().endswith(ext) and os.path.realpath(n) not in taken:
                try:
                    tracks = read(n)
                    if not _starts(tracks):
                        continue
                except (DataError, OSError):
                    continue
                out.append(n)
                taken |= {os.path.realpath(t.path) for t in tracks} | {os.path.realpath(n)}
    out += [n for n in names if n.lower().endswith(ARCHIVES) and os.path.basename(n).lower() != WHDLOAD.lower() and _packed(n)]
    if not out:
        for root, folders, files in os.walk(path):          # a folder with a program: not one of another system with thousands of files
            if root[len(path):].count(os.sep) > 4 or len(files) > 2000:
                folders.clear()
            for n in files:
                if n.lower() == "startup-sequence" or (not NEVER.search(n) and os.path.getsize(os.path.join(root, n)) > 64 and _head(os.path.join(root, n)) == HUNK):
                    return [path]
    return sorted(out, key=lambda n: os.path.basename(n).lower())


def _head(path: str) -> bytes:
    try:
        with open(path, "rb") as f:
            return f.read(4)
    except OSError:
        return b""


def find(path: str) -> str | None:
    return path if sources(path) else None


def list_maps(path: str) -> list[str]:
    return ["CD32/" + _title(n) for n in sources(path)]


OPTIONS = "cd32.ini"


def wishes(folder: str) -> dict[str, dict]:
    """CD32.INI beside the files: [Name of the file] title, start (the program), workbench, pad (cd32, joystick, mouse), tv (ntsc), memory (2, 4, 6, 8)"""
    ini = configparser.ConfigParser(interpolation=None)
    for n in os.listdir(folder) if os.path.isdir(folder) else ():
        if n.lower() == OPTIONS:
            try:
                ini.read(os.path.join(folder, n), "utf-8-sig")
            except (configparser.Error, UnicodeError) as e:
                raise DataError(f"{n}: {e}")
    out = {}
    for name in ini.sections():
        w, o = ini[name], {}
        if "title" in w:
            o["title"] = w["title"][:47]
        if "start" in w:
            o["start"] = w["start"].replace("\\", "/")
        o["workbench"] = w.getboolean("workbench", False)
        if w.get("pad", "").lower() in ("cd32", "joystick", "mouse"):
            o["hands"] = ("cd32", "joystick", "mouse").index(w["pad"].lower())
        o["ntsc"] = w.get("tv", "").lower() == "ntsc"
        if w.get("memory", "") in ("2", "4", "6", "8"):
            o["fast"] = int(w["memory"]) // 2 - 1
        out[name.lower()] = o
    return out


def prepare(path: str, folder: str, options: dict | None = None, tool=None) -> Disc:
    """A disc of an image, or of an archive or folder with an Amiga program. options: title, start, workbench, hands, fast, ntsc"""
    o = dict(options or {})
    title = o.get("title") or _title(path)
    if os.path.isfile(path) and path.lower().endswith(IMAGES):
        return Disc(read(path), title, o.get("hands", PAD), o.get("fast", 3), o.get("ntsc", False))
    handle, target = tempfile.mkstemp(".iso", "amiga-", folder)
    os.close(handle)
    make_disc(unpack(path), target, title, o.get("start"), o.get("workbench", False), tool)
    return Disc(read(target), title, o.get("hands", MIXED), o.get("fast", 3), o.get("ntsc", False))


def convert(discs: list[Disc], folder: str, step=lambda part: None) -> tuple[dict[str, str], list, list[tuple]]:
    """Writes D001.DAT and so on; returns the files, the music and what the list says of the discs"""
    files, music, entries = {}, [], []
    whole = sum(t.sectors for d in discs for t in d.tracks if t.mode) or 1
    done = 0
    for n, d in enumerate(discs, 1):
        name = f"D{n:03d}.DAT"
        data = [t for t in d.tracks if t.mode]
        size = 2048 if any(t.size == 2048 for t in data) or _plain(data, lambda: step(done / whole)) else 2336
        files[name] = os.path.join(folder, name)
        table, first = [], 0
        with open(files[name], "wb") as out:
            for t in d.tracks:
                if not t.mode:
                    table.append([t.number, 0, 0, len(music) + 1, t.fad - 150, 0, t.sectors])
                    music.append((t.path, t.offset, t.sectors))
                    continue
                table.append([t.number, 4, t.mode, 0, t.fad - 150, first, t.sectors])
                at = _user(t) if size == 2048 else (0 if t.size == 2336 else 16)
                with open(t.path, "rb") as f:
                    f.seek(t.offset)
                    left = t.sectors
                    while left:
                        k = min(left, 1024)
                        block = f.read(k * t.size)
                        if len(block) < k * t.size:
                            raise DataError(tr("{} is incomplete.", os.path.basename(t.path)))
                        out.write(block if t.size == size else b"".join(block[i + at:i + at + size] for i in range(0, len(block), t.size)))
                        left -= k
                        done += k
                        step(done / whole)
                first += t.sectors
        last = d.tracks[-1]
        entries.append((d.title.encode("latin-1", "replace")[:47], name.encode(), last.fad - 150 + last.sectors, size, d.hands, d.fast, int(d.ntsc), table))
    return files, music, entries


def listing(entries: list[tuple], first: int) -> bytes:
    """CD32.LST for a disc whose first track with music has this number, see cd32/sys/dc.h"""
    out = [struct.pack("<4sI", b"CD32", len(entries))]
    for title, file, leadout, size, hands, fast, ntsc, table in entries:
        out.append(struct.pack("<48s12sIHHBBBB", title, file, leadout, size, len(table), hands, fast, ntsc, 0))
        out += [struct.pack("<4B3I", n, ctl, mode, native + first - 1 if native else 0, lba, start, sectors) for n, ctl, mode, native, lba, start, sectors in table]
    return b"".join(out)


def build(source, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False, options: dict[str, dict] | None = None, base: str | None = None) -> list[str]:
    """Makes the images and returns them. source: an image, an archive or a folder with them, or a list of these; "": a disc for the
    player's real CDs. options: by the path of a source, see prepare(); else those of CD32.INI"""
    paths, options = [], dict(options or {})
    for s in [source] if isinstance(source, str) else source:
        if not s:
            continue
        found = sources(s)
        if not found:
            raise DataError(tr("There is no CD image and no Amiga program in {}.", os.path.basename(os.path.normpath(s))))
        said = wishes(s if os.path.isdir(s) else os.path.dirname(os.path.abspath(s)))
        for p in found:
            if maps is None or "CD32/" + _title(p) in maps:
                paths.append(p)
                options.setdefault(p, said.get(os.path.basename(os.path.normpath(p)).lower(), {}))
    if len(paths) > MANY:
        raise DataError(tr("At most {} CDs fit in the list.", MANY))
    os.makedirs(target, exist_ok=True)
    work = tempfile.mkdtemp(prefix="cd32-", dir=target)

    def step(part, text):
        if cancelled():
            raise Cancelled()
        progress(min(part, 1), text)
    places, got = [p if os.path.isdir(p) else os.path.dirname(os.path.abspath(p)) for p in paths], []

    def tool():
        if not got:
            got.append(whdload(places, target, line, cancelled))
        return got[0]
    try:
        discs, text = [], tr("Reading the CDs for the Amiga")
        for n, p in enumerate(paths):
            step(.2 * n / len(paths), text)
            try:
                discs.append(prepare(p, work, options.get(p), tool))
                line(tr("CD: {}", discs[-1].title))
            except DataError as e:              # one that is none does not stop the others
                if len(paths) == 1:
                    raise
                line(str(e))
        if paths and not discs:
            raise DataError(tr("None of this can be started."))
        if len(discs) > PAGE:                   # L and R jump from letter to letter in the menu
            discs.sort(key=lambda d: _order(d.title))
        files, music, entries = convert(discs, work, lambda part: step(.2 + .2 * part, text))
        if len(music) > 90:
            raise DataError(tr("These CDs have {} pieces of music together, a disc has room for 90.", len(music)))
        for n in ("AROS.ROM", "AROS.EXT", "LICENCE.TXT"):
            files[n] = os.path.join(FOLDER, n)
        with open(os.path.join(FOLDER, "1ST_READ.BIN"), "rb") as f:
            program_ = f.read()
        with open(os.path.join(FOLDER, "IP.BIN"), "rb") as f:
            ip_bin = f.read()
        base = os.path.join(target, base or "CD32" + (re.sub(r"[^A-Za-z0-9]+", "", discs[0].title.title())[:32] if len(discs) == 1 else "Collection" if discs else "Emulator"))
        formats, made = [f for f in FORMATS if f in formats], []
        for n, fmt in enumerate(formats):
            def report(done, total, n=n, text=tr("Writing {}", fmt.upper())):
                step(.4 + .6 * (n + done / max(total, 1)) / len(formats), text)
            report(0, 1)
            files["CD32.LST"] = listing(entries, 4 if fmt == "gdi" else 1)      # a GD-ROM has its music behind the data, a CD before
            try:
                if fmt == "gdi":
                    made.append(image.write_gdi(base + "_GDI", files, program_, ip_bin, report, "CD32", NOTE, music))
                elif fmt == "cdi":
                    made.append(image.write_cdi(base + ".cdi", files, program_, ip_bin, report, "CD32", music))
                else:
                    made += image.write_cd_tracks(base, files, program_, ip_bin, report, "CD32", music)
            except ValueError as e:
                if "too much data" not in str(e):
                    raise
                if fmt == "gdi":
                    raise DataError(tr("This is too much for one disc. Take fewer titles.")) from None
                if fmt == formats[-1] and not made:
                    raise DataError(tr("This is too much for a CD-R. A GDI image has room for it."))
                line(tr("This is too much for a CD-R. A GDI image has room for it."))
    finally:
        shutil.rmtree(work, ignore_errors=True)
    progress(1, tr("Done"))
    return made
