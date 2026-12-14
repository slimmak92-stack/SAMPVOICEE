-- sv_hide.lua : paste this into any MoonLoader script whose UI should hide the SampVoice mic box.
-- Call svHide(true) while your UI/map/menu is open and svHide(false) when it closes (calling it every frame is fine).
local ffi = require 'ffi'
pcall(ffi.cdef, [[
    unsigned short GlobalAddAtomA(const char*);
    unsigned short GlobalDeleteAtom(unsigned short);
    unsigned short GlobalFindAtomA(const char*);
]])

local svHidden = false
function svHide(on)
    on = on and true or false
    if on == svHidden then return end
    svHidden = on
    if on then
        ffi.C.GlobalAddAtomA("SAMPVOICE_HIDE")                  -- ref counted: each script adds once...
    else
        local a = ffi.C.GlobalFindAtomA("SAMPVOICE_HIDE")
        if a ~= 0 then ffi.C.GlobalDeleteAtom(a) end            -- ...and removes its own count
    end
end

-- never leave the icon hidden if the script is reloaded/unloaded while the UI is open
function onScriptTerminate(scr)
    if scr == thisScript() then svHide(false) end
end

-- example:  svHide(mapWindow[0])
