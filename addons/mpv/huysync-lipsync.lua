-- HuygenSync lip-sync for mpv. UNTESTED: written without mpv or Lua at hand; never run.
-- The speakers of a HuygenSync group play a little later than mpv thinks (the group latency, often
-- 200-300 ms with Bluetooth). This script reads how late from huysyncd (lipsync.json, written by the
-- daemon whenever it changes and removed when it stops; see path() below) and holds the
-- picture back by as much, through mpv's audio-delay. What you set yourself is kept: only the
-- daemon's part is added or taken away.
-- Install: copy into ~/.config/mpv/scripts/ (Windows: %APPDATA%\mpv\scripts\). Options (script-opts/huysync-lipsync.conf):
--   enabled=yes      off: leave the delay alone
--   extra_ms=0       added to the daemon's figure, for a player or a screen that adds its own delay
-- Use it only when the HuygenSync sink's own latency does not reach mpv: play a clip with clear lip
-- movements first without the script (see the README).
local mp = require 'mp'
local options = require 'mp.options'

local opts = { enabled = true, extra_ms = 0 }
options.read_options(opts, 'huysync-lipsync')

local applied = 0 -- seconds of audio-delay this script added

-- Where huysyncd writes the figure: $XDG_RUNTIME_DIR/huysync on Linux, %LOCALAPPDATA%\HuygenSync\huysync
-- on Windows.
local function path()
  local runtime = os.getenv('XDG_RUNTIME_DIR')
  if runtime and runtime ~= '' then return runtime .. '/huysync/lipsync.json' end
  local local_app = os.getenv('LOCALAPPDATA')
  if local_app and local_app ~= '' then return local_app .. '\\HuygenSync\\huysync\\lipsync.json' end
  return nil
end

-- The daemon's figure in seconds, or nil when it is not running.
local function read_latency()
  local p = path()
  if not p then return nil end
  local f = io.open(p, 'r')
  if not f then return nil end
  local text = f:read('*a')
  f:close()
  local ms = text and tonumber(text:match('"latency_ms"%s*:%s*([%d%.]+)'))
  if not ms then return nil end
  return ms / 1000
end

local function update()
  local target = 0
  if opts.enabled then
    local latency = read_latency()
    if latency then target = -(latency + opts.extra_ms / 1000) end
  end
  if math.abs(target - applied) < 0.0005 then return end
  local current = mp.get_property_number('audio-delay', 0)
  -- Negative audio-delay holds the picture back; take ours out, put the new figure in.
  mp.set_property_number('audio-delay', current - applied + target)
  applied = target
  if target ~= 0 then
    mp.osd_message(string.format('HuygenSync lip-sync: picture held back %d ms', math.floor(-target * 1000 + 0.5)))
  end
end

mp.register_event('file-loaded', update)
mp.add_periodic_timer(1, update)
mp.register_event('shutdown', function()
  if applied ~= 0 then
    mp.set_property_number('audio-delay', mp.get_property_number('audio-delay', 0) - applied)
  end
end)
