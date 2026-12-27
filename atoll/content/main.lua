-- Atoll Nord: a small piece of the mission as a script. (c) 2026 Pascal Papara, GPL v3
Atoll.on("token", function(name, value)
	if name == "atoll.last" and value == "1" then
		Atoll.message("Last mast. They will not let it go easily.", "Der letzte Mast. Sie geben ihn nicht kampflos her.", 5)
		Script.SetTimer(6000, function() Atoll.wake(-1) end)
	end
end)
local seen = {}
Atoll.on("tool", function(name)
	if not seen[name] then
		seen[name] = true
		local hint = {
			["Riveter"] = { "Riveter: strong up close", "Nieter: stark auf kurze Distanz" },
			["Line thrower"] = { "Line thrower: one shot, one machine", "Leinenwerfer: ein Schuss, eine Maschine" },
		}
		if hint[name] then Atoll.message(hint[name][1], hint[name][2], 3) end
	end
end)
