"""Lua scripts in one file for the console: SCR1, u32 n, n * (char name[96], u32 place, u32 size), texts. (c) 2026 Pascal Papara. GPL v3."""
from __future__ import annotations

import struct


def pack(scripts: dict[str, bytes]) -> bytes:
    at, head, body = 8 + 104 * len(scripts), b"", b""
    for name, text in sorted(scripts.items()):
        n = name.encode("latin1", "replace")
        if len(n) > 95:
            raise ValueError(f"{name}: the name is too long")
        head += struct.pack("<96s2I", n, at + len(body), len(text))
        body += text + b"\0"
    return struct.pack("<4sI", b"SCR1", len(scripts)) + head + body
