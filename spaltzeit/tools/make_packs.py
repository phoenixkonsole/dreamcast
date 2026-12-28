#!/usr/bin/env python3
"""Packt die Daten je Kapitel in eine Datei, damit die Disc am Stück lesen kann.

    python3 tools/make_packs.py romdisk pakete

`gemein` bleibt immer geladen, dazu kommt genau ein Kapitel. Vorn im Paket
stehen Texturen und Töne: sie laufen beim Laden nur durch einen Zwischenpuffer
in den Textur- und Tonspeicher. Dahinter steht in einem Block, was im
Hauptspeicher bleibt. Aufbau, alles je 4 Byte:

    "SPP1", Zahl der Dateien, davon flüchtig, Anfang und Größe des Blocks,
    größte flüchtige Datei; dann je Datei Name (24 Byte), Ort, Größe
"""
import functools
import os
import struct
import sys
from pathlib import Path

SRC, OUT = Path(sys.argv[1]), Path(sys.argv[2])
SECTOR = 2048
COMMON = """font.tab font.tex smoke.tex glow.tex rift.tex water.tex metal.tex bark.tex grass.tex ground.tex rock.tex
    foliage.tex foliage2.tex billboard.tex hands.tex rifle.tex soldier.tex head_whitlock.tex fire.tex
    soldier.skn head_whitlock.skn raptor.skn rifle0.msh rifle1.msh rifle_l.msh rifle_r.msh
    palm.msh tree.msh fern.msh tuft.msh horsetail.msh giant.msh broadleaf.msh shrub.msh log.msh boulder.msh bamboo.msh
    ambient.wav rift.wav fire.wav shot.wav screech.wav bark.wav roar.wav call.wav step.wav stomp.wav reload.wav hurt.wav whistle.wav scream.wav whoosh.wav titel.snm""".split()
# nur in Kapitel 2; „a:b“ heißt, dass die Datei a im Paket b heißt
SECOND = """things2.tex:things.tex shadow2.tex:shadow.tex stone.tex warrior.tex warrior2.tex priest.tex head_warrior_a.tex head_warrior_b.tex head_priest.tex
    warrior.skn priest.skn head_warrior_a.skn head_warrior_b.skn head_priest.skn valley.bin
    pyr_s.msh pyr_e.msh pyr_n.msh pyr_w.msh stairs0.msh stairs1.msh gate.msh pillar.msh
    tent0.msh tent1.msh tent2.msh totem0.msh totem1.msh totem2.msh face0.msh face1.msh face2.msh column0.msh column1.msh column2.msh basket0.msh basket1.msh basket2.msh skulls0.msh skulls1.msh skulls2.msh logs0.msh
    headdress0.msh headdress1.msh spear0.msh spear1.msh bow0.msh bow1.msh arrow0.msh arrow1.msh quiver0.msh feather0.msh bow_l.msh nock_r.msh
    bowshot.wav thunk.wav shout.wav chant.wav bolts.wav tearing.wav drums.wav tal.snm priester.snm""".split()
# nur in Kapitel 3
THIRD = """things3.tex:things.tex shadow3.tex:shadow.tex stone3.tex:stone.tex snow.tex ice.tex fir.tex crowd.tex shield.tex knight.tex norman.tex artus.tex morcant.tex horse.tex
    knight.skn norman.skn artus.skn morcant.skn horse.skn ice.bin castle.msh fir.msh reed.msh snag1.msh crag1.msh rock31.msh
    tent30.msh tent31.msh cart0.msh cart1.msh catapult0.msh pyre0.msh sword0.msh sword1.msh sword2.msh axe0.msh axe1.msh axe2.msh
    kite_r0.msh kite_r1.msh kite_r2.msh kite_b0.msh kite_b1.msh kite_b2.msh heater0.msh heater1.msh lance0.msh lance1.msh helm0.msh helm2.msh crown0.msh crown20.msh crown21.msh sword_r.msh heater_l.msh shield.msh
    clash.wav block.wav cut.wav horn.wav crack.wav splash.wav gallop.wav neigh.wav cheer.wav wind.wav shout.wav agony2.wav stepsnow.wav din.wav schnee.snm schlacht.snm zweikampf.snm""".split()
# nur in Kapitel 4
FOURTH = """things4.tex:things.tex stone4.tex:stone.tex cobble.tex:ice.tex snow.tex rubble.tex house.tex fir.tex crowd.tex shield.tex knight.tex norman.tex artus.tex man.tex woman.tex mabon.tex merlin.tex
    knight.skn norman.skn artus.skn man.skn woman.skn mabon.skn merlin.skn city.bin city.dat fir.msh
    treb0.msh treb1.msh treb2.msh trebarm0.msh trebarm1.msh trebarm2.msh stall0.msh stall1.msh haycart0.msh haycart1.msh haycart2.msh anvil0.msh anvil1.msh brazier0.msh brazier1.msh brazier2.msh throne0.msh throne1.msh chandelier0.msh chandelier1.msh
    sword0.msh sword1.msh sword2.msh axe0.msh axe1.msh axe2.msh kite_r0.msh kite_r1.msh kite_r2.msh kite_b0.msh kite_b1.msh kite_b2.msh heater0.msh heater1.msh lance0.msh lance1.msh helm0.msh helm2.msh crown0.msh sword_r.msh heater_l.msh shield.msh
    clash.wav block.wav cut.wav horn.wav cheer.wav wind.wav shout.wav agony2.wav chant.wav bolts.wav tearing.wav thunk.wav bells.wav creak.wav stepstone.wav din.wav market.wav stadt.snm sturm.snm mabon.snm merlin.snm""".split()
# nur in Kapitel 5
FIFTH = """things5.tex:things.tex church.tex:house.tex rubble.tex autumn.tex:fir.tex meadow.tex:snow.tex shadow5.tex:shadow.tex crowd5.tex:crowd.tex redcoat.tex:knight.tex continental.tex:norman.tex militia.tex:artus.tex woman.tex horse.tex
    redcoat.skn:knight.skn woman.skn horse.skn war.bin oak.msh maple.msh birch.msh corn.msh weed.msh farmhouse0.msh farmhouse1.msh barn0.msh barn1.msh house50.msh house51.msh church0.msh church1.msh bridge0.msh bridge1.msh
    stonewall0.msh stonewall1.msh fence0.msh fence1.msh haybale0.msh haybale1.msh cart50.msh cannon0.msh cannon1.msh kegs0.msh camp50.msh logs50.msh sabre0.msh:sword0.msh sabre1.msh:sword1.msh sabre2.msh:sword2.msh nock_r.msh
    brownbess0.msh brownbess1.msh brownbess2.msh brownbess3.msh brownbess_l.msh brownbess_r.msh
    clash.wav block.wav cut.wav gallop.wav neigh.wav cheer.wav shout.wav agony2.wav tearing.wav wind.wav thunk.wav din5.wav:din.wav musketshot.wav muskets.wav ramrod.wav cannonshot.wav shell.wav nebel.snm linie.snm marsch.snm""".split()
# nur in Kapitel 6
SIXTH = """things6.tex:things.tex concrete.tex:rubble.tex boards.tex:house.tex hedge.tex:fir.tex downs.tex:snow.tex strand.tex:ice.tex shadow6.tex:shadow.tex crowd6.tex:crowd.tex landser.tex:knight.tex gi.tex:artus.tex hund.tex:horse.tex hund.skn:horse.skn hound.wav gnarl.wav yelp.wav beneath.wav ringing.wav
    head_ruiz.tex head_kowalski.tex head_dale.tex head_miller.tex head_ruiz.skn head_kowalski.skn head_dale.skn head_miller.skn landser.skn:knight.skn gi.skn:artus.skn leutnant.skn:norman.skn shore.bin
    shoak.msh:oak.msh shhedge.msh:maple.msh shsnag.msh:birch.msh shweed.msh:weed.msh seawall0.msh seawall1.msh wire0.msh revet0.msh revet1.msh casemate0.msh casemate1.msh casemate2.msh fieldgun0.msh fieldgun1.msh craft0.msh craft1.msh craft2.msh bowramp0.msh
    shlog0.msh shsign0.msh shpost0.msh steelgate0.msh steelgate1.msh shbags0.msh shbags1.msh shcrates0.msh shcrates1.msh sherman0.msh sherman1.msh hedgehog0.msh hedgehog1.msh pillbox0.msh pillbox1.msh p470.msh p471.msh stump.msh
    kar980.msh:ak.msh kar981.msh:ak_far.msh garand0.msh:brownbess0.msh garand1.msh:brownbess1.msh garand2.msh:brownbess2.msh garand2.msh:brownbess3.msh garand_l.msh:brownbess_l.msh garand_r.msh:brownbess_r.msh
    thompson0.msh:sword0.msh thompson1.msh:sword1.msh thompson1.msh:sword2.msh thompson_r.msh:sword_r.msh thompson_l.msh:heater_l.msh mg420.msh:m60.msh mg42_l.msh:m60_l.msh mg42_r.msh:m60_r.msh
    garandshot.wav ping.wav tommyshot.wav karshot.wav mgburst.wav rampfall.wav plane.wav shell.wav brandung.wav:wind.wav diesel.wav:rotor.wav din6.wav:din.wav agony.wav agony2.wav shout.wav horn.wav creak.wav bolts.wav tearing.wav splash.wav boom.wav ebbe.snm strand.snm""".split()
# nur in Kapitel 7
SEVENTH = """things7.tex:things.tex hull.tex:rubble.tex vein.tex:house.tex shadow7.tex:shadow.tex crowd7.tex:crowd.tex yapper.tex:knight.tex warden.tex:norman.tex trike.tex:horse.tex
    yapper.skn:knight.skn warden.skn:norman.skn trike.skn:horse.skn raptor.tex tyrant.tex tyrant.skn longneck.tex longneck.skn impact.bin
    mother0.msh mother1.msh mother2.msh cage0.msh bigcage0.msh lamp0.msh chest0.msh pod0.msh pod1.msh desk0.msh desk1.msh reactor0.msh ring0.msh
    room0.msh room1.msh room2.msh room3.msh room4.msh room5.msh room6.msh flyer0.msh flyer1.msh wingl0.msh wingl1.msh wingr0.msh wingr1.msh
    plasma0.msh plasma1.msh plasma_l.msh plasma_r.msh spitter0.msh:ak.msh spitter1.msh:ak_far.msh garand0.msh:brownbess0.msh garand1.msh:brownbess1.msh garand2.msh:brownbess2.msh garand2.msh:brownbess3.msh garand_l.msh:brownbess_l.msh garand_r.msh:brownbess_r.msh
    thompson0.msh:sword0.msh thompson1.msh:sword1.msh thompson1.msh:sword2.msh thompson_r.msh:sword_r.msh thompson_l.msh:heater_l.msh
    garandshot.wav ping.wav tommyshot.wav shell.wav boom.wav tearing.wav bolts.wav
    yap.wav shriek.wav growl.wav zap.wav plasmashot.wav klaxon.wav gatehum.wav shiphum.wav fallin.wav thunder.wav rumble.wav inside.wav:din.wav
    omen.snm fremde.snm schiff.snm einschlag.snm""".split()
# nur in Kapitel 8
EIGHTH = """things8.tex:things.tex office.tex:stone.tex flats.tex:rubble.tex front.tex:house.tex asphalt.tex:ice.tex paving.tex:snow.tex neon.tex crowd8.tex:crowd.tex
    servant.tex:knight.tex guard.tex:norman.tex drifter.tex:artus.tex clerk.tex:man.tex mira.tex:woman.tex strider.tex:horse.tex
    servant.skn:knight.skn guard.skn:norman.skn drifter.skn:artus.skn clerk.skn:man.skn mira.skn:woman.skn strider.skn:horse.skn neon.bin neon.dat signs.dat
    coupe0.msh coupe1.msh coupe2.msh atra0.msh car80.msh car81.msh car82.msh drone0.msh drone1.msh drone2.msh vending0.msh vending1.msh aircon0.msh aircon1.msh archway0.msh archway1.msh
    rail0.msh:plasma0.msh rail1.msh:plasma1.msh rail_l.msh:plasma_l.msh rail_r.msh:plasma_r.msh rail1.msh:ak.msh rail2.msh:ak_far.msh
    railshot.wav laser.wav servo.wav beamshot.wav scrap.wav chime.wav charge.wav groan.wav hover.wav rain.wav:wind.wav murmur.wav:market.wav
    din6.wav:din.wav boom.wav agony.wav agony2.wav shout.wav thunder.wav tearing.wav cheer.wav stepstone.wav regen.snm aufstand.snm jagd.snm asche.snm""".split()
# nur in Kapitel 9
NINTH = """things9.tex:things.tex marble.tex:stone.tex glass9.tex:rubble.tex trim9.tex:house.tex hull.tex:shield.tex slabs.tex:ice.tex lawn.tex:snow.tex ringsky.tex:neon.tex crowd9.tex:crowd.tex near9.tex:fir.tex
    yapper.tex:knight.tex warden.tex:norman.tex ward.tex:artus.tex ranger.tex:morcant.tex stalker.tex:horse.tex shepherd.tex:mabon.tex clerk.tex:man.tex woman.tex merlin.tex
    yapper.skn:knight.skn warden.skn:norman.skn ward.skn:artus.skn ranger.skn:morcant.skn stalker.skn:horse.skn shepherd.skn:mabon.skn clerk.skn:man.skn woman.skn merlin.skn ring.bin ring.dat signs9.dat:signs.dat
    mothr90.msh:mother0.msh mothr91.msh:mother1.msh mothr92.msh:mother2.msh figure0.msh figure1.msh figure2.msh sentry0.msh sentry1.msh sentry2.msh helix0.msh helix1.msh
    pulse0.msh:plasma0.msh plasma1.msh pulse_l.msh:plasma_l.msh pulse_r.msh:plasma_r.msh pulse1.msh:ak.msh pulse2.msh:ak_far.msh spitter0.msh:sword0.msh spitter1.msh:sword1.msh
    pulseshot.wav sentryshot.wav gong.wav alienhorn.wav chains.wav ringair.wav:wind.wav ringwar.wav:din.wav murmur.wav:market.wav
    yap.wav shriek.wav growl.wav zap.wav gnarl.wav yelp.wav boom.wav agony.wav agony2.wav shout.wav horn.wav creak.wav tearing.wav cheer.wav stepstone.wav ring.snm brueder.snm untergang.snm ketten.snm""".split()
# Vorstufen, die kein Kapitel braucht
SPARE = """snag0.msh snag2.msh crag0.msh crag2.msh rock30.msh rock32.msh tent32.msh mg421.msh ammobox0.msh ammobox1.msh cart2.msh catapult1.msh catapult2.msh helm1.msh crown1.msh crown2.msh crown22.msh spitter2.msh brood0.msh brood1.msh brood2.msh sickle0.msh sickle1.msh sickle2.msh atra1.msh atra2.msh""".split()
BOTH = """raptor.tex longneck.tex longneck.skn boom.wav""".split()


def strips(T):
    """Dreiecke zu Streifen verbinden, beginnend bei denen mit den wenigsten Nachbarn. Der Umlaufsinn bleibt."""
    edge = {}
    for i, t in enumerate(T):
        for k in range(3):
            edge.setdefault((t[k], t[(k + 1) % 3]), []).append(i)
    used = [False] * len(T)

    def free(a, b):                             # freies Dreieck mit der Kante a->b
        return next((i for i in edge.get((a, b), ()) if not used[i]), None)

    def walk(i, k):
        s, took = [T[i][k], T[i][(k + 1) % 3], T[i][(k + 2) % 3]], [i]
        used[i] = True
        while (j := free(s[-1], s[-2]) if len(s) % 2 else free(s[-2], s[-1])) is not None:
            used[j] = True
            took.append(j)
            s.append(next(v for v in T[j] if v not in (s[-1], s[-2])))
        for j in took:
            used[j] = False
        return s, took
    out, left = [], dict.fromkeys(range(len(T)))
    while left:
        few = [i for i, _ in zip(left, range(40))]
        i = min(few, key=lambda i: sum(free(T[i][(k + 1) % 3], T[i][k]) is not None for k in range(3)))
        s, took = max((walk(i, k) for k in range(3)), key=lambda q: len(q[1]))
        for j in took:
            used[j] = True
            del left[j]
        out.append(s)
    return out


@functools.cache
def woven(f):
    """Netze aus losen Dreiecken als Streifen: dasselbe Bild mit weniger Eckpunkten."""
    d = (SRC / f).read_bytes()
    count, at, out = struct.unpack_from("<I", d, 4)[0], 8, b""
    for _ in range(count):
        head = struct.unpack_from("<4I", d, at)
        first = at
        at += 16 + 24 * head[2]
        if head[3] >> 31:
            at += 2 * (head[3] & 0x7fffffff)
            out += d[first:at]
            continue
        t = struct.unpack_from(f"<{3 * head[3]}H", d, at)
        at += head[3] * 6 + 3 & ~3
        T = [t[k:k + 3] for k in range(0, len(t), 3)]
        plain, k = 0, 0
        while k < len(T):                       # so zeichnet drawMesh sie sonst: Vierecke am Stück
            quad = k + 1 < len(T) and T[k + 1][0] == T[k][0] and T[k + 1][1] == T[k][2]
            plain, k = plain + (4 if quad else 3), k + 1 + quad
        good = [q for q in T if len(set(q)) == 3]
        S = strips(good)
        turn = lambda q: min((q[k], q[(k + 1) % 3], q[(k + 2) % 3]) for k in range(3))
        assert sorted(map(turn, good)) == sorted(turn((s[k + k % 2], s[k + 1 - k % 2], s[k + 2])) for s in S for k in range(len(s) - 2)), f
        if sum(map(len, S)) >= plain:
            out += d[first:at]
            continue
        saved[f] = saved.get(f, 0) + plain - sum(map(len, S))
        words = [w for s in S for w in (len(s), *s)] + [0]
        words += [0] * (len(words) & 1)
        out += struct.pack("<4I", *head[:3], 1 << 31 | len(words)) + d[first + 16:first + 16 + 24 * head[2]] + struct.pack(f"<{len(words)}H", *words)
    return d[:8] + out


saved = {}


def pack(name, files, room=0):
    """room: so viel Speicher am Stück braucht das größte Kapitel, steht im gemeinsamen Paket."""
    if "STUMM" in os.environ:
        files = [f for f in files if not f.endswith(".snm")]
    passing = [f for f in files if f.endswith((".tex", ".wav")) and not f.endswith("shadow.tex")]
    staying = [f for f in files if f not in passing]
    entries, body, at = [], [], -(-(28 + 32 * len(files)) // SECTOR) * SECTOR
    start = at

    def add(f, step):
        nonlocal at
        f, name = (f.split(":") * 2)[:2] if ":" in f else (f, f)
        d = woven(f) if f.endswith(".msh") else (SRC / f).read_bytes()
        assert len(name) < 24, name
        entries.append(struct.pack("<24sII", name.encode(), at, len(d)))
        d += b"\0" * (-len(d) % step)
        body.append(d)
        at += len(d)
        return len(d)
    most = max([add(f, SECTOR) for f in passing] or [0])
    block = at
    for f in staying:
        add(f, 32)
    size = -(-(at - block) // SECTOR) * SECTOR
    body.append(b"\0" * (block + size - at))
    head = struct.pack("<4sIIIIII", b"SPP2", len(files), len(passing), block, size, most, room) + b"".join(entries)
    (OUT / f"{name}.pak").write_bytes(head + b"\0" * (start - len(head)) + b"".join(body))
    print(f"Paket {name}: {len(files)} Dateien, {(block + size) / 1e6:.2f} MB, davon bleiben {size / 1e6:.2f} MB im Speicher")
    return size


OUT.mkdir(parents=True, exist_ok=True)
every = sorted(p.name for p in SRC.iterdir() if p.is_file())
second = [f.split(":")[0] for f in SECOND]
third = [f.split(":")[0] for f in THIRD]
fourth = [f.split(":")[0] for f in FOURTH]
fifth = [f.split(":")[0] for f in FIFTH]
sixth = [f.split(":")[0] for f in SIXTH]
seventh = [f.split(":")[0] for f in SEVENTH]
eighth = [f.split(":")[0] for f in EIGHTH]
ninth = [f.split(":")[0] for f in NINTH]
missing = [f for f in COMMON + second + third + fourth + fifth + sixth + seventh + eighth + ninth + SPARE + BOTH if f not in every]
assert not missing, missing
ALSO = "agony.wav agony2.wav boom.wav stump.msh head_ruiz.tex head_kowalski.tex head_dale.tex head_miller.tex head_ruiz.skn head_kowalski.skn head_dale.skn head_miller.skn tyrant.tex tyrant.skn raptor.tex longneck.tex longneck.skn".split()      # auch in Kapitel 1
own = [f for f in third + fourth + fifth + sixth + seventh + eighth + ninth if f not in ALSO]              # was sonst kein Kapitel hat
first = [f for f in every if f not in COMMON + second + own + SPARE]
pack("gemein", COMMON, max(pack("kapitel1", first), pack("kapitel2", SECOND + BOTH), pack("kapitel3", THIRD), pack("kapitel4", FOURTH + ["boom.wav"]), pack("kapitel5", FIFTH + ["boom.wav"]), pack("kapitel6", SIXTH), pack("kapitel7", SEVENTH), pack("kapitel8", EIGHTH), pack("kapitel9", NINTH)))
print("Streifen sparen Eckpunkte:", ", ".join(f"{f[:-4]} {n}" for f, n in sorted(saved.items(), key=lambda q: -q[1])[:30]))
