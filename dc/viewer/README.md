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

### Linear maps (DCP1)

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

### Branching maps (DCP2)

Generate a five-room scene with parallel green and orange passages,
a shared junction and a final chamber.

```sh
python3 tools/d3dc/portals.py --test-fork fork
sh-elf-objcopy -O binary -R .stack build/dc/viewer.elf fork/1ST_READ.BIN
```

From the spawn point, strafe left or right to line up with a passage
before moving forward. Both doors start open. A toggles the nearest
aligned opening. Include an empty `fork.flag` in the viewer disc root to
replay both routes automatically. The expected entries are
1, 3, 4, 3, 1, 0, 2, 3, 4, 3, 2, 0 followed by `[viewer] branches complete`.

For custom input use `--graph --proc file.proc`. DCP2 has the same header
layout as DCP1 with magic DCP2. Each door record starts with two additional
little-endian uint32 room IDs. The source must be on the lower X side,
the destination on the higher X side. Movement works in both directions.
Door numbers follow the input portal order. Room zero is the start.
Each room may have multiple disjoint rectangular openings on its entry
and exit planes, separated by more than 16 units along X. Branches may
rejoin. Arbitrarily rotated planes and cycles are unsupported.

### Streaming and visibility budgets

Both formats use the same breadth-first traversal. At each step the next
opening is intersected with the projection of the previous visible window.
Separate paths retain separate windows. A room is submitted once, with
groups rejected only when hidden along every path or outside the frustum.
Closed portals and unavailable rooms are covered with a panel.
Visibility is conservative at group granularity and assumes actual wall
geometry surrounding the openings.

Up to 16 rooms, 32 links, 64 view records including the camera and six
resident rooms are supported. That permits up to five successive openings
when no branches compete for memory. Aligned nearby exits get priority
for backwards movement. Each room allows 2,400 triangles and 300 bounds.
The six-room limit allows up to 619,200 bytes for meshes and bounds, plus
file buffers and controller state. All rooms share the existing limit of
3,600 submitted triangles per frame. The first room loads synchronously.
Other rooms read up to 64 triangles per room per frame, using synchronous
disc reads that can stall. Close and reopen an unavailable door to retry.
A room is freed when no path or nearby exit needs it.

The host regression test exercises branching, occlusion, rejoining and
the six-room limit without a disc image.

```sh
c++ -std=c++11 -O2 dc/tests/portal_graph.cpp -o /tmp/portal-graph
/tmp/portal-graph
```
