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

## Portal streaming

Create a new disc root from the original four-room calibration scene, then
package it with the viewer executable as above.

```sh
python3 tools/d3dc/portals.py --test-corridor --closed 0 corridor
sh-elf-objcopy -O binary -R .stack build/dc/viewer.elf corridor/1ST_READ.BIN
```

With a controller, press A to open the first door, then hold D-pad up to
fly down the corridor. D-pad down takes you back. A toggles the nearest
opening within 80 units when aligned with it. Start returns to the first
room and retains door states. Movement is free flight with crossing checks
at the door planes. There is no general wall or floor collision.

For a reproducible viewer test, add an empty `walk.flag` file to that image.
It overrides the controller, opens, closes and reopens the first door and
flies forward and back. Expect the serial log to show room entries in the
order 1, 2, 3, 2, 1, 0 and finally `[viewer] walk complete`. Remove the flag
for interactive use. The full engine also reads portal data on opening an
area, but uses its normal controller path.

### Input and limits

Use `--proc file.proc` instead of `--test-corridor` for a compatible custom
map. All rooms use one origin, set with `--origin X Y Z`. Place the origin
in room zero. Room IDs must run consecutively from 0 to at most 15 in
increasing X order. Each pair of consecutive rooms shares one rectangular
portal perpendicular to X. The first door must be more than two units
ahead, others more than 16 units apart. Use `--closed N` once for each
initially closed door, counting from zero. The exporter rejects other
topologies. Every room must supply its own walls around the openings.

The optional `portals.bin` takes precedence over `area.bin`. It contains
DCP1, a little-endian uint32 door count and one record per door
(float32 X, Y min/max, Z min/max and uint32 closed flag). Files
`r00.bin` through `r15.bin` contain DCA1 meshes. Omit the portal file
to use the original area viewer or the two-room delivery route.

The starting room loads synchronously. Each immediate neighbour reads up
to 64 triangles per frame when its opening is visible, or when approached
backwards within 32 units. Disc reads are synchronous and may stall.
Closed doors release the neighbour. A missing, incomplete or invalid room
blocks traversal. Close and reopen the door to retry. The renderer tests
groups against the opening and the camera frustum. It renders only one
portal deep, so distant rooms through aligned openings are not drawn.
The renderer retains at most three rooms, each up to 2,400 triangles and
300 bounds, at most 309,600 bytes combined for meshes and bounds. All
rooms share the existing 3,600 submitted triangle limit per frame.
