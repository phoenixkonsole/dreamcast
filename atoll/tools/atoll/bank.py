"""Shots, steps and music of a mission, from the banks of the game. (c) 2026 Pascal Papara. GPL v3.

A bank is a .fsb of FMOD 4:
  "FSB3", u32 sounds, bytes of the list, bytes of the sounds, version, how
  per sound: u16 length of the entry, char name[30], u32 samples, bytes, loop from, loop to, how, rate, ...
The sounds lie one after another, IMA ADPCM: blocks of 36 bytes for 64 samples of one channel: i16 first, u8 step, u8 0, 4 bits each.
Which of them belong together says a .fdp beside the banks (XML): event -> sound definitions -> waveforms.

DSOUND.BIN: "DSD1", u32 n, per sound: u16 what (SOUNDS), u16 loud, u32 at, u32 bytes, u16 rate, u16 loops; then the sounds, 4 bits a sample.
DMUSIC.BIN: "DMU1", u32 pieces, moods, places; per piece: u32 at, u32 bytes, f32 loud; per mood: u16 theme, u16 name, u16 first place, u8 main, starts,
  ends, between, stings, x, f32 seconds to fade; per place u16 piece; then the pieces, stereo, 4 bits a sample, each at the start of a sector.
"""
from __future__ import annotations

import io
import re
import struct
import subprocess
import wave
import xml.etree.ElementTree as ET

import numpy as np

from . import adpcm

STEP = np.array([7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449,
                 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442,
                 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767])
MOVE = np.array([-1, -1, -1, -1, 2, 4, 6, 8])
MUSIC = 32000

# what the console plays: name, how many different ones, rate, how loud, seconds at most, events (all of them in one after another: "+", with a pause: ">seconds")
G, F, I = "physics:bullet_impact:mat_", "physics:footstep_walk:mat_", "interface:suit:"
# what the soldiers shout, as their game has it (libs/readability): of each soldier in turn
SHOUTS = [("HEAR", 3, "alerthearsolo"), ("SEE", 2, "alertseegroup"), ("THREAT", 2, "alertthreatheargroup"), ("CONTACT", 4, "contactgroup"), ("COMBAT", 4, "combatgroup"), ("RAIN", 3, "bulletrain"), ("DOWN", 3, "aidowngroup"), ("GRENADE", 2, "grenade"), ("INCOMING", 2, "incominggrenade"),
          ("RELOAD", 2, "reloading"), ("SEARCH", 3, "searching"), ("LOST", 2, "lost"), ("MOVE", 2, "movecommand"), ("COVER", 2, "supressingfire"), ("TAUNT", 3, "taunt"), ("RELAX", 2, "relaxgroup"), ("PAIN", 4, "pain"), ("DEATH", 4, "death"), ("BODY", 2, "checkbody"), ("HELP", 2, "callinghelp"), ("CHAT", 4, "idlechatter_close"), ("BLIND", 1, "confused")]
SOUNDS = [
    ("SCAR", 3, 22050, 1., 1., "weapons:scar:fire_fp_single_outdoor"), ("FY71", 3, 22050, 1., 1., "weapons:fy71:fire_fp_single_outdoor"),
    ("SHOTGUN", 1, 22050, 1., 1.9, "weapons:shotgun:fire_outdoor_fp"), ("SOCOM", 2, 22050, 1., 1.2, "weapons:socom:fire_outdoor_fp weapons:socom:fire_fp"),
    ("SCAR_LOW", 3, 22050, .8, .5, "weapons:scar:fire_silenced_fp_single"), ("FY71_LOW", 3, 22050, .8, .5, "weapons:fy71:fire_silenced_fp_single"),
    ("SHOTGUN_LOW", 1, 22050, 1., 1.9, "weapons:shotgun:fire_outdoor_fp"), ("SOCOM_LOW", 1, 22050, .8, .5, "weapons:socom:fire_silenced_fp"),
    ("TAIL", 2, 22050, .8, 1.6, "weapons:scar:fire_fp_tail_outdoor"),
    ("FOE_NEAR", 3, 22050, .9, .8, "weapons:fy71:fire_3rd_single_outdoor"), ("FOE_FAR", 3, 16000, .9, 1.4, "weapons:fy71:fire_3rd_single_outdoor#2"), ("FRIEND", 3, 22050, .9, .8, "weapons:scar:fire_3rd_single_outdoor"),
    ("LOAD_SCAR", 1, 22050, .8, 2.8, "weapons:scar:scar_reload_01_wpnup>.35 weapons:scar:scar_reload_03_clipout>.75 weapons:scar:scar_reload_04_clipin>.35 weapons:scar:scar_reload_06_cockback>.15 weapons:scar:scar_reload_07_cockfwd>.3 weapons:scar:scar_reload_08_wpndn"),
    ("LOAD_FY71", 1, 22050, .8, 2.8, "weapons:fy71:fy71_reload_01_wpnup>.35 weapons:fy71:fy71_reload_02_clipout>.7 weapons:fy71:fy71_reload_03_clipin>.55 weapons:fy71:fy71_reload_04_chockback>.18 weapons:fy71:fy71_reload_05_cockfwd>.2 weapons:fy71:fy71_reload_06_wpndn"),
    ("LOAD_SHOTGUN", 1, 22050, .8, 2.8, "weapons:shotgun:select>.5 weapons:shotgun:shotgun_shell_insert1>.35 weapons:shotgun:shotgun_shell_insert1>.35 weapons:shotgun:shotgun_shell_insert1>.35 weapons:shotgun:shotgun_shell_insert1>.35 weapons:shotgun:shotgun_sel_cock_03_cock1"),
    ("LOAD_SOCOM", 1, 22050, .8, 2.6, "weapons:socom:socom_reld_full_01_wpnup>.35 weapons:socom:socom_reld_full_02_clipout>.6 weapons:socom:socom_reld_full_03_clipin>.4 weapons:socom:socom_reld_full_04_wpndn"),
    ("DRY", 1, 22050, .7, .4, "weapons:scar:dryfire_fp"), ("SELECT", 1, 22050, .7, 1., "weapons:scar:select"), ("MODE", 1, 22050, .9, .5, "weapons:weapon_accessories:change_firemode"),
    ("ATTACH", 1, 22050, .7, .7, I + "modification_menu_appear"), ("CLICK", 1, 22050, .8, .5, "vehicles:vehicle_accessories:flashlight " + I + "generic_beep"),
    ("NIGHT_ON", 1, 22050, .9, .7, "interface/nightvision_on.wav"), ("NIGHT_OFF", 1, 22050, .9, .5, "interface/nightvision_off.wav"),
    ("ARMOUR", 1, 22050, .8, .9, I + "suit_armor_activate"), ("STRENGTH", 1, 22050, .8, 1.5, I + "suit_strength_activate"), ("SPEED", 1, 22050, .8, 1.4, I + "suit_speed_activate"), ("CLOAK", 1, 22050, .8, 1.5, I + "suit_cloak_activate"),
    ("HURT", 3, 22050, .9, .6, G + "suit_fp"), ("WHIZ", 3, 22050, .7, .6, "physics:bullet_whiz:bullet_whiz_small"), ("RICOCHET", 3, 16000, .5, .9, "physics:bullet_ricochet:bullet_ricochet"),
    ("BOOM", 2, 22050, 1., 2.9, "physics:explosions:grenade_explosion"), ("BOOM_FAR", 2, 16000, 1., 3.2, "physics:explosions:explo_distant_med"), ("BOOM_BIG", 1, 22050, 1., 2.9, "physics:explosions:vehicle_explosion_big"),
    ("CLINK", 2, 22050, .7, .4, "physics:collisions:grenade physics:bullet_casing_shotgun:mat_metal_thick"), ("SPLASH", 2, 22050, .7, 1.2, "physics:player_foley:dive_in"), ("SWIM", 3, 16000, .6, 1.2, "physics:player_foley:swim_fp physics:player_foley:swim"),
    ("KNIFE", 2, 22050, .8, .7, "weapons:melee:fire_fp_sw"), ("PUNCH", 2, 22050, .9, .5, "physics:bullet_impact:punch_impact"), ("PICK", 1, 22050, .8, 1., "weapons:weapon_accessories:pickup_weapon_fp"),
    ("THROW", 1, 22050, .7, .6, "physics:player_foley:throw_foley"), ("FALL", 2, 22050, .8, .8, "physics:player_foley:bodyfall_dirt"), ("LAND", 2, 22050, .8, .5, "physics:player_foley:jump_on"),
    ("BREAK_WOOD", 2, 22050, .9, 1.5, "physics:destructibles:wood_shatter"), ("BREAK_METAL", 1, 22050, .9, 1.5, "physics:destructibles:metal_shatter"), ("BREAK_GLASS", 1, 22050, .9, 1.2, "physics:destructibles:glass_shatter"),
    ("GOAL", 1, 22050, .9, 2., "interface:hud:objective_completed"), ("NOTE", 1, 22050, .7, 1., "interface:hud:pda_update"), ("ALARM", 1, 16000, .8, 2.5, "physics:usable_objects:alarm_siren_loop interface:hud:target_lock"),
    ("BIRD", 4, 16000, .7, 3., "environment:random_oneshots_natural:animals_birds_dawn environment:random_oneshots_natural:animal_birds_tropic_3d environment:random_oneshots_natural:oneshot_animals_scared_nobattle_3d"),
    ("SHORE", 1, 11025, .9, -5.9, "environment:amb_natural_no_battle:ambience_beach_2"), ("JUNGLE", 1, 11025, .9, -5.9, "environment:amb_natural_animals:ambience_in_the_jungle_02"),
    ("CAR", 1, 11025, .9, -2., "vehicles:us_ltv:run"), ("BOAT", 1, 11025, .9, -2., "vehicles:us_smallboat:run"),
    ("LAUNCH", 1, 22050, .9, 1., "weapons:scar:fire_grenademode_fp"), ("LOAD_LAUNCHER", 1, 22050, .8, 1.5, "weapons:scar:scar_reload_10_grenadein"),
    ("GLASS_ON", 1, 22050, .7, .8, I + "binocular_select"), ("GLASS_OFF", 1, 22050, .7, .8, I + "binocular_deselect"), ("ZOOM", 1, 22050, .7, .6, I + "binocular_zoom_in"), ("TAGGED", 1, 22050, .7, .6, I + "binocular_tagged"),
    *((f"SAY_{n}", v, 11025, .95, 1.9, "say:" + e) for n, v, e in SHOUTS),
    *((f"STEP_{n}", 3, 16000, .8, .45, F + a + "_fp") for n, a in (("SAND", "sand_dry"), ("GRASS", "grass"), ("DIRT", "dirt"), ("STONE", "concrete"), ("WOOD", "wood_hollow"), ("METAL", "metal_grate"), ("WATER", "water_shallow"), ("LEAVES", "vegetation"))),
    *((f"HIT_{n}", 2, 22050, .8, .5, G + a) for n, a in (("SAND", "sand"), ("GRASS", "grass"), ("DIRT", "dirt"), ("STONE", "concrete"), ("WOOD", "wood_solid"), ("METAL", "metal_sheet"), ("WATER", "water"), ("LEAVES", "vegetation"), ("FLESH", "flesh"))),
]
MOODS = ["", "ambient", "middle", "action", "incidental", "silence"]      # those that the console chooses by itself
FEEL = ["SAND", "GRASS", "DIRT", "STONE", "WOOD", "METAL", "WATER", "LEAVES"]      # what one walks on: number in SOUNDS from STEP_SAND and HIT_SAND on


def header() -> str:
    from .hands import header as hands
    return "/* made by tools/atoll/bank.py, do not change here */\nenum { " + ", ".join("H_" + s[0] for s in SOUNDS) + ", H_KINDS };\nenum { " + ", ".join("FEEL_" + n for n in FEEL) + " };\nenum { " + ", ".join(f"MOOD_{n.upper() or 'NONE'}" for n in MOODS) + " };\n" + hands()


def feel(name):
    """what something is made of, from the name of its surface or picture -> number in FEEL, None: it does not say"""
    for k, w in ((0, "sand|beach"), (6, "water"), (5, "metal|iron|steel|vehicle|chain|pipe"), (4, "wood|bamboo|plank|bark|log|trunk"), (7, "veget|leaves|leaf|canopy|bush|plant"), (1, "grass"), (3, "rock|stone|concrete|gravel|rubble|cliff|pebble|brick|asphalt|ceramic|glass"),
                 (2, "dirt|soil|mud|ground|earth")):
        if re.search(w, name):
            return k
    return None


def ima(b, stereo):
    """all blocks at once -> [samples, channels], -1 .. 1"""
    ch = 1 + stereo
    n = len(b) // (36 * ch)
    a = np.frombuffer(b, np.uint8, n * 36 * ch).reshape(n, 36 * ch)
    out = np.empty((ch, 64, n), np.int32)
    for c in range(ch):
        head = a[:, 4 * c:4 * c + 4]
        y = head[:, :2].copy().view("<i2")[:, 0].astype(np.int32)
        k = np.minimum(head[:, 2], 88).astype(np.int32)
        data = a[:, 4 * ch:].reshape(n, 8, ch, 4)[:, :, c].reshape(n, 32)
        code = np.stack([data & 15, data >> 4], -1).reshape(n, 64).astype(np.int32)
        for i in range(64):
            q = code[:, i]
            s = STEP[k]
            d = (s >> 3) + np.where(q & 4, s, 0) + np.where(q & 2, s >> 1, 0) + np.where(q & 1, s >> 2, 0)
            y = np.clip(np.where(q & 8, y - d, y + d), -32768, 32767)
            k = np.clip(k + MOVE[q & 7], 0, 88)
            out[c, i] = y
    return out.transpose(2, 1, 0).reshape(-1, ch) / 32768.


class Banks:
    def __init__(self, files):
        self.files, self.place, self.events, self.open, self.missing = files, {}, {}, (None, b""), []
        for n in files.names(".fsb", "sounds/"):
            b = files.read(n)
            if b is None or b[:4] != b"FSB3" or len(b) < 48:
                continue
            many, long = struct.unpack_from("<2I", b, 4)
            at, data = 24, 24 + long
            for _ in range(min(many, 5000)):
                if at + 64 > min(24 + long, len(b)):
                    break
                size, name = struct.unpack_from("<H30s", b, at)
                count, much, _, _, how, rate = struct.unpack_from("<6I", b, at + 32)
                name = name.split(b"\0")[0].decode("latin1").lower()
                if how & 0x400200 and 2000 < rate <= 96000:         # IMA ADPCM or MPEG
                    self.place.setdefault((n.split("/")[1], name), (n, data, much, count, bool(how & 0x40), rate, bool(how & 0x200)))
                data += much
                at += max(size, 64)
        for n in files.names(".fdp", "sounds/"):
            try:
                root = ET.fromstring(files.read(n))
            except (ET.ParseError, TypeError):
                continue
            home = n.split("/")[1]
            waves = {d.findtext("name"): [w.findtext("filename") or "" for w in d.iter("waveform")] for d in root.iter("sounddef")}
            self._events(root, home, [home], waves)

    def _events(self, group, home, path, waves):
        for c in group:
            if c.tag == "eventgroup":
                self._events(c, home, [*path, (c.findtext("name") or "").lower()], waves)
            elif c.tag in ("event", "simpleevent"):
                name = c.findtext("name") or (c.find("event").findtext("name") if c.find("event") is not None else "") or ""
                self.events[":".join([*path, name.lower()])] = [(home, waves.get(s.findtext("name")) or waves.get("/" + (s.findtext("name") or "")) or []) for s in c.iter("sound")]

    def sound(self, home, path):
        name = path.replace("\\", "/").split("/")[-1].lower()[:30].rstrip()
        p = self.place.get((home, name)) or self.place.get((home, name[:29]))
        if p is None:
            return None
        n, at, much, count, stereo, rate, mpeg = p
        if self.open[0] != n:
            self.open = n, self.files.read(n)
        if mpeg:
            b = subprocess.run(["ffmpeg", "-v", "quiet", "-f", "mp3", "-i", "pipe:0", "-t", "20", "-ac", "1", "-ar", str(rate), "-f", "s16le", "pipe:1"], input=self.open[1][at:at + min(much, 1 << 20)], stdout=subprocess.PIPE).stdout
            return np.frombuffer(b[:len(b) & ~1], "<i2") / 32768., rate
        a = ima(self.open[1][at:at + much], stereo)[:count]
        return a.mean(1), rate

    def event(self, name, k):
        """the k-th way it can sound; name#2: heard from afar"""
        if name.startswith("say:"):                 # the k-th thing that is said, each time by another
            for who in (k % 3 + 1, 1):
                for n in (f"{k:02}", f"{k:02}a"):
                    b = self.files.read(f"languages/dialog/ai_korean_soldier_{who}/{name[4:]}_{n}.mp2")
                    if b:
                        b = subprocess.run(["ffmpeg", "-v", "quiet", "-i", "pipe:0", "-ac", "1", "-ar", "22050", "-f", "s16le", "pipe:1"], input=b, stdout=subprocess.PIPE).stdout
                        return np.frombuffer(b[:len(b) & ~1], "<i2") / 32768., 22050
            return None
        if "/" in name:                             # no event, just a file
            return self.sound(*name.split("/")) if not k else None
        name, _, layer = name.partition("#")
        parts = self.events.get(name)
        if not parts:
            return None
        home, ways = parts[min(int(layer or 0), len(parts) - 1)]
        for j in range(len(ways)):
            s = self.sound(home, ways[(k + j) % len(ways)])
            if s is not None:
                return s
        return None

    def make(self, what, k):
        """-> samples of a line of SOUNDS"""
        name, _, rate, _, long, events = what
        if ">" in events:                           # one after another
            out, at = np.zeros(0), 0.
            for e in events.split():
                e, _, wait = e.partition(">")
                s = self.event(e, 0)
                if s is not None:
                    a = sample(*s, rate)
                    i = int(at * rate)
                    out = np.r_[out, np.zeros(max(i + len(a) - len(out), 0))]
                    out[i:i + len(a)] += a
                at += float(wait or 0)
        else:
            s = next((s for s in (self.event(e, k) for e in events.split()) if s is not None), None)
            if s is None:
                return None
            out = sample(*s, rate)
        if not len(out):
            return None
        n = int(min(abs(long) * rate, 65000))
        if long < 0:                                # runs on and on: the end goes over into the start
            n = min(n, len(out) * 4 // 5) // 64 * 64
            soft = min(n // 5, len(out) - n)
            w = np.linspace(0, 1, soft)
            start = out[:n].copy()
            start[:soft] = start[:soft] * np.sqrt(w) + out[n:n + soft] * np.sqrt(1 - w)
            calm = np.abs(start) + np.abs(np.roll(start, -1)) + np.abs(np.roll(start, -2))
            return np.roll(start, -int(calm.argmin()))        # each time round the chip begins at rest
        loud = np.flatnonzero(abs(out) > .004)
        if not len(loud):
            return None
        out = out[max(loud[0] - 20, 0):loud[-1] + 1][:n]
        end = min(len(out) // 4, rate // 6)
        out[-end:] *= np.linspace(1, 0, end) ** 1.5
        return out


def sample(a, rate, to):
    """another rate, without what it cannot hold"""
    n = int(len(a) * to / rate)
    if n < 8:
        return a[:0]
    f = np.fft.rfft(a)
    k = n // 2 + 1
    f = f[:k] if k <= len(f) else np.r_[f, np.zeros(k - len(f))]
    return np.fft.irfft(f, n) * n / len(a)


def _ffmpeg(raw, *how):
    b = subprocess.run(["ffmpeg", "-v", "quiet", "-i", "pipe:0", *how, "-c:a", "adpcm_yamaha", "-f", "wav", "pipe:1"], input=raw, stdout=subprocess.PIPE).stdout
    at = b.find(b"data")
    b = b[at + 8:] if at > 0 else b""
    return b + bytes([adpcm.REST]) * (-len(b) % 32)


def sounds(files, run=map, more=()):
    """more: names of other events, they come after those of SOUNDS -> DSOUND.BIN, None if there are no banks"""
    banks, jobs, what = Banks(files), [], []
    for i, s in enumerate(SOUNDS + [(e, 1, 16000, .9, 4., e) for e in more]):
        seen = 0
        for k in range(s[1]):
            a = banks.make(s, k)
            if a is None:
                break
            jobs.append(a)
            what.append((i, s))
            seen += 1
        if not seen:
            banks.missing.append(s[0])
    if not jobs:
        return None, banks.missing
    at, head, body = 8 + 20 * len(jobs), [], []
    at += -at % 32
    for (i, s), b in zip(what, adpcm.encode([a / max(abs(a).max(), 1e-6) * .95 for a in jobs])):
        head.append(struct.pack("<2H2I2HI", i, int(s[3] * 255), at, len(b), s[2], s[4] < 0, 0))
        body.append(b)
        at += len(b)
    head = struct.pack("<4sI", b"DSD1", len(jobs)) + b"".join(head)
    return head + bytes(-len(head) % 32) + b"".join(body), banks.missing


# --------------------------------------------------------------- music
class Music:
    """the music of the game by themes, and in them by moods; a mission says which"""

    def __init__(self, files):
        self.files, self.themes, self.patterns = files, {}, {}
        for n in files.names(".xml", "music/"):
            try:
                root = ET.fromstring(files.read(n))
            except (ET.ParseError, TypeError):
                continue
            for t in root.iter("Theme"):
                self.themes.setdefault((t.get("Name") or "").lower(), t)
                for p in t.iter("Pattern"):
                    self.patterns.setdefault((p.get("Name") or "").lower(), p)
        self.pieces, self.moods, self.places, self.names, self.used = {}, [], [], list(MOODS), {}

    def name(self, s):
        """of a mood -> number, 0: none"""
        s = s.lower()
        if s not in self.names:
            self.names.append(s)
        return self.names.index(s)

    def piece(self, p):
        """-> number from 1 on, 0: there is none, it is silent"""
        n = re.sub(r"\.\w+$", "", (p.get("Filename") or "").replace("\\", "/").lower())
        if not n or "silence" in n:
            return 0
        if n not in self.pieces:
            raw = self.files.read(n + ".ogg") or self.files.read(n + ".wav") or self.files.read(n + ".mp2")
            self.pieces[n] = (len([v for v in self.pieces.values() if v]) + 1, raw, min(float(p.get("LayeringVolume") or .3) / .3, 1.2)) if raw else None
        return self.pieces[n][0] if self.pieces[n] else 0

    def pattern(self, name):
        p = self.patterns.get(name.lower())
        return self.piece(p) if p is not None else 0

    def theme(self, name):
        """-> number from 1 on, 0: there is none"""
        name = name.lower()
        t = self.themes.get(name)
        if t is None:
            return 0
        if name not in self.used:
            self.used[name] = len(self.used) + 1
            moods = sorted(t.iter("Mood"), key=lambda m: (m.get("Name") or "").lower() != (t.get("DefaultMood") or "").lower())          # the usual one comes first
            for m in moods:
                lists = [[self.piece(p) for l in m.iter(tag) for p in l] for tag in ("MainLayer", "StartLayer", "EndLayer", "IncidentalLayer", "StingerLayer")]
                lists = [[p for p in l if p][:20] for l in lists]
                self.moods.append((self.used[name], self.name(m.get("Name") or ""), len(self.places), *map(len, lists), 0, float(m.get("FadeOutTime") or 3)))
                self.places += sum(lists, [])
        return self.used[name]

    def pack(self, run=map):
        there = [v for v in self.pieces.values() if v]
        if not there:
            return None
        head = 16 + 12 * len(there) + 16 * len(self.moods) + 2 * len(self.places)
        at = head + -head % 2048
        rows, body = [], [bytes(-head % 2048)]
        for (_, _, loud), b in zip(there, run(_piece, [v[1] for v in there])):
            rows.append(struct.pack("<2If", at, len(b), loud))
            body.append(b + bytes(-len(b) % 2048))
            at += len(body[-1])
        return b"".join([struct.pack("<4s3I", b"DMU1", len(there), len(self.moods), len(self.places)), *rows, *(struct.pack("<3H6Bf", *m) for m in self.moods), struct.pack(f"<{len(self.places)}H", *self.places), *body])


def _piece(raw):
    """both ends at rest: the sound chip goes on from where the last piece has left it"""
    b = subprocess.run(["ffmpeg", "-v", "quiet", "-i", "pipe:0", "-ac", "2", "-ar", str(MUSIC), "-f", "s16le", "pipe:1"], input=raw, stdout=subprocess.PIPE).stdout
    a = np.frombuffer(b[:len(b) // 4 * 4], "<i2").reshape(-1, 2).astype(float)
    n = min(160, len(a) // 2)
    if n:
        a[:n] *= np.linspace(0, 1, n)[:, None]
        a[-n:] *= np.linspace(1, 0, n)[:, None]
    f = io.BytesIO()
    with wave.open(f, "wb") as w:
        w.setparams((2, 2, MUSIC, 0, "NONE", ""))
        w.writeframes(np.r_[a, np.zeros((96, 2))].astype("<i2").tobytes())
    return _ffmpeg(f.getvalue(), "-ac", "2")
