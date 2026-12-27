-- GuildManager: the roster tab
--
-- Every member on one scrolling list, and the selected one in full beside it: role, talent build,
-- raid subgroup, a rename, the buttons that summon, dismiss, respec and retire it, and what it is
-- wearing and carrying. Gear is read from the server, so it is there for a member who is offline.

local GM = GuildManager

local panel = CreateFrame("Frame", "GuildManagerRosterPanel", UIParent)
local Roster = { selected = nil, filter = "all", gear = {}, pendingGear = {}, settling = {} }
GM.Roster = Roster

-- The reply to a summon or a dismiss only says it has begun. A summoned member logs in on the bot
-- manager's next update, a second or more later, and a dismissed one on its session's next update,
-- so the roster read that follows the reply can still show the old state. The member is asked
-- after until it shows the new one or the wait runs out.
local SETTLE_POLL = 1.5
local SETTLE_LIMIT = 15
local GROUP_SETTLE = 1

local LIST_WIDTH = 330
local LIST_ROWS = 21
local ROW_HEIGHT = 20

local CARRIED_COLUMNS = 8
local CARRIED_SLOTS = CARRIED_COLUMNS * 6
local FILTERS = {
    { key = "all",      text = "Everyone" },
    { key = "here",     text = "Summoned" },
    { key = "tank",     text = "Tanks" },
    { key = "healer",   text = "Healers" },
    { key = "meleedps", text = "Melee DPS" },
    { key = "rangedps", text = "Ranged DPS" },
}

local ROLE_SORT = { tank = 1, healer = 2, meleedps = 3, rangedps = 4, auto = 5 }

----------------------------------------------------------------------------------------------------
-- The list
----------------------------------------------------------------------------------------------------

local function Matches(member, filter)
    if filter == "all" then
        return true
    end
    if filter == "here" then
        return member.online
    end
    if GM.ROLE_LABELS[filter] then
        return member.role == filter
    end
    local _, _, classId = string.find(filter, "^class(%d+)$")
    return classId and member.classId == tonumber(classId)
end

function Roster:Items()
    local items = {}
    for n = 1, table.getn(GM.roster) do
        if Matches(GM.roster[n], self.filter) then
            table.insert(items, GM.roster[n])
        end
    end
    table.sort(items, function(a, b)
        local ra = ROLE_SORT[a.role] or 9
        local rb = ROLE_SORT[b.role] or 9
        if ra ~= rb then
            return ra < rb
        end
        return a.name < b.name
    end)
    return items
end

local function StatusText(member)
    local settling = Roster.settling[member.name]
    if settling then
        return settling.online and "|cffffd040arriving|r" or "|cffffd040leaving|r"
    end
    if not member.provisioned then
        return "|cffff8040not created|r"
    end
    if member.online then
        return "|cff40ff40summoned|r"
    end
    return "|cff888888offline|r"
end

local function BuildRow(row)
    row.icon = row:CreateTexture(nil, "ARTWORK")
    row.icon:SetWidth(16)
    row.icon:SetHeight(16)
    row.icon:SetPoint("LEFT", row, "LEFT", 3, 0)
    row.icon:SetTexCoord(0.07, 0.93, 0.07, 0.93)

    row.name = GM.Label(row, "", "GameFontHighlightSmall")
    row.name:SetPoint("LEFT", row, "LEFT", 24, 0)
    row.name:SetWidth(84)

    row.role = GM.Label(row, "", "GameFontHighlightSmall")
    row.role:SetPoint("LEFT", row, "LEFT", 110, 0)
    row.role:SetWidth(64)

    row.spec = GM.Label(row, "", "GameFontDisableSmall")
    row.spec:SetPoint("LEFT", row, "LEFT", 176, 0)
    row.spec:SetWidth(84)

    row.state = GM.Label(row, "", "GameFontHighlightSmall")
    row.state:SetPoint("LEFT", row, "LEFT", 262, 0)
    row.state:SetWidth(52)

    row.selection = row:CreateTexture(nil, "BORDER")
    row.selection:SetAllPoints(row)
    row.selection:SetTexture(1, 0.82, 0, 0.18)

    row:SetScript("OnClick", function()
        Roster:Select(this.member and this.member.name)
    end)
end

local function DrawRow(row, member)
    row.member = member
    row.icon:SetTexture(GM.CLASS_ICONS[member.classId] or "Interface\\Icons\\INV_Misc_QuestionMark")
    row.name:SetText(GM.ClassText(member.classId, member.name))
    row.role:SetText(GM.ROLE_LABELS[member.role] or member.role)
    row.spec:SetText(member.spec or "default")
    row.state:SetText(StatusText(member))
    if member.name == Roster.selected then
        row.selection:Show()
    else
        row.selection:Hide()
    end
end

----------------------------------------------------------------------------------------------------
-- The detail panel
----------------------------------------------------------------------------------------------------

local detail = CreateFrame("Frame", nil, panel)

local function Selected()
    return Roster.selected and GM.rosterByName[Roster.selected] or nil
end

function Roster:Select(name)
    self.selected = name
    GM.HidePicker()
    self.list:Refresh()
    self:DrawDetail()
    local member = Selected()
    if member and member.provisioned then
        self:RequestGear(member.name)
    end
    if not GM.Sheet then
        return
    end
    if member and GM.frame:IsShown() then
        GM.Sheet:Open(member.name)
    else
        GM.Sheet:SetMember(nil)
    end
end

function Roster:RequestGear(name)
    self.pendingGear[name] = { items = {}, carried = {}, at = GetTime() }
    GM:Send(".raidguild gear " .. name)
end

GM:Handle("gearitem", function(text)
    local name = GM.Lead(text, "name")
    local pending = name and Roster.pendingGear[name]
    if not pending then
        return
    end
    local slot = tonumber(GM.Field(text, "slot") or "")
    if slot then
        pending.items[slot] = {
            id = tonumber(GM.Field(text, "item") or "") or 0,
            enchant = tonumber(GM.Field(text, "enchant") or "") or 0,
            suffix = tonumber(GM.Field(text, "suffix") or "") or 0,
        }
    end
end)

GM:Handle("carried", function(text)
    local name = GM.Lead(text, "name")
    local pending = name and Roster.pendingGear[name]
    if not pending then
        return
    end
    table.insert(pending.carried, {
        id = tonumber(GM.Field(text, "item") or "") or 0,
        count = tonumber(GM.Field(text, "count") or "") or 1,
        enchant = tonumber(GM.Field(text, "enchant") or "") or 0,
    })
end)

-- Stats arrive as two lines of key=value; numbers stay strings except the ones drawn as such.
local function ReadStats(pending, text)
    pending.stats = pending.stats or {}
    for key, value in string.gfind(text, " (%l+)=(%S+)") do
        if key ~= "name" then
            pending.stats[key] = value
        end
    end
    local stats = pending.stats
    stats.live = stats.live == "1" or stats.live == true
    stats.saved = stats.saved == "1" or stats.saved == true
    stats.powertype = tonumber(stats.powertype or "") or stats.powertype
    if type(stats.res) == "string" then
        local res = {}
        for value in string.gfind(stats.res, "(%-?%d+)") do
            table.insert(res, tonumber(value))
        end
        stats.res = res
    end
end

GM:Handle("gearstats", function(text)
    local name = GM.Lead(text, "name")
    if name and Roster.pendingGear[name] then
        ReadStats(Roster.pendingGear[name], text)
    end
end)

GM:Handle("gearcombat", function(text)
    local name = GM.Lead(text, "name")
    if name and Roster.pendingGear[name] then
        ReadStats(Roster.pendingGear[name], text)
    end
end)

GM:Handle("gear", function(text)
    local name = GM.Lead(text, "name")
    if not name or not Roster.pendingGear[name] then
        return
    end
    Roster.gear[name] = Roster.pendingGear[name]
    Roster.pendingGear[name] = nil
    Roster.iconRetryUntil = GetTime() + 8
    if name == Roster.selected then
        Roster:DrawGear()
    end
end)

-- The reply to Gear up, Restock and Reset gear. A named line is one member. The trailing
-- summary has no name. Reset gear is the only one of the three that replaces a whole set, so
-- its summary is the line worth keeping; the others already said what they did per member.
GM:Handle("outfit", function(text)
    local name = GM.Lead(text, "name")
    if not name then
        local kind = Roster.outfitKind
        Roster.outfitKind = nil
        if kind == "reset" then
            local members = GM.Field(text, "members") or "0"
            local skipped = GM.Field(text, "skipped") or "0"
            -- One member was asked for, and its own line already said what changed. The summary
            -- only matters when that member could not be reset.
            if members == "0" then
                GM:SetStatus("Reset gear: " .. (Roster.resetting or "the member") ..
                             " was left as is (not summoned or in combat).")
            end
            Roster.resetting = nil
            if Roster.selected then
                Roster:RequestGear(Roster.selected)
            end
        end
        return
    end
    if GM.Field(text, "restocked") then
        local msg = name .. " restocked: " .. (GM.Field(text, "mana") or "0") .. " mana and " ..
                    (GM.Field(text, "health") or "0") .. " health potions"
        local fire = GM.Field(text, "fire")
        if fire then
            msg = msg .. " and " .. fire .. " fire protection"
        end
        GM:SetStatus(msg .. ".")
    end
    local filled = tonumber(GM.Field(text, "filled") or "")
    if filled ~= nil then
        local empty = GM.Field(text, "empty")
        local msg
        if Roster.outfitKind == "reset" then
            local cleared = GM.Field(text, "cleared") or "0"
            msg = name .. ": replaced " .. cleared .. " pieces, " .. filled .. " slots filled"
        else
            msg = name .. " geared: " .. filled .. " slot" .. ((filled == 1) and "" or "s") .. " filled"
        end
        if empty and empty ~= "0" then
            msg = msg .. ", " .. empty .. " left empty (nothing suitable in range)"
        end
        GM:SetStatus(msg .. ".")
    end
    if name == Roster.selected and Roster.outfitKind ~= "reset" then
        Roster:RequestGear(name)
    end
end)

local function ItemButton(parent, size)
    local button = CreateFrame("Button", nil, parent)
    button:SetWidth(size)
    button:SetHeight(size)
    button.icon = button:CreateTexture(nil, "ARTWORK")
    button.icon:SetAllPoints(button)
    button.count = button:CreateFontString(nil, "OVERLAY", "NumberFontNormalSmall")
    button.count:SetPoint("BOTTOMRIGHT", button, "BOTTOMRIGHT", -1, 1)
    local border = button:CreateTexture(nil, "OVERLAY")
    border:SetTexture("Interface\\Buttons\\UI-Quickslot2")
    border:SetPoint("TOPLEFT", button, "TOPLEFT", -size * 0.3, size * 0.3)
    border:SetPoint("BOTTOMRIGHT", button, "BOTTOMRIGHT", size * 0.3, -size * 0.3)
    button:SetScript("OnEnter", function()
        GameTooltip:SetOwner(this, "ANCHOR_RIGHT")
        if this.link then
            GM.ShowItemTooltip(this.link, Roster.selected)
        elseif this.emptyText then
            GameTooltip:SetText(this.emptyText, 0.6, 0.6, 0.6)
        end
        GameTooltip:Show()
    end)
    button:SetScript("OnLeave", function() GameTooltip:Hide() end)
    return button
end

local function SetItem(button, id, enchant, suffix, count, emptyArt, emptyText)
    if id and id > 0 then
        GM.PrimeItem(id)
        button.icon:SetTexture(GM.ItemIcon(id) or "Interface\\Icons\\INV_Misc_QuestionMark")
        button.icon:SetVertexColor(1, 1, 1)
        button.link = GM.ItemLink(id, enchant, suffix)
        button.itemId = id
        button.count:SetText((count and count > 1) and count or "")
    else
        button.icon:SetTexture(emptyArt or "Interface\\PaperDoll\\UI-Backpack-EmptySlot")
        button.icon:SetVertexColor(0.6, 0.6, 0.6)
        button.link = nil
        button.itemId = nil
        button.count:SetText("")
    end
    button.emptyText = emptyText
end

function Roster:DrawGear()
    local member = Selected()
    local gear = member and self.gear[member.name]

    for slot = 19, 22 do
        local item = gear and gear.items[slot]
        SetItem(detail.slots[slot], item and item.id, item and item.enchant, item and item.suffix, nil,
                "Interface\\PaperDoll\\UI-PaperDoll-Slot-Bag", "Bag slot (empty)")
    end

    local carried = gear and gear.carried or {}
    for n = 1, CARRIED_SLOTS do
        local item = carried[n]
        SetItem(detail.carried[n], item and item.id, item and item.enchant, 0, item and item.count, nil, nil)
        if item then
            detail.carried[n]:Show()
        else
            detail.carried[n]:Hide()
        end
    end

    local note = ""
    if not member then
        note = ""
    elseif not member.provisioned then
        note = "No character yet, so nothing carried."
    elseif not gear then
        note = "Reading..."
    else
        local extra = table.getn(carried) - CARRIED_SLOTS
        note = table.getn(carried) .. " kinds of item" ..
               ((extra > 0) and (", " .. extra .. " more not shown") or "") ..
               (member.online and "" or "  |cff888888(as of the last save)|r")
    end
    detail.gearNote:SetText(note)

    if GM.Sheet then
        GM.Sheet:Draw()
    end
end

function Roster:DrawDetail()
    local member = Selected()
    if not member then
        detail.empty:Show()
        detail.body:Hide()
        return
    end
    detail.empty:Hide()
    detail.body:Show()

    detail.title:SetText(GM.ClassText(member.classId, member.name))
    GM.FitText(detail.roleButton, GM.ROLE_LABELS[member.role] or member.role)
    GM.FitText(detail.specButton, member.spec or "Default for role")
    GM.FitText(detail.groupButton, member.subgroup > 0 and ("Group " .. member.subgroup) or "Any")
    detail.renameBox:SetText("")

    self:DrawState()
end

local function SetEnabled(button, enabled)
    if enabled then
        button:Enable()
    else
        button:Disable()
    end
end

-- Every button whose use depends on the member's state. A member still arriving or leaving has
-- none of them until the server says which it is.
function Roster:DrawButtons()
    local member = Selected()
    if not member then
        return
    end
    local settled = not self.settling[member.name]
    local online = member.online and settled
    local offline = not member.online and settled
    SetEnabled(detail.summon, offline and member.provisioned)
    SetEnabled(detail.dismiss, online)
    SetEnabled(detail.respec, online)
    SetEnabled(detail.gearup, online)
    SetEnabled(detail.resetGear, online)
    SetEnabled(detail.restock, online)
    SetEnabled(detail.retire, offline)
    SetEnabled(detail.rename, offline)
    SetEnabled(detail.refreshGear, member.provisioned)
end

-- The parts of the detail that follow the member coming and going. Unlike DrawDetail it leaves
-- the rename box alone, since it runs while someone may be typing in it.
function Roster:DrawState()
    local member = Selected()
    if not member then
        return
    end
    local race = GM.RACES[member.race]
    local class = GM.CLASSES[member.classId]
    detail.subtitle:SetText((race and race.name or "?") .. " " .. (class and class.name or "?") ..
                            "  " .. StatusText(member))
    self:DrawButtons()
    self:DrawGear()
end

function Roster:Expect(name, online)
    self.settling[name] = { online = online, untilTime = GetTime() + SETTLE_LIMIT }
    self:PollStatus(SETTLE_POLL)
    self:RefreshState()
end

-- Drops what has settled or waited too long, and reports whether anything is still waited on.
function Roster:Settle()
    local now = GetTime()
    local pending = false
    for name, want in pairs(self.settling) do
        local member = GM.rosterByName[name]
        if not member or member.online == want.online or now > want.untilTime then
            self.settling[name] = nil
        else
            pending = true
        end
    end
    return pending
end

function Roster:PollStatus(delay)
    local at = GetTime() + delay
    if not self.nextStatus or at < self.nextStatus then
        self.nextStatus = at
    end
end

local function PickRole(anchor)
    local member = Selected()
    if not member then
        return
    end
    local class = GM.CLASSES[member.classId]
    local entries = { { text = "Auto (from talents)", value = "auto" } }
    for n = 1, table.getn(class.roles) do
        local role = class.roles[n]
        table.insert(entries, { text = GM.ROLE_LABELS[role], value = role })
    end
    GM.ShowPicker(anchor, entries, function(role)
        GM:Send(".raidguild set " .. member.name .. " role " .. role)
        GM:SetStatus(member.name .. " will be " .. GM.ROLE_LABELS[role] .. " from the next summon.")
    end)
end

local function PickBuild(anchor)
    local member = Selected()
    if not member then
        return
    end
    local builds = GM:BuildsForClass(member.classId)
    local entries = { { text = "|cff888888Default for role|r", value = "-" } }
    for n = 1, table.getn(builds) do
        local build = builds[n]
        local text = build.name .. "  |cff888888" .. (GM.ROLE_LABELS[build.role] or "") .. "|r"
        if not build.ordered then
            text = text .. " |cffff8040(level 60 only)|r"
        end
        table.insert(entries, { text = text, value = build.name })
    end
    GM.ShowPicker(anchor, entries, function(spec)
        local label = (spec == "-") and "the default build" or spec
        GM:Send(".raidguild spec " .. member.name .. " " .. spec)
        if member.online then
            GM:Send(".raidguild respec " .. member.name)
            GM:SetStatus(member.name .. " is respeccing to " .. label .. " now.")
        else
            GM:SetStatus(member.name .. " will arrive with " .. label .. " at the next summon.")
        end
    end)
end

local function PickGroup(anchor)
    local member = Selected()
    if not member then
        return
    end
    local entries = { { text = "Any group", value = 0 } }
    for n = 1, 8 do
        table.insert(entries, { text = "Group " .. n, value = n })
    end
    GM.ShowPicker(anchor, entries, function(group)
        GM:Send(".raidguild set " .. member.name .. " subgroup " .. group)
    end)
end

StaticPopupDialogs["GUILDMANAGER_RESET_GEAR"] = {
    text = "Reset gear on %s? What they are wearing is replaced with a new pre-raid set. " ..
           "Bags stay.",
    button1 = "Reset gear",
    button2 = "Cancel",
    OnAccept = function()
        local name = Roster.resetting
        if name then
            Roster.outfitKind = "reset"
            GM:Send(".raidguild outfit " .. name .. " reset")
            GM:SetStatus("Resetting gear on " .. name .. "...")
        end
    end,
    timeout = 0,
    whileDead = 1,
    hideOnEscape = 1,
}

StaticPopupDialogs["GUILDMANAGER_RETIRE"] = {
    text = "Retire %s? The character is deleted for good, gear and all, and cannot be brought back. " ..
           "The name is free to make again as any race and class.",
    button1 = "Retire",
    button2 = "Cancel",
    OnAccept = function()
        if Roster.retiring then
            GM:Send(".raidguild retire " .. Roster.retiring)
            Roster.selected = nil
            Roster.retiring = nil
        end
    end,
    timeout = 0,
    whileDead = 1,
    hideOnEscape = 1,
}

local function BuildDetail()
    detail:SetPoint("TOPLEFT", panel, "TOPLEFT", LIST_WIDTH + 18, 0)
    detail:SetPoint("BOTTOMRIGHT", panel, "BOTTOMRIGHT", 0, 0)
    detail:SetBackdrop(GM.BACKDROP)

    detail.empty = GM.Label(detail, "Choose a member on the left.", "GameFontDisable")
    detail.empty:SetPoint("CENTER", detail, "CENTER", 0, 0)

    local body = CreateFrame("Frame", nil, detail)
    body:SetAllPoints(detail)
    detail.body = body

    detail.title = GM.Label(body, "", "GameFontNormalLarge")
    detail.title:SetPoint("TOPLEFT", body, "TOPLEFT", 14, -12)
    detail.subtitle = GM.Label(body, "", "GameFontHighlightSmall")
    detail.subtitle:SetPoint("TOPLEFT", detail.title, "BOTTOMLEFT", 0, -4)

    -- The pane is laid out on one grid. Captions sit in a column at the left edge, centred on
    -- their row; every control starts at FIELD_X; everything ends at RIGHT_X. Rows are ROW_HEIGHT
    -- tall with ROW_GAP between them.
    local LEFT_X = 14
    local FIELD_X = 84
    local RIGHT_X = 410
    local CONTROL_HEIGHT = 22
    local ROW_STEP = CONTROL_HEIGHT + 4

    local function Caption(label, x, y)
        local text = GM.Label(body, label, "GameFontNormalSmall")
        text:SetPoint("LEFT", body, "TOPLEFT", x, y - CONTROL_HEIGHT / 2)
        return text
    end

    local rowY = -52
    Caption("Role", LEFT_X, rowY)
    detail.roleButton = GM.Button(body, "", 140, CONTROL_HEIGHT)
    detail.roleButton:SetPoint("TOPLEFT", body, "TOPLEFT", FIELD_X, rowY)
    detail.roleButton:SetScript("OnClick", function() PickRole(this) end)

    detail.groupButton = GM.Button(body, "", 100, CONTROL_HEIGHT)
    detail.groupButton:SetPoint("TOPRIGHT", body, "TOPLEFT", RIGHT_X, rowY)
    local groupCaption = GM.Label(body, "Raid group", "GameFontNormalSmall")
    groupCaption:SetPoint("RIGHT", detail.groupButton, "LEFT", -8, 0)
    detail.groupButton:SetScript("OnClick", function() PickGroup(this) end)

    rowY = rowY - ROW_STEP
    Caption("Build", LEFT_X, rowY)
    detail.specButton = GM.Button(body, "", RIGHT_X - FIELD_X, CONTROL_HEIGHT)
    detail.specButton:SetPoint("TOPLEFT", body, "TOPLEFT", FIELD_X, rowY)
    detail.specButton:SetScript("OnClick", function() PickBuild(this) end)

    -- The edit box's border is drawn about 6 outside its frame on the left, so the frame is
    -- inset by that much to line the border up with the buttons above it.
    rowY = rowY - ROW_STEP
    Caption("Rename", LEFT_X, rowY)
    detail.rename = GM.Button(body, "Rename", 100, CONTROL_HEIGHT)
    detail.rename:SetPoint("TOPRIGHT", body, "TOPLEFT", RIGHT_X, rowY)
    detail.renameBox = GM.EditBox(body, RIGHT_X - 100 - 12 - FIELD_X - 6, 12)
    detail.renameBox:SetPoint("LEFT", body, "TOPLEFT", FIELD_X + 6, rowY - CONTROL_HEIGHT / 2)

    -- The actions, three columns of three, all one size. By column: being in the world,
    -- looking at the member, and what it wears and carries.
    local GRID_TOP = rowY - ROW_STEP - 8
    local GRID_GAP = 9
    local GRID_WIDTH = (RIGHT_X - LEFT_X - 2 * GRID_GAP) / 3
    local function Action(text, col, row)
        local button = GM.Button(body, text, GRID_WIDTH, CONTROL_HEIGHT)
        button:SetPoint("TOPLEFT", body, "TOPLEFT", LEFT_X + col * (GRID_WIDTH + GRID_GAP),
                        GRID_TOP - row * ROW_STEP)
        return button
    end
    detail.rename:SetScript("OnClick", function()
        local member = Selected()
        local newName = detail.renameBox:GetText()
        if member and newName ~= "" then
            GM:Send(".raidguild rename " .. member.name .. " " .. newName)
            Roster.selected = newName
            detail.renameBox:ClearFocus()
        end
    end)

    local me = UnitName("player")
    detail.summon = Action("Summon", 0, 0)
    detail.summon:SetScript("OnClick", function()
        local member = Selected()
        if member then
            GM:Send(".raidguild summon " .. me .. " " .. member.name)
            Roster:Expect(member.name, true)
        end
    end)

    detail.dismiss = Action("Dismiss", 0, 1)
    detail.dismiss:SetScript("OnClick", function()
        local member = Selected()
        if member then
            GM:Send(".raidguild dismiss " .. member.name)
            Roster:Expect(member.name, false)
        end
    end)

    detail.respec = Action("Respec now", 1, 1)
    detail.respec:SetScript("OnClick", function()
        local member = Selected()
        if member then
            GM:Send(".raidguild respec " .. member.name)
        end
    end)

    detail.retire = Action("Retire", 0, 2)
    detail.retire:SetScript("OnClick", function()
        local member = Selected()
        if member then
            Roster.retiring = member.name
            StaticPopup_Show("GUILDMANAGER_RETIRE", member.name)
        end
    end)

    detail.sheetButton = Action("Character sheet", 1, 0)
    detail.sheetButton:SetScript("OnClick", function()
        local member = Selected()
        if not member then
            return
        end
        if not GM.Sheet then
            GM:SetStatus("The character sheet did not load; restart the game so it reads GuildManager.toc again.")
            return
        end
        if GM.Sheet:IsOpen() then
            GM.Sheet:Close()
        else
            GM.Sheet:Open(member.name)
        end
    end)

    -- Re-reads what this member wears and carries. It does not change either, which is why the
    -- label says items rather than gear.
    local refresh = Action("Refresh items", 2, 2)
    detail.refreshGear = refresh
    refresh:SetScript("OnClick", function()
        local member = Selected()
        if member and member.provisioned then
            Roster:RequestGear(member.name)
            Roster:DrawGear()
        end
    end)

    -- Strips what the selected member wears and dresses it again from the pre-raid rules: blue at
    -- most, item level 64 at most. Bags are kept. Only this member; the rest of the roster is
    -- left alone.
    detail.resetGear = Action("Reset gear", 2, 1)
    detail.resetGear:SetScript("OnClick", function()
        local member = Selected()
        if not member or not member.provisioned then
            return
        end
        if not member.online then
            GM:SetStatus(member.name .. " must be summoned before its gear can be reset.")
            return
        end
        Roster.resetting = member.name
        StaticPopup_Show("GUILDMANAGER_RESET_GEAR", member.name)
    end)
    detail.resetGear:SetScript("OnEnter", function()
        GameTooltip:SetOwner(this, "ANCHOR_RIGHT")
        GameTooltip:AddLine("Reset gear", 1, 1, 1)
        GameTooltip:AddLine("New pre-raid set for this member only. Replaces what it is wearing. Bags stay.", 0.9, 0.9, 0.9, 1)
        GameTooltip:Show()
    end)
    detail.resetGear:SetScript("OnLeave", function() GameTooltip:Hide() end)

    -- Fills the empty slots of the selected member with the best in-band items for that spec and
    -- never touches a slot that already holds something, so it is safe to press more than once.
    -- It needs the member summoned, since armour cannot be changed on an offline character.
    detail.gearup = Action("Gear up", 2, 0)
    detail.gearup:SetScript("OnClick", function()
        local member = Selected()
        if not member or not member.provisioned then
            return
        end
        if not member.online then
            GM:SetStatus(member.name .. " must be summoned before it can be geared.")
            return
        end
        Roster.outfitKind = nil
        GM:Send(".raidguild outfit " .. member.name)
        GM:SetStatus("Gearing " .. member.name .. " (filling empty slots)...")
    end)

    -- Summon stocks a member once and a long run spends it. This refills potions and any
    -- missing consumables, touches nothing worn, and works mid-fight, so it only needs the member
    -- to be in the world. The reply re-reads the inventory, which is what redraws the Carried row.
    detail.restock = Action("Restock", 1, 2)
    detail.restock:SetScript("OnClick", function()
        local member = Selected()
        if not member or not member.provisioned then
            return
        end
        if not member.online then
            GM:SetStatus(member.name .. " must be summoned before it can be restocked.")
            return
        end
        Roster.outfitKind = nil
        GM:Send(".raidguild outfit " .. member.name .. " restock")
        GM:SetStatus("Restocking " .. member.name .. "...")
    end)

    -- Item icons share one step both ways, and start in the field column like every control.
    local SIZE = 30
    local STEP = 36

    rowY = GRID_TOP - 2 * ROW_STEP - CONTROL_HEIGHT - 14
    local bagsLabel = GM.Label(body, "Bags", "GameFontNormalSmall")
    bagsLabel:SetPoint("LEFT", body, "TOPLEFT", LEFT_X, rowY - SIZE / 2)
    detail.slots = {}
    for n = 1, 4 do
        local button = ItemButton(body, SIZE)
        button:SetPoint("TOPLEFT", body, "TOPLEFT", FIELD_X + (n - 1) * STEP, rowY)
        detail.slots[18 + n] = button
    end

    -- The note gets its own line above the icons, in the field column, so the caption column
    -- stays clear.
    rowY = rowY - SIZE - 12
    local carriedLabel = GM.Label(body, "Carried", "GameFontNormalSmall")
    carriedLabel:SetPoint("TOPLEFT", body, "TOPLEFT", LEFT_X, rowY)
    detail.gearNote = GM.Label(body, "", "GameFontDisableSmall")
    detail.gearNote:SetPoint("TOPLEFT", body, "TOPLEFT", FIELD_X, rowY)
    rowY = rowY - 16

    detail.carried = {}
    for n = 1, CARRIED_SLOTS do
        local button = ItemButton(body, SIZE)
        local col = math.mod(n - 1, CARRIED_COLUMNS)
        local row = math.floor((n - 1) / CARRIED_COLUMNS)
        button:SetPoint("TOPLEFT", body, "TOPLEFT", FIELD_X + col * STEP, rowY - row * STEP)
        detail.carried[n] = button
    end
end

----------------------------------------------------------------------------------------------------
-- Adding a member
----------------------------------------------------------------------------------------------------

local adder = CreateFrame("Frame", "GuildManagerAddMember", UIParent)
local draft = {}

local function DrawAdder()
    local race = GM.RACES[draft.race]
    local class = GM.CLASSES[draft.classId]
    adder.raceButton:SetText(race and race.name or "Race")
    adder.classButton:SetText(class and GM.ClassText(draft.classId, class.name) or "Class")
    adder.genderButton:SetText(draft.gender == 1 and "Female" or "Male")
    adder.roleButton:SetText(draft.role and GM.ROLE_LABELS[draft.role] or "Role")
end

local function BuildAdder()
    adder:SetWidth(300)
    adder:SetHeight(220)
    adder:SetPoint("CENTER", UIParent, "CENTER", 0, 40)
    adder:SetFrameStrata("DIALOG")
    adder:SetBackdrop(GM.BACKDROP)
    adder:EnableMouse(true)
    adder:SetMovable(true)
    adder:SetClampedToScreen(true)
    adder:RegisterForDrag("LeftButton")
    -- An open picker stays where it was anchored, so it would be left behind by the drag.
    adder:SetScript("OnDragStart", function()
        GM.HidePicker()
        this:StartMoving()
    end)
    adder:SetScript("OnDragStop", function() this:StopMovingOrSizing() end)
    adder:Hide()

    local title = GM.Label(adder, "Add a guild member", "GameFontNormal")
    title:SetPoint("TOP", adder, "TOP", 0, -12)

    local nameLabel = GM.Label(adder, "Name", "GameFontNormalSmall")
    nameLabel:SetPoint("TOPLEFT", adder, "TOPLEFT", 16, -42)
    adder.nameBox = GM.EditBox(adder, 134, 12)
    adder.nameBox:SetPoint("TOPLEFT", adder, "TOPLEFT", 90, -38)

    -- Asked of the server so the name comes from the same generator spawned bots are named by and
    -- is checked against the roster and the characters table before it is offered.
    local randomName = GM.Button(adder, "Random", 58, 20)
    randomName:SetPoint("LEFT", adder.nameBox, "RIGHT", 4, 0)
    randomName:SetScript("OnClick", function()
        adder.nameBox:ClearFocus()
        adder.nameAsked = GetTime()
        adder.note:SetText("Asking the server for a name...")
        GM:Send(".raidguild list randomname")
    end)

    adder.note = GM.Label(adder, "", "GameFontHighlightSmall")
    adder.note:SetPoint("TOPLEFT", adder, "TOPLEFT", 16, -168)
    adder.note:SetWidth(268)

    -- A server too old for randomname answers with something no handler here claims, or nothing.
    adder:SetScript("OnUpdate", function()
        if adder.nameAsked and GetTime() - adder.nameAsked > 10 then
            adder.nameAsked = nil
            adder.note:SetText("|cffff6060No name came back. Random names need the updated server.|r")
        end
    end)

    local function Picker(label, y, onClick)
        local text = GM.Label(adder, label, "GameFontNormalSmall")
        text:SetPoint("TOPLEFT", adder, "TOPLEFT", 16, y - 4)
        local button = GM.Button(adder, "", 150)
        button:SetPoint("TOPLEFT", adder, "TOPLEFT", 86, y)
        button:SetScript("OnClick", function() onClick(this) end)
        return button
    end

    adder.raceButton = Picker("Race", -64, function(anchor)
        local entries = {}
        for n = 1, table.getn(GM.RACE_ORDER) do
            local id = GM.RACE_ORDER[n]
            if GM.RACES[id].team == GM.MyTeam() then
                table.insert(entries, { text = GM.RACES[id].name, value = id })
            end
        end
        GM.ShowPicker(anchor, entries, function(id)
            draft.race = id
            draft.classId = nil
            draft.role = nil
            DrawAdder()
        end)
    end)

    adder.classButton = Picker("Class", -90, function(anchor)
        local race = GM.RACES[draft.race]
        if not race then
            return
        end
        local entries = {}
        for n = 1, table.getn(race.classes) do
            local id = race.classes[n]
            table.insert(entries, { text = GM.ClassText(id, GM.CLASSES[id].name), value = id })
        end
        GM.ShowPicker(anchor, entries, function(id)
            draft.classId = id
            draft.role = GM.CLASSES[id].roles[1]
            DrawAdder()
        end)
    end)

    adder.genderButton = Picker("Gender", -116, function()
        draft.gender = (draft.gender == 1) and 0 or 1
        DrawAdder()
    end)

    adder.roleButton = Picker("Role", -142, function(anchor)
        local class = GM.CLASSES[draft.classId]
        if not class then
            return
        end
        local entries = {}
        for n = 1, table.getn(class.roles) do
            table.insert(entries, { text = GM.ROLE_LABELS[class.roles[n]], value = class.roles[n] })
        end
        GM.ShowPicker(anchor, entries, function(role)
            draft.role = role
            DrawAdder()
        end)
    end)

    local create = GM.Button(adder, "Create", 90)
    create:SetPoint("BOTTOMLEFT", adder, "BOTTOMLEFT", 40, 14)
    create:SetScript("OnClick", function()
        local name = adder.nameBox:GetText()
        if name == "" or not draft.race or not draft.classId or not draft.role then
            GM:SetStatus("A new member needs a name, a race, a class and a role.")
            return
        end
        GM:Send(".raidguild add " .. name .. " " .. draft.race .. " " .. draft.classId .. " " ..
                (draft.gender or 0) .. " " .. draft.role)
        GM:Send(".raidguild provision " .. name)
        GM:SetStatus("Creating " .. name .. ". Summon them, then press Gear up to dress them.")
        Roster.selected = string.upper(string.sub(name, 1, 1)) .. string.lower(string.sub(name, 2))
        GM.HidePicker()
        adder:Hide()
    end)

    local cancel = GM.Button(adder, "Cancel", 90)
    cancel:SetPoint("BOTTOMRIGHT", adder, "BOTTOMRIGHT", -40, 14)
    cancel:SetScript("OnClick", function()
        GM.HidePicker()
        adder:Hide()
    end)
end

GM:Handle("randomname", function(text)
    adder.nameAsked = nil
    local name = GM.Lead(text, "name")
    if name and adder.nameBox and adder:IsVisible() then
        adder.nameBox:SetText(name)
        adder.note:SetText("")
    end
end)

-- A server from before randomname ignores the word and answers `.raidguild list` with the roster.
GM:On("roster", function()
    if adder.nameAsked then
        adder.nameAsked = nil
        adder.note:SetText("|cffff6060Random names need the updated server.|r")
    end
end)

GM:On("error", function(text)
    if adder.nameAsked and string.find(text, "^RaidGuild: no unused name") then
        adder.nameAsked = nil
        adder.note:SetText("|cffff6060No unused name came up, click Random again.|r")
    end
end)

----------------------------------------------------------------------------------------------------
-- Layout and wiring
----------------------------------------------------------------------------------------------------

local function FilterLabel()
    for n = 1, table.getn(FILTERS) do
        if FILTERS[n].key == Roster.filter then
            return FILTERS[n].text
        end
    end
    local _, _, classId = string.find(Roster.filter, "^class(%d+)$")
    local class = classId and GM.CLASSES[tonumber(classId)]
    return class and class.name or "Everyone"
end

local function BuildPanel()
    local showLabel = GM.Label(panel, "Show", "GameFontNormalSmall")
    showLabel:SetPoint("TOPLEFT", panel, "TOPLEFT", 4, -6)
    local filterButton = GM.Button(panel, "Everyone", 110)
    filterButton:SetPoint("TOPLEFT", panel, "TOPLEFT", 40, -2)
    filterButton:SetScript("OnClick", function()
        local entries = {}
        for n = 1, table.getn(FILTERS) do
            table.insert(entries, { text = FILTERS[n].text, value = FILTERS[n].key })
        end
        for n = 1, table.getn(GM.CLASS_ORDER) do
            local id = GM.CLASS_ORDER[n]
            table.insert(entries, { text = GM.ClassText(id, GM.CLASSES[id].name), value = "class" .. id })
        end
        GM.ShowPicker(this, entries, function(key)
            Roster.filter = key
            filterButton:SetText(FilterLabel())
            Roster:Refresh()
        end)
    end)

    Roster.countText = GM.Label(panel, "", "GameFontDisableSmall")
    Roster.countText:SetPoint("LEFT", filterButton, "RIGHT", 10, 0)

    local header = CreateFrame("Frame", nil, panel)
    header:SetPoint("TOPLEFT", panel, "TOPLEFT", 0, -30)
    header:SetWidth(LIST_WIDTH)
    header:SetHeight(14)
    local function Header(text, x)
        local label = GM.Label(header, text, "GameFontDisableSmall")
        label:SetPoint("LEFT", header, "LEFT", x, 0)
    end
    Header("Name", 24)
    Header("Role", 110)
    Header("Build", 176)
    Header("Status", 262)

    Roster.list = GM.ScrollList(panel, LIST_ROWS, ROW_HEIGHT, LIST_WIDTH, BuildRow, DrawRow)
    Roster.list:SetPoint("TOPLEFT", header, "BOTTOMLEFT", 0, -2)

    local add = GM.Button(panel, "Add member", 110)
    add:SetPoint("BOTTOMLEFT", panel, "BOTTOMLEFT", 0, 0)
    add:SetScript("OnClick", function()
        draft = { gender = 0 }
        adder.nameBox:SetText("")
        adder.nameAsked = nil
        adder.note:SetText("")
        DrawAdder()
        adder:Show()
    end)

    local refresh = GM.Button(panel, "Refresh", 80)
    refresh:SetPoint("LEFT", add, "RIGHT", 6, 0)
    refresh:SetScript("OnClick", function()
        GM:RequestRoster()
        GM:RequestBuilds()
    end)

    BuildDetail()
    BuildAdder()
end

function Roster:DrawList()
    local items = self:Items()
    self.list:SetItems(items)
    self.countText:SetText(table.getn(items) .. " of " .. table.getn(GM.roster))
end

function Roster:Refresh()
    self:DrawList()
    self:DrawDetail()
end

function Roster:RefreshState()
    self:DrawList()
    self:DrawState()
end

BuildPanel()
Roster:DrawDetail()
GM:AddTab("Roster", panel)

GM:On("roster", function()
    if Roster.selected and not GM.rosterByName[Roster.selected] then
        Roster.selected = nil
    end
    Roster:Settle()
    Roster:Refresh()
    GM:SetStatus("Roster: " .. table.getn(GM.roster) .. " members.")
end)

GM:On("online", function()
    Roster:Settle()
    Roster:RefreshState()
end)

-- A summon or dismiss the server refused will never settle, so it stops being waited on.
GM:On("error", function(text)
    local _, _, name = string.find(text, "^RaidGuild: cannot summon '([^']+)'")
    if not name then
        _, _, name = string.find(text, "^RaidGuild: cannot dismiss '([^']+)'")
    end
    if name then
        Roster.settling[name] = nil
    elseif string.find(text, "^RaidGuild: cannot summon to ") then
        for other, want in pairs(Roster.settling) do
            if want.online then
                Roster.settling[other] = nil
            end
        end
    else
        return
    end
    Roster:RefreshState()
end)

-- Summoned members join the group as they arrive and are taken out of it as they leave, so a
-- change to the group is a sign that who is in the world may have changed too.
local statusTimer = CreateFrame("Frame")
statusTimer:RegisterEvent("PARTY_MEMBERS_CHANGED")
statusTimer:RegisterEvent("RAID_ROSTER_UPDATE")
statusTimer:SetScript("OnEvent", function()
    if GM.frame:IsVisible() and table.getn(GM.roster) > 0 then
        Roster.groupChanged = true
        Roster:PollStatus(GROUP_SETTLE)
    end
end)
statusTimer:SetScript("OnUpdate", function()
    if not Roster.nextStatus or GetTime() < Roster.nextStatus or table.getn(GM.queue) > 0 then
        return
    end
    local pending = Roster:Settle()
    Roster.nextStatus = pending and (GetTime() + SETTLE_POLL) or nil
    if pending or Roster.groupChanged then
        Roster.groupChanged = nil
        GM:RequestStatus()
    else
        Roster:RefreshState()
    end
end)

GM:On("respec", function(text)
    local name = GM.Lead(text, "name")
    if GM.Field(text, "summoned") == "1" then
        GM:SetStatus(name .. " respecced to " .. (GM.Field(text, "spec") or "?") .. ".")
        if name == Roster.selected then
            Roster:RequestGear(name)
        end
    else
        GM:SetStatus(name .. " is not summoned; the build applies at the next summon.")
    end
end)

-- Icons for items the client had not seen arrive a moment after the tooltip primer asks.
-- The selected member's items are read again every few seconds while the panel is open and the
-- member is in the world. They used to be read only when the member was selected or one of this
-- panel's buttons changed them, so anything done another way -- a command typed in chat, a loot
-- roll, the bot dressing itself -- stayed out of date until the member was clicked again: Mogrim's
-- new main hand showed as an empty slot while he stood there wearing it. An offline member is read
-- from the last save, which does not change while it is offline, so it is not polled.
local GEAR_POLL_SECONDS = 4
local gearPoll = CreateFrame("Frame")
gearPoll:SetScript("OnUpdate", function()
    local open = panel:IsVisible() or (GuildManagerSheet and GuildManagerSheet:IsVisible())
    if not open or GetTime() < (Roster.nextGearPoll or 0) then
        return
    end
    Roster.nextGearPoll = GetTime() + GEAR_POLL_SECONDS
    local member = Selected()
    -- A request whose reply never came does not stop the polling for good.
    local pending = Roster.pendingGear[member and member.name or ""]
    if not member or not member.provisioned or not member.online or table.getn(GM.queue) > 0 or
       (pending and GetTime() - (pending.at or 0) < 10) then
        return
    end
    Roster:RequestGear(member.name)
end)

local iconTimer = CreateFrame("Frame")
iconTimer:SetScript("OnUpdate", function()
    if not Roster.iconRetryUntil or GetTime() > Roster.iconRetryUntil then
        return
    end
    if not Roster.nextIconCheck or GetTime() >= Roster.nextIconCheck then
        Roster.nextIconCheck = GetTime() + 0.5
        if panel:IsVisible() then
            Roster:DrawGear()
        end
    end
end)
