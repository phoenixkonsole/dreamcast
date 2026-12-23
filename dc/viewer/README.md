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
walk down the corridor. D-pad down takes you back. A toggles the nearest
opening within 80 units when aligned with it. Start returns to the first
room and retains door states. Press X to jump while grounded. Release X
before jumping again. Steps up to 16 units high are climbed automatically.
Gravity is 800 units/s² and the launch speed is 220 units/s, for a jump
height of about 30 units.

In DCP1 and DCP2 the player extends 48 units below the eye, 8 above it
and 8 to either side. Use a spawn with this clearance above a solid floor.
The renderer reuses mesh group bounds to select candidate triangles.
Swept box tests stop motion at walls, floors and ceilings while allowing
sliding. Align the whole box inside an opening before crossing. Doors
cannot close through the player. All nondegenerate portal-room triangles
are two-sided solids, including decorations. Standalone DCA1 areas retain
free flight with the triggers.

For a reproducible viewer test, add an empty `walk.flag` file to that image.
It overrides the controller, opens, closes and reopens the first door and
walks forward and back. Expect the serial log to show room entries in the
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
`r00.bin` through `r15.bin` contain DCA1 or DCA2 meshes. Omit the portal file
to use the original area viewer or the two-room delivery route.

### Indexed room meshes (DCA2)

Pass `--indexed` to `tools/d3dc/portals.py` for either portal layout.
The default remains DCA1. Only the portal room loader accepts DCA2.
Quantization rounds to the nearest 1/16 world unit on a shared grid
before choosing each room's base. The maximum error is 1/32 per axis.
The exporter rejects collapsed triangles and axis spans above 65,535
grid steps. Use DCA1 for rooms that exceed those limits or require
finer collision precision. Portal rectangles keep their original floats.

All fields are little-endian. The 24-byte header contains the tag DCA2,
uint32 face and vertex counts, then three int32 grid minima. Each vertex
stores three uint16 offsets. Add the minima and divide by 16 to recover
XYZ. Each 10-byte face contains three uint16 indices in winding order
and one uint32 colour. The loader prepares flags in the high colour
byte in groups of eight. Rendering and collision expand individual
triangles only after testing the group bounds. The serial log reports
the mesh plus bounds allocation per room, excluding allocator overhead.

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

Add `--stairs` to `--test-fork` to put three ascending 8-unit steps
and a matching descent in the green passage. For a scripted physics test
include both `fork.flag` and `jump.flag`. Run `python3 scripts/check-fork.py --motion /tmp/stairs.log` on its serial log. The viewer jumps on the orange
route at frame 420 and reports peak and final eye positions in hundredths
of a world unit relative to spawn. Omit both flags for manual control.

For custom input use `--graph --proc file.proc`. DCP2 has the same header
layout as DCP1 with magic DCP2. Each door record starts with two additional
little-endian uint32 room IDs. The source must be on the lower X side,
the destination on the higher X side. Movement works in both directions.
Door numbers follow the input portal order. Room zero is the start.
Each room may have multiple disjoint rectangular openings on its entry
and exit planes, separated by more than 16 units along X. Branches may
rejoin. Arbitrarily rotated planes and cycles are unsupported.

### Measuring the fork route

Capture the serial output of the viewer with `fork.flag` present. Run
`python3 scripts/check-fork.py /tmp/fork.log` to validate all twelve
transitions, both door events and the timing record. The viewer records
645 frame intervals starting at frame 10, including movement, collision,
streaming and waiting for PowerVR. The clock measures emulated time.
The `[io]` record counts frames with room open/read attempts and reports the
slowest frames with and without those calls. It does not isolate drive time.
The 645 samples cost 2,580 bytes in the viewer only. Run the tests
with `c++ -std=c++11 -O2 dc/tests/collision.cpp -o /tmp/collision && /tmp/collision`
and the graph test below.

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
The shared disc worker loads the remaining rooms one at a time. It
checks and prepares groups of up to 64 triangles in a private slot that
counts toward the six-room limit. Once the file passes validation, the
renderer adopts its mesh and bounds together if still needed. Until then
the portal stays blocked. Close and reopen an unavailable door to retry.
If Start needs an evicted spawn room, the camera resets after that room
finishes loading. The current room stays playable in the meantime.
Completed rooms can stay cached while invisible, using only spare slots and
at most 64 KiB of the existing mesh and bounds budget. Visible and nearby
rooms take priority. Failed and partial loads are released when no longer
needed. The cache never makes an occluded room visible.

The host regression test exercises branching, occlusion, rejoining and
the six-room limit without a disc image.

```sh
c++ -std=c++11 -O2 -pthread dc/tests/portal_graph.cpp -o /tmp/portal-graph
/tmp/portal-graph
```

## SH-4 and PowerVR target calibration

From the repository root with KallistiOS and pvrtex available, prepare a
fresh directory for the viewer disc. The supplied geometry is procedural.

```sh
make -C dc viewer
python3 tools/d3dc/portals.py --test-fork --stairs --strips range
python3 tools/d3dc/panel.py range/panel.dt --size 256 --mipmaps
touch range/target.flag
sh-elf-objcopy -O binary -R .stack build/dc/viewer.elf range/1ST_READ.BIN
```

Use the existing Flycast GDI packaging steps. Start facing the dummy,
aim with the stick and press Y. A hit flashes the selected zone for about
200 ms. Move backwards and tilt down to see the shadow on the floor.
The target is a nonblocking calibration object in room zero. It has no
health, pathfinding or damage simulation. Y casts a centre ray against
its five posed boxes, without a separate world occlusion test. Firing
refreshes the pose at the current simulation tick before testing the ray.

Add `fork.flag` and `jump.flag` for the automatic test. The first shot
should report zone 1 (chest). Other zone indices are 0 for head, 2 for
pelvis and 3/4 for legs. Remove both flags for manual control.

* The viewer compares XMTRX/FTRV with scalar rotation for 32 camera angles
  at startup. The two-bone target uses FTRV and FIPR on SH-4. Its normal
  pose rate drops from 30 to 15 and 10 Hz at distances of 56 and 88 units
  from the torso. It switches back below 80 and 48 units. Simulation and
  flash timing retain the 60 Hz clock while the target is active. The
  slower levels skip back-facing triangles with an eight-unit margin.
  Camera travel beyond that margin rebuilds the visible mesh even between
  poses. The shadow probe logs one simulated second at each level before
  checking an off-cycle shot and starting its framebuffer comparison.
* The panel loader accepts square twiddled RGB565 VQ DcTx files with
  sides of 64, 128, 256 or 512 pixels. The generator defaults to 64
  without mipmaps. Larger samples repeat the original texels to test
  storage and filtering. Add `--mipmaps` for a full chain. The loader
  streams through a 1 KiB buffer and restores short codebooks in VRAM.
  Missing or malformed files select the generated raw texture.
  To check generated files on the host, compile `dc/tests/vq.cpp`
  with C++11 and pass the .dt paths as arguments to the executable.
  This does not compress the menu or install an arbitrary material loader.
* The target flag enables opaque modifier bins. A closed 12-triangle
  volume follows the target's lean on the test floor at Z = -48. The
  shadow is omitted when it intersects the near plane. The diagnostic
  below renders with the volume off and on and compares RGB565 buffers.

With the KOS environment loaded, build the separate pixel test using
`kos-c++ -std=gnu++11 -O3 dc/tests/shadowprobe.cpp -o build/dc/probe.elf -lm`.
Substitute that executable for the viewer when preparing a separate
disc and enable Flycast's `config:rend.EmulateFramebuffer=yes`. Use the
five indexed stair rooms, `target.flag` and only the shared panel for
a static comparison. The probe compares each sample to the previous
one. Frame 22 is the baseline. Frame 34 repeats the triangle list as
a control. Frame 46 switches to strips. Frame 58 adds the shadow and
should show darkened pixels. The three `max_rgb` values are the largest
absolute per-channel changes in native RGB565 steps. The diagnostic
waits after logging its results.

## Room texture cache

For the five-room fork above, generate five tinted VQ panels alongside
the common texture before packaging the disc.

```sh
python3 tools/d3dc/panel.py range/panel.dt --size 256 --mipmaps --room-panels 5
touch range/fork.flag range/jump.flag
```

Files `r00.dt` through `r15.dt` correspond to the geometry IDs. Each room
uses one optional panel. Doors and the target retain the shared texture.
The renderer reserves at most 96 KiB of requested VRAM for room panels,
including the current upload. The common panel is separate. With the
settings above four room panels fit at once. The cache favours the current
room, then the next open portal along actual movement within 128 world
units, then visible neighbours in portal traversal order. Walking
backwards can request a panel outside the camera view. The cache keeps spare
panels for backtracking and evicts the least recently used unprotected
panel. A panel used in the previous scene is withheld for one frame
before its allocation can be reused. The renderer rechecks the visible
set on the next frame. It can still wait for rendering when closing the
area. This relies on one area draw per scene after `pvr_wait_ready()`.

The same KOS worker reads both meshes and room panels. Pending mesh
requests have priority when the worker becomes free. A 4 KiB aligned
file buffer fits on the worker stack. One full panel is staged in RAM
(23,904 bytes here, up to 89,440 bytes for 512px with mipmaps). The
default KOS thread stack adds 32 KiB. The render thread polls completion
without waiting, checks the current priority again and uploads at most
4 KiB per frame. Only the render thread accesses the PVR. The shared
panel remains visible until the upload completes. Closing the area waits
for outstanding file I/O and joins the worker. Opening the portal graph,
first room and initial shared panel remains synchronous. Missing or corrupt
room panels use the fallback until the area is reopened. Remove both
route flags for manual navigation.

Validate the automatic run from its serial log or run the host simulation.

```sh
python3 scripts/check-fork.py --motion --cache /tmp/cache.log
c++ -std=c++11 -O2 -pthread dc/tests/room_textures.cpp -o /tmp/room-textures
/tmp/room-textures
```

For a second run with more VRAM pressure, replace room 4 before
repackaging. The log check requires at least one predicted room to have
its panel resident before the player enters it.

```sh
python3 tools/d3dc/panel.py range/r04.dt --size 512
# Rebuild the GDI, run the same automatic route and save its serial log.
python3 scripts/check-fork.py --motion --mixed /tmp/mixed.log
```

## Transformed vertex cache

DCA2 draws use a shared 64-entry cache for decoded world position, camera
position and lighting. Each entry occupies 32 bytes. A new generation at
the start of each mesh prevents reuse across rooms or camera changes.
Indices with the same low six bits compete for one entry. A collision
recomputes the vertex. Texture projection, emissive overrides and colour
remain face-specific. The scalar reference path bypasses the cache.

Run the collision and generation rollover checks on the host.

```sh
c++ -std=c++11 -O2 dc/tests/vertex_cache.cpp -o /tmp/vertex-cache
/tmp/vertex-cache
```

For a separate SH-4 comparison, prepare the five indexed stair rooms as
above. Build the diagnostic executable in the KOS environment and put
its binary on the disc in place of the viewer.

```sh
kos-c++ -std=gnu++11 -O3 dc/tests/vertexprobe.cpp -o build/dc/vertexprobe.elf -lm
sh-elf-objcopy -O binary -R .stack build/dc/vertexprobe.elf range/1ST_READ.BIN
```

The probe alternates which path runs first across 32 views of each room.
Both paths use the SH-4 camera transform and the existing adjacent-face
reuse. A mismatch stops the probe with the room and view number. The
success line reports the total bytes compared, rotations and elapsed
microseconds per path. Timings include copying vertices into RAM in
place of TA submission. The capture buffers exist only in the probe.

## PowerVR triangle strips

For adjacent unclipped faces ABC and ACD, the fast renderer emits
B, C, A, D when the two shared positions, projection, emissive mode
and RGB match. Alternating strip winding produces BCA and ACD.
This cyclic rotation keeps the original diagonal. If the second face
needs clipping the pending first triangle is emitted on its own.
Clipped polygons use four-vertex strips for successive pairs of fan
triangles and one three-vertex strip for any leftover triangle.

Strips end inside a single 48-vertex batch. The 3,600-triangle frame
limit still counts triangles. The scalar reference keeps individual
triangles. Benchmark hashing restores the original triangle order
and end flags before comparing reference and fast paths.

The SH-4 vertex probe above first compares both cache modes without
strips, then runs the cached path with strips. It reconstructs triangles
with alternating winding and compares every vertex attribute except the
strip command, accepting only cyclic rotations. The separate `[strip]`
line reports the pair count, original and packed bytes, and elapsed
microseconds. The probe also tests clipped neighbours, colour changes,
chained fan triangles and the last one to five triangles of the budget.

### Offline strip ordering

Use `--strips` for opaque portal rooms. It implies `--indexed` and keeps
the DCA2 layout. Use `--indexed` alone to retain the original face order,
for instance if overlapping surfaces depend on submission order.

```sh
python3 tools/d3dc/portals.py --test-fork --stairs --strips range
```

The converter searches directed edges inside each eight-face culling
group. It tries each cyclic starting orientation and greedily selects a
long run with matching projection and RGB. Only the order inside a group
and the starting vertex of a face may change. The converter also assigns
vertex IDs to reduce overlap of live indices on the 64 cache lines.
It keeps the first-use layout if simulating the full index stream shows
no reduction in misses. This simulation does not predict camera culling.

The renderer verifies the next directed edge and its attributes before
extending an unclipped strip. Each additional triangle costs one vertex.
Strips end at the group boundary or earlier on a seam or clipping.
No extra index list is stored. The probe reports the number of strips
longer than two triangles and the largest triangle count in a strip.

## Baked lighting and potential visibility

```sh
python3 tools/d3dc/portals.py --test-fork --stairs --strips --bake --pvs range
```

Use either option independently. `--bake` implies indexed geometry. DCA3
inserts a little-endian uint16 per vertex between the DCA2 positions and
faces. Divide by 32768 to recover the static intensity. The converter
samples ambient 0.46 plus the default point light at (320, 0, 80) on
the quantized grid. The camera light still moves at runtime. Emissive
surfaces keep their own intensity.

To replace the default, repeat `--light X Y Z POWER FALLOFF` in viewer
coordinates. This also enables baking. Each light contributes
`POWER / (1 + distance_squared / FALLOFF)`. The static sum saturates
at 65535/32768. This does not bake shadows.

`--pvs` converts either corridor or branch data to DCP3. It appends
16 little-endian 16-bit masks to the DCP2 link records. Bit j of row i
allows room j during traversal from room i. The exporter checks whether
a line can cross successive portal rectangles along X with all doors open.
Runtime door state and window clipping still apply. Regenerate the masks
after editing any portal geometry. DCP1 and DCP2 skip this filter.

## Optional texture LOD and shared materials

Generate lower-resolution VQ variants for the same five rooms with

```sh
python3 tools/d3dc/panel.py range/panel.dt --size 256 --mipmaps --room-panels 5 --lod-size 128
```

This adds `r16.dt` through `r20.dt` and a 36-byte `mats.bin`. The table
starts with ASCII `DCM1` followed by 16 pairs of unsigned bytes in room
order. Each pair selects a near and distant texture ID (0–31). IDs refer
to `rNN.dt` and can be shared across rooms. Equal IDs disable switching
for that room. Remove `mats.bin` to return to the original one-to-one
mapping. Invalid tables also select the original mapping.

The current and predicted rooms request near textures. Other visible
rooms switch to distant textures when the closest visible entry plane
is at least 160 units away along X and switch back below 128 units.
During streaming, the renderer can use the other resident level before
falling back to the common panel. Geometry and collision stay unchanged.
The cache log's `room` field identifies the texture ID when mapping is on.

Check the five-room run with `python3 scripts/check-fork.py --motion --lod
walk.log`. Add `--mixed` for the 512px room 4 test. Use a fresh output
directory when changing the material layout to avoid stale tables.

## Optional geometry LOD

```sh
python3 tools/d3dc/portals.py --test-fork --stairs --strips --bake --pvs --geometry-lod range
```

This works independently of texture LOD. Before strip ordering the
converter looks for consecutive axis-aligned rectangular tiles, each
triangulated as ABC and ACD. It merges matching full edges with identical
colour and winding, extending a span up to 64 world units. A second pass removes interior
vertices of closed triangle fans on any plane. It accepts four to eight
triangles with identical colour, consistent winding and a strictly convex
rim at most 64 units across. The test uses integer grid coordinates and
rejects holes, folds and self-crossings. This preserves the rim but may
change lighting inside it. Add `--facets` to the test fork command to
exercise ten sloped hexagonal ceiling lights. The converter keeps a
second index list only if it saves at least 25% of the faces. Arbitrary
meshes without eligible runs keep the original indexed format.

DCA4 adds two little-endian uint32 fields immediately after the DCA2 grid
points, giving the distant face count and a 0/1 baked-light flag. Optional
DCA3 light samples precede the full and then distant indexed face arrays.
Both levels share positions and light samples. Each has its own bounds.
The loader validates both lists before publishing a room.

The renderer switches when all visible entrances to a room are at least
160 units away along X and returns to full detail below 128 units. The
current room, reference path and collision always use full detail.
Coarser triangles can change interpolated lighting. The vertex probe
compares submitted triangles, transforms and runtime over 16 distant
views per reduced room. This isolated comparison omits portal clipping,
hardware submission and display waits.

## Nine-actor SH-4 benchmark

With KallistiOS active, build and prepare the disc with

```sh
make -C dc crowdprobe
python3 tools/d3dc/portals.py --test-fork --stairs --facets --strips --bake --pvs --geometry-lod crowd
python3 tools/d3dc/panel.py crowd/panel.dt --size 256 --mipmaps
sh-elf-objcopy -O binary -R .stack build/dc/crowdprobe.elf crowd/1ST_READ.BIN
```

Package the crowd directory as a GDI using the same workflow as the
viewer. No flags are needed. Capture the serial output until
`[crowd] complete` and run `python3 scripts/check-crowd.py crowd.log`.
The last frame stays on screen after the test.

The fixed camera looks at two near, three middle and four distant
two-bone actors in the first room. All nine maintain independent poses,
hit boxes and draw buffers. Each pass starts from the same animation
phases and runs 60 warmup frames followed by 240 measured frames. One
simulation tick advances per frame. The first pass updates every actor
at 30 Hz. The second uses 30/15/10 Hz with aligned update ticks. The
third offsets each schedule by actor ID. All passes apply the same
distance-based backface rules. A frame fails if any actor submits no
triangles or the scene reaches the submission limit.

The update timer covers scheduling, posing and rebuilding actor meshes.
Frame timing also includes drawing the room and actors and waiting for
the PVR. The benchmark excludes AI, shadows, combat and room streaming.

## Scaling the benchmark to 16, 32 and 64 actors

Use the same crowdprobe executable with a new disc directory.

```sh
make -C dc crowdprobe
python3 tools/d3dc/portals.py --test-fork --crowd-hall --strips --bake --pvs --geometry-lod scale
python3 tools/d3dc/panel.py scale/panel.dt --size 256 --mipmaps
sh-elf-objcopy -O binary -R .stack build/dc/crowdprobe.elf scale/1ST_READ.BIN
```

The converter lengthens room zero and adds `scale.flag`. Without the
flag the executable runs the original nine-actor benchmark. Boot the
packaged GDI and capture serial output until `[crowd] complete`. Use
`python3 scripts/check-crowd.py scale.log` to validate all nine passes.

Three near and five middle actors stay in place as the distant ranks grow
from 8 to 24 and then 56. This models adding distant actors to the scene.
It does not measure a crowd entirely at close range. The 64-actor pool
is allocated once, even in the smaller runs. Each active actor must submit
exactly its prepared face count, after backface removal. The camera keeps
the full ranks within the frustum. Actors can occlude each other on screen.
The scene peak includes the room and must stay below 3,600 triangles.

Each mode advances one simulation tick per displayed frame. The rates
30/15/10 Hz describe the schedule at 60 FPS. As the frame rate falls,
the simulated clock falls behind real time. Frame times are from the
emulated Dreamcast clock, not the host computer.
