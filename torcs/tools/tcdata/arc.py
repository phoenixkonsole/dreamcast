"""The archives the console loads (TCP1) and the parameter files of TORCS in them.

TCP1: number of entries, then for each its name (56 bytes), place and size; the data begins at multiples of 32.

(c) 2026 Pascal Papara, GPL v3
"""
from __future__ import annotations

import re
import struct
from pathlib import Path

NAME = 56


def pack(entries: dict[str, bytes]) -> bytes:
    at = 8 + 64 * len(entries)
    at += -at % 32
    head, body = b"TCP1" + struct.pack("<I", len(entries)), []
    for name, data in entries.items():
        raw = name.encode("ascii")
        if len(raw) >= NAME:
            raise ValueError(f"name too long: {name}")
        head += raw.ljust(NAME, b"\0") + struct.pack("<2I", at, len(data))
        pad = bytes(-len(data) % 32) or b""
        body.append(data + pad)
        at += len(data) + len(pad)
    return head + bytes(-len(head) % 32) + b"".join(body)


def unpack(data: bytes) -> dict[str, bytes]:
    if data[:4] != b"TCP1":
        raise ValueError("this is no TCP1 archive")
    out = {}
    for i in range(struct.unpack_from("<I", data, 4)[0]):
        name, at, size = struct.unpack_from(f"<{NAME}s2I", data, 8 + 64 * i)
        out[name.rstrip(b"\0").decode("ascii")] = data[at:at + size]
    return out


COMMENT = re.compile(r"<!--.*?-->", re.S)
DOCTYPE = re.compile(r"<!DOCTYPE\s+[^\[>]*(\[(.*?)\]\s*)?>", re.S)
ENTITY = re.compile(r'<!ENTITY\s+([\w.-]+)\s+SYSTEM\s+"([^"]+)"\s*>')


def xml(path: Path, root: Path) -> bytes:
    """one file without comments, with everything it includes. The included ones are looked for in root by their names"""
    text = COMMENT.sub("", Path(path).read_text("latin-1"))
    kind = DOCTYPE.search(text)
    known = dict(ENTITY.findall(kind.group(2) or "")) if kind else {}
    text = DOCTYPE.sub("", text, count=1)
    for name, where in known.items():
        if f"&{name};" not in text:
            continue
        part = root / Path(where.replace("\\", "/")).name
        more = part.read_text("latin-1") if part.is_file() else ""
        more = DOCTYPE.sub("", COMMENT.sub("", re.sub(r"<\?xml.*?\?>", "", more, flags=re.S)))
        text = text.replace(f"&{name};", more)
    text = re.sub(r"<\?xml.*?\?>", "", text, flags=re.S)
    text = re.sub(r">\s+<", "><", text.strip())
    # attributes nobody reads; the order of the others stays
    return ('<?xml version="1.0" encoding="ISO-8859-1"?>\n' + text + "\n").encode("latin-1")
