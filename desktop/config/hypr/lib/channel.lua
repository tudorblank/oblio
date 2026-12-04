-- Messages to the shell: lines appended to $XDG_RUNTIME_DIR/oblio-fx, a file the shell watches
-- (services/Windows.qml reads it): a write, not a process to start (qs ipc took ~50 ms a message,
-- and nothing may move while one is on its way). Without XDG_RUNTIME_DIR nothing is sent.
--
-- The channel, version 1 (the reader checks the same table). One line per message:
--   oblio1 EPOCH SEQ VERB ARGS...
--   EPOCH  random, one per Lua state (a config reload starts a new one)
--   SEQ    1, 2, ... within the epoch. The shell takes each line once: a line of an epoch it hasn't
--          seen starts that epoch over, lines of an epoch it has left are old
--   ARGS   exactly as many as the verb has; ADDR is 0x and hex digits, booleans 0|1, rects in
--          layout coordinates, times in ms
-- Verbs:
--   epoch N                       the file's first line (N counts the times it started over);
--                                 SEQ 0, so it never counts as a message
--   leave ADDR X Y W H ACTIVE MS  put a picture of the window exactly over it; report ready.
--                                 MS: past it the shell drops the picture by itself (Lua finishes
--                                 the minimize before that)
--   arrive ADDR X Y W H MS        the window is coming back, invisible, to this place: ready a
--                                 picture of it, unseen in the dock icon; report ready. MS as above
--   go ADDR MS                    fly the picture in MS; report done
--   drop ADDR                     the picture goes
--   keys                          a window takes focus: the desktop lets go of the keyboard
--   display KEY STATE SECONDS     a monitor change (modules/display.lua): STATE trying (goes back
--                                 in SECONDS unless kept), kept or reverted; KEY is %XX-encoded
-- Once the file is long it starts over: the epoch line, then the last lines again (same SEQ), so
-- lines the shell hadn't read yet aren't lost; it skips the ones it had.

require("lib.oblio")

local channel = {}
local FILE = oblio.paths.channel
channel.VERSION = "oblio1"
channel.ARITY = { epoch = 1, leave = 7, arrive = 6, go = 2, drop = 1, keys = 0, display = 3 }
-- bytes before the file starts over, and the lines carried over then
local LIMIT, CARRY = 32768, 16

channel.epoch = string.format("%x%04x", os.time() % 0x1000000, math.random(0, 0xffff))
local seq, restarts = 0, 0
local recent = {}

if not FILE then print("oblio: XDG_RUNTIME_DIR is not set: no messages to the shell, no window state across reloads") end

local function line(n, verb, args)
    local out = channel.VERSION .. " " .. channel.epoch .. " " .. n .. " " .. verb
    for _, a in ipairs(args) do out = out .. " " .. tostring(a) end
    return out .. "\n"
end

-- a fresh file: the epoch line and the last lines
local function start_over()
    local f = io.open(FILE, "w")
    if not f then return nil end
    restarts = restarts + 1
    f:write(line(0, "epoch", { restarts }), table.concat(recent))
    return f
end

-- a display key (a monitor's description has spaces) as one word: %XX for anything else
function channel.word(s)
    return (tostring(s):gsub("[^%w%-%._~:]", function(c) return string.format("%%%02X", c:byte()) end))
end

-- the file exists from the start (the shell watches it), with its epoch line
if FILE then
    local f = io.open(FILE, "a")
    if f then
        if f:seek("end") == 0 then f:write(line(0, "epoch", { restarts })) end
        f:close()
    end
end

function channel.send(verb, ...)
    local args = table.pack(...)
    if channel.ARITY[verb] ~= args.n then
        print("oblio channel: " .. tostring(verb) .. " takes " .. tostring(channel.ARITY[verb]) .. " arguments, not " .. args.n)
        return
    end
    for i = 1, args.n do
        local a = args[i]
        if type(a) == "boolean" then args[i] = a and 1 or 0 end
        if type(args[i]) == "number" then args[i] = math.floor(args[i] + 0.5) end
    end
    if not FILE then return end
    local f = io.open(FILE, "a")
    if not f then return end
    local size = f:seek("end")
    if size > LIMIT then f:close(); f = start_over() elseif size == 0 then f:write(line(0, "epoch", { restarts })) end
    if not f then return end
    seq = seq + 1
    local text = line(seq, verb, { table.unpack(args, 1, args.n) })
    f:write(text)
    f:close()
    recent[#recent + 1] = text
    if #recent > CARRY then table.remove(recent, 1) end
end

return channel
