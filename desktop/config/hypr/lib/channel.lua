-- Messages to the shell (services/Windows.qml): lines appended to $XDG_RUNTIME_DIR/oblio-fx, a file
-- the shell watches: a write, not a process to start (qs ipc took ~50 ms a message, and nothing may
-- move while one is on its way). Each line is
--   EPOCH SEQ VERB ARGS...   EPOCH: random, one per Lua state (a config reload starts a new one);
--                            SEQ: 1, 2, ... within the epoch. The shell takes each line once: a
--                            line of an epoch it hasn't seen starts that epoch over, lines of an
--                            epoch it has left are old.
-- The file starts over once it gets long. Without XDG_RUNTIME_DIR nothing is sent.

require("lib.oblio")

local channel = {}
local FILE = oblio.paths.channel
-- bytes before the file starts over
local LIMIT = 32768

channel.epoch = string.format("%x%04x", os.time() % 0x1000000, math.random(0, 0xffff))
local seq = 0
if not FILE then print("oblio: XDG_RUNTIME_DIR is not set: no messages to the shell, no window state across reloads") end
if FILE then local f = io.open(FILE, "a"); if f then f:close() end end

function channel.send(...)
    if not FILE then return end
    local f = io.open(FILE, "a")
    if f and f:seek("end") > LIMIT then f:close(); f = io.open(FILE, "w") end
    if not f then return end
    seq = seq + 1
    f:write(channel.epoch, " ", seq, " ", table.concat({ ... }, " "), "\n")
    f:close()
end

return channel
