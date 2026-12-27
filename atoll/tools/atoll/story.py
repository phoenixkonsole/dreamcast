"""Names of the kinds of nodes and of their ports, the same here and in src/story.c. (c) 2026 Pascal Papara. GPL v3."""
KINDS = """? ai:? entity:? start logic:any logic:all logic:once logic:gate logic:blocker logic:indexer logic:multiplexer logic:demultiplexer logic:randomselect
time:delay time:randomdelay time:timer time:timeofday mission:setgametoken mission:checkgametoken mission:gametoken mission:endlevelnew
math:equal math:less math:setnumber math:toboolean math:counter math:add math:mul math:div math:random interpol:float
vec3:subvec3 vec3:magnitudevec3 vec3:fromvec3 entity:entityid entity:entitypos entity:getpos entity:beamentity entity:entitiesinrange game:localplayer
entity:areatrigger entity:proximitytrigger entity:grunt entity:missionobjective entity:particleeffect entity:destroyableobject entity:interactiveentity entity:aireinforcementspot
entity:spawnpoint entity:scout entity:asian_ltv entity:us_smallboat entity:asian_helicopter entity:animobject entity:volumeobject
ai:aiexecute ai:aigotospeedstance ai:aifollowpathspeedstance ai:aiweapondraw ai:aistance ai:autodisable ai:aigroupalertness ai:aishootat ai:ailookat ai:aisignal ai:aiignore
ai:perceptionscale ai:aifollow ai:aimergegroups ai:aiuseobject ai:aianim
vehicle:enter vehicle:unload vehicle:vehiclepassenger vehicle:vehicledamage weapon:fireweapon
dialog:playdialog hud:overlaymsg hud:showhudmessage hud:progressbar hud:hudcontrol system:savegame crysisfx:screenfader camera:viewshake
animations:playsequence sound:playsoundevent inventory:additem inventory:addequippack inventory:removeallitems nanosuit:modecontrol nanosuit:nanosuit nanosuit:nanosuitget
game:actorsensor game:damageactor game:difficultylevel movement:moveentityto movement:rotateentityto string:compare string:setstring crysis:explosioninfo physics:actionimpulse
inventory:storeplayerinventory sound:sfxvolume sound:musicvolume
entity:musicthemeselector entity:musicmoodselector entity:musicplaypattern entity:musicendtheme entity:musiclogictrigger sound:musiclogiccontrol hud:nightvision weapon:accessorychanged
image:filterblur image:filterradialblur image:depthoffield image:filtergrain image:alieninterference image:raindrops image:effectcondensation image:effectfrost image:colorcorrection hud:interferenceeffect hud:radarcontrol hud:radarjammer ai:aiformation""".split()
PORTS = """? in out in1 in2 in3 in4 in5 in6 output input input1 input2 input3 input4 input5 input6 reset open close closed out1 out2 out3 out4 out5 out6 outmin outmax outmaxx outrounded
port0 port1 port2 port3 port4 port5 port6 index delay mindelay maxdelay period min max paused trigger token value true false checkvalue outvalue a b set count start stop startvalue endvalue time done
show hide text timeout enter leave enable disable enabled kill dead spawn sink succeed cancel pos stopdistance run stance speed groupid orange red alertness entityid id entity1 entity2 range
fwddir rotate rotation position beam vec3 vector length x y z activate completed failed deactivate silentactivate silentdeactivate explode hit used usable enableusable disableusable turnedon turnedoff
destroyed progress setprogress called toid leaderid objectid targetid targetpos direction on off ignore hostile vehicleid seatnumber actorin actorout startfire stopfire firestarted
play startline curline donefoa started aborted actor1 actor2 actor3 fadein fadeout fadedout fadecolor fadetime playtrigger stoptrigger add ammo item cloak strength defense energy setdefect repair remove
entervehicle exitvehicle itempickedup grabbed damage easy normal hard destination donetrigger compare save success get curtime setspeed duration passthrough opened loops maxalertness generate
minimum maximum block bstartininteractive ingame ineditor radius impulse settheme endtheme setmood playpattern startfade targetvalue deactivated accessoryadded once addteammate removeteammate addtoradar bootseq breakseq""".split()


# those of the effects have long names
IMAGE = {"filterblurring_amount": "value", "filterradialblurring_amount": "value", "filterradialblurring_screenposx": "x", "filterradialblurring_screenposy": "y", "filterradialblurring_radius": "radius", "dof_user_active": "on",
         "dof_user_focusdistance": "a", "dof_user_focusrange": "b", "dof_user_bluramount": "value", "filtergrain_amount": "value", "alieninterference_amount": "value", "raindrops_amount": "value", "raindrops_size": "a",
         "screencondensation_amount": "value", "screencondensation_centeramount": "a", "screenfrost_amount": "value", "screenfrost_centeramount": "a", "global_user_colorc": "x", "global_user_colorm": "y", "global_user_colory": "z",
         "global_user_colork": "radius", "global_user_brightness": "a", "global_user_contrast": "b", "global_user_saturation": "value", "distortion": "a", "displacement": "b", "alpha": "value", "decay": "duration", "alieninterferencestrength": "value", "alieninterference": "on"}


def port(name, kind):
    name = name.lower()
    return IMAGE.get(name, name) if kind.startswith(("image:", "hud:")) else name


def header() -> str:
    def name(s):
        return s.replace("?", "NONE").replace(":", "_").upper()
    return ("/* made by tools/atoll/story.py, do not change here */\nenum { " + ", ".join("S_" + name(k) for k in KINDS) + ", S_KINDS };\nenum { "
            + ", ".join("I_" + name(p) for p in PORTS) + ", I_PORTS };\n")
