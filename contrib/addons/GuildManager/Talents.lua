-- GuildManager: the talent build tab
--
-- Talent builds for the guild's members, drawn as the three trees of the client's own talent
-- frame and saved to the server as premade specs. A build here is an order, not just a set of
-- ranks: the server hands a character the first N points of it at N points, so every member on
-- the way to sixty gets a legal prefix. That is why each click is checked against the points
-- before it rather than against the finished build, the same rules the server applies on save.
--
-- The trees come from TalentData.lua, generated from the server's DBC files, because the 1.12
-- client only answers talent questions about the class it is logged in as.

local GM = GuildManager

local panel = CreateFrame("Frame", "GuildManagerTalentPanel", UIParent)
local Talents = {
    classId = nil,
    order = {},
    entry = nil,        -- the authored build being edited, when one was loaded
    loaded = nil,       -- the build entry last loaded, shipped or authored
    role = nil,
    weights = nil,
}
GM.Talents = Talents

local MAX_POINTS = 51
local SEND_CHUNK = 24
local TREE_WIDTH = 248
local TREE_HEIGHT = 330
local BUTTON_SIZE = 32
local STRIP_SIZE = 20
local STRIP_PER_ROW = 34

-- Talent id to { talent, tab index } for every class, built once.
local lookup = {}
for classId, tabs in pairs(GuildManagerTalents) do
    for t = 1, table.getn(tabs) do
        local talents = tabs[t].talents
        for n = 1, table.getn(talents) do
            lookup[talents[n].id] = { talent = talents[n], tab = t, classId = classId }
        end
    end
end

----------------------------------------------------------------------------------------------------
-- The rules
----------------------------------------------------------------------------------------------------

-- What an order adds up to: ranks per talent and points per tree and per tree row.
local function Tally(order, upTo)
    local tally = { rank = {}, tab = { 0, 0, 0 }, row = { {}, {}, {} } }
    local last = upTo or table.getn(order)
    for n = 1, last do
        local info = lookup[order[n]]
        if info then
            tally.rank[order[n]] = (tally.rank[order[n]] or 0) + 1
            tally.tab[info.tab] = tally.tab[info.tab] + 1
            tally.row[info.tab][info.talent.row] = (tally.row[info.tab][info.talent.row] or 0) + 1
        end
    end
    return tally
end

local function PointsAbove(tally, tab, row)
    local above = 0
    for r, count in pairs(tally.row[tab]) do
        if r < row then
            above = above + count
        end
    end
    return above
end

-- Why one more point in a talent would be illegal after the points already tallied, or nil.
local function WhyNot(classId, tally, total, talentId)
    local info = lookup[talentId]
    if not info or info.classId ~= classId then
        return "it is not a talent of this class"
    end
    local talent = info.talent
    if total >= MAX_POINTS then
        return "all " .. MAX_POINTS .. " points are spent"
    end
    if (tally.rank[talentId] or 0) >= talent.ranks then
        return "it is already at its top rank"
    end
    local above = PointsAbove(tally, info.tab, talent.row)
    if above < talent.row * 5 then
        local tree = GuildManagerTalents[classId][info.tab].name
        return "it needs " .. (talent.row * 5) .. " points in " .. tree .. " above it, and there are " .. above
    end
    if talent.req and (tally.rank[talent.req] or 0) < talent.reqRank then
        local req = lookup[talent.req]
        return "it needs " .. (req and req.talent.name or "another talent") .. " at rank " .. talent.reqRank
    end
    return nil
end

-- The first point of an order that breaks the rules, and why; nil when it is all legal.
local function Validate(classId, order)
    for n = 1, table.getn(order) do
        local why = WhyNot(classId, Tally(order, n - 1), n - 1, order[n])
        if why then
            return n, why
        end
    end
    return nil
end

local function SortUnordered(points)
    table.sort(points, function(a, b)
        local ia = lookup[a]
        local ib = lookup[b]
        if not ia or not ib then
            return a < b
        end
        if ia.tab ~= ib.tab then
            return ia.tab < ib.tab
        end
        if ia.talent.row ~= ib.talent.row then
            return ia.talent.row < ib.talent.row
        end
        if ia.talent.col ~= ib.talent.col then
            return ia.talent.col < ib.talent.col
        end
        return a < b
    end)
end

----------------------------------------------------------------------------------------------------
-- Editing
----------------------------------------------------------------------------------------------------

function Talents:Add(talentId, toTop)
    local added = 0
    while true do
        local tally = Tally(self.order)
        local why = WhyNot(self.classId, tally, table.getn(self.order), talentId)
        if why then
            if added == 0 then
                GM:SetStatus("|cffff6060Cannot learn " .. lookup[talentId].talent.name .. ": " .. why .. ".|r")
            end
            break
        end
        table.insert(self.order, talentId)
        added = added + 1
        if not toTop then
            break
        end
    end
    if added > 0 then
        GM:SetStatus("")
        self:Draw()
    end
end

-- Takes back the latest point in a talent, refused when a later point was leaning on it.
function Talents:Remove(talentId)
    local at = nil
    for n = table.getn(self.order), 1, -1 do
        if self.order[n] == talentId then
            at = n
            break
        end
    end
    if not at then
        return
    end
    local trial = {}
    for n = 1, table.getn(self.order) do
        if n ~= at then
            table.insert(trial, self.order[n])
        end
    end
    local bad, why = Validate(self.classId, trial)
    if bad then
        local name = lookup[trial[bad]].talent.name
        GM:SetStatus("|cffff6060Cannot unlearn that point: without it, point " .. bad .. " (" .. name ..
                     ") fails because " .. why .. ".|r")
        return
    end
    self.order = trial
    GM:SetStatus("")
    self:Draw()
end

function Talents:Undo()
    if table.getn(self.order) > 0 then
        table.remove(self.order)
        self:Draw()
    end
end

function Talents:Reset()
    self.order = {}
    self:Draw()
end

function Talents:SetClass(classId)
    self.classId = classId
    self.order = {}
    self.entry = nil
    self.loaded = nil
    self.role = GM.CLASSES[classId].roles[1]
    self.weights = GM:WeightsForClass(classId)[1]
    self.nameBox:SetText("")
    self:BuildTrees()
    self:Draw()
end

----------------------------------------------------------------------------------------------------
-- Loading and saving
----------------------------------------------------------------------------------------------------

local function FindBuildByEntry(entry)
    for n = 1, table.getn(GM.builds) do
        if GM.builds[n].entry == entry then
            return GM.builds[n]
        end
    end
    return nil
end

local loading = nil

function Talents:Load(build)
    loading = { entry = build.entry, name = build.name, points = {},
                deadline = GetTime() + 8 + table.getn(GM.queue) * 0.2 }
    GM:Send(".raidguild build show " .. build.entry)
    GM:SetStatus("Loading " .. build.name .. "...")
end

local loadWatch = CreateFrame("Frame")
loadWatch:SetScript("OnUpdate", function()
    if loading and GetTime() > loading.deadline then
        GM:SetStatus("|cffff6060No reply to .raidguild build show " .. loading.entry .. " (" .. loading.name ..
                     ") after 8 seconds; " .. table.getn(loading.points) .. " points had arrived.|r")
        loading = nil
    end
end)

GM:Handle("buildpoints", function(text)
    local entry = tonumber(GM.Lead(text, "entry") or "")
    if not loading or loading.entry ~= entry then
        return
    end
    for id in string.gfind(GM.Field(text, "talents") or "", "(%d+)") do
        table.insert(loading.points, tonumber(id))
    end
end)

GM:Handle("buildshow", function(text)
    local entry = tonumber(GM.Lead(text, "entry") or "")
    if not loading or loading.entry ~= entry then
        return
    end
    local points = loading.points
    loading = nil

    local build = FindBuildByEntry(entry)
    local ordered = GM.Field(text, "ordered") == "1"
    if not ordered then
        SortUnordered(points)
    end

    Talents.classId = tonumber(GM.Field(text, "class") or "") or Talents.classId
    Talents:BuildTrees()
    Talents.order = points
    Talents.loaded = entry
    Talents.role = GM.ROLE_BY_NUMBER[tonumber(GM.Field(text, "role") or "") or 0] or Talents.role

    local name = GM.Field(text, "name") or ""
    if build and build.authored then
        Talents.entry = entry
        Talents.nameBox:SetText(name)
        Talents.weights = build.hasWeights and "keep" or GM:WeightsForClass(Talents.classId)[1]
    else
        Talents.entry = nil
        Talents.nameBox:SetText(name .. "-custom")
        Talents.weights = (build and build.hasWeights) and name or GM:WeightsForClass(Talents.classId)[1]
    end

    Talents:Draw()

    local tally = Tally(points)
    local split = table.getn(points) .. " points (" .. tally.tab[1] .. "/" .. tally.tab[2] .. "/" ..
                  tally.tab[3] .. ")"
    local bad, why = Validate(Talents.classId, points)
    if bad then
        GM:SetStatus("|cffff6060" .. name .. " loaded, " .. split .. ", but point " .. bad ..
                     " is not legal: " .. why .. ".|r")
    elseif not ordered then
        GM:SetStatus(name .. " loaded, " .. split .. ". It has no spend order on the server, so it was " ..
                     "given one a tree at a time; save it under a new name to keep one.")
    elseif build and not build.authored then
        GM:SetStatus(name .. " loaded, " .. split .. ". It ships with the server, so it saves as a copy.")
    else
        GM:SetStatus(name .. " loaded, " .. split .. ".")
    end
end)

local function NameIsUsable(name)
    return name ~= "" and string.len(name) <= 48 and not string.find(name, "[^a-z0-9%-_]")
end

function Talents:Save()
    local name = self.nameBox:GetText()
    if not NameIsUsable(name) then
        GM:SetStatus("|cffff6060A build name is lower case letters, digits, - and _, up to 48 long.|r")
        return
    end
    if table.getn(self.order) == 0 then
        GM:SetStatus("|cffff6060Spend some points first.|r")
        return
    end
    local bad, why = Validate(self.classId, self.order)
    if bad then
        GM:SetStatus("|cffff6060Point " .. bad .. " is not legal: " .. why .. ".|r")
        return
    end
    if not self.weights then
        GM:SetStatus("|cffff6060Pick a gear profile; the server has none for this class.|r")
        return
    end

    GM:Send(".raidguild build begin " .. self.classId .. " " .. self.role .. " " .. self.weights .. " " .. name)
    local line = nil
    local count = 0
    for n = 1, table.getn(self.order) do
        line = (line and (line .. " ") or "") .. self.order[n]
        count = count + 1
        if count == SEND_CHUNK then
            GM:Send(".raidguild build add " .. line)
            line = nil
            count = 0
        end
    end
    if line then
        GM:Send(".raidguild build add " .. line)
    end
    GM:Send(".raidguild build save")
    GM:SetStatus("Saving " .. name .. "...")
end

GM:Handle("buildbegin", function() end)
GM:Handle("buildadd", function() end)

GM:Handle("buildsaved", function(text)
    local entry = tonumber(GM.Lead(text, "entry") or "")
    Talents.entry = entry
    Talents.loaded = entry
    Talents.weights = "keep"
    GM:SetStatus("Saved " .. (GM.Field(text, "name") or "") .. " with " .. (GM.Field(text, "points") or "?") ..
                 " points. Members on it pick it up at their next summon or respec.")
    GM:RequestBuilds()
end)

GM:Handle("buildrenamed", function(text)
    local members = tonumber(GM.Field(text, "members") or "") or 0
    GM:SetStatus("Renamed to " .. (GM.Field(text, "name") or "") ..
                 ((members > 0) and (", and moved " .. members .. " members with it.") or "."))
    GM:RequestBuilds()
    GM:RequestRoster()
end)

GM:Handle("builddeleted", function()
    Talents.entry = nil
    Talents.loaded = nil
    if Talents.weights == "keep" then
        Talents.weights = GM:WeightsForClass(Talents.classId)[1]
    end
    GM:SetStatus("Build deleted. What is on screen is kept, so it can still be saved again.")
    GM:RequestBuilds()
    Talents:Draw()
end)

StaticPopupDialogs["GUILDMANAGER_DELETE_BUILD"] = {
    text = "Delete the build %s? Its stat weights go with it.",
    button1 = "Delete",
    button2 = "Cancel",
    OnAccept = function()
        if Talents.deleting then
            GM:Send(".raidguild build delete " .. Talents.deleting)
            Talents.deleting = nil
        end
    end,
    timeout = 0,
    whileDead = 1,
    hideOnEscape = 1,
}

----------------------------------------------------------------------------------------------------
-- The trees
----------------------------------------------------------------------------------------------------

local trees = {}
local strip = {}

local function TalentTooltip(button)
    local talent = button.talent
    local classId = Talents.classId
    local tally = Tally(Talents.order)
    local rank = tally.rank[talent.id] or 0

    GameTooltip:SetOwner(button, "ANCHOR_RIGHT")
    GameTooltip:AddLine(talent.name, 1, 1, 1)
    GameTooltip:AddLine("Rank " .. rank .. "/" .. talent.ranks, 1, 0.82, 0)
    if rank > 0 and talent.desc[rank] then
        GameTooltip:AddLine(talent.desc[rank], 1, 0.82, 0, 1)
    end
    if rank < talent.ranks and talent.desc[rank + 1] then
        if rank > 0 then
            GameTooltip:AddLine(" ")
            GameTooltip:AddLine("Next rank:", 1, 1, 1)
        end
        GameTooltip:AddLine(talent.desc[rank + 1], 1, 0.82, 0, 1)
    end

    local why = WhyNot(classId, tally, table.getn(Talents.order), talent.id)
    if why and rank < talent.ranks then
        GameTooltip:AddLine(" ")
        GameTooltip:AddLine("Not yet: " .. why .. ".", 1, 0.25, 0.25, 1)
    end

    local taken = nil
    for n = 1, table.getn(Talents.order) do
        if Talents.order[n] == talent.id then
            taken = (taken and (taken .. ", ") or "") .. (n + 9)
        end
    end
    if taken then
        GameTooltip:AddLine(" ")
        GameTooltip:AddLine("Taken at level " .. taken, 0.6, 0.8, 1, 1)
    end
    GameTooltip:AddLine("Left-click to learn, shift-click for every rank, right-click to unlearn.",
                        0.5, 0.5, 0.5, 1)
    GameTooltip:Show()
end

local function MakeTree(index)
    local tree = CreateFrame("Frame", nil, panel)
    tree:SetWidth(TREE_WIDTH)
    tree:SetHeight(TREE_HEIGHT)
    tree:SetPoint("TOPLEFT", panel, "TOPLEFT", (index - 1) * (TREE_WIDTH + 14), -58)
    tree:SetBackdrop({
        edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border",
        edgeSize = 14,
        insets = { left = 4, right = 4, top = 4, bottom = 4 },
    })

    -- The talent frame's art is a 320 by 384 picture in four pieces, shrunk to fit.
    local leftWidth = (TREE_WIDTH - 8) * 256 / 320
    local topHeight = (TREE_HEIGHT - 8) * 256 / 384
    local pieces = {
        { "TopLeft", 0, 0, leftWidth, topHeight },
        { "TopRight", leftWidth, 0, TREE_WIDTH - 8 - leftWidth, topHeight },
        { "BottomLeft", 0, topHeight, leftWidth, TREE_HEIGHT - 8 - topHeight },
        { "BottomRight", leftWidth, topHeight, TREE_WIDTH - 8 - leftWidth, TREE_HEIGHT - 8 - topHeight },
    }
    tree.art = {}
    for n = 1, 4 do
        local piece = pieces[n]
        local texture = tree:CreateTexture(nil, "BACKGROUND")
        texture:SetPoint("TOPLEFT", tree, "TOPLEFT", 4 + piece[2], -4 - piece[3])
        texture:SetWidth(piece[4])
        texture:SetHeight(piece[5])
        texture:SetVertexColor(0.7, 0.7, 0.7)
        texture.suffix = piece[1]
        tree.art[n] = texture
    end

    tree.title = GM.Label(tree, "", "GameFontNormal")
    tree.title:SetPoint("TOP", tree, "TOP", 0, -8)
    tree.title:SetJustifyH("CENTER")

    tree.buttons = {}
    return tree
end

-- FrameXML's own helper where the client has it, which greys through the shader when the card
-- can and falls back to darkening when it cannot.
local function Desaturate(texture, on)
    if SetDesaturation then
        SetDesaturation(texture, on and 1 or nil)
    elseif on then
        texture:SetVertexColor(0.4, 0.4, 0.4)
    else
        texture:SetVertexColor(1, 1, 1)
    end
end

local function TalentButton(tree)
    local button = CreateFrame("Button", nil, tree)
    button:SetWidth(BUTTON_SIZE)
    button:SetHeight(BUTTON_SIZE)
    button:RegisterForClicks("LeftButtonUp", "RightButtonUp")
    -- The same pieces as the client's own talent button: the icon, a slot ring that is green while
    -- a point can go in and gold once it cannot, and the rank in a small box on the corner.
    button.slot = button:CreateTexture(nil, "BACKGROUND")
    button.slot:SetTexture("Interface\\Buttons\\UI-EmptySlot-White")
    button.slot:SetWidth(BUTTON_SIZE * 2)
    button.slot:SetHeight(BUTTON_SIZE * 2)
    button.slot:SetPoint("CENTER", button, "CENTER", 0, 0)
    button.icon = button:CreateTexture(nil, "BORDER")
    button.icon:SetAllPoints(button)
    local highlight = button:CreateTexture(nil, "HIGHLIGHT")
    highlight:SetTexture("Interface\\Buttons\\ButtonHilight-Square")
    highlight:SetBlendMode("ADD")
    highlight:SetAllPoints(button)

    button.rankBorder = button:CreateTexture(nil, "ARTWORK")
    button.rankBorder:SetTexture("Interface\\TalentFrame\\TalentFrame-RankBorder")
    button.rankBorder:SetWidth(32)
    button.rankBorder:SetHeight(32)
    button.rankBorder:SetPoint("CENTER", button, "BOTTOMRIGHT", 0, 0)
    button.rank = button:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
    button.rank:SetPoint("CENTER", button.rankBorder, "CENTER", 0, 0)

    button:SetScript("OnClick", function()
        if arg1 == "RightButton" then
            Talents:Remove(this.talent.id)
        else
            Talents:Add(this.talent.id, IsShiftKeyDown())
        end
        TalentTooltip(this)
    end)
    button:SetScript("OnEnter", function() TalentTooltip(this) end)
    button:SetScript("OnLeave", function() GameTooltip:Hide() end)
    return button
end

function Talents:BuildTrees()
    local tabs = GuildManagerTalents[self.classId]
    for t = 1, 3 do
        local tree = trees[t]
        local tab = tabs and tabs[t]
        for n = 1, table.getn(tree.buttons) do
            tree.buttons[n]:Hide()
        end
        if tab then
            for n = 1, 4 do
                tree.art[n]:SetTexture("Interface\\TalentFrame\\" .. tab.bg .. "-" .. tree.art[n].suffix)
            end
            for n = 1, table.getn(tab.talents) do
                local talent = tab.talents[n]
                local button = tree.buttons[n]
                if not button then
                    button = TalentButton(tree)
                    tree.buttons[n] = button
                end
                button.talent = talent
                button.icon:SetTexture(talent.icon)
                button:ClearAllPoints()
                button:SetPoint("TOPLEFT", tree, "TOPLEFT", 26 + talent.col * 54, -30 - talent.row * 42)
                button:Show()
            end
        end
    end
end

local function StripTooltip(button)
    local info = lookup[button.talentId]
    if not info then
        return
    end
    local rank = 0
    for n = 1, button.point do
        if Talents.order[n] == button.talentId then
            rank = rank + 1
        end
    end
    GameTooltip:SetOwner(button, "ANCHOR_RIGHT")
    GameTooltip:AddLine("Point " .. button.point .. ", level " .. (button.point + 9), 1, 1, 1)
    GameTooltip:AddLine(info.talent.name .. " rank " .. rank, 1, 0.82, 0)
    GameTooltip:AddLine(GuildManagerTalents[Talents.classId][info.tab].name, 0.6, 0.6, 0.6)
    GameTooltip:Show()
end

function Talents:Draw()
    local classId = self.classId
    local tabs = classId and GuildManagerTalents[classId]
    local tally = Tally(self.order)
    local total = table.getn(self.order)

    for t = 1, 3 do
        local tree = trees[t]
        local tab = tabs and tabs[t]
        if tab then
            tree.title:SetText(tab.name .. "  |cffffffff" .. tally.tab[t] .. "|r")
            for n = 1, table.getn(tab.talents) do
                local button = tree.buttons[n]
                local talent = button.talent
                local rank = tally.rank[talent.id] or 0
                local open = WhyNot(classId, tally, total, talent.id) == nil
                button.rank:SetText(rank)
                if open then
                    Desaturate(button.icon, false)
                    button.slot:SetVertexColor(0.1, 1, 0.1)
                    button.rank:SetTextColor(0.1, 1, 0.1)
                elseif rank > 0 then
                    Desaturate(button.icon, false)
                    button.slot:SetVertexColor(1, 0.82, 0)
                    button.rank:SetTextColor(1, 0.82, 0)
                else
                    Desaturate(button.icon, true)
                    button.slot:SetVertexColor(0.5, 0.5, 0.5)
                end
                if open or rank > 0 then
                    button.rankBorder:Show()
                    button.rank:Show()
                else
                    button.rankBorder:Hide()
                    button.rank:Hide()
                end
            end
        else
            tree.title:SetText("")
        end
    end

    for n = 1, MAX_POINTS do
        local button = strip[n]
        local info = lookup[self.order[n] or 0]
        if info then
            button.talentId = self.order[n]
            button.point = n
            button.icon:SetTexture(info.talent.icon)
            button:Show()
        else
            button:Hide()
        end
    end

    local class = classId and GM.CLASSES[classId]
    GM.FitText(self.classButton, class and GM.ClassText(classId, class.name) or "Class")
    GM.FitText(self.roleButton, GM.ROLE_LABELS[self.role or ""] or "Role")
    GM.FitText(self.weightsButton, self.weights == "keep" and "Its own" or (self.weights or "None"))
    local loaded = self.loaded and FindBuildByEntry(self.loaded)
    GM.FitText(self.buildButton, loaded and loaded.name or "New build")
    self.points:SetText("Points " .. total .. "/" .. MAX_POINTS .. "   (" .. tally.tab[1] .. "/" ..
                        tally.tab[2] .. "/" .. tally.tab[3] .. ")   reached at level " ..
                        ((total > 0) and (total + 9) or "-"))

    if self.entry then
        self.renameButton:Enable()
        self.deleteButton:Enable()
    else
        self.renameButton:Disable()
        self.deleteButton:Disable()
    end
end

----------------------------------------------------------------------------------------------------
-- Layout
----------------------------------------------------------------------------------------------------

local function PickClass(anchor)
    local entries = {}
    for n = 1, table.getn(GM.CLASS_ORDER) do
        local id = GM.CLASS_ORDER[n]
        table.insert(entries, { text = GM.ClassText(id, GM.CLASSES[id].name), value = id })
    end
    GM.ShowPicker(anchor, entries, function(id) Talents:SetClass(id) end)
end

local function PickBuild(anchor)
    if not Talents.classId then
        return
    end
    local entries = { { text = "|cff888888New build|r", value = 0 } }
    local builds = GM:BuildsForClass(Talents.classId)
    for n = 1, table.getn(builds) do
        local build = builds[n]
        local tags = GM.ROLE_LABELS[build.role or ""] or ""
        if build.authored then
            tags = tags .. ", ours"
        end
        if build.inUse > 0 then
            tags = tags .. ", " .. build.inUse .. " on it"
        end
        table.insert(entries, { text = build.name .. "  |cff888888" .. tags .. "|r", value = build.entry })
    end
    GM.ShowPicker(anchor, entries, function(entry)
        if entry == 0 then
            Talents:SetClass(Talents.classId)
        else
            Talents:Load(FindBuildByEntry(entry))
        end
    end)
end

local function PickRole(anchor)
    if not Talents.classId then
        return
    end
    local roles = GM.CLASSES[Talents.classId].roles
    local entries = {}
    for n = 1, table.getn(roles) do
        table.insert(entries, { text = GM.ROLE_LABELS[roles[n]], value = roles[n] })
    end
    GM.ShowPicker(anchor, entries, function(role)
        Talents.role = role
        Talents:Draw()
    end)
end

local function PickWeights(anchor)
    if not Talents.classId then
        return
    end
    local entries = {}
    local loaded = Talents.entry and FindBuildByEntry(Talents.entry)
    if loaded and loaded.hasWeights then
        table.insert(entries, { text = "Its own weights (keep)", value = "keep" })
    end
    local profiles = GM:WeightsForClass(Talents.classId)
    for n = 1, table.getn(profiles) do
        table.insert(entries, { text = "Copy from " .. profiles[n], value = profiles[n] })
    end
    GM.ShowPicker(anchor, entries, function(weights)
        Talents.weights = weights
        Talents:Draw()
    end)
end

local function BuildPanel()
    local function Caption(text, anchor, x)
        local label = GM.Label(panel, text, "GameFontNormalSmall")
        label:SetPoint("LEFT", anchor, "RIGHT", x or 10, 0)
        return label
    end

    Talents.classButton = GM.Button(panel, "Class", 100)
    Talents.classButton:SetPoint("TOPLEFT", panel, "TOPLEFT", 0, -2)
    Talents.classButton:SetScript("OnClick", function() PickClass(this) end)

    local buildCaption = Caption("Build", Talents.classButton, 10)
    Talents.buildButton = GM.Button(panel, "New build", 150)
    Talents.buildButton:SetPoint("LEFT", buildCaption, "RIGHT", 6, 0)
    Talents.buildButton:SetScript("OnClick", function() PickBuild(this) end)

    local nameCaption = Caption("Name", Talents.buildButton, 12)
    Talents.nameBox = GM.EditBox(panel, 130, 48)
    Talents.nameBox:SetPoint("LEFT", nameCaption, "RIGHT", 10, 0)

    local roleCaption = Caption("Role", Talents.nameBox, 10)
    Talents.roleButton = GM.Button(panel, "Role", 90)
    Talents.roleButton:SetPoint("LEFT", roleCaption, "RIGHT", 6, 0)
    Talents.roleButton:SetScript("OnClick", function() PickRole(this) end)

    Talents.weightsButton = GM.Button(panel, "", 96)
    Talents.weightsButton:SetScript("OnClick", function() PickWeights(this) end)
    Talents.weightsButton.fitsTooltip = true
    Talents.weightsButton:SetScript("OnEnter", function()
        GameTooltip:SetOwner(this, "ANCHOR_BOTTOM")
        GameTooltip:AddLine("Stat weights", 1, 1, 1)
        GameTooltip:AddLine("How members on this build score gear when they choose what to wear. " ..
                            "A build is scored under its own name, so a new one starts by copying " ..
                            "the weights of an existing profile; a saved build keeps its own.",
                            1, 0.82, 0, 1)
        if this.fullText then
            GameTooltip:AddLine(" ")
            GameTooltip:AddLine("Now: " .. this.fullText, 0.6, 0.8, 1)
        end
        GameTooltip:Show()
    end)
    Talents.weightsButton:SetScript("OnLeave", function() GameTooltip:Hide() end)

    Talents.points = GM.Label(panel, "", "GameFontHighlightSmall")
    Talents.points:SetPoint("TOPLEFT", panel, "TOPLEFT", 2, -36)

    local function Action(text, width, onClick, anchor)
        local button = GM.Button(panel, text, width)
        if anchor then
            button:SetPoint("RIGHT", anchor, "LEFT", -6, 0)
        else
            button:SetPoint("TOPRIGHT", panel, "TOPRIGHT", 0, -30)
        end
        button:SetScript("OnClick", onClick)
        return button
    end

    Talents.deleteButton = Action("Delete", 70, function()
        local build = Talents.entry and FindBuildByEntry(Talents.entry)
        if build then
            Talents.deleting = build.entry
            StaticPopup_Show("GUILDMANAGER_DELETE_BUILD", build.name)
        end
    end)
    Talents.renameButton = Action("Rename", 70, function()
        local name = Talents.nameBox:GetText()
        if not Talents.entry then
            return
        end
        if not NameIsUsable(name) then
            GM:SetStatus("|cffff6060A build name is lower case letters, digits, - and _, up to 48 long.|r")
            return
        end
        GM:Send(".raidguild build rename " .. Talents.entry .. " " .. name)
    end, Talents.deleteButton)
    local save = Action("Save", 70, function() Talents:Save() end, Talents.renameButton)
    local reset = Action("Reset", 60, function() Talents:Reset() end, save)
    local undo = Action("Undo", 60, function() Talents:Undo() end, reset)

    Talents.weightsButton:SetPoint("RIGHT", undo, "LEFT", -18, 0)
    local weightsCaption = GM.Label(panel, "Stat weights", "GameFontNormalSmall")
    weightsCaption:SetPoint("RIGHT", Talents.weightsButton, "LEFT", -6, 0)

    for t = 1, 3 do
        trees[t] = MakeTree(t)
    end

    for n = 1, MAX_POINTS do
        local button = CreateFrame("Button", nil, panel)
        button:SetWidth(STRIP_SIZE)
        button:SetHeight(STRIP_SIZE)
        local col = math.mod(n - 1, STRIP_PER_ROW)
        local row = math.floor((n - 1) / STRIP_PER_ROW)
        button:SetPoint("TOPLEFT", panel, "TOPLEFT", col * (STRIP_SIZE + 2), -396 - row * (STRIP_SIZE + 2))
        button.icon = button:CreateTexture(nil, "ARTWORK")
        button.icon:SetAllPoints(button)
        button:SetScript("OnEnter", function() StripTooltip(this) end)
        button:SetScript("OnLeave", function() GameTooltip:Hide() end)
        button:Hide()
        strip[n] = button
    end
end

BuildPanel()
GM:AddTab("Talent builds", panel)

local function PlayerClassId()
    local _, token = UnitClass("player")
    for id, class in pairs(GM.CLASSES) do
        if string.upper(class.key) == token then
            return id
        end
    end
    return 1
end

panel:SetScript("OnShow", function()
    if not Talents.classId then
        Talents:SetClass(PlayerClassId())
    end
end)

GM:On("builds", function()
    if Talents.classId then
        if not Talents.weights then
            Talents.weights = GM:WeightsForClass(Talents.classId)[1]
        end
        Talents:Draw()
    end
end)
