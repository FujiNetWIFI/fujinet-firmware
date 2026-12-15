-- zxtext.lua -- drives a MAME Spectrum from $ZX_STEPS and prints a verdict. Lines starting
-- with ';' are run.sh's; the rest are steps, timed in emulated seconds:
--   wait TEXT [SECS]   until the screen shows TEXT (A||B: either one; default 30)
--   type TEXT          keys through natkeyboard: \r ENTER, \" a quote, # and $ as SS+3, SS+4
--   key NAME [SECS]    hold a key or shift+key, such as BREAK or SS+P (default 0.1)
--   joy HEX, nmi [SECS], sleep SECS, must TEXT, dump, peek HEX COUNT
--   rises HEX SECS     the word at HEX grows within SECS: a program is running
--   boot               past power on: BREAK in CONFIG or at the ROM's prompt, else on
--   menu N             item N (from 0) of a 128K, +2 or +3 boot menu; nothing on a 48K
--   pass               the verdict, then exit ($ZX_KEEP=1: keep running)
-- The screen is read by matching 8x8 cells, plain or inverse, against the ROM's font and
-- $ZX_FONTS; SpectraNet's 42 columns as 6-pixel cells against $ZX_FONTS42.

-- MAME runs an autoboot script again at every soft reset, as when the card resets the
-- Spectrum into an image: the steps already running go on.
if ZXTEXT_FRAME then
    return
end

local BOOT_SECS = 40          -- how long `boot` looks for CONFIG or the BREAK prompt
local MENU_SECS = 20          -- and `menu` for the boot menu

local steps = {}
local steps_path = os.getenv("ZX_STEPS")
if steps_path then
    for line in io.lines(steps_path) do
        if not line:match("^%s*;") and line:match("%S") then
            table.insert(steps, line)
        end
    end
end

local machine = manager.machine
local program = machine.devices[":maincpu"].spaces["program"]
local step_idx = 1
local step_start = nil
local held = {}
local held_until = 0
local verdict_given = false
local posted = false
local rises_from = nil

local function now_secs()
    return machine.time:as_double()
end

-- glyph bytes as a string -> character
local glyphs = {}

local function add_font(bytes, first)
    for code = 0, #bytes // 8 - 1 do
        local key = bytes:sub(code * 8 + 1, code * 8 + 8)
        if glyphs[key] == nil then
            glyphs[key] = string.char(first + code)
        end
    end
end

-- The 48K font sits at 3D00h in the 48 BASIC ROM, wherever that ROM lands in the region.
local function load_rom_font()
    local region = machine.memory.regions[":maincpu"]
    if region == nil then
        return
    end
    for _key, base in ipairs({0x3D00, 0x17D00, 0x1FD00}) do
        if base + 0x300 <= region.size and region:read_u8(base + 9) == 0x10
                and region:read_u8(base + 0x80) == 0x00 then
            local chars = {}
            for idx = 0, 0x2FF do
                chars[#chars + 1] = string.char(region:read_u8(base + idx))
            end
            add_font(table.concat(chars), 0x20)
            return
        end
    end
end

local function load_file_fonts()
    local list = os.getenv("ZX_FONTS")
    if not list then
        return
    end
    for entry in list:gmatch("[^:]+") do
        local file = io.open(entry, "rb")
        if file then
            add_font(file:read("a"), 0x20)
            file:close()
        end
    end
end

-- 5x8 glyph (the top 5 bits of each row) -> character, 6 pixels a column.
local glyphs42 = {}

local function load_font42_file()
    local name = os.getenv("ZX_FONTS42")
    local file = name and io.open(name, "rb")
    if not file then
        return
    end
    local bytes = file:read("a")
    file:close()
    for code = 0, #bytes // 8 - 1 do
        local rows = {}
        for line = 1, 8 do
            rows[line] = string.char(bytes:byte(code * 8 + line) >> 3)
        end
        local key = table.concat(rows)
        if glyphs42[key] == nil then
            glyphs42[key] = string.char(0x20 + code)
        end
    end
end

load_rom_font()
load_file_fonts()
load_font42_file()

local function cell_bytes(row, col)
    local bytes = {}
    for line = 0, 7 do
        local ypos = row * 8 + line
        local addr = 0x4000 | ((ypos & 0xC0) << 5) | ((ypos & 0x07) << 8) | ((ypos & 0x38) << 2) | col
        bytes[#bytes + 1] = program:read_u8(addr)
    end
    return bytes
end

local function cell_char(row, col)
    local bytes = cell_bytes(row, col)
    local plain, inverse = {}, {}
    for idx = 1, 8 do
        plain[idx] = string.char(bytes[idx])
        inverse[idx] = string.char(bytes[idx] ~ 0xFF)
    end
    return glyphs[table.concat(plain)] or glyphs[table.concat(inverse)] or "?"
end

local function screen_lines()
    local lines = {}
    for row = 0, 23 do
        local chars = {}
        for col = 0, 31 do
            chars[#chars + 1] = cell_char(row, col)
        end
        lines[#lines + 1] = table.concat(chars)
    end
    return lines
end

local function pixel_line(ypos)
    local bytes = {}
    local base = 0x4000 | ((ypos & 0xC0) << 5) | ((ypos & 0x07) << 8) | ((ypos & 0x38) << 2)
    for col = 0, 31 do
        bytes[col + 1] = program:read_u8(base + col)
    end
    bytes[33] = 0
    return bytes
end

-- The screen as SpectraNet's 42-column console draws it, if its font was given.
local function screen_lines42()
    local lines = {}
    if next(glyphs42) == nil then
        return lines
    end
    for row = 0, 23 do
        local cells = {}
        for line = 0, 7 do
            local bytes = pixel_line(row * 8 + line)
            for col = 0, 41 do
                local xpos = col * 6
                local word = (bytes[(xpos >> 3) + 1] << 8) | bytes[(xpos >> 3) + 2]
                local cell = (word >> (11 - (xpos & 7))) & 0x1F
                cells[col] = (cells[col] or "") .. string.char(cell)
            end
        end
        local chars = {}
        for col = 0, 41 do
            local inverse = cells[col]:gsub(".", function(cell)
                return string.char(cell:byte() ~ 0x1F)
            end)
            chars[#chars + 1] = glyphs42[cells[col]] or glyphs42[inverse] or "?"
        end
        lines[#lines + 1] = table.concat(chars)
    end
    return lines
end

-- Lines can wrap, so a match is tried on the rows joined without newlines too.
local function screen_has(text)
    for _key, lines in ipairs({screen_lines(), screen_lines42()}) do
        if table.concat(lines, "\n"):find(text, 1, true) ~= nil
                or table.concat(lines):find(text, 1, true) ~= nil then
            return true
        end
    end
    return false
end

local function readable(lines)
    local text = table.concat(lines):gsub("[ ?]", "")
    return #text
end

-- The 32-column reading, then the 42-column one if it reads more of the screen.
local function dump()
    local plain = screen_lines()
    local narrow = screen_lines42()
    print("---- screen ----")
    for _key, line in ipairs(plain) do
        print("|" .. line .. "|")
    end
    if readable(narrow) > readable(plain) then
        print("---- screen, 42 columns ----")
        for _key, line in ipairs(narrow) do
            print("|" .. line .. "|")
        end
    end
end

local function verdict(passed, why)
    if verdict_given then
        return
    end
    verdict_given = true
    dump()
    print("VERDICT " .. (passed and "PASS" or "FAIL") .. (why and (" " .. why) or ""))
    if not passed or os.getenv("ZX_KEEP") ~= "1" then
        machine:exit()
    end
end

local function unquote(text)
    text = text:gsub("^%s+", ""):gsub("%s+$", "")
    if text:sub(1, 1) == '"' and text:sub(-1) == '"' then
        text = text:sub(2, -2)
    end
    return (text:gsub('\\"', '"'):gsub("\\r", "\r"))
end

-- Key names: a letter or digit, ENTER, SPACE (BREAK is CS+SPACE), CS, SS, CS+x, SS+x.
local key_ports = {
    ["CS"] = {"LINE0", 0x01}, ["Z"] = {"LINE0", 0x02}, ["X"] = {"LINE0", 0x04}, ["C"] = {"LINE0", 0x08},
    ["V"] = {"LINE0", 0x10}, ["A"] = {"LINE1", 0x01}, ["S"] = {"LINE1", 0x02}, ["D"] = {"LINE1", 0x04},
    ["F"] = {"LINE1", 0x08}, ["G"] = {"LINE1", 0x10}, ["Q"] = {"LINE2", 0x01}, ["W"] = {"LINE2", 0x02},
    ["E"] = {"LINE2", 0x04}, ["R"] = {"LINE2", 0x08}, ["T"] = {"LINE2", 0x10}, ["1"] = {"LINE3", 0x01},
    ["2"] = {"LINE3", 0x02}, ["3"] = {"LINE3", 0x04}, ["4"] = {"LINE3", 0x08}, ["5"] = {"LINE3", 0x10},
    ["0"] = {"LINE4", 0x01}, ["9"] = {"LINE4", 0x02}, ["8"] = {"LINE4", 0x04}, ["7"] = {"LINE4", 0x08},
    ["6"] = {"LINE4", 0x10}, ["P"] = {"LINE5", 0x01}, ["O"] = {"LINE5", 0x02}, ["I"] = {"LINE5", 0x04},
    ["U"] = {"LINE5", 0x08}, ["Y"] = {"LINE5", 0x10}, ["ENTER"] = {"LINE6", 0x01}, ["L"] = {"LINE6", 0x02},
    ["K"] = {"LINE6", 0x04}, ["J"] = {"LINE6", 0x08}, ["H"] = {"LINE6", 0x10}, ["SPACE"] = {"LINE7", 0x01},
    ["SS"] = {"LINE7", 0x02}, ["M"] = {"LINE7", 0x04}, ["N"] = {"LINE7", 0x08}, ["B"] = {"LINE7", 0x10},
}

local function find_field(name)
    local entry = key_ports[name]
    if entry == nil then
        return nil
    end
    local port = machine.ioport.ports[":" .. entry[1]]
    if port == nil then
        return nil
    end
    for _key, field in pairs(port.fields) do
        if field.mask == entry[2] then
            return field
        end
    end
    return nil
end

local function press(name, secs)
    if name == "BREAK" then
        name = "CS+SPACE"
    end
    for part in name:gmatch("[^+]+") do
        local field = find_field(part)
        if field == nil then
            verdict(false, "no key " .. part)
            return
        end
        field:set_value(1)
        held[#held + 1] = field
    end
    held_until = now_secs() + secs
end

local function release_keys()
    for _key, field in ipairs(held) do
        field:clear_value()
    end
    held = {}
end

local function run_step()
    if verdict_given then
        return
    end
    if #held > 0 then
        if now_secs() < held_until then
            return
        end
        release_keys()
    end
    local line = steps[step_idx]
    if line == nil then
        verdict(true)
        return
    end
    if step_start == nil then
        step_start = now_secs()
    end
    local verb, rest = line:match("^%s*(%S+)%s*(.*)$")
    local done = true
    if verb == "wait" then
        local text, secs = rest:match('^(".*")%s+([%d%.]+)$')
        if not text then
            text, secs = rest, "30"
        end
        text = unquote(text)
        local seen = false
        for alt in (text .. "||"):gmatch("(.-)||") do
            seen = seen or screen_has(alt)
        end
        if not seen then
            done = false
            if now_secs() - step_start > tonumber(secs) then
                verdict(false, "timeout waiting for " .. text)
                return
            end
        end
    elseif verb == "type" then
        local text = unquote(rest)
        -- natkeyboard can't type # or $ here, and drops the second of a doubled letter
        if text:find("[#$]") or text:find("(.)%1") then
            local more, piece, prev = {}, "", nil
            local function flush()
                if piece ~= "" then
                    local quoted = piece:gsub('"', '\\"'):gsub("\r", "\\r")
                    more[#more + 1] = 'type "' .. quoted .. '"'
                    piece = ""
                end
            end
            for char in text:gmatch(".") do
                if char == "#" or char == "$" then
                    flush()
                    more[#more + 1] = "key SS+" .. (char == "#" and "3" or "4") .. " 0.2"
                    more[#more + 1] = "sleep 0.5"
                    prev = nil
                else
                    if char == prev then
                        flush()
                        more[#more + 1] = "sleep 0.3"
                    end
                    piece = piece .. char
                    prev = char
                end
            end
            flush()
            for idx = #more, 1, -1 do
                table.insert(steps, step_idx + 1, more[idx])
            end
        elseif not posted then
            machine.natkeyboard:post(text)
            posted = true
            done = false
        else
            done = not machine.natkeyboard.is_posting
        end
    elseif verb == "key" then
        local name, secs = rest:match("^(%S+)%s*([%d%.]*)$")
        press(name, tonumber(secs) or 0.1)
    elseif verb == "joy" then
        local bits = tonumber(rest, 16)
        for tag, port in pairs(machine.ioport.ports) do
            if tag:match(":JOY$") then
                for _key, field in pairs(port.fields) do
                    if bits & field.mask ~= 0 then
                        field:set_value(1)
                    else
                        field:clear_value()
                    end
                end
            end
        end
    elseif verb == "nmi" then
        for tag, port in pairs(machine.ioport.ports) do
            if tag:match(":BUTTONS$") then
                for _key, field in pairs(port.fields) do
                    field:set_value(1)
                    held[#held + 1] = field
                end
            end
        end
        held_until = now_secs() + (tonumber(rest) or 0.2)
    elseif verb == "sleep" then
        done = now_secs() - step_start >= tonumber(rest)
    elseif verb == "must" then
        if not screen_has(unquote(rest)) then
            verdict(false, "screen lacks " .. unquote(rest))
            return
        end
    elseif verb == "dump" then
        dump()
    elseif verb == "boot" then
        if screen_has("Host Slots") or screen_has("BREAK: BASIC") then
            table.insert(steps, step_idx + 1, "key BREAK 0.3")
            table.insert(steps, step_idx + 1, "sleep 1")
        elseif now_secs() - step_start < BOOT_SECS then
            done = false
        end
    elseif verb == "menu" then
        if screen_has("1982 Sinclair Research Ltd") then
            done = true
        elseif screen_has("48 BASIC") then
            local more = {"sleep 3"}
            for _count = 1, tonumber(rest) do
                more[#more + 1] = "key CS+6 0.4"
                more[#more + 1] = "sleep 1.5"
            end
            more[#more + 1] = "key ENTER 0.4"
            more[#more + 1] = "sleep 2"
            for idx = #more, 1, -1 do
                table.insert(steps, step_idx + 1, more[idx])
            end
        else
            done = false
            if now_secs() - step_start > MENU_SECS then
                verdict(false, "no boot menu")
                return
            end
        end
    elseif verb == "peek" then
        local addr, count = rest:match("^(%x+)%s+(%d+)$")
        local bytes = {}
        for idx = 0, tonumber(count) - 1 do
            bytes[#bytes + 1] = string.format("%02X", program:read_u8(tonumber(addr, 16) + idx))
        end
        print("PEEK " .. addr .. ": " .. table.concat(bytes, " "))
    elseif verb == "rises" then
        local addr, secs = rest:match("^(%x+)%s+([%d%.]+)$")
        addr = tonumber(addr, 16)
        local value = program:read_u8(addr) | program:read_u8(addr + 1) << 8
        if rises_from == nil then
            rises_from = value
            done = false
        elseif value ~= rises_from then
            rises_from = nil
        elseif now_secs() - step_start > tonumber(secs) then
            verdict(false, string.format("%04X stays %04X", addr, value))
            return
        else
            done = false
        end
    elseif verb == "pass" then
        verdict(true)
        return
    else
        verdict(false, "bad step " .. line)
        return
    end
    if done then
        step_idx = step_idx + 1
        step_start = nil
        posted = false
    end
end

ZXTEXT_FRAME = emu.add_machine_frame_notifier(run_step)
