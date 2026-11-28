-- HuygenSync lip-sync for VLC (an extension: View > HuygenSync lip-sync). UNTESTED: written without
-- VLC or Lua at hand; never run.
-- Reads how late the HuygenSync group plays (lipsync.json, written by huysyncd; see lipsync_path()) and holds the picture back by as much through VLC's audio delay, each time a video starts.
-- Only its own part is changed: an audio delay you set by hand stays.
-- Install: copy into ~/.local/share/vlc/lua/extensions/ (Windows: %APPDATA%\vlc\lua\extensions\), restart VLC, enable it in the View menu.
-- Use it only when the HuygenSync sink's own latency does not reach VLC (see the README).

local applied_us = 0 -- microseconds of audio delay this extension added

function descriptor()
  return {
    title = 'HuygenSync lip-sync',
    version = '0.1',
    author = 'HuygenSync',
    shortdesc = 'HuygenSync lip-sync',
    description = 'Holds the picture back by the latency of the HuygenSync speaker group.',
    capabilities = { 'input-listener' },
  }
end

-- Where huysyncd writes the figure: $XDG_RUNTIME_DIR/huysync on Linux, %LOCALAPPDATA%\HuygenSync\huysync
-- on Windows.
local function lipsync_path()
  local runtime = os.getenv('XDG_RUNTIME_DIR')
  if runtime and runtime ~= '' then return runtime .. '/huysync/lipsync.json' end
  local local_app = os.getenv('LOCALAPPDATA')
  if local_app and local_app ~= '' then return local_app .. '\\HuygenSync\\huysync\\lipsync.json' end
  return nil
end

local function read_latency_us()
  local p = lipsync_path()
  if not p then return nil end
  local f = io.open(p, 'r')
  if not f then return nil end
  local text = f:read('*a')
  f:close()
  local ms = text and tonumber(text:match('"latency_ms"%s*:%s*([%d%.]+)'))
  if not ms then return nil end
  return math.floor(ms * 1000 + 0.5)
end

local function get_delay_us(input)
  if vlc.player and vlc.player.get_audio_delay then return math.floor(vlc.player.get_audio_delay() * 1e6) end
  return vlc.var.get(input, 'audio-delay') or 0
end

local function set_delay_us(input, us)
  if vlc.player and vlc.player.set_audio_delay then
    vlc.player.set_audio_delay(us / 1e6) -- VLC 4: seconds
  else
    vlc.var.set(input, 'audio-delay', us) -- VLC 3: microseconds
  end
end

local function update()
  local input = vlc.object.input()
  if not input then return end
  local latency = read_latency_us()
  local target = latency and -latency or 0
  if target == applied_us then return end
  -- Negative audio delay holds the picture back; take ours out, put the new figure in.
  set_delay_us(input, get_delay_us(input) - applied_us + target)
  applied_us = target
  if target ~= 0 then vlc.osd.message(string.format('HuygenSync lip-sync: picture held back %d ms', math.floor(-target / 1000))) end
end

function activate() update() end
function input_changed() applied_us = 0; update() end -- a new item starts from its own delay
function deactivate()
  local input = vlc.object.input()
  if input and applied_us ~= 0 then set_delay_us(input, get_delay_us(input) - applied_us) end
  applied_us = 0
end
