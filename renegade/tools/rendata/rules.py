"""Weapons, soldiers, armour and buildings with the values of the original (objects.ddb, armor.ini)."""
import re
import struct

import numpy as np

from . import drive, persist

GDI, NOD = 0, 1
WARHEADS = ("None", "Steel", "Steel_NoBuilding", "Shrapnel", "Explosive", "Explosive_NoBuilding", "Shell", "Shell_NoBuilding", "Flamethrower", "TiberiumRaw",
            "TiberiumBullet", "TiberiumShrapnel", "C4", "Laser", "Laser_NoBuilding", "Repair", "IonCannon", "Nuke", "Fire", "Chem", "Electric", "Visceroid",
            "Earth", "RegenHealth", "BlamoKiller", "Death", "Harmless", "CNC_Flamethrower", "CNC_Chem")
ARMOURS = ("SkinFlesh", "ShieldKevlar", "CNCStructureMedium", "CNCMCTSkin", "CNCVehicleLight", "CNCVehicleHeavy")
VEHICLE_ARMOUR = {27: 4, 29: 5}         # numbers in saved things (armor.ini, Armor_Save_IDs): rows of ARMOURS
HOLD = {0: "a0", 2: "c2", 3: "d2", 5: "f2"}
LEGS = ("a0", "a1", "a2", "a3", "a4", "j0", "c0", "c1", "c2", "c3", "c4")
DEATHS = ("h_a_622a", "h_a_635a", "h_a_632a", "h_a_612a", "h_a_623a", "h_a_634a")

# the number of a weapon in the game is its place in this list (sys/ren_game.h)
WEAPONS = ("Weapon_AutoRifle_Player", "Weapon_Shotgun_Player", "Weapon_GrenadeLauncher_Player", "CNC_Weapon_Flamethrower_Player", "Weapon_RepairGun_Player",
           "Weapon_Chaingun_Player", "Weapon_RocketLauncher_Player", "CnC_Weapon_SniperRifle_Player", "Weapon_Pistol_Player", "CnC_Weapon_MineTimed_Player",
           "Weapon_AGT_HMG", "Weapon_AGT_Missile", "Weapon_Obelisk")
CARRIED = 10            # the others belong to buildings
SILENT = {"CNC_Weapon_Flamethrower_Player": "flamethrower_fire", "Weapon_FlameTank_Player": "flamethrower_fire"}
# After WEAPONS come the weapons of the vehicles in their order, then the second one of the Mammoth Tank and what a vehicle does when it blows up.

# team, name, definition, model, weapon, price. The prices are those of the original's purchase terminal.
SOLDIERS = (
    (GDI, "Soldier", "CnC_GDI_MiniGunner_0", "c_ag_gdi_mg", 0, 0),
    (GDI, "Shotgun trooper", "CnC_GDI_RocketSoldier_0", "c_ag_gdi_rk", 1, 0),
    (GDI, "Grenadier", "CnC_GDI_Grenadier_0", "c_ag_gdi_gr", 2, 0),
    (GDI, "Engineer", "CnC_GDI_Engineer_0", "c_ag_gdi_en", 4, 0),
    (GDI, "Officer", "CnC_GDI_MiniGunner_1Off", "c_ag_gdi_mgo", 5, 175),
    (GDI, "Rocket soldier", "CnC_GDI_RocketSoldier_1Off", "c_ag_gdi_rko", 6, 225),
    (GDI, "Deadeye", "CnC_GDI_MiniGunner_2SF", "c_ag_gdi_lt", 7, 500),
    (NOD, "Soldier", "CnC_Nod_Minigunner_0", "c_ag_nod_mg", 0, 0),
    (NOD, "Shotgun trooper", "CnC_Nod_RocketSoldier_0", "c_ag_nod_rk", 1, 0),
    (NOD, "Flamethrower", "CnC_Nod_FlameThrower_0", "c_ag_nod_fl", 3, 0),
    (NOD, "Engineer", "CnC_Nod_Engineer_0", "c_ag_nod_en", 4, 0),
    (NOD, "Officer", "CnC_Nod_Minigunner_1Off", "c_ag_nod_mgo", 5, 175),
    (NOD, "Rocket soldier", "CnC_Nod_RocketSoldier_1Off", "c_ag_nod_rko", 6, 225),
    (NOD, "Black Hand sniper", "CnC_Nod_Minigunner_2SF", "c_ag_nod_sniper", 7, 500),
)
# team, name, definition, model, price. The prices are those of the original's purchase terminal. How they drive: drive.py.
VEHICLES = (
    (GDI, "Humm-vee", "CnC_GDI_Humm-vee", "v_gdi_humvee", 350),
    (GDI, "APC", "CnC_GDI_APC", "v_gdi_apc", 500),
    (GDI, "MRLS", "CnC_GDI_MRLS", "v_gdi_mrls", 450),
    (GDI, "Medium Tank", "CnC_GDI_Medium_Tank", "v_gdi_medtnk", 800),
    (GDI, "Mammoth Tank", "CnC_GDI_Mammoth_Tank", "v_gdi_mammth", 1500),
    (NOD, "Buggy", "CnC_Nod_Buggy", "v_nod_buggy", 300),
    (NOD, "APC", "CnC_Nod_APC", "v_nod_apc", 500),
    (NOD, "Mobile Artillery", "CnC_Nod_Mobile_Artillery", "v_nod_artlry", 450),
    (NOD, "Light Tank", "CnC_Nod_Light_Tank", "v_nod_ltank", 600),
    (NOD, "Flame Tank", "CnC_Nod_Flame_Tank", "v_nod_flame", 800),
    (NOD, "Stealth Tank", "CnC_Nod_Stealth_Tank", "v_nod_stlth", 900),
    (GDI, "Harvester", "CnC_GDI_Harvester", "v_gdi_hrvstr", 0),
    (NOD, "Harvester", "CnC_Nod_Harvester", "v_nod_hrvstr", 0),
)
# team, name, prefix in the level, definition, letters of its announcements
BUILDINGS = (
    (GDI, "Advanced Guard Tower", "mgagd", "mp_GDI_Advanced_Guard_Tower", "gat"),
    (GDI, "Barracks", "mgbar", "mp_GDI_Barracks", "gib"),
    (GDI, "Power Plant", "mgpwr", "mp_GDI_Power_Plant", "gpp"),
    (GDI, "Tiberium Refinery", "mgref", "mp_GDI_Refinery", "gtr"),
    (GDI, "Weapons Factory", "mgwep", "mp_GDI_War_Factory", "gwf"),
    (NOD, "Obelisk of Light", "mnobl", "mp_Nod_Obelisk", "nol"),
    (NOD, "Hand of Nod", "mnhnd", "mp_Hand_of_Nod", "nhn"),
    (NOD, "Power Plant", "mnpwr", "mp_Nod_Power_Plant", "npp"),
    (NOD, "Tiberium Refinery", "mnref", "mp_Nod_Refinery", "ntr"),
    (NOD, "Airstrip", "mnatr", "mp_Nod_Airstrip", "naf"),
)
# the number of a sound is its place: these, then fire and reload of every weapon, then 4 for every building (sys/ren_game.h)
SOUNDS = ("explodelarge10", "explodemedium4", "death01", "death02", "death03", "stpsnowr1", "stpsnowr2", "stpsnowr3", "stpmtlr1", "stpmtlr2",
          "ricosand1", "ricohm1", "ricoflsh1", "gun_click", "c4plant1", "beep", "powerup_ammo", "door_2s_heavy1", "obelpowr", "pplant_powerdown",
          "interface_mouseclick", "interface_escape", "gamestart", "gameover", "spawn", "repair_damage", "w_lite_loop")


class Rules:
    def __init__(self, files):
        self.files = files
        self.by_id, self.by_name = {}, {}
        for group in persist.read(files.read("objects.ddb")):
            for chunk in group.parts:
                for c in chunk.parts:
                    for x in c.all(0x100):
                        if x.get(1) and len(x.get(1)) == 4:
                            if x.get(3, "s"):
                                self.by_id[x.get(1, "i")] = c
                                self.by_name.setdefault(x.get(3, "s").lower(), c)
                            else:           # how things move: without a name
                                self.by_id.setdefault(x.get(1, "i"), c)
                            break
        self.sounds = list(SOUNDS)
        self.armour = files.read("armor.ini").decode("latin-1")

    def number(self, name):
        c = self.by_name[name]
        return next(x.get(1, "i") for x in c.all(0x100) if len(x.get(1) or b"") == 4)

    def leaf(self, c, kind):
        return next(x for x in c.leaves() if x.kind == kind)

    def values(self, c):
        return c.parts[1].parts[1]

    def wave(self, number):
        c = self.by_id.get(number)
        for x in c.leaves() if c is not None else ():
            for _, raw in x.records or ():
                m = re.search(rb"([\w &.-]+)\.wav", raw, re.I)
                if m:
                    return m.group(1).decode().lower()
        return None

    def sound(self, name):
        if not name:
            return -1
        if name not in self.sounds:
            self.sounds.append(name)
        return self.sounds.index(name)

    def physics(self, c):
        for x in c.leaves():
            for _, raw in x.records or ():
                d = self.by_id.get(struct.unpack("<i", raw)[0]) if len(raw) == 4 else None
                if d is not None and any(y.kind == drive.SPRINGS for y in d.leaves()):
                    return d

    def scale(self, armour):
        body = re.search(rf"\[Scale_{armour}\](.*?)(\n\[|$)", self.armour, re.S | re.I).group(1)
        v = {k.strip().lower(): float(x) for k, x in re.findall(r"^\s*(\w+)\s*=\s*([\d.]+)", body, re.M)}
        return [v.get(w.lower(), 1.0) for w in WARHEADS]

    def vehicle(self, figures, model, row, weapon, second):
        """name[20], s16: team price weapon second model[3] turret barrel muzzle[2] muzzle2[2] wheels wheel[8] tracked skin shield sounds[3] anim seats,
        float: health armour turning low high speed push turn worth kill rest radius bend squish centre[3] half[3]"""
        team, name, definition, stem, price = row
        c = self.by_name[definition.lower()]
        life, gun, own = self.leaf(c, 0x6F90F7), self.leaf(c, 0x18EA33A6), self.leaf(c, 0x377DCE29)
        f = figures.file(stem)
        tree = f.trees[stem]
        bones = [p[0].upper() for p in tree.pivots]
        bone = lambda n: bones.index(n) if n in bones else -1
        wheels = [i for i, n in enumerate(bones) if n.startswith("WHEELC")]
        contact = [i for i, n in enumerate(bones) if n.startswith("WHEELP")]
        box = f.boxes[stem + ".worldbox"]
        details = [model(stem + ".w3d", d) for d in range(3)]
        anim = -1
        if f.anims:
            if stem not in figures.anims:
                figures.anim(stem)
            anim = figures.anims[stem]
        sounds = [self.sound(self.wave(own.get(n, "i"))) for n in (23, 24, 25)]
        wheel = (wheels + [-1] * 8)[:8]
        muzzle = [bone("MUZZLEA0"), bone("MUZZLEA1")]
        muzzle2 = [bone("MUZZLEB0"), bone("MUZZLEB1")]
        speed, seconds, turn, bend = drive.Machine(self.files, self.physics(c), tree, box).figures()
        rest = -min(tree.pivots[i][2][2] for i in contact)
        radius = max(tree.pivots[i][2][2] for i in wheels)
        return struct.pack("<20s30h20f", name.encode(), team, price, weapon, second, *details, bone("TURRET"), bone("BARREL"), *muzzle, *muzzle2, len(wheels), *wheel,
                           own.get(1, "i"), VEHICLE_ARMOUR[life.get(2, "i")], VEHICLE_ARMOUR[life.get(5, "i")], *sounds, anim, own.get(32, "i"),
                           life.get(0, "f"), life.get(3, "f"), gun.get(4, "f"), gun.get(2, "f"), gun.get(3, "f"), speed, speed / seconds, turn, life.get(6, "f"), life.get(7, "f"), rest, radius, bend, own.get(29, "f"),
                           *box.center, *box.extent)

    def write(self, figures, tables, look, info, level_boxes, mct, spawns, doors, works):
        def model(path, detail=0):
            stem = re.sub(r"\.w3d$", "", (path or "").split("\\")[-1], flags=re.I).lower()
            if not stem or stem + ".w3d" not in self.files:
                return -1
            title = stem + (f"@{detail}" if detail else "")
            return figures.models[title] if title in figures.models else figures.model(stem, detail, title)

        def anim(name):
            if name + ".w3d" not in self.files:
                return -1
            if name not in figures.anims:
                figures.anim(name)
            return figures.anims[name]

        guns, second = [], []
        for _, name, definition, *_ in VEHICLES:
            c = self.leaf(self.by_name[definition.lower()], 0x18EA33A6)
            for number, list_ in ((11, guns), (14, second)):
                if c.get(number, "i"):
                    w = self.by_id[c.get(number, "i")]
                    title = next(x.get(3, "s") for x in w.all(0x100) if x.get(1)) or "Weapon_" + name
                    list_.append((title, w))
        weapons = [(name, self.by_name[name.lower()]) for name in WEAPONS] + guns + second
        rows = b""
        for number, (name, w) in enumerate(weapons):
            w = self.values(w)
            a = self.values(self.by_id[w.get(27, "i")])
            carried = number < CARRIED
            stem = (w.get(22, "s") or "x_none.w3d").split("\\")[-1][5:].rsplit(".", 1)[0].lower()
            states = ("idle", "fire", "relod", "enter")
            bang = self.by_id.get(a.get(24, "i"))
            bang = self.leaf(bang, 0x33C0355) if bang is not None else None
            fire = self.sound(SILENT.get(name) or self.wave(a.get(62, "i")))
            reload_ = self.sound(self.wave(w.get(26, "i")))
            f = lambda x, number: x.get(number, "f") or 0.0
            n = lambda x, number: x.get(number, "i") or 0
            offset = struct.unpack("<3f", w.get(23)) if w.get(23) else (0, 0, 0)
            icon = look.texture(w.get(39, "s").split("\\")[-1], largest=128) if carried and w.get(39, "s") else 0xFFFF
            icon_uv = struct.unpack("<4f", w.get(40)) if w.get(40) and len(w.get(40)) == 16 else (0, 0, 0, 0)
            if icon != 0xFFFF:
                look.material(icon, 2)
            rows += struct.pack("<20s2h8h4h2h", re.sub(r"^(cnc_)?weapon_|_player$", "", name, flags=re.I).encode()[:19],
                                model(w.get(2, "s"), 1) if carried else -1, model(w.get(22, "s")) if carried else -1,
                                *[anim(f"f_ha_{stem}_{s}") if carried else -1 for s in states], *[anim(f"f_ga_{stem}_{s}") if carried else -1 for s in states],
                                n(w, 1), n(w, 29), n(w, 35), n(a, 3), fire, reload_)
            rows += struct.pack("<9f", f(w, 9), f(a, 48), f(a, 4), f(a, 5), f(a, 6), f(a, 7), f(a, 10), n(a, 11), f(a, 35))
            rows += struct.pack("<3fi", *((f(bang, 3), f(bang, 4), f(a, 18), n(bang, 5)) if bang is not None else (0, 0, 0, 0)))
            rows += struct.pack("<3f4fHh", *offset, *icon_uv, icon, model(a.get(2, "s")) if f(a, 6) < 120 and (carried or number >= len(WEAPONS)) or "Missile" in name else -1)
        # what is left of a vehicle: the explosion of the definition
        bang = self.leaf(self.by_name["explosion_gdi_medium_tank"], 0x33C0355)
        rows += struct.pack("<20s2h8h4h2h9f", b"Explosion", *[-1] * 10, 0, 0, 0, 0, self.sound("vehicle_explo_med1"), -1, 0, 1, 0, 1, 1, 0, 0, 1, 0)
        rows += struct.pack("<3fi3f4fHh", bang.get(3, "f"), bang.get(4, "f"), 0, bang.get(5, "i"), *[0] * 7, 0xFFFF, -1)
        tables.add("WEAP", rows)
        tables.add("RIDE", b"".join(self.vehicle(figures, model, v, len(WEAPONS) + i if i < len(guns) else -1,
                                                 len(WEAPONS) + len(guns) if v[1] == "Mammoth Tank" else -1) for i, v in enumerate(VEHICLES)))
        tables.add("WORK", b"".join(struct.pack("<4f", *p, a) for p, a in works))

        rows = b""
        for team, name, definition, look_, weapon, price in SOLDIERS:
            c = self.by_name[definition.lower()]
            life = self.leaf(c, 0x6F90F7)
            hands = "f_hm_gdi" if team == GDI else "f_hm_nod"
            speed = next(x.get(2, "f") for x in c.leaves() if x.kind == 0x363D5EE9 and x.get(1) and x.get(2) and x.get(10))
            rows += struct.pack("<20s8h3f", name.encode(), team, weapon, price, model(hands), *[model(look_, d) for d in range(4)], life.get(0, "f"), life.get(3, "f"), speed)
        tables.add("SOLD", rows)

        # hold style, legs: number of the animation
        rows = []
        for style in (0, 2, 3, 5):
            rows += [anim(f"h_a_{HOLD[style]}{legs}") for legs in LEGS]
        rows += [anim(d) for d in DEATHS]
        tables.add("MOVE", np.array(rows, "<i2"))

        rows = b""
        for i, (team, name, prefix, definition, letters) in enumerate(BUILDINGS):
            life = self.leaf(self.by_name[definition.lower()], 0x6F90F7)
            low, high = level_boxes[i + 1]
            speech = [self.sound(f"m00b{letters}_{what}000{n}i1eva{side}_snd") for what in ("tdfe", "kill") for n, side in
                      ((1, "gn"[team]), (2, "ng"[team]))]
            rows += struct.pack("<24s6h10f", name.encode(), team, 0, *speech, life.get(0, "f"), *mct[i + 1], *low, *high)
        tables.add("BLDG", rows)
        tables.add("SPWN", b"".join(struct.pack("<4fi", *p, yaw, team) for team, p, yaw in spawns))
        tables.add("ARMR", np.array([self.scale(a) for a in ARMOURS], "<f4"))
        tables.add("INFO", np.array(info, "<f4"))
        rows = b""
        for stem, place in doors:
            m = model(stem)
            f = figures.file(stem)
            if m < 0 or not f.anims:
                continue
            if stem not in figures.anims:
                figures.anim(stem)
            rows += struct.pack("<2h12f", m, figures.anims[stem], *place.reshape(-1))
        tables.add("DOOR", rows)
        return self.sounds
