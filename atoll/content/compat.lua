-- What entity scripts of CryEngine 2 find around them, as far as this game has it. (c) 2026 Pascal Papara, GPL v3
-- Anything else answers to every call with nothing, so that a script can go on. Atoll.missing counts what was asked for in vain.
local handlers, timers, now = {}, {}, 0
Atoll.missing = {}
function Atoll.on(event, f) handlers[event] = handlers[event] or {}; table.insert(handlers[event], f) end
local function guarded(what, f, ...)
	local ok, err = pcall(f, ...)
	if not ok then Atoll.log(what .. ": " .. tostring(err)) end
	return ok, err
end
local silent
silent = function(name)
	return setmetatable({}, {
		__index = function(t, k)
			local full = name .. "." .. tostring(k)
			local f = function() Atoll.missing[full] = (Atoll.missing[full] or 0) + 1 end
			rawset(t, k, f)
			return f
		end })
end
local loaded = {}
local function run(path)
	path = string.lower(string.gsub(path, "\\", "/"))
	if loaded[path] then return true end
	loaded[path] = true
	local f, err = Atoll.load(path)
	if not f then Atoll.log(tostring(err)); return false end
	return (guarded(path, f))
end
Script = setmetatable({
	ReloadScript = run, LoadScript = run,
	ReloadScripts = function() end,
	SetTimer = function(ms, f, a) timers[#timers + 1] = { now + (tonumber(ms) or 0) / 1000, f, a }; return timers[#timers] end,
	KillTimer = function(id) for i, t in ipairs(timers) do if t == id then table.remove(timers, i); return end end end,
}, { __index = silent("Script") })
System = setmetatable({
	Log = function(s) Atoll.log(tostring(s)) end, LogToConsole = function(s) Atoll.log(tostring(s)) end, Warning = function(s) Atoll.log(tostring(s)) end, Error = function(s) Atoll.log(tostring(s)) end,
	GetCurrTime = function() return now end, GetFrameTime = function() return Atoll.dt or 0 end, IsEditor = function() return false end, IsMultiplayer = function() return false end,
	GetTerrainElevation = function(p) return Atoll.ground(p.x, p.y) end, GetCVar = function() return 0 end,
}, { __index = silent("System") })
for _, name in ipairs { "AI", "Sound", "Physics", "Particle", "Game", "HUD", "CryAction", "Movie", "Net", "BasicAI" , "MusicLogic", "Item", "ActionMapManager", "UI", "Vehicle" } do
	if rawget(_G, name) == nil then _G[name] = silent(name) end
end
function LogWarning() end
Log, LogError = LogWarning, LogWarning

local entities, last = {}, 0
local Entity = {}
function Entity:GetName() return self.__name end
function Entity:GetPos() return { x = self.__pos.x, y = self.__pos.y, z = self.__pos.z } end
Entity.GetWorldPos = Entity.GetPos
function Entity:SetPos(p) self.__pos = { x = p.x, y = p.y, z = p.z } end
function Entity:GetDistance() local x, y = Atoll.player(); return math.sqrt((self.__pos.x - x) ^ 2 + (self.__pos.y - y) ^ 2) end
function Entity:Activate(on) self.__active = on == 1 or on == true end
function Entity:IsActive() return self.__active end
function Entity:Hide(h) self.__hidden = h == 1 or h == true end
function Entity:IsHidden() return self.__hidden end
function Entity:SetTimer(id, ms) Script.SetTimer(ms, function() if not self.__gone then Atoll.send(self, "OnTimer", id, ms) end end) end
function Entity:GotoState(s)
	if self.__state == s then return end
	Atoll.send(self, "OnEndState"); self.__state = s; Atoll.send(self, "OnBeginState")
end
function Entity:GetState() return self.__state or "" end
function Entity:IsInState(s) return self.__state == s and 1 or 0 end
function Entity:ActivateOutput(port, value) Atoll.output(self.__name, port, value) end
function Entity:DeleteThis() self.__gone = true end
local other = silent("entity")
local function copy(t, seen)
	if type(t) ~= "table" then return t end
	seen = seen or {}
	if seen[t] then return seen[t] end
	local n = {}; seen[t] = n
	for k, v in pairs(t) do n[copy(k, seen)] = copy(v, seen) end
	return n
end
-- a class is the global table with the name of the script; every entity gets a copy with the methods above
function Atoll.spawn(class, name, pos, properties)
	local c = rawget(_G, class)
	if type(c) ~= "table" then return nil end
	last = last + 1
	local e = copy(c)
	e.__gone, e.__active, e.__hidden, e.__state = false, false, false, false
	e.id, e.class, e.__name, e.__pos = last, class, name or class .. last, pos or { x = 0, y = 0, z = 0 }
	for k, v in pairs(properties or {}) do e.Properties = e.Properties or {}; e.Properties[k] = v end
	setmetatable(e, { __index = function(_, k)     -- a method of the engine we do not have, or a field that is simply empty?
		if Entity[k] then return Entity[k] end
		if type(k) == "string" and string.find(k, "^%u%l+%u") and not string.find(k, "^On%u") and not string.find(k, "^Properties") then return other[k] end
	end })
	entities[#entities + 1] = e
	Atoll.send(e, "OnSpawn"); Atoll.send(e, "OnInit")
	return e
end
-- first the state the entity is in, then its server and client part, then itself
function Atoll.send(e, event, a, b)
	local found = false
	local function try(t) local f = type(t) == "table" and rawget(t, event); if type(f) == "function" then found = true; guarded(e.__name .. "." .. event, f, e, a, b) end end
	local s = rawget(e, "__state")
	for _, side in ipairs { "Server", "Client" } do
		local t = rawget(e, side)
		if type(t) == "table" then try(t); if s then try(rawget(t, s)) end end
	end
	if s then try(rawget(e, s)) end
	try(e)
	return found
end
function Atoll.frame(dt)
	now = now + dt; Atoll.dt = dt
	for i = #timers, 1, -1 do local t = timers[i]; if t and t[1] <= now then table.remove(timers, i); if type(t[2]) == "function" then guarded("timer", t[2], t[3]) end end end
	for i = #entities, 1, -1 do local e = entities[i]; if e.__gone then table.remove(entities, i) elseif e.__active then Atoll.send(e, "OnUpdate", dt) end end
end
function Atoll.event(name, ...) for _, f in ipairs(handlers[name] or {}) do guarded(name, f, ...) end end
