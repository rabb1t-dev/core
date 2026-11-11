-- GuildManager: the roster tab
--
-- Every member on one scrolling list, and the selected one in full beside it: role, talent build,
-- raid subgroup, a rename, the buttons that summon, dismiss, respec and retire it, and what it is
-- wearing and carrying. Gear is read from the server, so it is there for a member who is offline.

local GM = GuildManager

local panel = CreateFrame("Frame", "GuildManagerRosterPanel", UIParent)
local Roster = { selected = nil, filter = "all", gear = {}, pendingGear = {} }
GM.Roster = Roster

local LIST_WIDTH = 330
local LIST_ROWS = 19
local ROW_HEIGHT = 20

local CARRIED_COLUMNS = 11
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
    self.pendingGear[name] = { items = {}, carried = {} }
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
        SetItem(detail.carried[n], item and item.id, 0, 0, item and item.count, nil, nil)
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

    local race = GM.RACES[member.race]
    local class = GM.CLASSES[member.classId]
    detail.title:SetText(GM.ClassText(member.classId, member.name))
    detail.subtitle:SetText((race and race.name or "?") .. " " .. (class and class.name or "?") ..
                            "  " .. StatusText(member))
    GM.FitText(detail.roleButton, GM.ROLE_LABELS[member.role] or member.role)
    GM.FitText(detail.specButton, member.spec or "Default for role")
    GM.FitText(detail.groupButton, member.subgroup > 0 and ("Group " .. member.subgroup) or "Any")
    detail.renameBox:SetText("")

    if member.online then
        detail.summon:Disable()
        detail.dismiss:Enable()
        detail.respec:Enable()
        detail.retire:Disable()
        detail.rename:Disable()
    else
        if member.provisioned then
            detail.summon:Enable()
        else
            detail.summon:Disable()
        end
        detail.dismiss:Disable()
        detail.respec:Disable()
        detail.retire:Enable()
        detail.rename:Enable()
    end

    self:DrawGear()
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

StaticPopupDialogs["GUILDMANAGER_RETIRE"] = {
    text = "Retire %s? They leave the roster and the guild. The character and its gear are kept, " ..
           "and adding the name back later brings them back.",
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

    local function Caption(label, x, y)
        local text = GM.Label(body, label, "GameFontNormalSmall")
        text:SetPoint("TOPLEFT", body, "TOPLEFT", x, y)
        return text
    end

    Caption("Role", 14, -56)
    detail.roleButton = GM.Button(body, "", 110)
    detail.roleButton:SetPoint("TOPLEFT", body, "TOPLEFT", 56, -52)
    detail.roleButton:SetScript("OnClick", function() PickRole(this) end)

    Caption("Raid group", 184, -56)
    detail.groupButton = GM.Button(body, "", 80)
    detail.groupButton:SetPoint("TOPLEFT", body, "TOPLEFT", 250, -52)
    detail.groupButton:SetScript("OnClick", function() PickGroup(this) end)

    Caption("Build", 14, -80)
    detail.specButton = GM.Button(body, "", 274)
    detail.specButton:SetPoint("TOPLEFT", body, "TOPLEFT", 56, -76)
    detail.specButton:SetScript("OnClick", function() PickBuild(this) end)

    Caption("Rename", 14, -104)
    detail.renameBox = GM.EditBox(body, 110, 12)
    detail.renameBox:SetPoint("TOPLEFT", body, "TOPLEFT", 62, -102)
    detail.rename = GM.Button(body, "Rename", 70)
    detail.rename:SetPoint("LEFT", detail.renameBox, "RIGHT", 8, 0)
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
    detail.summon = GM.Button(body, "Summon", 80)
    detail.summon:SetPoint("TOPLEFT", body, "TOPLEFT", 14, -128)
    detail.summon:SetScript("OnClick", function()
        local member = Selected()
        if member then
            GM:Send(".raidguild summon " .. me .. " " .. member.name)
        end
    end)

    detail.dismiss = GM.Button(body, "Dismiss", 80)
    detail.dismiss:SetPoint("LEFT", detail.summon, "RIGHT", 6, 0)
    detail.dismiss:SetScript("OnClick", function()
        local member = Selected()
        if member then
            GM:Send(".raidguild dismiss " .. member.name)
        end
    end)

    detail.respec = GM.Button(body, "Respec now", 90)
    detail.respec:SetPoint("LEFT", detail.dismiss, "RIGHT", 6, 0)
    detail.respec:SetScript("OnClick", function()
        local member = Selected()
        if member then
            GM:Send(".raidguild respec " .. member.name)
        end
    end)

    detail.retire = GM.Button(body, "Retire", 70)
    detail.retire:SetPoint("LEFT", detail.respec, "RIGHT", 6, 0)
    detail.retire:SetScript("OnClick", function()
        local member = Selected()
        if member then
            Roster.retiring = member.name
            StaticPopup_Show("GUILDMANAGER_RETIRE", member.name)
        end
    end)

    detail.sheetButton = GM.Button(body, "Character sheet", 120, 18)
    detail.sheetButton:SetPoint("TOPLEFT", body, "TOPLEFT", 14, -160)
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

    local refresh = GM.Button(body, "Refresh gear", 96, 18)
    refresh:SetPoint("TOPRIGHT", body, "TOPRIGHT", -12, -160)
    refresh:SetScript("OnClick", function()
        local member = Selected()
        if member and member.provisioned then
            Roster:RequestGear(member.name)
            Roster:DrawGear()
        end
    end)

    local SIZE = 30
    local STEP = 34

    local bagsLabel = GM.Label(body, "Bags", "GameFontNormalSmall")
    bagsLabel:SetPoint("TOPLEFT", body, "TOPLEFT", 16, -190)
    detail.slots = {}
    for n = 1, 4 do
        local button = ItemButton(body, SIZE)
        button:SetPoint("TOPLEFT", body, "TOPLEFT", 56 + (n - 1) * STEP, -184)
        detail.slots[18 + n] = button
    end

    local carriedLabel = GM.Label(body, "Carried", "GameFontNormalSmall")
    carriedLabel:SetPoint("TOPLEFT", body, "TOPLEFT", 16, -226)
    detail.gearNote = GM.Label(body, "", "GameFontDisableSmall")
    detail.gearNote:SetPoint("LEFT", carriedLabel, "RIGHT", 10, 0)

    detail.carried = {}
    for n = 1, CARRIED_SLOTS do
        local button = ItemButton(body, SIZE)
        local col = math.mod(n - 1, CARRIED_COLUMNS)
        local row = math.floor((n - 1) / CARRIED_COLUMNS)
        button:SetPoint("TOPLEFT", body, "TOPLEFT", 16 + col * (STEP + 2), -242 - row * STEP)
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
    adder:Hide()

    local title = GM.Label(adder, "Add a guild member", "GameFontNormal")
    title:SetPoint("TOP", adder, "TOP", 0, -12)

    local nameLabel = GM.Label(adder, "Name", "GameFontNormalSmall")
    nameLabel:SetPoint("TOPLEFT", adder, "TOPLEFT", 16, -42)
    adder.nameBox = GM.EditBox(adder, 150, 12)
    adder.nameBox:SetPoint("TOPLEFT", adder, "TOPLEFT", 90, -38)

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
        GM:SetStatus("Creating " .. name .. ". Summon them to dress them with .raidguild outfit.")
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

function Roster:Refresh()
    local items = self:Items()
    self.list:SetItems(items)
    self.countText:SetText(table.getn(items) .. " of " .. table.getn(GM.roster))
    self:DrawDetail()
end

BuildPanel()
Roster:DrawDetail()
GM:AddTab("Roster", panel)

GM:On("roster", function()
    if Roster.selected and not GM.rosterByName[Roster.selected] then
        Roster.selected = nil
    end
    Roster:Refresh()
    GM:SetStatus("Roster: " .. table.getn(GM.roster) .. " members.")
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
