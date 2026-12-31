#!/usr/bin/env python3
"""PureReality: shows what is in a game made with Unreal Engine 4, and how much of its logic is bytecode.

    ue4scan.py FOLDER_OR_PAK ... [--json FILE] [--top N]

Reads .pak files and loose .uasset / .umap files. Changes nothing, extracts nothing and opens nothing encrypted.
(c) 2026 Pascal Papara. GPL v3.
"""

from __future__ import annotations

import argparse
import json
import os
import sys
from collections import Counter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from package import NATIVE, Package  # noqa: E402
from pak import Encrypted, Pak, PakError  # noqa: E402

# Modules of the engine itself. Everything else under /Script/ is C++ of the game or of a plugin.
ENGINE = set("""AIModule AnimGraphRuntime AnimationCore AssetRegistry AudioExtensions AudioMixer AudioPlatformConfiguration
CinematicCamera ClothingSystemRuntimeInterface ClothingSystemRuntimeNv ClothingSystemRuntimeCommon CoreUObject CableComponent
ChaosSolverEngine CustomMeshComponent DeveloperSettings Engine EngineMessages EngineSettings EyeTracker FieldSystemEngine Foliage
GameplayAbilities GameplayTags GameplayTasks GeometryCollectionEngine HeadMountedDisplay ImageWrapper ImageWriteQueue InputCore
InteractiveToolsFramework JsonUtilities Landscape LevelSequence LiveLinkInterface LocationServicesBPLibrary MRMesh MaterialShaderQualitySettings
MediaAssets MediaUtils MeshDescription MobilePatchingUtils MoviePlayer MovieScene MovieSceneCapture MovieSceneTracks NavigationSystem NetCore
Niagara NiagaraCore NiagaraShader OnlineSubsystem OnlineSubsystemUtils Overlay PacketHandler Paper2D PhysXVehicles PhysicsCore ProceduralMeshComponent
PropertyAccess PropertyPath Renderer Serialization SignificanceManager Slate SlateCore SoundFields StaticMeshDescription TcpMessaging TimeManagement
UMG UdpMessaging VectorVM""".split())
SIDE = (".uexp", ".ubulk", ".uptnl")


class Folder:
    """Loose files, used like a Pak."""

    def __init__(self, root: str, names):
        self.path, self.root, self.entries = root, root, dict.fromkeys(names)

    def size(self, name):
        return os.path.getsize(os.path.join(self.root, name))

    def read(self, name):
        if not os.path.isfile(os.path.join(self.root, name)):
            raise PakError(f"{name}: not there")
        with open(os.path.join(self.root, name), "rb") as f:
            return f.read()

    def part(self, name, start, size):
        if not os.path.isfile(os.path.join(self.root, name)):
            raise PakError(f"{name}: not there")
        with open(os.path.join(self.root, name), "rb") as f:
            f.seek(start)
            return f.read(size)

    def close(self):
        pass


def sources(paths, problems):
    for path in paths:
        paks, loose = [], []
        if os.path.isdir(path):
            for folder, _, files in os.walk(path):
                for f in files:
                    full, low = os.path.join(folder, f), f.lower()
                    if low.endswith(".pak"):
                        paks.append(full)
                    elif low.endswith(".utoc"):
                        problems[".utoc/.ucas (IoStore) is not supported"] += 1
                    elif low.endswith((".uasset", ".umap") + SIDE):
                        loose.append(os.path.relpath(full, path))
        elif os.path.exists(path):
            paks.append(path)
        else:
            raise SystemExit(f"Missing: {path}")
        for p in sorted(paks):
            try:
                yield Pak(p)
            except Encrypted:
                problems["pak with encrypted list of files"] += 1
            except (PakError, OSError) as e:
                problems[f"{os.path.basename(p)}: {e}"] += 1
        if loose:
            yield Folder(path, loose)


def scan(paths) -> dict:
    problems, kinds, kind_bytes = Counter(), Counter(), Counter()
    modules, calls, engine_calls, extensions = Counter(), Counter(), Counter(), Counter()
    total = dict(paks=0, files=0, packages=0, read=0, blueprints=0, functions=0, with_code=0, native=0, code=0, loaded=0, unclear=0)
    biggest = []
    for source in sources(paths, problems):
        total["paks"] += isinstance(source, Pak)
        size = source.size if isinstance(source, Folder) else lambda n, s=source: s.entries[n].full
        try:
            for name in source.entries:
                total["files"] += 1
                base, ext = os.path.splitext(name)
                extensions[ext.lower() or "(none)"] += 1
                if ext.lower() not in (".uasset", ".umap"):
                    continue
                total["packages"] += 1
                try:
                    head = source.read(name)
                    p = Package(head)
                    kinds_here = {p.name_of(e.kind) for e in p.exports}
                    rest = b""
                    if any(k.endswith("Function") for k in kinds_here) and base + ".uexp" in source.entries:
                        rest = source.read(base + ".uexp")
                    scripts, unclear = p.scripts(head, rest)
                except Encrypted:
                    problems["encrypted packages"] += 1
                    continue
                except PakError as e:
                    problems[str(e).removeprefix(name).lstrip(": ")] += 1
                    continue
                total["read"] += 1
                top = [e for e in p.exports if e.outer == 0]
                main = "World" if ext.lower() == ".umap" else p.name_of(max(top, key=lambda e: e.size).kind) if top else "?"
                for e in top:
                    if p.name_of(e.kind).endswith("BlueprintGeneratedClass"):
                        main = p.name_of(e.kind)
                        total["blueprints"] += 1
                kinds[main] += 1
                kind_bytes[main] += sum(size(base + x) for x in (ext, *SIDE) if base + x in source.entries)
                code = sum(len(s.code) for s in scripts)
                total["functions"] += len(scripts) + len(unclear)
                total["with_code"] += sum(1 for s in scripts if s.code)
                total["native"] += sum(1 for s in scripts if s.flags & NATIVE)
                total["code"] += code
                total["loaded"] += sum(s.memory for s in scripts)
                total["unclear"] += len(unclear)
                if code:
                    biggest.append((code, name))
                for i in p.imports:
                    module = p.module(i)
                    if module.startswith("/Script/") and i.outer:
                        module = module[8:]
                        if i.kind == "Function":
                            (engine_calls if module in ENGINE else calls)[f"{module}.{p.name_of(i.outer)}.{i.name}"] += 1
                        elif i.kind == "Class" and module not in ENGINE:
                            modules[f"{module}.{i.name}"] += 1
        finally:
            source.close()
    return dict(total=total, kinds={k: [n, kind_bytes[k]] for k, n in kinds.most_common()}, extensions=dict(extensions.most_common()),
                own_classes=dict(modules.most_common()), own_functions=dict(calls.most_common()), engine_functions=dict(engine_calls.most_common()),
                biggest=[[n, c] for c, n in sorted(biggest, reverse=True)], problems=dict(problems.most_common()))


def mb(n):
    return f"{n / 1048576:,.1f} MB" if n >= 104858 else f"{n / 1024:,.1f} KB"


def show(r: dict, top: int):
    t = r["total"]
    print(f"{t['paks']} pak files, {t['files']} files, {t['packages']} packages, {t['read']} of them read\n")

    def table(title, rows):
        if rows:
            print(title)
            for row in rows[:top]:
                print("  " + row)
            if len(rows) > top:
                print(f"  ... and {len(rows) - top} more")
            print()
    table("Contents", [f"{n:7}  {mb(size):>12}  {k}" for k, (n, size) in sorted(r["kinds"].items(), key=lambda x: -x[1][1])])
    print("Logic as bytecode (can be interpreted)")
    print(f"  {t['blueprints']} Blueprint classes, {t['functions']} functions, {t['with_code']} of them with code")
    print(f"  {mb(t['code'])} of code, {mb(t['loaded'])} once loaded")
    if t["unclear"]:
        print(f"  {t['unclear']} functions could not be read")
    print()
    table("Packages with the most code", [f"{mb(c):>12}  {n}" for n, c in r["biggest"]])
    print("Logic in C++ that the data asks for (not in the data, it would be missing)")
    print(f"  {len(r['own_classes'])} classes and {len(r['own_functions'])} functions of the game or its plugins, {len(r['engine_functions'])} functions of the engine\n")
    table("Classes of the game or its plugins, by packages that use them", [f"{n:7}  {k}" for k, n in r["own_classes"].items()])
    table("Functions of the game or its plugins, by packages that call them", [f"{n:7}  {k}" for k, n in r["own_functions"].items()])
    table("Not read", [f"{n:7}  {k}" for k, n in r["problems"].items()])
    print("How much C++ there is in the program itself cannot be seen from the data.")


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("paths", nargs="+")
    a.add_argument("--json", metavar="FILE")
    a.add_argument("--top", type=int, default=20)
    o = a.parse_args()
    r = scan(o.paths)
    show(r, o.top)
    if o.json:
        with open(o.json, "w", encoding="utf-8") as f:
            json.dump(r, f, indent=1, ensure_ascii=False)
    return 0 if r["total"]["read"] else 1


if __name__ == "__main__":
    sys.exit(main())
