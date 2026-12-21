# Standalone PowerVR area viewer

With the KallistiOS environment active, run `make -C dc viewer` from the
repository root. This links only the area renderer and controller frontend.
The regular engine and Flycast targets are unchanged.

For the existing unscrambled Flycast GDI workflow, prepare the disc root with

```sh
mkdir -p disc
sh-elf-objcopy -O binary -R .stack build/dc/viewer.elf disc/1ST_READ.BIN
python3 tools/d3dc/area.py --proc example.proc --area 0 disc/area.bin
```

Optionally add a second DCA1 area as `area2.bin`. Each may contain up to
2,400 triangles. Use `--origin X Y Z` to place the camera in each room.
The D-pad moves, the stick looks around, triggers change elevation, Start
resets and A switches areas. A failed switch keeps the current area.
The viewer uses generated panels and free flight. It runs without a game
installation and does not execute game scripts, physics or AI.
