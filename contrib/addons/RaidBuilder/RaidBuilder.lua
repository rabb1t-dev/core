-- RaidBuilder
--
-- A seating plan for the persistent bot guild: eight groups of five, filled from the roster, then
-- written to the server as each member's raid subgroup and summoned in one go. The server keeps
-- members in the subgroup they are given, so the plan outlives the raid and a member who is
-- summoned later still finds their seat.
--
-- Self-contained, so it works without GuildManager: it has its own command queue and reads the
-- same `.raidguild` replies. Written for the 1.12 client (Lua 5.0, this and arg1 in handlers).

RaidBuilder = {}
local RB = RaidBuilder

RaidBuilderPlan = nil

local GROUPS = 8
local SLOTS = 5
local LINE_LIMIT = 200
local SEND_INTERVAL = 0.25
local LISTEN_WINDOW = 6

local CLASS_COLOURS = {
    [1] = "C79C6E", [2] = "F58CBA", [3] = "ABD473", [4] = "FFF569", [5] = "FFFFFF",
    [7] = "0070DE", [8] = "69CCF0", [9] = "9482C9", [11] = "FF7D0A",
}
local ROLE_SHORT = { tank = "T", healer = "H", meleedps = "M", rangedps = "R", auto = "?" }
local ROLE_ORDER = { tank = 1, healer = 2, meleedps = 3, rangedps = 4, auto = 5 }

RB.roster = {}
RB.byName = {}
RB.plan = {}
RB.held = nil

local function Field(line, key)
    local _, _, value = string.find(line, " " .. key .. "=(%S+)")
    return value
end

local function Lead(line, key)
    local _, _, value = string.find(line, "^%S+ " .. key .. "=(%S+)")
    return value
end

local function Coloured(member)
    local colour = CLASS_COLOURS[member.classId] or "AAAAAA"
    return "|cff" .. colour .. member.name .. "|r"
end

----------------------------------------------------------------------------------------------------
-- Talking to the server
----------------------------------------------------------------------------------------------------

RB.queue = {}
RB.nextSend = 0
RB.listenUntil = 0

function RB:Send(command)
    table.insert(self.queue, command)
end

-- One command per name list, split so no line passes the chat limit.
function RB:SendNames(prefix, names)
    local line = prefix
    local count = 0
    for n = 1, table.getn(names) do
        if count > 0 and string.len(line) + 1 + string.len(names[n]) > LINE_LIMIT then
            self:Send(line)
            line = prefix
            count = 0
        end
        line = line .. " " .. names[n]
        count = count + 1
    end
    if count > 0 then
        self:Send(line)
    end
end

local sender = CreateFrame("Frame")
sender:SetScript("OnUpdate", function()
    if table.getn(RB.queue) > 0 and GetTime() >= RB.nextSend then
        local command = table.remove(RB.queue, 1)
        RB.nextSend = GetTime() + SEND_INTERVAL
        RB.listenUntil = GetTime() + LISTEN_WINDOW
        SendChatMessage(command, "SAY")
    end
    if RB.rosterDirty and table.getn(RB.queue) == 0 and GetTime() >= RB.nextSend then
        RB.rosterDirty = false
        RB:RequestRoster()
    end
end)

local handlers = {}
local collecting = nil

handlers.member = function(text)
    collecting = collecting or {}
    table.insert(collecting, {
        name = Lead(text, "name"),
        classId = tonumber(Field(text, "class") or "") or 0,
        role = Field(text, "role") or "auto",
        subgroup = tonumber(Field(text, "subgroup") or "") or 0,
        provisioned = (tonumber(Field(text, "guid") or "") or 0) ~= 0,
        online = Field(text, "online") == "1",
    })
end

handlers.roster = function()
    RB.roster = collecting or {}
    collecting = nil
    RB.byName = {}
    for n = 1, table.getn(RB.roster) do
        RB.byName[RB.roster[n].name] = RB.roster[n]
    end
    RB:OnRoster()
end

local function MarkDirty()
    RB.rosterDirty = true
end
handlers.subgroup = MarkDirty
handlers.summon = MarkDirty
handlers.dismiss = MarkDirty

function RB:RequestRoster()
    collecting = {}
    self:Send(".raidguild list")
end

local function ReplyWord(text)
    local _, _, word = string.find(text, "^(%l+) %l+=")
    return word
end

local receiver = CreateFrame("Frame")
receiver:RegisterEvent("CHAT_MSG_SYSTEM")
receiver:SetScript("OnEvent", function()
    local text = arg1
    if not text then
        return
    end
    if string.find(text, "^RaidGuild: ") then
        RB:SetStatus("|cffff6060" .. text .. "|r")
        return
    end
    if GetTime() > RB.listenUntil then
        return
    end
    local word = ReplyWord(text)
    if word and handlers[word] then
        RB.listenUntil = GetTime() + LISTEN_WINDOW
        handlers[word](text)
    end
end)

local originalChatFrameOnEvent = ChatFrame_OnEvent
ChatFrame_OnEvent = function(event)
    if event == "CHAT_MSG_SYSTEM" and arg1 and GetTime() <= RB.listenUntil then
        local word = ReplyWord(arg1)
        if word and handlers[word] then
            return
        end
    end
    originalChatFrameOnEvent(event)
end

----------------------------------------------------------------------------------------------------
-- The plan
----------------------------------------------------------------------------------------------------

local function EmptyPlan()
    local plan = {}
    for g = 1, GROUPS do
        plan[g] = {}
    end
    return plan
end

-- Group 1 slot 1 is the leader, who is the player and not on the roster.
local function IsLocked(g, s)
    return g == 1 and s == 1
end

function RB:Where(name)
    for g = 1, GROUPS do
        for s = 1, SLOTS do
            if self.plan[g][s] == name then
                return g, s
            end
        end
    end
    return nil
end

function RB:Planned()
    local names = {}
    for g = 1, GROUPS do
        for s = 1, SLOTS do
            if self.plan[g][s] then
                table.insert(names, self.plan[g][s])
            end
        end
    end
    return names
end

function RB:Bench()
    local bench = {}
    for n = 1, table.getn(self.roster) do
        local member = self.roster[n]
        if not self:Where(member.name) then
            table.insert(bench, member)
        end
    end
    table.sort(bench, function(a, b)
        local ra = ROLE_ORDER[a.role] or 9
        local rb = ROLE_ORDER[b.role] or 9
        if ra ~= rb then
            return ra < rb
        end
        return a.name < b.name
    end)
    return bench
end

function RB:FreeSlot(g)
    for s = 1, SLOTS do
        if not IsLocked(g, s) and not self.plan[g][s] then
            return s
        end
    end
    return nil
end

-- Seats members by the subgroups the server has for them, which is the plan last saved.
function RB:LoadFromRoster()
    self.plan = EmptyPlan()
    for n = 1, table.getn(self.roster) do
        local member = self.roster[n]
        local g = member.subgroup
        if g >= 1 and g <= GROUPS then
            local s = self:FreeSlot(g)
            if s then
                self.plan[g][s] = member.name
            end
        end
    end
end

-- Drops names that left the roster, so a retired or renamed member is not saved back.
function RB:Prune()
    for g = 1, GROUPS do
        for s = 1, SLOTS do
            local name = self.plan[g][s]
            if name and not self.byName[name] then
                self.plan[g][s] = nil
            end
        end
    end
end

local function CountRole(plan, g, role, byName)
    local count = 0
    for s = 1, SLOTS do
        local member = plan[g][s] and byName[plan[g][s]]
        if member and member.role == role then
            count = count + 1
        end
    end
    return count
end

-- Fills the empty seats from the bench: tanks and healers spread across the groups so every
-- group has someone to heal it, melee from the top and ranged from the bottom so each kind
-- shares buffs with its own.
function RB:AutoFill()
    local bench = self:Bench()
    for n = 1, table.getn(bench) do
        local member = bench[n]
        if member.provisioned then
            local target = nil
            if member.role == "tank" or member.role == "healer" then
                local best = nil
                for g = 1, GROUPS do
                    if self:FreeSlot(g) then
                        local count = CountRole(self.plan, g, member.role, self.byName)
                        if not best or count < best then
                            best = count
                            target = g
                        end
                    end
                end
            elseif member.role == "rangedps" then
                for g = GROUPS, 1, -1 do
                    if not target and self:FreeSlot(g) then
                        target = g
                    end
                end
            else
                for g = 1, GROUPS do
                    if not target and self:FreeSlot(g) then
                        target = g
                    end
                end
            end
            if target then
                self.plan[target][self:FreeSlot(target)] = member.name
            end
        end
    end
end

----------------------------------------------------------------------------------------------------
-- Moving people around
----------------------------------------------------------------------------------------------------

function RB:Hold(name, g, s)
    self.held = { name = name, g = g, s = s }
end

function RB:ClickSlot(g, s, button)
    if IsLocked(g, s) then
        return
    end
    local occupant = self.plan[g][s]

    if button == "RightButton" then
        self.plan[g][s] = nil
        self.held = nil
        self:Draw()
        return
    end

    local held = self.held
    if not held then
        if occupant then
            self:Hold(occupant, g, s)
        end
        self:Draw()
        return
    end

    if held.g == g and held.s == s then
        self.held = nil
        self:Draw()
        return
    end

    -- A member held from a seat swaps with whoever is sitting here; one held from the bench
    -- sends them to the bench.
    if held.g then
        self.plan[held.g][held.s] = occupant
    end
    self.plan[g][s] = held.name
    self.held = nil
    self:Draw()
end

function RB:ClickBench(member)
    local held = self.held
    if held and held.g then
        self.plan[held.g][held.s] = nil
        self.held = nil
    elseif held and held.name == member.name then
        self.held = nil
    else
        self:Hold(member.name, nil, nil)
    end
    self:Draw()
end

----------------------------------------------------------------------------------------------------
-- Writing it to the server
----------------------------------------------------------------------------------------------------

function RB:Save()
    for g = 1, GROUPS do
        local names = {}
        for s = 1, SLOTS do
            local name = self.plan[g][s]
            local member = name and self.byName[name]
            if member and member.subgroup ~= g then
                table.insert(names, name)
            end
        end
        if table.getn(names) > 0 then
            self:SendNames(".raidguild subgroup " .. g, names)
        end
    end

    local cleared = {}
    for n = 1, table.getn(self.roster) do
        local member = self.roster[n]
        if member.subgroup ~= 0 and not self:Where(member.name) then
            table.insert(cleared, member.name)
        end
    end
    if table.getn(cleared) > 0 then
        self:SendNames(".raidguild subgroup 0", cleared)
    end
    self:SetStatus("Seating plan saved.")
end

function RB:Summon()
    self:Save()
    local names = {}
    local planned = self:Planned()
    for n = 1, table.getn(planned) do
        local member = self.byName[planned[n]]
        if member and member.provisioned and not member.online then
            table.insert(names, member.name)
        end
    end
    if table.getn(names) == 0 then
        self:SetStatus("Everyone in the plan is already here.")
        return
    end
    self:SendNames(".raidguild summon " .. UnitName("player"), names)
    self:SetStatus("Summoning " .. table.getn(names) .. ".")
end

function RB:DismissUnplanned()
    local names = {}
    for n = 1, table.getn(self.roster) do
        local member = self.roster[n]
        if member.online and not self:Where(member.name) then
            table.insert(names, member.name)
        end
    end
    if table.getn(names) == 0 then
        self:SetStatus("Nobody outside the plan is summoned.")
        return
    end
    self:SendNames(".raidguild dismiss", names)
    self:SetStatus("Dismissing " .. table.getn(names) .. " not in the plan.")
end

----------------------------------------------------------------------------------------------------
-- The window
----------------------------------------------------------------------------------------------------

local BACKDROP = {
    bgFile = "Interface\\DialogFrame\\UI-DialogBox-Background",
    edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border",
    tile = true, tileSize = 16, edgeSize = 14,
    insets = { left = 4, right = 4, top = 4, bottom = 4 },
}

local GROUP_WIDTH = 150
local SLOT_HEIGHT = 19
local BENCH_COLUMNS = 5
local BENCH_ROWS = 6
local BENCH_WIDTH = 122

local frame = CreateFrame("Frame", "RaidBuilderFrame", UIParent)
local slotButtons = {}
local benchButtons = {}
RB.benchOffset = 0

local function Button(parent, text, width)
    local button = CreateFrame("Button", nil, parent, "UIPanelButtonTemplate")
    button:SetWidth(width)
    button:SetHeight(21)
    button:SetText(text)
    return button
end

local function Cell(parent, width)
    local cell = CreateFrame("Button", nil, parent)
    cell:SetWidth(width)
    cell:SetHeight(SLOT_HEIGHT - 1)
    cell:RegisterForClicks("LeftButtonUp", "RightButtonUp")
    cell.back = cell:CreateTexture(nil, "BACKGROUND")
    cell.back:SetAllPoints(cell)
    cell.back:SetTexture(1, 1, 1, 0.05)
    local highlight = cell:CreateTexture(nil, "HIGHLIGHT")
    highlight:SetAllPoints(cell)
    highlight:SetTexture(1, 1, 1, 0.1)
    cell.text = cell:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    cell.text:SetPoint("LEFT", cell, "LEFT", 4, 0)
    cell.text:SetJustifyH("LEFT")
    cell.tag = cell:CreateFontString(nil, "OVERLAY", "GameFontDisableSmall")
    cell.tag:SetPoint("RIGHT", cell, "RIGHT", -4, 0)
    return cell
end

local function DrawCell(cell, member, held)
    if not member then
        cell.text:SetText("")
        cell.tag:SetText("")
        cell.back:SetTexture(1, 1, 1, 0.05)
        return
    end
    local state = ""
    if not member.provisioned then
        state = " |cffff8040new|r"
    elseif member.online then
        state = " |cff40ff40here|r"
    end
    cell.text:SetText(Coloured(member) .. state)
    cell.tag:SetText(ROLE_SHORT[member.role] or "?")
    if held then
        cell.back:SetTexture(1, 0.82, 0, 0.35)
    else
        cell.back:SetTexture(1, 1, 1, 0.05)
    end
end

function RB:Draw()
    local held = self.held and self.held.name
    for g = 1, GROUPS do
        for s = 1, SLOTS do
            local cell = slotButtons[g][s]
            if IsLocked(g, s) then
                cell.text:SetText("|cffffd100" .. UnitName("player") .. "|r (you)")
                cell.tag:SetText("")
                cell.back:SetTexture(1, 0.82, 0, 0.12)
            else
                local name = self.plan[g][s]
                local member = name and self.byName[name]
                DrawCell(cell, member, name ~= nil and name == held)
            end
        end
    end

    local bench = self:Bench()
    local visible = BENCH_COLUMNS * BENCH_ROWS
    local maxOffset = math.max(0, math.ceil((table.getn(bench) - visible) / BENCH_COLUMNS) * BENCH_COLUMNS)
    if self.benchOffset > maxOffset then
        self.benchOffset = maxOffset
    end
    for n = 1, visible do
        local member = bench[n + self.benchOffset]
        local cell = benchButtons[n]
        cell.member = member
        if member then
            DrawCell(cell, member, member.name == held)
            cell:Show()
        else
            cell:Hide()
        end
    end

    local planned = table.getn(self:Planned())
    local here = 0
    for n = 1, table.getn(self.roster) do
        if self.roster[n].online then
            here = here + 1
        end
    end
    self.count:SetText("Planned " .. (planned + 1) .. "/40   Summoned " .. here ..
                       "   Bench " .. table.getn(bench) ..
                       ((table.getn(bench) > visible) and "  (scroll)" or ""))
    if held then
        self.hint:SetText("Holding " .. held .. ": click a seat to place, the bench to return.")
    else
        self.hint:SetText("Click to pick up, click to place or swap, right-click a seat to empty it.")
    end

    if self.planReady then
        RaidBuilderPlan = self.plan
    end
end

function RB:SetStatus(text)
    if self.status then
        self.status:SetText(text or "")
    end
end

local function BuildWindow()
    frame:SetWidth(4 * (GROUP_WIDTH + 6) + 26)
    frame:SetHeight(520)
    frame:SetPoint("CENTER", UIParent, "CENTER", 0, 20)
    frame:SetBackdrop(BACKDROP)
    frame:SetMovable(true)
    frame:EnableMouse(true)
    frame:RegisterForDrag("LeftButton")
    frame:SetScript("OnDragStart", function() this:StartMoving() end)
    frame:SetScript("OnDragStop", function() this:StopMovingOrSizing() end)
    frame:SetFrameStrata("HIGH")
    frame:Hide()
    table.insert(UISpecialFrames, "RaidBuilderFrame")

    local title = frame:CreateFontString(nil, "OVERLAY", "GameFontNormal")
    title:SetPoint("TOP", frame, "TOP", 0, -12)
    title:SetText("Raid Builder")

    local close = CreateFrame("Button", nil, frame, "UIPanelCloseButton")
    close:SetPoint("TOPRIGHT", frame, "TOPRIGHT", -4, -4)

    for g = 1, GROUPS do
        local col = math.mod(g - 1, 4)
        local row = math.floor((g - 1) / 4)
        local group = CreateFrame("Frame", nil, frame)
        group:SetWidth(GROUP_WIDTH)
        group:SetHeight(SLOTS * SLOT_HEIGHT + 24)
        group:SetPoint("TOPLEFT", frame, "TOPLEFT", 14 + col * (GROUP_WIDTH + 6), -36 - row * (SLOTS * SLOT_HEIGHT + 30))
        group:SetBackdrop(BACKDROP)
        local label = group:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
        label:SetPoint("TOPLEFT", group, "TOPLEFT", 8, -6)
        label:SetText("Group " .. g)
        slotButtons[g] = {}
        for s = 1, SLOTS do
            local cell = Cell(group, GROUP_WIDTH - 12)
            cell:SetPoint("TOPLEFT", group, "TOPLEFT", 6, -18 - (s - 1) * SLOT_HEIGHT)
            cell.g = g
            cell.s = s
            cell:SetScript("OnClick", function() RB:ClickSlot(this.g, this.s, arg1) end)
            slotButtons[g][s] = cell
        end
    end

    local benchTop = -36 - 2 * (SLOTS * SLOT_HEIGHT + 30) - 4
    local benchLabel = frame:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
    benchLabel:SetPoint("TOPLEFT", frame, "TOPLEFT", 16, benchTop)
    benchLabel:SetText("Bench")

    RB.count = frame:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    RB.count:SetPoint("LEFT", benchLabel, "RIGHT", 12, 0)

    local bench = CreateFrame("Frame", nil, frame)
    bench:SetPoint("TOPLEFT", frame, "TOPLEFT", 14, benchTop - 14)
    bench:SetWidth(BENCH_COLUMNS * (BENCH_WIDTH + 2))
    bench:SetHeight(BENCH_ROWS * SLOT_HEIGHT)
    bench:EnableMouseWheel(true)
    bench:SetScript("OnMouseWheel", function()
        RB.benchOffset = math.max(0, RB.benchOffset - arg1 * BENCH_COLUMNS)
        RB:Draw()
    end)
    for n = 1, BENCH_COLUMNS * BENCH_ROWS do
        local col = math.mod(n - 1, BENCH_COLUMNS)
        local row = math.floor((n - 1) / BENCH_COLUMNS)
        local cell = Cell(bench, BENCH_WIDTH)
        cell:SetPoint("TOPLEFT", bench, "TOPLEFT", col * (BENCH_WIDTH + 2), -row * SLOT_HEIGHT)
        cell:SetScript("OnClick", function()
            if this.member then
                RB:ClickBench(this.member)
            end
        end)
        benchButtons[n] = cell
    end

    RB.hint = frame:CreateFontString(nil, "OVERLAY", "GameFontDisableSmall")
    RB.hint:SetPoint("TOPLEFT", bench, "BOTTOMLEFT", 2, -4)

    local actions = {
        { "Load saved", 84, function()
            RB:LoadFromRoster()
            RB:Draw()
            RB:SetStatus("Seats loaded from the subgroups the server has.")
        end },
        { "Auto-fill", 74, function()
            RB:AutoFill()
            RB:Draw()
        end },
        { "Clear", 56, function()
            RB.plan = EmptyPlan()
            RB.held = nil
            RB:Draw()
        end },
        { "Save plan", 80, function() RB:Save() end },
        { "Summon raid", 90, function() RB:Summon() end },
        { "Dismiss others", 104, function() RB:DismissUnplanned() end },
        { "Dismiss all", 84, function()
            RB:Send(".raidguild dismiss")
            RB:SetStatus("Dismissing everyone.")
        end },
    }
    local previous = nil
    for n = 1, table.getn(actions) do
        local action = actions[n]
        local button = Button(frame, action[1], action[2])
        if previous then
            button:SetPoint("LEFT", previous, "RIGHT", 4, 0)
        else
            button:SetPoint("BOTTOMLEFT", frame, "BOTTOMLEFT", 14, 30)
        end
        button:SetScript("OnClick", action[3])
        previous = button
    end

    RB.status = frame:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    RB.status:SetPoint("BOTTOMLEFT", frame, "BOTTOMLEFT", 16, 12)
    RB.status:SetPoint("BOTTOMRIGHT", frame, "BOTTOMRIGHT", -16, 12)
    RB.status:SetJustifyH("LEFT")
end

function RB:OnRoster()
    if not self.planReady then
        self.planReady = true
        if RaidBuilderPlan and table.getn(self:Planned()) == 0 then
            self.plan = RaidBuilderPlan
            for g = 1, GROUPS do
                self.plan[g] = self.plan[g] or {}
            end
        end
        if table.getn(self:Planned()) == 0 then
            self:LoadFromRoster()
        end
    end
    self:Prune()
    self:Draw()
end

BuildWindow()
RB.plan = EmptyPlan()

SLASH_RAIDBUILDER1 = "/raidbuilder"
SLASH_RAIDBUILDER2 = "/rb"
SlashCmdList["RAIDBUILDER"] = function()
    if frame:IsVisible() then
        frame:Hide()
        return
    end
    RB:RequestRoster()
    RB:Draw()
    frame:Show()
end
