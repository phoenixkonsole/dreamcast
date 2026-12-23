"""Runs a command line program compiled to WebAssembly (WASI) with wasmtime.

One file works on Windows, macOS and Linux and sees only the folders it is
given. Used for pvrtex and the script compiler, see tools/gdicreator/wasm.
"""

from __future__ import annotations

import functools
import os
import tempfile


@functools.lru_cache(maxsize=None)
def _module(path: str):
    import wasmtime
    engine = wasmtime.Engine()
    return engine, wasmtime.Module.from_file(engine, path)


def run(wasm: str, argv: list[str], folders: dict[str, str], env: dict[str, str] | None = None) -> tuple[int, str]:
    """folders: name the program sees -> folder on this computer. Returns exit code and output."""
    import wasmtime
    engine, module = _module(os.path.abspath(wasm))
    fd, log = tempfile.mkstemp(suffix=".log")
    os.close(fd)
    try:
        store = wasmtime.Store(engine)
        config = wasmtime.WasiConfig()
        config.argv = argv
        config.env = list((env or {}).items())
        for guest, host in folders.items():
            config.preopen_dir(os.path.abspath(host), guest)
        config.stdout_file = log
        config.stderr_file = log + "e"
        store.set_wasi(config)
        linker = wasmtime.Linker(engine)
        linker.define_wasi()
        code, trap = 0, ""
        try:
            linker.instantiate(store, module).exports(store)["_start"](store)
        except wasmtime.ExitTrap as e:
            code = e.code
        except wasmtime.Trap as e:
            code, trap = 134, str(e)
        del linker, store           # closes the log files, Windows cannot read them before
        text = ""
        for name in (log, log + "e"):
            if os.path.exists(name):
                with open(name, encoding="utf-8", errors="replace") as f:
                    text += f.read()
        return code, text + trap
    finally:
        for name in (log, log + "e"):
            try:
                os.remove(name)
            except OSError:
                pass
