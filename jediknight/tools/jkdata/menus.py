"""The menus of the Dreamcast version. Those of the games need 4 MB of memory and a mouse.
GPL-2.0-or-later."""

GLOBAL = """
	assetGlobalDef
	{
		smallFont "ergoec" 18
		mediumFont "ergoec" 18
		bigFont "anewhope" 20
		cursor "cursor"
		itemFocusSound "sound/interface/menuroam.wav"
		fadeClamp 1.0
		fadeCycle 1
		fadeAmount 0.1
		focuscolor 1 1 1 1
		shadowColor 0.1 0.1 0.1 0.25
	}
"""


def picture(shader, x, y, w, h):
    return f"""	itemDef
	{{
		name picture
		group none
		style WINDOW_STYLE_SHADER
		rect {x} {y} {w} {h}
		background "{shader}"
		forecolor 1 1 1 1
		visible 1
		decoration
	}}
"""


def panel(x, y, w, h):
    return f"""	itemDef
	{{
		name panel
		group none
		style WINDOW_STYLE_FILLED
		rect {x} {y} {w} {h}
		backcolor .015 .015 .15 .7
		visible 1
		decoration
	}}
"""


def label(text, y, scale=1.0, color="1 .682 0 1", cvar=None):
    what = f'type ITEM_TYPE_TEXT cvar "{cvar}" autowrapped' if cvar else f'text "{text}"'
    x, w, align = (120, 400, 200) if cvar else (0, 640, 320)
    return f"""	itemDef
	{{
		name label
		group none
		{what}
		style WINDOW_STYLE_EMPTY
		rect {x} {y} {w} 26
		font 2
		textscale {scale}
		textalign ITEM_ALIGN_CENTER
		textalignx {align}
		textaligny 0
		forecolor {color}
		visible 1
		decoration
	}}
"""


def text(words, x, y, scale, color):
    """on the left, without a choice"""
    return f"""	itemDef
	{{
		name text
		group none
		text "{words}"
		style WINDOW_STYLE_EMPTY
		rect {x} {y} 280 20
		font 2
		textscale {scale}
		textalign ITEM_ALIGN_LEFT
		textalignx 0
		textaligny 0
		forecolor {color}
		visible 1
		decoration
	}}
"""


def button(name, text, y, action):
    return f"""	itemDef
	{{
		name {name}
		group buttons
		style WINDOW_STYLE_EMPTY
		type ITEM_TYPE_BUTTON
		text "{text}"
		rect 120 {y} 400 26
		font 2
		textscale 1
		textalign ITEM_ALIGN_CENTER
		textalignx 200
		textaligny 0
		forecolor 1 .682 0 1
		visible 1
		action
		{{
			play "sound/interface/button1.wav" ;
			{action}
		}}
	}}
"""


def choice(name, text, y, cvar, values, strings=False, wide=0):
    kind = "cvarStrList" if strings else "cvarFloatList"
    items = " ".join(f'"{n}" {chr(34) + v + chr(34) if strings else v}' for n, v in values)
    return f"""	itemDef
	{{
		name {name}
		group buttons
		style WINDOW_STYLE_EMPTY
		type ITEM_TYPE_MULTI
		text "{text}"
		cvar "{cvar}"
		{kind} {{ {items} }}
		rect {120 - wide} {y} {400 + 2 * wide} 26
		font 2
		textscale 1
		textalign ITEM_ALIGN_RIGHT
		textalignx {185 + 2 * wide}
		textaligny 0
		forecolor 1 .682 0 1
		visible 1
		action
		{{
			play "sound/interface/button1.wav"
		}}
	}}
"""


def menu(name, items, first=None, full=False, esc="", opened="", extra=""):
    focus = f"setfocus {first}" if first else ""
    return f"""{{{GLOBAL}
	menuDef
	{{
		name "{name}"
		fullScreen {int(full)}
		visible 0
		rect 0 0 640 480
		focusColor 1 1 1 1
		{extra}
		onOpen
		{{
			{opened}
			{focus}
		}}
		onESC
		{{
			{esc}
		}}
{"".join(items)}	}}
}}
"""


def background(ja):
    if ja:
        return [picture("gfx/menus/main_background", 0, 0, 640, 480), picture("gfx/menus/jediacademy", 107, 8, 428, 112)]
    return [picture("gfx/menus/menu1", 0, 0, 640, 480), picture("gfx/menus/menu4", 85, 12, 470, 93)]


def slots(name, title, command, before, inside, behind=()):
    """three places on the memory card (jediknight/sys/jk_save.cpp); before: the menu this one is opened from"""
    close = f"close {name}" + (" ; uiScript closeingame" if inside else "")
    items = [*behind, panel(110, 120, 420, 296), label(title, 132, 1.2)]
    for i in (1, 2, 3):
        y = 118 + 54 * i
        items.append(button(f"slot{i}", f"Slot {i}", y, f'{close} ; exec "{command} slot{i}"' if inside else f'exec "{command} slot{i}"'))
        items.append(label("", y + 24, .7, ".8 .8 .9 1", f"jk_slot{i}"))
    items.append(button("back", "Back", 340, f"close {name} ; open {before}"))
    items.append(label("", 376, .7, "1 .4 .3 1", "jk_saveText"))
    return menu(name, items, "slot1", bool(behind), f"close {name} ; open {before}", 'exec "jk_slots"', "ignoreescape 1")


KEYS = (
    (("Stick", "look around"), ("D-Pad", "walk"), ("R", "attack"), ("B", "second attack"), ("A", "jump"),
     ("X", "use"), ("Y", "use the Force"), ("Start", "menu")),
    (("L", "next weapon"), ("L + A", "crouch"), ("L + B", "saber style"), ("L + X", "bacta"), ("L + R", "Force push"),
     ("L + left/right", "choose Force"), ("L + up", "use item"), ("L + down", "next item")),
)
SPEEDS = [("Slow", ".6"), ("Normal", "1"), ("Fast", "1.4"), ("Very fast", "2")]


def controls(name, before, behind=()):
    """what the buttons do (jediknight/sys/jk_pad.cpp) and how the stick looks around"""
    items = [*behind, panel(24, 40, 592, 400), label("Controls", 48, 1.1)]
    for column, x, wide in ((KEYS[0], 44, 72), (KEYS[1], 312, 136)):
        for i, (key, what) in enumerate(column):
            items.append(text(key, x, 84 + 22 * i, .62, ".85 .88 1 1"))
            items.append(text(what, x + wide, 84 + 22 * i, .62, "1 .682 0 1"))
    items.append(label("X or Start: skip a scene     L + Start: player 2 comes to player 1", 264, .58, ".85 .88 1 1"))
    for n in (1, 2):
        y = 236 + 56 * n
        items.append(choice(f"look{n}", f"Player {n}, up and down:", y, f"jk_invert{n}", [("Normal", "0"), ("Inverted", "1")], wide=60))
        items.append(choice(f"speed{n}", f"Player {n}, look speed:", y + 28, f"jk_lookspeed{n}", SPEEDS, wide=60))
    items.append(button("back", "Back", 408, f"close {name} ; open {before}"))
    return menu(name, items, "look1", bool(behind), f"close {name} ; open {before}", "", "ignoreescape 1")       # else B leaves all menus


PLAYERS = [("1", "1"), ("2", "2")]
MODES = [("Together", "0"), ("Against each other", "1")]
SKILL = [("Padawan", "0"), ("Jedi", "1"), ("Jedi Knight", "2"), ("Jedi Master", "3")]


def files(game):
    """name in the pack -> text"""
    ja = game == "ja"
    rows = [choice("players", "Players:", 0, "jk_players", PLAYERS), choice("mode", "Mode:", 0, "jk_versus", MODES)]
    main = background(ja)
    if not ja:
        main.append(label("Jedi Outcast", 120, 1.6))
    y = 174
    main.append(panel(100, y - 10, 440, 266 if ja else 236))
    main.append(button("start", "Start", y, 'exec "jk_start"'))
    y += 30
    main.append(button("load", "Load a saved game", y, "close mainMenu ; open jk_loadmain"))
    y += 30
    main.append(button("controls", "Controls", y, "close mainMenu ; open jk_controlsmain"))
    y += 32
    main.append(choice("players", "Players:", y, "jk_players", PLAYERS))
    y += 30
    main.append(choice("mode", "Mode:", y, "jk_versus", MODES))
    y += 30
    if ja:
        main.append(choice("level", "Level:", y, "jk_map", [("Tatooine", "t1_sour"), ("Rift", "t3_rift")], True))
        y += 30
    main.append(choice("skill", "Difficulty:", y, "g_spskill", SKILL))
    main.append(label("A: choose    left / right: change    B: back    Start: play", y + 34, .6, ".85 .88 1 1"))
    main.append(label("Dreamcast Port by Pascal Papara", 416, .8, ".85 .88 1 1"))
    main.append(label("Data of the PC demo, (c) LucasArts / Raven Software", 440, .6, ".6 .6 .7 1"))
    ingame = [
        panel(110, 104, 420, 280), label("Pause", 120, 1.2),
        button("resume", "Continue", 162, "close ingameMainMenu ; uiScript closeingame"),
        button("save", "Save", 196, "close ingameMainMenu ; open jk_save"),
        button("load", "Load", 230, "close ingameMainMenu ; open jk_load"),
        button("controls", "Controls", 264, "close ingameMainMenu ; open jk_controls"),
        button("again", "Start the level again", 298, 'close ingameMainMenu ; uiScript closeingame ; exec "jk_start"'),
        button("leave", "Leave the game", 332, 'close ingameMainMenu ; uiScript closeingame ; exec "jk_leave"'),
    ]
    failed = [
        panel(110, 120, 420, 230), label("Mission failed", 136, 1.2, "1 .2 .1 1"),
        button("again", "Try again", 190, 'close missionfailed_menu ; uiScript closeingame ; exec "load *respawn"'),
        button("load", "Load a saved game", 230, "close missionfailed_menu ; open jk_loadfailed"),
        button("leave", "Leave the game", 270, 'close missionfailed_menu ; uiScript closeingame ; exec "jk_leave"'),
    ]
    error = [
        panel(110, 100, 420, 260), label("Error", 116, 1.2), label("", 160, .8, "1 1 1 1", "com_errorMessage"),
        button("okay", "OK", 320, "close error_popmenu ; open mainMenu"),
    ]
    out = {
        "ui/jk_main.menu": menu("mainMenu", main, "start", True),
        "ui/jk_error.menu": menu("error_popmenu", error, "okay", False, "close error_popmenu ; open mainMenu", "", "popup"),
        "ui/jk_ingame.menu": menu("ingameMainMenu", ingame, "resume", False, "close ingameMainMenu ; uiScript closeingame"),
        "ui/jk_failed.menu": menu("missionfailed_menu", failed, "again", False, "", 'setcvar ui_missionfailed "0"', "ignoreescape 1"),
    }
    out["ui/jk_loadmain.menu"] = slots("jk_loadmain", "Load a saved game", "load", "mainMenu", False, background(ja))
    out["ui/jk_save.menu"] = slots("jk_save", "Save", "save", "ingameMainMenu", True)
    out["ui/jk_load.menu"] = slots("jk_load", "Load", "load", "ingameMainMenu", True)
    out["ui/jk_loadfailed.menu"] = slots("jk_loadfailed", "Load", "load", "missionfailed_menu", True)
    out["ui/jk_controlsmain.menu"] = controls("jk_controlsmain", "mainMenu", background(ja)[:1])
    out["ui/jk_controls.menu"] = controls("jk_controls", "ingameMainMenu")
    inside = [f"ui/jk_{n}.menu" for n in ("ingame", "controls", "failed", "save", "load", "loadfailed")]
    first = ["ui/jk_main.menu", "ui/jk_loadmain.menu", "ui/jk_controlsmain.menu"]
    load = ["ui/jk_error.menu"] + (["ui/loadscreen.menu"] if ja else [])

    def listing(names):
        return "{\n" + "".join(f'	loadMenu {{ "{n}" }}\n' for n in names) + "}\n"
    if ja:
        out["ui/menus.txt"] = listing(first + load)
        out["ui/ingame.txt"] = listing(inside + load)
    else:
        out["ui/menus.txt"] = listing(first + inside + load)
    return out


KEEP = ("ui/hud.menu", "ui/loadscreen.menu", "ui/jahud.txt", "ui/jk2hud.txt")
