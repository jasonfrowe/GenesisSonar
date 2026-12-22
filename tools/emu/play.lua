-- Scripted play for headless tests (tools/play.sh), MAME `genesis` driver.
--
-- PLAY_SCRIPT names a text file of "<frame> <command> [args]" lines:
--   300 press P1 Start        hold an input (6-button pad fields: P1 Up/Down/Left/Right,
--   310 release P1 Start        P1 A/B/C/X/Y/Z, P1 Mode, P1 Start; console: Reset Button)
--   400 tap P1 A [n]          press for n frames (default 4), then release
--   650 snap [name]           screenshot -> <out>/<name or frame>.png
--   650 peek ff0000 4         log 4 bytes of 68000 address space (RAM is $FF0000-$FFFFFF)
--   650 poke ff0010 01 02     write bytes from that address
--   650 peek ff0000+14 2      an address may have a decimal offset ({symbol}+14 for a struct's field)
--   650 pc                    log the 68000 PC, SR, SP
--   900 exit
-- Frame 1 is the first frame after power-on. Lines starting with # are comments.

local actions, last = {}, 0
for line in io.lines(os.getenv("PLAY_SCRIPT")) do
  local f, rest = line:match("^%s*(%d+)%s+([^#].*)$")
  if f then
    f = tonumber(f)
    actions[f] = actions[f] or {}
    table.insert(actions[f], rest)
    if f > last then last = f end
  end
end

local fields = {}
for _, port in pairs(manager.machine.ioport.ports) do
  for name, field in pairs(port.fields) do
    if name:sub(1, 1) ~= "%" then fields[name] = field end
  end
end
local function field(name)
  local fl = fields[name]
  if not fl then error("play.lua: no input named '" .. name .. "'") end
  return fl
end

local mem = manager.machine.devices[":maincpu"].spaces["program"]
local screen = manager.machine.screens[":megadriv"]
local outdir = os.getenv("PLAY_DIR") or "."
local out = io.open(outdir .. "/play.txt", "w")
local held, releases, f = {}, {}, 0

local function log(s) out:write(s .. "\n"); out:flush() end

emu.register_frame_done(function()
  f = f + 1
  for name, _ in pairs(held) do field(name):set_value(1) end
  for name, at in pairs(releases) do
    if f >= at then held[name] = nil; releases[name] = nil; field(name):set_value(0) end
  end
  for _, cmd in ipairs(actions[f] or {}) do
    local verb, arg = cmd:match("^(%S+)%s*(.-)%s*$")
    if verb == "press" then
      held[arg] = true; field(arg):set_value(1)
    elseif verb == "release" then
      held[arg] = nil; field(arg):set_value(0)
    elseif verb == "tap" then
      local name, n = arg:match("^(.-)%s*(%d*)$")
      held[name] = true; field(name):set_value(1)
      releases[name] = f + (tonumber(n) or 4)
    elseif verb == "snap" then
      screen:snapshot(string.format("%s.png", arg ~= "" and arg or string.format("%05d", f)))
    elseif verb == "peek" then
      local a, o, n = arg:match("(%x+)%+?(%d*)%s*(%d*)")
      a = tonumber(a, 16) + (tonumber(o) or 0); n = tonumber(n) or 1
      local vals = {}
      for i = 0, n - 1 do vals[#vals + 1] = string.format("%02x", mem:read_u8(a + i)) end
      log(string.format("%d %06x %s", f, a, table.concat(vals, " ")))
    elseif verb == "poke" then
      local a, o, rest = arg:match("(%x+)%+?(%d*)%s*(.*)$")
      a = tonumber(a, 16) + (tonumber(o) or 0)
      for v in rest:gmatch("%x+") do mem:write_u8(a, tonumber(v, 16)); a = a + 1 end
    elseif verb == "pc" then
      local st = manager.machine.devices[":maincpu"].state
      log(string.format("%d pc %06x sr %04x sp %08x", f, st["PC"].value, st["SR"].value, st["SP"].value))
    elseif verb == "exit" then
      out:close(); manager.machine:exit(); return
    else
      error("play.lua: unknown command '" .. cmd .. "'")
    end
  end
  if f > last then out:close(); manager.machine:exit() end
end)
