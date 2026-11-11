-- GuildManager: a guild member's character sheet
--
-- The client's own character frame, drawn for somebody else: its art, its slot positions, its
-- stat panels and a model in the middle. The stats come from the server, live for a member who
-- is summoned and as last saved for one who is not, because the client only knows its own.
--
-- The model is the member themselves when they are in your group and in sight, which is the only
-- way a 1.12 client can draw another character. Otherwise it is their race and sex, wearing what
-- they have on where the client lets an item be tried on.

local GM = GuildManager

local Sheet = { name = nil }
GM.Sheet = Sheet

local sheet = CreateFrame("Frame", "GuildManagerSheet", UIParent)
local SLOT_SIZE = 37
local SLOT_STEP = 41

local SLOT_ART = {
    [0] = "Head", [1] = "Neck", [2] = "Shoulder", [3] = "Shirt", [4] = "Chest", [5] = "Waist",
    [6] = "Legs", [7] = "Feet", [8] = "Wrists", [9] = "Hands", [10] = "Finger", [11] = "Finger",
    [12] = "Trinket", [13] = "Trinket", [14] = "Chest", [15] = "MainHand", [16] = "SecondaryHand",
    [17] = "Ranged", [18] = "Tabard",
}
local SLOT_NAMES = {
    [0] = "Head", [1] = "Neck", [2] = "Shoulder", [3] = "Shirt", [4] = "Chest", [5] = "Waist",
    [6] = "Legs", [7] = "Feet", [8] = "Wrist", [9] = "Hands", [10] = "Finger", [11] = "Finger",
    [12] = "Trinket", [13] = "Trinket", [14] = "Back", [15] = "Main Hand", [16] = "Off Hand",
    [17] = "Ranged", [18] = "Tabard",
}

local RACE_MODEL = {
    [1] = "Human", [2] = "Orc", [3] = "Dwarf", [4] = "NightElf",
    [5] = "Scourge", [6] = "Tauren", [7] = "Gnome", [8] = "Troll",
}

local POWER_NAMES = { [0] = "Mana", [1] = "Rage", [3] = "Energy" }

local RESISTANCES = {
    { key = 1, name = "Fire",   icon = "Interface\\Icons\\Spell_Fire_FireArmor" },
    { key = 2, name = "Nature", icon = "Interface\\Icons\\Spell_Nature_ResistNature" },
    { key = 3, name = "Frost",  icon = "Interface\\Icons\\Spell_Frost_FrostWard" },
    { key = 4, name = "Shadow", icon = "Interface\\Icons\\Spell_Shadow_AntiShadow" },
    { key = 5, name = "Arcane", icon = "Interface\\Icons\\Spell_Nature_StarFall" },
}

local LEFT_STATS = {
    { "Strength", "str" }, { "Agility", "agi" }, { "Stamina", "sta" },
    { "Intellect", "int" }, { "Spirit", "spi" }, { "Armor", "armor" },
}
local RIGHT_STATS = {
    { "Attack Power", "ap" }, { "Crit", "crit", "%" }, { "Spell Damage", "spdmg" },
    { "Healing", "heal" }, { "Spell Crit", "scrit", "%" }, { "Dodge", "dodge", "%" },
}

----------------------------------------------------------------------------------------------------
-- Building it
----------------------------------------------------------------------------------------------------

local slots = {}

local function SetSlotTexture(button, texture)
    if SetItemButtonTexture then
        SetItemButtonTexture(button, texture)
    else
        getglobal(button:GetName() .. "IconTexture"):SetTexture(texture)
    end
end

local function SlotButton(slot, x, y)
    local button = CreateFrame("Button", "GuildManagerSheetSlot" .. slot, sheet, "ItemButtonTemplate")
    button:SetPoint("TOPLEFT", sheet, "TOPLEFT", x, y)
    button.slot = slot
    button:SetScript("OnEnter", function()
        GameTooltip:SetOwner(this, "ANCHOR_RIGHT")
        if this.link then
            GameTooltip:SetHyperlink(this.link)
        else
            GameTooltip:SetText(SLOT_NAMES[this.slot], 0.6, 0.6, 0.6)
        end
        GameTooltip:Show()
    end)
    button:SetScript("OnLeave", function() GameTooltip:Hide() end)
    button:SetScript("OnClick", function()
        if this.link and IsShiftKeyDown() and ChatFrameEditBox:IsVisible() then
            local name = GetItemInfo(this.itemId)
            if name then
                ChatFrameEditBox:Insert("|cffffffff|H" .. this.link .. "|h[" .. name .. "]|h|r")
            end
        end
    end)
    slots[slot] = button
    return button
end

local function StatPanel(x, y, width, rows)
    local panel = CreateFrame("Frame", nil, sheet)
    panel:SetPoint("TOPLEFT", sheet, "TOPLEFT", x, y)
    panel:SetWidth(width)
    panel:SetHeight(table.getn(rows) * 13 + 6)
    panel:EnableMouse(true)
    panel.labels = {}
    panel.values = {}
    for n = 1, table.getn(rows) do
        local label = panel:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
        label:SetPoint("TOPLEFT", panel, "TOPLEFT", 4, -3 - (n - 1) * 13)
        label:SetText(rows[n][1] .. ":")
        local value = panel:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
        value:SetPoint("TOPRIGHT", panel, "TOPRIGHT", -4, -3 - (n - 1) * 13)
        value:SetJustifyH("RIGHT")
        panel.values[n] = value
    end
    panel.rows = rows
    return panel
end

local function Build()
    sheet:SetWidth(384)
    sheet:SetHeight(512)
    sheet:SetHitRectInsets(0, 30, 0, 75)
    sheet:SetFrameStrata("HIGH")
    sheet:EnableMouse(true)
    sheet:Hide()

    sheet.portrait = sheet:CreateTexture(nil, "BACKGROUND")
    sheet.portrait:SetWidth(60)
    sheet.portrait:SetHeight(60)
    sheet.portrait:SetPoint("TOPLEFT", sheet, "TOPLEFT", 7, -6)

    local art = {
        { "TopLeft", 256, 256, 2, -1 }, { "TopRight", 128, 256, 258, -1 },
        { "BottomLeft", 256, 256, 2, -257 }, { "BottomRight", 128, 256, 258, -257 },
    }
    for n = 1, 4 do
        local piece = art[n]
        local texture = sheet:CreateTexture(nil, "BORDER")
        texture:SetTexture("Interface\\PaperDollInfoFrame\\UI-Character-General-" .. piece[1])
        texture:SetWidth(piece[2])
        texture:SetHeight(piece[3])
        texture:SetPoint("TOPLEFT", sheet, "TOPLEFT", piece[4], piece[5])
    end

    sheet.title = sheet:CreateFontString(nil, "OVERLAY", "GameFontHighlight")
    sheet.title:SetPoint("TOP", sheet, "TOP", 6, -17)
    sheet.level = sheet:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
    sheet.level:SetPoint("TOP", sheet, "TOP", 6, -46)
    sheet.build = sheet:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    sheet.build:SetPoint("TOP", sheet.level, "BOTTOM", 0, -2)

    local close = CreateFrame("Button", nil, sheet, "UIPanelCloseButton")
    close:SetPoint("TOPRIGHT", sheet, "TOPRIGHT", -29, -8)

    local left = { 0, 1, 2, 14, 4, 3, 18, 8 }
    local right = { 9, 5, 6, 7, 10, 11, 12, 13 }
    for n = 1, 8 do
        SlotButton(left[n], 21, -74 - (n - 1) * SLOT_STEP)
        SlotButton(right[n], 305, -74 - (n - 1) * SLOT_STEP)
    end
    SlotButton(15, 122, -386)
    SlotButton(16, 122 + SLOT_SIZE + 5, -386)
    SlotButton(17, 122 + 2 * (SLOT_SIZE + 5), -386)

    local model = CreateFrame("DressUpModel", "GuildManagerSheetModel", sheet)
    model:SetWidth(233)
    model:SetHeight(212)
    model:SetPoint("TOPLEFT", sheet, "TOPLEFT", 66, -76)
    model:EnableMouse(true)
    model:SetScript("OnMouseDown", function()
        this.dragFrom = GetCursorPosition()
        this.dragFacing = this:GetFacing()
    end)
    model:SetScript("OnMouseUp", function() this.dragFrom = nil end)
    model:SetScript("OnUpdate", function()
        if this.dragFrom then
            local x = GetCursorPosition()
            this:SetFacing(this.dragFacing + (x - this.dragFrom) / 80)
        end
    end)
    sheet.model = model

    local function Rotate(texture, x, step)
        local button = CreateFrame("Button", nil, model)
        button:SetWidth(35)
        button:SetHeight(35)
        button:SetPoint("TOPLEFT", model, "TOPLEFT", x, -3)
        button:SetNormalTexture("Interface\\Buttons\\UI-Rotation" .. texture .. "-Button-Up")
        button:SetPushedTexture("Interface\\Buttons\\UI-Rotation" .. texture .. "-Button-Down")
        button:SetHighlightTexture("Interface\\Buttons\\ButtonHilight-Round", "ADD")
        button:SetScript("OnClick", function() model:SetFacing(model:GetFacing() + step) end)
    end
    Rotate("Left", 3, -0.4)
    Rotate("Right", 38, 0.4)

    sheet.resistances = {}
    for n = 1, table.getn(RESISTANCES) do
        local res = RESISTANCES[n]
        local frame = CreateFrame("Frame", nil, model)
        frame:SetWidth(24)
        frame:SetHeight(24)
        frame:SetPoint("TOPRIGHT", model, "TOPRIGHT", -3, -4 - (n - 1) * 27)
        frame:EnableMouse(true)
        local icon = frame:CreateTexture(nil, "ARTWORK")
        icon:SetAllPoints(frame)
        icon:SetTexture(res.icon)
        frame.value = frame:CreateFontString(nil, "OVERLAY", "NumberFontNormalSmall")
        frame.value:SetPoint("BOTTOMRIGHT", frame, "BOTTOMRIGHT", 0, 1)
        frame.res = res
        frame:SetScript("OnEnter", function()
            GameTooltip:SetOwner(this, "ANCHOR_RIGHT")
            GameTooltip:SetText(this.res.name .. " Resistance " .. (this.amount or 0), 1, 1, 1)
            GameTooltip:Show()
        end)
        frame:SetScript("OnLeave", function() GameTooltip:Hide() end)
        sheet.resistances[n] = frame
    end

    sheet.vitals = model:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    sheet.vitals:SetPoint("BOTTOM", model, "BOTTOM", 0, 4)
    sheet.note = model:CreateFontString(nil, "OVERLAY", "GameFontDisableSmall")
    sheet.note:SetPoint("BOTTOM", sheet.vitals, "TOP", 0, 4)
    sheet.note:SetWidth(200)

    sheet.leftStats = StatPanel(67, -291, 108, LEFT_STATS)
    sheet.rightStats = StatPanel(180, -291, 117, RIGHT_STATS)
    sheet.rightStats:SetScript("OnEnter", function() Sheet:CombatTooltip(this) end)
    sheet.rightStats:SetScript("OnLeave", function() GameTooltip:Hide() end)
end

----------------------------------------------------------------------------------------------------
-- Drawing it
----------------------------------------------------------------------------------------------------

local function UnitFor(name)
    if UnitName("target") == name then
        return "target"
    end
    for n = 1, 40 do
        if UnitName("raid" .. n) == name then
            return "raid" .. n
        end
    end
    for n = 1, 4 do
        if UnitName("party" .. n) == name then
            return "party" .. n
        end
    end
    return nil
end

local function Stat(stats, key, suffix)
    local value = stats and stats[key]
    if not value then
        return "--"
    end
    if suffix == "%" then
        return string.format("%.2f%%", tonumber(value) or 0)
    end
    return value
end

function Sheet:CombatTooltip(owner)
    local stats = self.stats
    if not stats then
        return
    end
    GameTooltip:SetOwner(owner, "ANCHOR_RIGHT")
    GameTooltip:AddLine("Combat", 1, 1, 1)
    local lines = {
        { "Attack power", Stat(stats, "ap") }, { "Ranged attack power", Stat(stats, "rap") },
        { "Melee crit", Stat(stats, "crit", "%") }, { "Ranged crit", Stat(stats, "rcrit", "%") },
        { "Spell crit", Stat(stats, "scrit", "%") }, { "Spell damage", Stat(stats, "spdmg") },
        { "Healing", Stat(stats, "heal") }, { "Dodge", Stat(stats, "dodge", "%") },
        { "Parry", Stat(stats, "parry", "%") }, { "Block", Stat(stats, "block", "%") },
    }
    for n = 1, table.getn(lines) do
        GameTooltip:AddDoubleLine(lines[n][1], lines[n][2], 1, 0.82, 0, 1, 1, 1)
    end
    GameTooltip:Show()
end

----------------------------------------------------------------------------------------------------
-- Mirrors
--
-- The client composites a character's textures only for a unit it knows, so a member who is not
-- in the world draws as a bare white shape. The server can send this client alone a copy of them,
-- standing out of sight below you; targeting it by name gives the model a unit to copy, and your
-- own target is put back straight after.
----------------------------------------------------------------------------------------------------

local MIRROR_TIMEOUT = 3
local MIRROR_POLL = 0.25

-- name: who; state: "asked", "finding", "shown" or "failed"; until: when finding gives up.
local mirror = nil

local function ClearMirror()
    if mirror and mirror.state ~= "failed" then
        GM:Send(".raidguild mirror clear")
    end
    mirror = nil
end

local function AskMirror(name)
    if UnitAffectingCombat("player") then
        return
    end
    mirror = { name = name, state = "asked" }
    GM:Send(".raidguild mirror " .. name)
end

GM:Handle("mirror", function(line)
    local name = GM.Field(line, "name")
    if not (name and mirror and mirror.name == name and mirror.state == "asked") then
        return
    end
    mirror.state = "finding"
    mirror["until"] = GetTime() + MIRROR_TIMEOUT
    mirror.next = 0
end)

GM:On("error", function(text)
    if mirror and mirror.state == "asked" and string.find(text, "'" .. mirror.name .. "'", 1, true) then
        GM.Trace("mirror refused for " .. mirror.name)
        mirror.state = "failed"
    end
end)

local function CopyMirror()
    local hadTarget = UnitExists("target")
    local before = UnitName("target")
    TargetByName(mirror.name)
    local now = UnitName("target")
    if now ~= mirror.name then
        -- A partial match picks somebody else; put the old target back only if it moved.
        if now ~= before then
            if hadTarget then
                TargetLastTarget()
            else
                ClearTarget()
            end
        end
        return false
    end

    sheet.model:SetUnit("target")
    sheet.model:SetPosition(0, 0, 0)
    SetPortraitTexture(sheet.portrait, "target")
    if hadTarget then
        TargetLastTarget()
    else
        ClearTarget()
    end
    return true
end

local finder = CreateFrame("Frame")
finder:SetScript("OnUpdate", function()
    if not (mirror and mirror.state == "finding") or GetTime() < mirror.next then
        return
    end
    if not sheet:IsShown() or Sheet.name ~= mirror.name then
        ClearMirror()
        return
    end
    if UnitAffectingCombat("player") then
        return
    end
    mirror.next = GetTime() + MIRROR_POLL

    local ok, copied = pcall(CopyMirror)
    if not ok then
        GM.Trace("ERROR mirror: " .. tostring(copied))
        mirror.state = "failed"
    elseif copied then
        GM.Trace("mirror shown for " .. mirror.name)
        mirror.state = "shown"
        Sheet:Draw()
    elseif GetTime() > mirror["until"] then
        GM.Trace("mirror not found for " .. mirror.name)
        mirror.state = "failed"
    end
end)

function Sheet:DrawModel(member, gear)
    local model = sheet.model
    local unit = member.online and UnitFor(member.name)
    if unit and UnitIsVisible(unit) then
        if mirror then
            ClearMirror()
        end
        model:SetUnit(unit)
        SetPortraitTexture(sheet.portrait, unit)
        self.modelNote = nil
        return
    end

    if mirror and mirror.name ~= member.name then
        ClearMirror()
    end
    if mirror and mirror.state == "shown" then
        self.modelNote = nil
        return
    end
    if not mirror then
        AskMirror(member.name)
    end

    sheet.portrait:SetTexture(GM.CLASS_ICONS[member.classId] or "Interface\\Icons\\INV_Misc_QuestionMark")
    local race = RACE_MODEL[member.race]
    if not race then
        if model.ClearModel then
            model:ClearModel()
        end
        return
    end
    local sex = (member.gender == 1) and "Female" or "Male"
    model:SetModel("Character\\" .. race .. "\\" .. sex .. "\\" .. race .. sex .. ".mdx")
    model:SetPosition(0, 0, 0)

    local dressed = false
    if gear and model.TryOn then
        for slot = 0, 18 do
            local item = gear.items[slot]
            if item and item.id > 0 then
                if pcall(model.TryOn, model, GM.ItemLink(item.id, item.enchant, item.suffix)) then
                    dressed = true
                end
            end
        end
    end
    self.modelNote = dressed and nil or "Their race and sex; summon them into your group to see them as they are."
end

function Sheet:Draw()
    if not sheet:IsShown() then
        return
    end
    local member = self.name and GM.rosterByName[self.name]
    if not member then
        sheet:Hide()
        return
    end
    local gear = GM.Roster and GM.Roster.gear[member.name]
    local stats = gear and gear.stats
    self.stats = stats

    local race = GM.RACES[member.race]
    local class = GM.CLASSES[member.classId]
    sheet.title:SetText(GM.ClassText(member.classId, member.name))
    sheet.level:SetText("Level " .. ((stats and stats.level) or "?") .. " " .. (race and race.name or "") ..
                        " " .. (class and class.name or ""))
    sheet.build:SetText((member.spec or "default build") .. "  -  " .. (GM.ROLE_LABELS[member.role] or member.role))

    for slot = 0, 18 do
        local button = slots[slot]
        local item = gear and gear.items[slot]
        if item and item.id > 0 then
            GM.PrimeItem(item.id)
            SetSlotTexture(button, GM.ItemIcon(item.id) or "Interface\\Icons\\INV_Misc_QuestionMark")
            button.link = GM.ItemLink(item.id, item.enchant, item.suffix)
            button.itemId = item.id
        else
            SetSlotTexture(button, "Interface\\PaperDoll\\UI-PaperDoll-Slot-" .. SLOT_ART[slot])
            button.link = nil
            button.itemId = nil
        end
    end

    local panels = { sheet.leftStats, sheet.rightStats }
    for p = 1, 2 do
        local panel = panels[p]
        for n = 1, table.getn(panel.rows) do
            local row = panel.rows[n]
            panel.values[n]:SetText(Stat(stats and stats.saved and stats, row[2], row[3]))
        end
    end

    local res = stats and stats.res
    for n = 1, table.getn(sheet.resistances) do
        local frame = sheet.resistances[n]
        frame.amount = res and res[n] or nil
        frame.value:SetText(frame.amount or "")
    end

    if stats and stats.saved then
        local power = POWER_NAMES[stats.powertype] or "Mana"
        local amount = tonumber(stats.power) or 0
        if stats.powertype == 1 then
            amount = math.floor(amount / 10)
        end
        sheet.vitals:SetText("Health " .. (stats.health or "?") .. "   " .. power .. " " .. amount ..
                             (stats.live and "" or "  |cff888888(last saved)|r"))
    else
        sheet.vitals:SetText("")
    end

    self:DrawModel(member, gear)

    local note = self.modelNote
    if not gear then
        note = "Reading gear..."
    elseif not (stats and stats.saved) then
        note = "No saved stats yet. They are recorded when a member is dismissed; summon one to see them live."
    end
    sheet.note:SetText(note or "")
end

-- Beside the manager window, on whichever side the screen has room for it.
function Sheet:Place()
    sheet:ClearAllPoints()
    local frame = GM.frame
    local right = frame:GetRight() or 0
    if right + 354 <= (UIParent:GetRight() or 0) then
        sheet:SetPoint("TOPLEFT", frame, "TOPRIGHT", -2, 4)
    elseif (frame:GetLeft() or 0) >= 354 then
        sheet:SetPoint("TOPRIGHT", frame, "TOPLEFT", 30, 4)
    else
        sheet:SetPoint("TOPLEFT", frame, "TOPRIGHT", -360, 4)
    end
end

function Sheet:Open(name)
    self.name = name
    self:Place()
    sheet:Show()
    self:Draw()
end

function Sheet:SetMember(name)
    self.name = name
    if not name then
        sheet:Hide()
    else
        self:Draw()
    end
end

function Sheet:IsOpen()
    return sheet:IsShown()
end

function Sheet:Close()
    sheet:Hide()
end

Build()
sheet:SetScript("OnShow", function() Sheet:Draw() end)
sheet:SetScript("OnHide", function() ClearMirror() end)

-- The sheet belongs to the manager: it goes when the manager goes.
local follower = CreateFrame("Frame")
follower:SetScript("OnUpdate", function()
    if sheet:IsShown() and not GM.frame:IsShown() then
        sheet:Hide()
    end
end)
