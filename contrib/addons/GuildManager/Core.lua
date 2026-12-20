-- GuildManager core
--
-- The roster, the talent builds and the conversation with the server that both rest on. The
-- addon has no channel of its own to the server: it types `.raidguild` commands into /say and
-- reads the system lines that come back, the same way PartyBuilder does. Everything here exists
-- to make that one narrow pipe reliable:
--
--   * Commands go out through a queue, a few per second, because a raid's worth sent in one
--     frame is a flood the client and the server both handle badly.
--   * Replies are machine-readable key=value lines. While a reply is expected they are taken out
--     of the chat frame, since they are for the addon rather than for reading. "RaidGuild: ..."
--     lines are the server's errors and are always left visible.
--
-- Written for the 1.12 client: Lua 5.0, so table.getn, math.mod and string.find with captures;
-- handlers read the globals this and arg1; and no FrameXML dropdown or scroll template is used,
-- because their signatures changed after this client and a wrong guess is a dead control.

GuildManager = {}
local GM = GuildManager

----------------------------------------------------------------------------------------------------
-- Static data
----------------------------------------------------------------------------------------------------

GM.CLASSES = {
    [1]  = { key = "warrior", name = "Warrior", colour = "C79C6E", roles = { "tank", "meleedps" } },
    [2]  = { key = "paladin", name = "Paladin", colour = "F58CBA", roles = { "tank", "healer", "meleedps" } },
    [3]  = { key = "hunter",  name = "Hunter",  colour = "ABD473", roles = { "rangedps" } },
    [4]  = { key = "rogue",   name = "Rogue",   colour = "FFF569", roles = { "meleedps" } },
    [5]  = { key = "priest",  name = "Priest",  colour = "FFFFFF", roles = { "healer", "rangedps" } },
    [7]  = { key = "shaman",  name = "Shaman",  colour = "0070DE", roles = { "healer", "meleedps", "rangedps" } },
    [8]  = { key = "mage",    name = "Mage",    colour = "69CCF0", roles = { "rangedps" } },
    [9]  = { key = "warlock", name = "Warlock", colour = "9482C9", roles = { "rangedps" } },
    [11] = { key = "druid",   name = "Druid",   colour = "FF7D0A", roles = { "tank", "healer", "meleedps", "rangedps" } },
}
GM.CLASS_ORDER = { 1, 2, 3, 4, 5, 7, 8, 9, 11 }

GM.CLASS_ICONS = {
    [1]  = "Interface\\Icons\\Ability_Warrior_OffensiveStance",
    [2]  = "Interface\\Icons\\Spell_Holy_AuraOfLight",
    [3]  = "Interface\\Icons\\Ability_Marksmanship",
    [4]  = "Interface\\Icons\\Ability_BackStab",
    [5]  = "Interface\\Icons\\Spell_Holy_PowerWordShield",
    [7]  = "Interface\\Icons\\Spell_Nature_Lightning",
    [8]  = "Interface\\Icons\\Spell_Frost_FrostBolt02",
    [9]  = "Interface\\Icons\\Spell_Shadow_ShadowBolt",
    [11] = "Interface\\Icons\\Spell_Nature_HealingTouch",
}

-- The race and class pairs 1.12 allows, which is also what the server's PlayerInfo accepts.
GM.RACES = {
    [1] = { name = "Human",     team = "Alliance", classes = { 1, 2, 4, 5, 8, 9 } },
    [2] = { name = "Orc",       team = "Horde",    classes = { 1, 3, 4, 7, 9 } },
    [3] = { name = "Dwarf",     team = "Alliance", classes = { 1, 2, 3, 4, 5 } },
    [4] = { name = "Night Elf", team = "Alliance", classes = { 1, 3, 4, 5, 11 } },
    [5] = { name = "Undead",    team = "Horde",    classes = { 1, 4, 5, 8, 9 } },
    [6] = { name = "Tauren",    team = "Horde",    classes = { 1, 3, 7, 11 } },
    [7] = { name = "Gnome",     team = "Alliance", classes = { 1, 4, 8, 9 } },
    [8] = { name = "Troll",     team = "Horde",    classes = { 1, 3, 4, 5, 7, 8 } },
}
GM.RACE_ORDER = { 1, 3, 4, 7, 2, 5, 6, 8 }

-- The server's spellings, which `.raidguild add` and `.raidguild set` take.
GM.ROLE_LABELS = {
    tank = "Tank",
    healer = "Healer",
    meleedps = "Melee DPS",
    rangedps = "Ranged DPS",
    auto = "Auto",
}

-- A premade spec stores its role as the CombatBotRoles number.
GM.ROLE_BY_NUMBER = { [1] = "meleedps", [2] = "rangedps", [3] = "tank", [4] = "healer" }

----------------------------------------------------------------------------------------------------
-- Small helpers
----------------------------------------------------------------------------------------------------

function GM.Field(line, key)
    local _, _, value = string.find(line, " " .. key .. "=(%S+)")
    return value
end

-- The first key on a line follows no space.
function GM.Lead(line, key)
    local _, _, value = string.find(line, "^%S+ " .. key .. "=(%S+)")
    return value
end

function GM.ClassText(classId, text)
    local class = GM.CLASSES[classId]
    if not class then
        return text
    end
    return "|cff" .. class.colour .. text .. "|r"
end

function GM.ColourToRGB(hex)
    local r = tonumber(string.sub(hex, 1, 2), 16)
    local g = tonumber(string.sub(hex, 3, 4), 16)
    local b = tonumber(string.sub(hex, 5, 6), 16)
    if not r or not g or not b then
        return 0.45, 0.45, 0.45
    end
    return r / 255, g / 255, b / 255
end

function GM.MyTeam()
    return UnitFactionGroup("player")
end

----------------------------------------------------------------------------------------------------
-- Events between the parts of the addon
----------------------------------------------------------------------------------------------------

GM.listeners = {}

function GM:On(event, handler)
    if not self.listeners[event] then
        self.listeners[event] = {}
    end
    table.insert(self.listeners[event], handler)
end

function GM:Fire(event, a, b)
    local list = self.listeners[event]
    if not list then
        return
    end
    for n = 1, table.getn(list) do
        list[n](a, b)
    end
end

----------------------------------------------------------------------------------------------------
-- Sending
----------------------------------------------------------------------------------------------------

local SEND_INTERVAL = 0.2
local LISTEN_WINDOW = 6

GM.queue = {}
GM.nextSend = 0
GM.listenUntil = 0

-- Every command and reply this session, saved on logout or /reload, so what happened in the
-- client can be read afterwards from WTF\Account\<name>\SavedVariables\GuildManager.lua.
local TRACE_LIMIT = 400
GuildManagerTrace = {}

function GM.Trace(text)
    table.insert(GuildManagerTrace, string.format("%.1f %s", GetTime(), text))
    if table.getn(GuildManagerTrace) > TRACE_LIMIT then
        table.remove(GuildManagerTrace, 1)
    end
end

local traceReset = CreateFrame("Frame")
traceReset:RegisterEvent("ADDON_LOADED")
traceReset:SetScript("OnEvent", function()
    if arg1 == "GuildManager" then
        GuildManagerTrace = {}
        GM.Trace("loaded")
    end
end)

-- A handler that fails is reported on the status line rather than left to the client's error
-- setting, which hides Lua errors by default.
function GM.Guard(where, fn, a, b)
    local ok, err = pcall(fn, a, b)
    if not ok then
        GM.Trace("ERROR " .. where .. ": " .. tostring(err))
        GM:SetStatus("|cffff6060GuildManager error in " .. where .. ": " .. tostring(err) .. "|r")
    end
end

function GM:Send(command)
    table.insert(self.queue, command)
end

local sender = CreateFrame("Frame")
sender:SetScript("OnUpdate", function()
    if table.getn(GM.queue) == 0 or GetTime() < GM.nextSend then
        return
    end

    local command = table.remove(GM.queue, 1)
    GM.nextSend = GetTime() + SEND_INTERVAL
    GM.listenUntil = GetTime() + LISTEN_WINDOW
    GM.Trace("> " .. command)
    SendChatMessage(command, GM.CommandChannel())
end)

-- The server reads a command off any chat channel, but a ghost cannot use /say, so while dead the
-- command goes out on the group channel instead, which the dead can still talk in.
function GM.CommandChannel()
    if UnitIsDeadOrGhost("player") then
        if GetNumRaidMembers() > 0 then
            return "RAID"
        elseif GetNumPartyMembers() > 0 then
            return "PARTY"
        end
    end
    return "SAY"
end

----------------------------------------------------------------------------------------------------
-- Receiving
----------------------------------------------------------------------------------------------------

-- Every reply kind this addon reads, by the word it starts with.
GM.handlers = {}

function GM:Handle(prefix, handler)
    self.handlers[prefix] = handler
end

local function ReplyPrefix(text)
    local _, _, word = string.find(text, "^(%l+) %l+=")
    return word
end

function GM:IsOwnReply(text)
    if not text or GetTime() > self.listenUntil then
        return false
    end
    local word = ReplyPrefix(text)
    return word ~= nil and self.handlers[word] ~= nil
end

local receiver = CreateFrame("Frame")
receiver:RegisterEvent("CHAT_MSG_SYSTEM")
receiver:SetScript("OnEvent", function()
    local text = arg1
    if not text then
        return
    end

    if string.find(text, "^RaidGuild: ") then
        GM.Trace("< " .. text)
        GM:Fire("error", text)
        return
    end

    local word = ReplyPrefix(text)
    local handler = word and GM.handlers[word]
    if GetTime() > GM.listenUntil then
        if handler then
            GM.Trace("< late, ignored: " .. string.sub(text, 1, 60))
        end
        return
    end

    if handler then
        -- Each reply keeps the window open, so a long list is not cut off part way through.
        GM.listenUntil = GetTime() + LISTEN_WINDOW
        if word ~= "member" and word ~= "buildinfo" and word ~= "buildweights" and word ~= "gearitem" and
           word ~= "carried" and word ~= "summoned" then
            GM.Trace("< " .. string.sub(text, 1, 90))
        end
        GM.Guard(word, handler, text)
    end
end)

local originalChatFrameOnEvent = ChatFrame_OnEvent
ChatFrame_OnEvent = function(event)
    if event == "CHAT_MSG_SYSTEM" and GM:IsOwnReply(arg1) then
        return
    end
    originalChatFrameOnEvent(event)
end

----------------------------------------------------------------------------------------------------
-- The roster
----------------------------------------------------------------------------------------------------

GM.roster = {}
GM.rosterByName = {}
local collectingRoster = nil

function GM:RequestRoster()
    collectingRoster = {}
    self:Send(".raidguild list")
end

GM:Handle("member", function(text)
    if not collectingRoster then
        collectingRoster = {}
    end
    local spec = GM.Field(text, "spec")
    table.insert(collectingRoster, {
        name = GM.Lead(text, "name"),
        race = tonumber(GM.Field(text, "race") or "") or 0,
        classId = tonumber(GM.Field(text, "class") or "") or 0,
        gender = tonumber(GM.Field(text, "gender") or "") or 0,
        role = GM.Field(text, "role") or "auto",
        subgroup = tonumber(GM.Field(text, "subgroup") or "") or 0,
        lootgroup = tonumber(GM.Field(text, "lootgroup") or "") or 0,
        provisioned = (tonumber(GM.Field(text, "guid") or "") or 0) ~= 0,
        spec = (spec ~= "-") and spec or nil,
        online = GM.Field(text, "online") == "1",
    })
end)

GM:Handle("roster", function()
    GM.roster = collectingRoster or {}
    collectingRoster = nil
    GM.rosterByName = {}
    for n = 1, table.getn(GM.roster) do
        GM.rosterByName[GM.roster[n].name] = GM.roster[n]
    end
    GM:Fire("roster")
end)

-- Who is in the world right now, without reading the rest of the roster again. The reply names
-- only the members that are, so a member it leaves out is offline.
local collectingOnline = nil

function GM:RequestStatus()
    collectingOnline = {}
    self:Send(".raidguild status")
end

GM:Handle("summoned", function(text)
    if not collectingOnline then
        collectingOnline = {}
    end
    local name = GM.Lead(text, "name")
    if name then
        collectingOnline[name] = true
    end
end)

GM:Handle("status", function()
    local online = collectingOnline or {}
    collectingOnline = nil
    for n = 1, table.getn(GM.roster) do
        GM.roster[n].online = online[GM.roster[n].name] == true
    end
    GM:Fire("online")
end)

-- Replies to roster edits, which are all answered by reading the roster again.
local function RefreshAfter()
    GM.rosterDirty = true
end
GM:Handle("added", RefreshAfter)
GM:Handle("provisioned", RefreshAfter)
GM:Handle("set", RefreshAfter)
GM:Handle("spec", RefreshAfter)
GM:Handle("subgroup", RefreshAfter)
GM:Handle("renamed", RefreshAfter)
GM:Handle("retired", RefreshAfter)
GM:Handle("summon", RefreshAfter)
GM:Handle("dismiss", RefreshAfter)
GM:Handle("respec", function(text) GM:Fire("respec", text) end)

-- One roster read after a burst of edits rather than one per edit, sent once the queue drains.
local refresher = CreateFrame("Frame")
refresher:SetScript("OnUpdate", function()
    if GM.rosterDirty and table.getn(GM.queue) == 0 and GetTime() >= GM.nextSend then
        GM.rosterDirty = false
        GM:RequestRoster()
    end
end)

----------------------------------------------------------------------------------------------------
-- Talent builds and gear profiles
----------------------------------------------------------------------------------------------------

GM.builds = {}
GM.weights = {}
local collectingBuilds = nil
local collectingWeights = nil

function GM:RequestBuilds()
    collectingBuilds = {}
    collectingWeights = {}
    self:Send(".raidguild build list")
end

GM:Handle("buildinfo", function(text)
    if not collectingBuilds then
        collectingBuilds = {}
    end
    table.insert(collectingBuilds, {
        entry = tonumber(GM.Lead(text, "entry")),
        classId = tonumber(GM.Field(text, "class") or "") or 0,
        role = GM.ROLE_BY_NUMBER[tonumber(GM.Field(text, "role") or "") or 0],
        level = tonumber(GM.Field(text, "level") or "") or 60,
        ordered = GM.Field(text, "ordered") == "1",
        points = tonumber(GM.Field(text, "points") or "") or 0,
        hasWeights = GM.Field(text, "weights") == "1",
        inUse = tonumber(GM.Field(text, "inuse") or "") or 0,
        authored = GM.Field(text, "authored") == "1",
        name = GM.Field(text, "name"),
    })
end)

GM:Handle("buildweights", function(text)
    if not collectingWeights then
        collectingWeights = {}
    end
    table.insert(collectingWeights, {
        classId = tonumber(GM.Lead(text, "class")),
        spec = GM.Field(text, "spec"),
    })
end)

GM:Handle("builds", function()
    GM.builds = collectingBuilds or {}
    GM.weights = collectingWeights or {}
    collectingBuilds = nil
    collectingWeights = nil
    GM:Fire("builds")
end)

-- Builds a given class can be put on: level sixty ones, which are the ones that spend in order or
-- were written for a raid, rather than the twink brackets the generated bots use.
function GM:BuildsForClass(classId)
    local out = {}
    for n = 1, table.getn(self.builds) do
        local build = self.builds[n]
        if build.classId == classId and build.level == 60 then
            table.insert(out, build)
        end
    end
    return out
end

function GM:WeightsForClass(classId)
    local out = {}
    for n = 1, table.getn(self.weights) do
        if self.weights[n].classId == classId then
            table.insert(out, self.weights[n].spec)
        end
    end
    return out
end

----------------------------------------------------------------------------------------------------
-- Item cache priming, as ItemFinder does it
----------------------------------------------------------------------------------------------------

-- Building a tooltip for an item the client has never seen asks the server for it, so a hidden
-- tooltip turns "no icon yet" into "icon on the next redraw" without the mouse going near it.
local primer = CreateFrame("GameTooltip", "GuildManagerPrimer", UIParent, "GameTooltipTemplate")
primer:SetOwner(UIParent, "ANCHOR_NONE")
primer:Hide()
local primed = {}

function GM.ItemLink(id, enchant, suffix)
    return "item:" .. id .. ":" .. (enchant or 0) .. ":" .. (suffix or 0) .. ":0"
end

function GM.PrimeItem(id)
    if primed[id] then
        return
    end
    primed[id] = true
    primer:SetOwner(UIParent, "ANCHOR_NONE")
    primer:SetHyperlink(GM.ItemLink(id))
    primer:Hide()
end

-- An item tooltip as the member would see it. The client fills in an item set's section from the
-- local player's own gear, so for anybody else it reads 0 of N with every bonus off; this counts
-- the member's equipped pieces instead and recolours the section to match.
function GM.ShowItemTooltip(link, memberName)
    GameTooltip:SetHyperlink(link)
    local gear = memberName and GM.Roster and GM.Roster.gear[memberName]
    if not gear then
        return
    end

    local worn = {}
    for slot = 0, 18 do
        local item = gear.items[slot]
        if item and item.id > 0 then
            local name = GetItemInfo(item.id)
            if name then
                worn[name] = true
            end
        end
    end

    local header, total, count = nil, 0, 0
    local pieces = {}
    for n = 1, GameTooltip:NumLines() do
        local line = getglobal("GameTooltipTextLeft" .. n)
        local text = line and line:GetText()
        if text then
            local _, _, setName, have, of = string.find(text, "^(.-) %((%d+)/(%d+)%)$")
            if setName and not header then
                header = { line = line, name = setName }
                total = tonumber(of)
            elseif header and table.getn(pieces) < total and string.find(text, "^%s+%S") then
                local _, _, piece = string.find(text, "^%s+(.-)%s*$")
                table.insert(pieces, line)
                if worn[piece] then
                    count = count + 1
                    line:SetTextColor(1, 1, 0.6)
                else
                    line:SetTextColor(0.5, 0.5, 0.5)
                end
            elseif header then
                local _, _, need, bonus = string.find(text, "^%((%d+)%) (Set: .*)$")
                if need and count >= tonumber(need) then
                    line:SetText(bonus)
                    line:SetTextColor(0, 1, 0)
                elseif need then
                    line:SetTextColor(0.5, 0.5, 0.5)
                end
            end
        end
    end
    if header then
        header.line:SetText(header.name .. " (" .. count .. "/" .. total .. ")")
    end
end

-- The 1.12 GetItemInfo return order differs from later clients, so the texture is recognised by
-- its shape rather than read by position.
function GM.ItemIcon(id)
    local a, b, c, d, e, f, g, h, i, j = GetItemInfo(id)
    local returns = { a, b, c, d, e, f, g, h, i, j }
    for n = 1, 10 do
        local value = returns[n]
        if type(value) == "string" and string.find(value, "\\") then
            return value
        end
    end
    return nil
end

----------------------------------------------------------------------------------------------------
-- Shared widgets
----------------------------------------------------------------------------------------------------

GM.BACKDROP = {
    bgFile = "Interface\\DialogFrame\\UI-DialogBox-Background",
    edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border",
    tile = true, tileSize = 16, edgeSize = 14,
    insets = { left = 4, right = 4, top = 4, bottom = 4 },
}

function GM.Button(parent, text, width, height)
    local button = CreateFrame("Button", nil, parent, "UIPanelButtonTemplate")
    button:SetWidth(width or 90)
    button:SetHeight(height or 21)
    button:SetText(text)
    return button
end

local function ShowFullText()
    if this.fullText then
        GameTooltip:SetOwner(this, "ANCHOR_RIGHT")
        GameTooltip:SetText(this.fullText, 1, 1, 1)
        GameTooltip:Show()
    end
end

-- Sets a button's text, cut short with "..." when it would run past the button's edges, and
-- shows the whole of it on mouseover when it was cut.
function GM.FitText(button, text)
    button:SetText(text)
    button.fullText = nil
    local label = button:GetFontString()
    local room = button:GetWidth() - 16
    if not label or label:GetStringWidth() <= room then
        return
    end

    local _, _, colour = string.find(text, "^(|c%x%x%x%x%x%x%x%x)")
    local plain = string.gsub(string.gsub(text, "|c%x%x%x%x%x%x%x%x", ""), "|r", "")
    local length = string.len(plain)
    while length > 1 do
        length = length - 1
        local short = string.sub(plain, 1, length) .. "..."
        button:SetText(colour and (colour .. short .. "|r") or short)
        if label:GetStringWidth() <= room then
            break
        end
    end

    button.fullText = plain
    if not button.fitsTooltip then
        button.fitsTooltip = true
        button:SetScript("OnEnter", ShowFullText)
        button:SetScript("OnLeave", function() GameTooltip:Hide() end)
    end
end

function GM.Label(parent, text, font)
    local label = parent:CreateFontString(nil, "OVERLAY", font or "GameFontHighlightSmall")
    label:SetJustifyH("LEFT")
    label:SetText(text or "")
    return label
end

local editBoxCount = 0
function GM.EditBox(parent, width, maxLetters)
    editBoxCount = editBoxCount + 1
    local box = CreateFrame("EditBox", "GuildManagerEdit" .. editBoxCount, parent, "InputBoxTemplate")
    box:SetWidth(width)
    box:SetHeight(18)
    box:SetAutoFocus(false)
    box:SetMaxLetters(maxLetters or 32)
    box:SetScript("OnEscapePressed", function() this:ClearFocus() end)
    box:SetScript("OnEnterPressed", function() this:ClearFocus() end)
    return box
end

-- The picker: one popup shared by every menu in the addon, scrolled with the mouse wheel when it
-- has more entries than rows.
local PICKER_ROWS = 14
local picker = nil

function GM.HidePicker()
    if picker then
        picker:Hide()
    end
end

local function DrawPicker()
    local count = table.getn(picker.entries)
    for n = 1, PICKER_ROWS do
        local button = picker.buttons[n]
        local entry = picker.entries[n + picker.offset]
        if entry then
            button.label:SetText(entry.text)
            button.value = entry.value
            button:Show()
        else
            button:Hide()
        end
    end

    local shown = count
    if shown > PICKER_ROWS then
        shown = PICKER_ROWS
    end
    picker:SetHeight(12 + shown * 17 + ((count > PICKER_ROWS) and 14 or 0))
    if count > PICKER_ROWS then
        picker.more:SetText((picker.offset + 1) .. "-" .. (picker.offset + shown) .. " of " .. count ..
                            "  (scroll)")
        picker.more:Show()
    else
        picker.more:Hide()
    end
end

local function BuildPicker()
    picker = CreateFrame("Frame", "GuildManagerPicker", UIParent)
    picker:SetWidth(260)
    picker:SetFrameStrata("FULLSCREEN_DIALOG")
    picker:SetBackdrop(GM.BACKDROP)
    picker:EnableMouse(true)
    picker:EnableMouseWheel(true)
    picker:Hide()
    picker.buttons = {}
    picker.entries = {}
    picker.offset = 0

    for n = 1, PICKER_ROWS do
        local button = CreateFrame("Button", nil, picker)
        button:SetWidth(244)
        button:SetHeight(17)
        button:SetPoint("TOPLEFT", picker, "TOPLEFT", 8, -(6 + (n - 1) * 17))
        local highlight = button:CreateTexture(nil, "HIGHLIGHT")
        highlight:SetAllPoints(button)
        highlight:SetTexture(1, 1, 1, 0.15)
        local label = button:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
        label:SetPoint("LEFT", button, "LEFT", 2, 0)
        label:SetWidth(240)
        label:SetHeight(17)
        label:SetJustifyH("LEFT")
        button.label = label

        -- Read before hiding: OnHide clears the action, as PartyBuilder learned the hard way.
        button:SetScript("OnClick", function()
            local action = picker.action
            local value = this.value
            GM.HidePicker()
            if action and value ~= nil then
                GM.Trace("picked " .. tostring(value))
                GM.Guard("menu choice", action, value)
            end
        end)
        picker.buttons[n] = button
    end

    picker.more = picker:CreateFontString(nil, "OVERLAY", "GameFontDisableSmall")
    picker.more:SetPoint("BOTTOMLEFT", picker, "BOTTOMLEFT", 10, 6)

    picker:SetScript("OnMouseWheel", function()
        local count = table.getn(picker.entries)
        local offset = picker.offset - arg1
        if offset > count - PICKER_ROWS then
            offset = count - PICKER_ROWS
        end
        if offset < 0 then
            offset = 0
        end
        picker.offset = offset
        DrawPicker()
    end)
    picker:SetScript("OnHide", function()
        picker.action = nil
    end)
end

-- entries: list of { text = what is shown, value = what the action receives (nil = not choosable) }
function GM.ShowPicker(anchor, entries, action)
    if not picker then
        BuildPicker()
    end
    picker.entries = entries
    picker.offset = 0
    picker.action = action
    DrawPicker()
    picker:ClearAllPoints()
    picker:SetPoint("TOPLEFT", anchor, "BOTTOMLEFT", 0, -2)
    picker:Show()
end

-- A list of rows over a longer list of items, scrolled with the mouse wheel and two arrows.
-- build(row) makes a row's controls once; draw(row, item, index) fills them in.
function GM.ScrollList(parent, visible, rowHeight, width, build, draw)
    local list = CreateFrame("Frame", nil, parent)
    list:SetWidth(width)
    list:SetHeight(visible * rowHeight)
    list:EnableMouseWheel(true)
    list.rows = {}
    list.items = {}
    list.offset = 0
    list.visible = visible

    for n = 1, visible do
        local row = CreateFrame("Button", nil, list)
        row:SetWidth(width - 18)
        row:SetHeight(rowHeight)
        row:SetPoint("TOPLEFT", list, "TOPLEFT", 0, -((n - 1) * rowHeight))
        local stripe = row:CreateTexture(nil, "BACKGROUND")
        stripe:SetAllPoints(row)
        stripe:SetTexture(1, 1, 1, (math.mod(n, 2) == 0) and 0.03 or 0.06)
        row.stripe = stripe
        local highlight = row:CreateTexture(nil, "HIGHLIGHT")
        highlight:SetAllPoints(row)
        highlight:SetTexture(1, 1, 1, 0.08)
        build(row)
        list.rows[n] = row
    end

    local up = CreateFrame("Button", nil, list)
    up:SetWidth(16)
    up:SetHeight(16)
    up:SetPoint("TOPRIGHT", list, "TOPRIGHT", 0, 0)
    up:SetNormalTexture("Interface\\Buttons\\UI-ScrollBar-ScrollUpButton-Up")
    up:SetPushedTexture("Interface\\Buttons\\UI-ScrollBar-ScrollUpButton-Down")
    up:SetHighlightTexture("Interface\\Buttons\\UI-ScrollBar-ScrollUpButton-Highlight")

    local down = CreateFrame("Button", nil, list)
    down:SetWidth(16)
    down:SetHeight(16)
    down:SetPoint("BOTTOMRIGHT", list, "BOTTOMRIGHT", 0, 0)
    down:SetNormalTexture("Interface\\Buttons\\UI-ScrollBar-ScrollDownButton-Up")
    down:SetPushedTexture("Interface\\Buttons\\UI-ScrollBar-ScrollDownButton-Down")
    down:SetHighlightTexture("Interface\\Buttons\\UI-ScrollBar-ScrollDownButton-Highlight")

    local position = list:CreateFontString(nil, "OVERLAY", "GameFontDisableSmall")
    position:SetPoint("RIGHT", list, "RIGHT", 0, 0)
    position:SetWidth(18)
    position:SetJustifyH("CENTER")

    function list:Refresh()
        local count = table.getn(self.items)
        if self.offset > count - self.visible then
            self.offset = count - self.visible
        end
        if self.offset < 0 then
            self.offset = 0
        end
        for n = 1, self.visible do
            local row = self.rows[n]
            local item = self.items[n + self.offset]
            if item then
                draw(row, item, n + self.offset)
                row:Show()
            else
                row:Hide()
            end
        end
        if count > self.visible then
            up:Show()
            down:Show()
        else
            up:Hide()
            down:Hide()
        end
    end

    function list:SetItems(items)
        self.items = items
        self:Refresh()
    end

    function list:Scroll(delta)
        self.offset = self.offset - delta
        self:Refresh()
    end

    list:SetScript("OnMouseWheel", function() list:Scroll(arg1 * 3) end)
    up:SetScript("OnClick", function() list:Scroll(list.visible - 1) end)
    down:SetScript("OnClick", function() list:Scroll(-(list.visible - 1)) end)

    return list
end

----------------------------------------------------------------------------------------------------
-- The window and its tabs
----------------------------------------------------------------------------------------------------

GM.tabs = {}

function GM:SetStatus(text)
    if self.status then
        self.status:SetText(text or "")
    end
end

GM:On("error", function(text)
    GM:SetStatus("|cffff6060" .. text .. "|r")
end)

function GM:AddTab(name, panel)
    local index = table.getn(self.tabs) + 1
    local button = GM.Button(self.frame, name, 110, 22)
    button:SetPoint("TOPLEFT", self.frame, "TOPLEFT", 16 + (index - 1) * 116, -36)
    button:SetScript("OnClick", function() GM:ShowTab(index) end)
    panel:SetParent(self.frame)
    panel:SetPoint("TOPLEFT", self.frame, "TOPLEFT", 14, -64)
    panel:SetPoint("BOTTOMRIGHT", self.frame, "BOTTOMRIGHT", -14, 34)
    panel:Hide()
    table.insert(self.tabs, { button = button, panel = panel })
end

function GM:ShowTab(index)
    GM.HidePicker()
    for n = 1, table.getn(self.tabs) do
        local tab = self.tabs[n]
        if n == index then
            tab.panel:Show()
            tab.button:LockHighlight()
        else
            tab.panel:Hide()
            tab.button:UnlockHighlight()
        end
    end
    self.currentTab = index
end

local function BuildWindow()
    local frame = CreateFrame("Frame", "GuildManagerFrame", UIParent)
    -- 800 is the narrowest the Talent builds tab allows: three talent trees side by side.
    frame:SetWidth(800)
    -- Tall enough for six rows of carried items under the member detail.
    frame:SetHeight(600)
    -- Left of centre, to leave room beside it for the character sheet. The right edge stays
    -- where it has always been so the sheet does not move.
    frame:SetPoint("CENTER", UIParent, "CENTER", -180, 20)
    frame:SetBackdrop({
        bgFile = "Interface\\DialogFrame\\UI-DialogBox-Background",
        edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border",
        tile = true, tileSize = 32, edgeSize = 16,
        insets = { left = 5, right = 5, top = 5, bottom = 5 },
    })
    frame:SetMovable(true)
    frame:EnableMouse(true)
    frame:RegisterForDrag("LeftButton")
    frame:SetScript("OnDragStart", function() this:StartMoving() end)
    frame:SetScript("OnDragStop", function() this:StopMovingOrSizing() end)
    frame:SetScript("OnMouseDown", GM.HidePicker)
    frame:SetScript("OnHide", GM.HidePicker)
    frame:SetFrameStrata("HIGH")
    frame:Hide()
    table.insert(UISpecialFrames, "GuildManagerFrame")

    local title = frame:CreateFontString(nil, "OVERLAY", "GameFontNormal")
    title:SetPoint("TOP", frame, "TOP", 0, -14)
    title:SetText("Guild Manager")

    local close = CreateFrame("Button", nil, frame, "UIPanelCloseButton")
    close:SetPoint("TOPRIGHT", frame, "TOPRIGHT", -4, -4)

    local status = frame:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    status:SetPoint("BOTTOMLEFT", frame, "BOTTOMLEFT", 18, 14)
    status:SetPoint("BOTTOMRIGHT", frame, "BOTTOMRIGHT", -18, 14)
    status:SetJustifyH("LEFT")

    GM.frame = frame
    GM.status = status
end

BuildWindow()

-- The tab files register themselves on load; this opens the first once they have.
local starter = CreateFrame("Frame")
starter:RegisterEvent("PLAYER_ENTERING_WORLD")
starter:SetScript("OnEvent", function()
    if not GM.currentTab and table.getn(GM.tabs) > 0 then
        GM:ShowTab(1)
    end
end)

-- Revives the whole group, you included, and brings everybody to where you died.
SLASH_GUILDMANAGERRALLY1 = "/rally"
SlashCmdList["GUILDMANAGERRALLY"] = function()
    GM:Send(".group revive here")
end

SLASH_GUILDMANAGER1 = "/guildmanager"
SLASH_GUILDMANAGER2 = "/gman"
SlashCmdList["GUILDMANAGER"] = function()
    if GM.frame:IsVisible() then
        GM.frame:Hide()
        return
    end
    if not GM.currentTab then
        GM:ShowTab(1)
    end
    GM:RequestRoster()
    GM:RequestBuilds()
    GM.frame:Show()
end
