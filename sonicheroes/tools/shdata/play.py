"""What it takes to run through a level: the team, what it throws and what comes of a hit. (c) 2026 Pascal Papara, GPL v3.

TEAM.SHM ... for Sonic, Tails and Knuckles; TEAM1, TEAM2, TEAM3 for Shadow's, Amy's and Espio's team where the game has them. In all of them the fast one, the one who flies and the strong one
are called as in the first team.
TEAM.SHM, TEAM.SHN: the models and the motions of the three, the models of attacks and shots; "ef 00", "ef 01" ...: squares with the pictures of cmn_ptcl.bin,
"it 1", "it 2" ...: those of what is in the boxes; "shade": the shadow under the feet.
TEAM.SHP, little end first: SHP1, u32 colours, numbers of each, sprays, motions of each; then
  colours  u16 (0-31: red, 32-1023: green, 1024-32767: blue) once through the rainbow, in even steps, then zeros up to 4 bytes
  numbers  f32 for Sonic, Tails, Knuckles: see NUMBERS; all speeds are units in 1/60 s
  sprays   those of cmn_ptcl.bin in their order, then the one of a ring that is taken; see objects.py
  motions  u16 number in TEAM.SHN + 1 for each of MOTIONS, for the three and for the tails of Tails, then zeros up to 4 bytes
The colours and the numbers are read from the program of the player's own game; where it cannot be read (it may be packed), RAINBOW and FALLBACK stand in, round values of our own."""
import re
import struct

import numpy as np

from . import bank, motion, objects

NUMBERS = """ticks a jump may be held, , , , top speed, , jump, , slides, jogs from, runs from, rushes from, crashes from, dash, more while held, faster a tick, in the air, slower, brake,
 in the air, drag, , , , friction, , , , wide, high, weight, eyes, middle"""
# our own round values, for a team that runs and jumps much like theirs
FALLBACK = [[60, 2, 30, 30, top, .5, 1.5, 3, .2, .5, 1.5, 2.5, 3.5, 5, .1, quick, .04, -.1, -.2, -.2, -.03, -.01, -.01, -.5, -.3, -1, -.5, .3, 4, 10, .1, 7, 5]
            for top, quick in ((6, .1), (2.5, .05), (2, .05))]
RAINBOW = ((20, 16, 31), (28, 12, 31), (31, 10, 31), (31, 8, 28), (31, 10, 18), (31, 12, 10), (31, 16, 2), (26, 22, 0), (16, 26, 0), (8, 30, 2), (2, 31, 8), (0, 31, 18), (0, 30, 26),
           (4, 26, 31), (10, 22, 31))
STEPS = 90
MOTIONS = "idle walk slow_run mid_run top_run jump_a jump_b jump_d jump_e dam_a atc_dash atc trap_jump fly fly_glind break_a glind win_b atc_2 atc_3 atc_air fly_idle fly_slow".split()
# the names differ a little from figure to figure: the first one that is there is taken; fast, flying, strong
OTHER = ({"dam_a": "dam_mid_a dam_m_a", "atc": "atc_ham atc_shuri pow_rot pow_rot_half", "fly": "fly_idle", "atc_dash": "atc_dash jump_trngl pow_jump jump_a", "mid_run": "mid_run slow_run",
          "top_run": "top_run mid_run slow_run"},
         {"dam_a": "dam_m_a dam_mid_a", "atc_dash": "jump_trngl jump_a", "atc": "atc_bomb atc_chao atc_hari pow_rot", "fly": "fly_slow", "walk": "walk slow_run fly_slow", "fly_glind": "fly_glind fly_idle"},
         {"dam_a": "dam_m_a dam_mid_a", "atc_dash": "jump_trngl jump_atc jump_batt jump_a", "atc": "atc_01 atc_gun atc_b atc_a atc_batt atc_press atc_start", "fly": "fly_glind"})
# where the names of a figure are known for sure: as the program lists them
EXACT = {"kn": {"atc_2": "atc_d", "atc_3": "atc_spike"},
         "ta": {"atc": "atc_bomb", "atc_air": "fly_kick"},
         "sh": {"mid_run": "mid_skate", "top_run": "top_skate", "atc": "pow_rot"},
         "ro": {"atc": "atc_bomb", "atc_air": "fly_kick"},
         "om": {"atc": "atc_a", "atc_2": "dash_push", "atc_3": "atc_gun"},
         "am": {"atc": "atc_trnade", "atc_dash": "pow_jump", "atc_2": "atc_ham"},
         "cr": {"atc": "atc_chao", "atc_air": "fly_kick", "glind": "jump_umbrella"},
         "bi": {"atc": "atc_start", "atc_2": "atc_batt", "atc_3": "atc_batt", "atc_air": "atc_press", "glind": "jump_umbrella"},
         "es": {"atc": "konoha", "atc_dash": "pow_rot", "atc_air": "atc_shuri"},
         "be": {"atc": "atc_hari", "atc_air": "fly_kick"},
         "ve": {"atc": "atc_a", "atc_2": "atc_b", "atc_3": "atc_down", "atc_dash": "jump_atc"}}
ALWAYS = {"idle": "idle idle_half", "jump_b": "jump_b jump_b_half", "win_b": "win_b win"}
NAMES = "sonic_locator", "tails_locator", "knuckles_locator"
CAST = ("so", "ta", "kn"), ("sh", "ro", "om"), ("am", "cr", "bi"), ("es", "be", "ve")       # fast, flying, strong
MODEL = {"so": "sonic", "ta": "tails", "kn": "knuckles", "sh": "shadow", "ro": "rouge", "om": "omega", "am": "amy", "cr": "cream", "bi": "big", "es": "espio", "be": "bee", "ve": "vector"}
# what each of them fights with; looked for in the archives of the figure
ARMS = {"am": "amy_hammer", "cr": "cheese ch_atc_chao_a ch_atc_chao_b", "bi": "fish_stick uki ukiwa umbrella", "es": "syuruken symisen es_konoha", "be": "be_atc_hari be_fly_kick",
        "ve": "ve_gum ve_atc_a ve_atc_b ve_atc_down", "om": "omega_r_gun omega_l_gun ef_omg_jet ef_omgmiss", "ro": "ro_atc_bomb", "sh": "sh_atc_dash ef_shd_jet0 ef_shd_jet1"}
TAILS, S = "ta_sippo", objects.Spray
SHOW = {objects.COMMON: "ef_barrier ef_bomb ef_chrball ef_chrball2 ef_chrball3 ef_dush ef_fdunk_fire ef_fdunk_hita ef_fdunk_hitb ef_tornado ef_tornade ef_tornadeb ef_tornado_ring ef_tshoot_main "
        "ef_tshoot_sub ef_tshoot_hita ef_tshoot_hitb obj_ring obj_boxc_x obj_boxc_y obj_boxc_z".split(),
        "en_common.one": ["en_ef_canshot", "en_ef_canfire", "en_powcore"],
        "en_icon.one": ["a_enestatus", "a_enesurprise", "a_enequestion", "a_enezzz", "a_enestun"]}


def there(names):
    """the teams all of whose files are there"""
    return [t for t, who in enumerate(CAST) if names.issuperset(f"playmodel/{k}_{x}.one" for k in who for x in ("dff", "anm"))]


def motion_of(own, place, wanted, who=None):
    """the name of a motion of a figure. own: all of it has, each with two letters in front"""
    exact = EXACT.get(who, {}).get(wanted)
    for m in ([exact] if exact else []) + (OTHER[place].get(wanted) or ALWAYS.get(wanted, wanted)).split():
        for n in own:
            if n[2:] == "_" + m:
                return n
    return None


def rainbow(program):
    """the table in a program: STEPS colours, each close to the one before, that go once through the rainbow; None: there is none"""
    for at in (0, 1):
        if len(program) < at + 2 * STEPS:
            break
        v = np.frombuffer(program, "<u2", (len(program) - at) // 2, at)
        c = np.stack([v & 31, v >> 5 & 31, v >> 10 & 31], 1).astype("i1")
        near = np.r_[False, np.abs(np.diff(c, axis=0)).max(1) <= 3] & (c.max(1) >= 24)
        edges = np.flatnonzero(np.diff(np.r_[0, near, 0]))
        for a, b in zip(edges[::2], edges[1::2]):
            part = c[a - 1:b]
            if STEPS <= len(part) <= STEPS + 4 and all((part[:, i] <= 8).any() and (part[:, i] == 31).any() for i in range(3)):
                return [int(x) & 0x7fff for x in v[a - 1:a - 1 + STEPS]]
    return None


def numbers(program):
    """three rows of numbers for each of the teams from a program: fast, flying, strong; or None. They are known by their build: 33 numbers each; the 10th to 15th, the same in all three, are
    five steps from jogging to dashing, each higher than the one before, and how quickly"""
    found = []
    for shift in range(4):
        count = (len(program) - shift) // 4
        if count < 99:
            continue
        u = np.frombuffer(program, "<u4", count, shift)
        f, n = u.view("<f4"), count - 98
        with np.errstate(all="ignore"):
            good = (f[9:9 + n] > .1) & (f[13:13 + n] < 20) & (f[14:14 + n] > 0) & (f[14:14 + n] < .5) & (u[:n] > 0) & (u[:n] < 1000)
            for k in range(9, 13):
                good &= f[k + 1:k + 1 + n] > f[k:k + n]
            for k in range(9, 15):
                good &= (u[k:k + n] == u[k + 33:k + 33 + n]) & (u[k:k + n] == u[k + 66:k + 66 + n])
        for at in np.flatnonzero(good).tolist():
            rows = [list(struct.unpack_from("<i32f", program, shift + 4 * at + 132 * i)) for i in range(12) if shift + 4 * at + 132 * (i + 1) <= len(program)]
            fine = [all(np.isfinite(r)) and max(map(abs, r)) < 1000 and r[4] > .5 and r[28] > 0 for r in rows]
            if all(fine[:3]):
                found.append((shift + 4 * at, [[rows[i + k] for k in (0, 2, 1)] for i in range(0, len(rows) - 2, 3) if all(fine[i:i + 3])]))      # in the program the strong one is the second
    return min(found)[1] if found else None      # the first team is Sonic's


def own_rainbow():
    k = np.array(RAINBOW + RAINBOW[:1], float)
    at = np.arange(STEPS) * len(RAINBOW) / STEPS
    c = np.rint(np.stack([np.interp(at, np.arange(len(k)), k[:, i]) for i in range(3)], 1)).astype(int)
    return [int(r | g << 5 | b << 10) for r, g, b in c]


def team(files, sets, pictures, named, spark, shade, run=map, limit=256, which=0):
    """which: 0 to 3, see CAST. models, motions, numbers, missing pictures, what was read from the program. sets: archive -> convert.Set; named, spark, shade: those of convert.py"""
    have, parts, moves, row = dict(pictures), [], [], {}
    for place, k in enumerate(CAST[which]):
        s, a = sets(f"playmodel/{k}_dff.one"), sets(f"playmodel/{k}_anm.one")
        have.update(s.pictures)
        parts.append((NAMES[place], s.parts(MODEL[k] + "_locator")))
        own = dict(a.motions())
        for m in MOTIONS:
            n = motion_of(own, place, m, k)
            if n:
                row[place, m] = len(moves) + 1
                moves.append((n, own[n]))
        if k == "ta":
            parts.append((TAILS, s.parts(TAILS)))
            for m in MOTIONS:                           # jump_a: jump_ta_a
                n = row.get((place, m)) and moves[row[place, m] - 1][0]
                n = n and (re.sub(r"_([a-e])$", r"_ta_\1", n) if re.search(r"_[a-e]$", m) else n + "_ta")
                if n in own:
                    row["tail", m] = len(moves) + 1
                    moves.append((n, own[n]))
    names = set(files.names())
    for archive, models in SHOW.items():
        if archive in names:
            s = sets(archive)
            have.update(s.pictures)
            parts += [(m, s.parts(m)) for m in models if m + ".dff" in s.items]
    for k in CAST[which]:
        want = ARMS.get(k, "").split()
        for archive in [f"playmodel/{k}_dff.one", "playmodel/cheese.one" if k == "cr" else "", objects.COMMON] if want else []:
            if archive in names:
                s = sets(archive)
                new = [m for m in want if m + ".dff" in s.items and m not in dict(parts)]
                if new:
                    have.update(s.pictures)
                    parts += [(m, s.parts(m)) for m in new]
    sprays = []
    if "cmn_ptcl.bin" in names:
        data = files.read("cmn_ptcl.bin")
        sprays = [objects.Spray.read(data, i) for i in range(len(data) // 128)]
    sprays.append(objects.Spray(first=0, last=15, times=1, many=(2, 0), flags=S.LIFE | S.ANY | S.MIRROR, life=(18, 0), roll=(0, 65535, 300, 200), step=(.5, 0.), size=(7.5, 1.5, -.3, 0.),
                                most=2, pic="ef_uv00", how=S.LIGHT))
    b = bank.Bank(have, limit, 1e9)
    for n, p in parts:
        b.add(n, *named(p))
    for i, s in enumerate(sprays):
        b.add(f"ef {i:02x}", *named(spark(s.pic, s.how)))
    for i, n in enumerate(objects.ITEMS):
        b.add(f"it {i + 1}", *named(spark(n, S.CLEAR)))
    b.add("shade", *named(shade("eff_sdw1", 11, 11)))
    colours = speeds = None
    for p in files.programs():
        colours, speeds = colours or rainbow(p), speeds or numbers(p)
    found = colours is not None, speeds is not None
    colours, speeds = colours or own_rainbow(), speeds[min(which, len(speeds) - 1)] if speeds else FALLBACK
    table = [row.get((k, m), 0) for k in (0, 1, 2, "tail") for m in MOTIONS]
    data = b"SHP1" + struct.pack("<4I", len(colours), len(speeds[0]), len(sprays), len(MOTIONS)) + struct.pack(f"<{len(colours)}H", *colours) + bytes(len(colours) % 2 * 2)
    data += b"".join(struct.pack("<33f", *r) for r in speeds) + b"".join(s.write(len(parts) + i) for i, s in enumerate(sprays)) + struct.pack(f"<{len(table)}H", *table)
    return b.write(run), motion.write(moves), data, b.missing, found
