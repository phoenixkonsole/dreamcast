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


def choice(name, text, y, cvar, values, strings=False):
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
		rect 120 {y} 400 26
		font 2
		textscale 1
		textalign ITEM_ALIGN_RIGHT
		textalignx 185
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


PLAYERS = [("1", "1"), ("2", "2"), ("3", "3"), ("4", "4")]
MODES = [("Together", "0"), ("Against each other", "1")]
SKILL = [("Padawan", "0"), ("Jedi", "1"), ("Jedi Knight", "2"), ("Jedi Master", "3")]


def files(game):
    """name in the pack -> text"""
    ja = game == "ja"
    rows = [choice("players", "Players:", 0, "jk_players", PLAYERS), choice("mode", "Mode:", 0, "jk_versus", MODES)]
    main = [picture("gfx/menus/main_background" if ja else "gfx/menus/menu1", 0, 0, 640, 480)]
    main.append(picture("gfx/menus/jediacademy", 107, 8, 428, 112) if ja else picture("gfx/menus/menu4", 85, 12, 470, 93))
    if not ja:
        main.append(label("Jedi Outcast", 120, 1.6))
    y = 190
    main.append(panel(100, y - 16, 440, 230 if ja else 200))
    main.append(button("start", "Start", y, 'exec "jk_start"'))
    y += 38
    main.append(choice("players", "Players:", y, "jk_players", PLAYERS))
    y += 34
    main.append(choice("mode", "Mode:", y, "jk_versus", MODES))
    y += 34
    if ja:
        main.append(choice("level", "Level:", y, "jk_map", [("Tatooine", "t1_sour"), ("Rift", "t3_rift")], True))
        y += 34
    main.append(choice("skill", "Difficulty:", y, "g_spskill", SKILL))
    main.append(label("Data of the PC demo, (c) LucasArts / Raven Software", 440, .6, ".6 .6 .7 1"))
    ingame = [
        panel(150, 120, 340, 230), label("Pause", 136, 1.2),
        button("resume", "Continue", 190, "close ingameMainMenu ; uiScript closeingame"),
        button("again", "Start the level again", 230, 'close ingameMainMenu ; uiScript closeingame ; exec "jk_start"'),
        button("leave", "Leave the game", 270, 'close ingameMainMenu ; uiScript closeingame ; exec "jk_leave"'),
    ]
    failed = [
        panel(150, 120, 340, 230), label("Mission failed", 136, 1.2, "1 .2 .1 1"),
        button("again", "Try again", 210, 'close missionfailed_menu ; uiScript closeingame ; exec "jk_start"'),
        button("leave", "Leave the game", 250, 'close missionfailed_menu ; uiScript closeingame ; exec "jk_leave"'),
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
    load = ["ui/jk_error.menu"] + (["ui/loadscreen.menu"] if ja else [])

    def listing(names):
        return "{\n" + "".join(f'	loadMenu {{ "{n}" }}\n' for n in names) + "}\n"
    if ja:
        out["ui/menus.txt"] = listing(["ui/jk_main.menu"] + load)
        out["ui/ingame.txt"] = listing(["ui/jk_ingame.menu", "ui/jk_failed.menu"] + load)
    else:
        out["ui/menus.txt"] = listing(["ui/jk_main.menu", "ui/jk_ingame.menu", "ui/jk_failed.menu"] + load)
    return out


KEEP = ("ui/hud.menu", "ui/loadscreen.menu", "ui/jahud.txt", "ui/jk2hud.txt")
