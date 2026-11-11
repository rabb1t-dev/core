-- GuildManager: a guild member's character sheet
--
-- The client's own character frame, drawn for somebody else: its art, its slot positions and its
-- stat panels, with the full stat list in the middle where the client draws its model. The stats
-- come from the server, live for a member who is summoned and as last saved for one who is not,
-- because the client only knows its own.

local GM = GuildManager

local Sheet = { name = nil }
GM.Sheet = Sheet

local sheet = CreateFrame("Frame", "GuildManagerSheet", UIParent)
Sheet.frame = sheet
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
    { "Health", "health" }, { "Mana", "power" }, { "Items worn", "worn" },
}

-- The middle: two columns of headed sections.
local CENTER_LEFT = {
    { "Melee" }, { "Attack Power", "ap" }, { "Crit", "crit", "%" },
    { "Ranged" }, { "Attack Power", "rap" }, { "Crit", "rcrit", "%" },
}
local CENTER_RIGHT = {
    { "Spell" }, { "Damage", "spdmg" }, { "Healing", "heal" }, { "Crit", "scrit", "%" },
    { "Defense" }, { "Dodge", "dodge", "%" }, { "Parry", "parry", "%" }, { "Block", "block", "%" },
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
            GM.ShowItemTooltip(this.link, Sheet.name)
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

-- A row with no key is a section heading.
local function StatPanel(parent, x, y, width, rows)
    local panel = CreateFrame("Frame", nil, parent)
    panel:SetPoint("TOPLEFT", parent, "TOPLEFT", x, y)
    panel:SetWidth(width)
    panel:SetHeight(table.getn(rows) * 13 + 6)
    panel.labels = {}
    panel.values = {}
    for n = 1, table.getn(rows) do
        local heading = rows[n][2] == nil
        local label = panel:CreateFontString(nil, "OVERLAY", heading and "GameFontHighlightSmall" or "GameFontNormalSmall")
        label:SetPoint("TOPLEFT", panel, "TOPLEFT", heading and 2 or 8, -3 - (n - 1) * 13)
        label:SetText(heading and rows[n][1] or (rows[n][1] .. ":"))
        panel.labels[n] = label
        if not heading then
            local value = panel:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
            value:SetPoint("TOPRIGHT", panel, "TOPRIGHT", -4, -3 - (n - 1) * 13)
            value:SetJustifyH("RIGHT")
            panel.values[n] = value
        end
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

    local center = CreateFrame("Frame", nil, sheet)
    center:SetWidth(233)
    center:SetHeight(212)
    center:SetPoint("TOPLEFT", sheet, "TOPLEFT", 66, -76)
    local shade = center:CreateTexture(nil, "BACKGROUND")
    shade:SetAllPoints(center)
    shade:SetTexture(0, 0, 0, 0.55)
    sheet.center = center

    sheet.source = center:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
    sheet.source:SetPoint("TOP", center, "TOP", 0, -6)
    sheet.centerLeft = StatPanel(center, 4, -20, 110, CENTER_LEFT)
    sheet.centerRight = StatPanel(center, 119, -20, 110, CENTER_RIGHT)

    sheet.resistances = {}
    for n = 1, table.getn(RESISTANCES) do
        local res = RESISTANCES[n]
        local frame = CreateFrame("Frame", nil, center)
        frame:SetWidth(24)
        frame:SetHeight(24)
        frame:SetPoint("TOPLEFT", center, "TOPLEFT", 39 + (n - 1) * 32, -134)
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

    sheet.note = center:CreateFontString(nil, "OVERLAY", "GameFontDisableSmall")
    sheet.note:SetPoint("BOTTOM", center, "BOTTOM", 0, 8)
    sheet.note:SetWidth(220)

    sheet.leftStats = StatPanel(sheet, 67, -291, 108, LEFT_STATS)
    sheet.rightStats = StatPanel(sheet, 180, -291, 117, RIGHT_STATS)
end

----------------------------------------------------------------------------------------------------
-- Drawing it
----------------------------------------------------------------------------------------------------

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

    local shown = nil
    if stats and stats.saved then
        shown = {}
        for key, value in pairs(stats) do
            shown[key] = value
        end
        if stats.powertype == 1 then
            shown.power = math.floor((tonumber(stats.power) or 0) / 10)
        end
    end
    if gear then
        shown = shown or {}
        local worn = 0
        for slot = 0, 18 do
            if gear.items[slot] and gear.items[slot].id > 0 then
                worn = worn + 1
            end
        end
        shown.worn = worn
    end
    sheet.rightStats.labels[2]:SetText((POWER_NAMES[stats and stats.powertype or 0] or "Mana") .. ":")

    local panels = { sheet.leftStats, sheet.rightStats, sheet.centerLeft, sheet.centerRight }
    for p = 1, table.getn(panels) do
        local panel = panels[p]
        for n = 1, table.getn(panel.rows) do
            local row = panel.rows[n]
            if panel.values[n] then
                panel.values[n]:SetText(Stat(shown, row[2], row[3]))
            end
        end
    end
    sheet.portrait:SetTexture(GM.CLASS_ICONS[member.classId] or "Interface\\Icons\\INV_Misc_QuestionMark")

    local res = stats and stats.res
    for n = 1, table.getn(sheet.resistances) do
        local frame = sheet.resistances[n]
        frame.amount = res and res[n] or nil
        frame.value:SetText(frame.amount or "")
    end

    if stats and stats.live then
        sheet.source:SetText("Live")
    elseif stats and stats.saved then
        sheet.source:SetText("As last saved")
    else
        sheet.source:SetText("")
    end

    local note = nil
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

-- The sheet belongs to the manager: it goes when the manager goes.
local follower = CreateFrame("Frame")
follower:SetScript("OnUpdate", function()
    if sheet:IsShown() and not GM.frame:IsShown() then
        sheet:Hide()
    end
end)
