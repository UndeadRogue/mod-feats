-- FeatsUI: the Feats tab of the talent frame (Talents | Feats | Glyphs), the client half of mod-feats.
--
-- Talks to the server with addon whispers to self (prefix "FEAT"); see modules/mod-feats/README.md for the protocol.
-- The server sends everything the tab shows (rows, unlock levels, the class's feats, picks, blocked talents), so the
-- addon carries no feat data of its own: rows and feats change with the server's data alone.
--
-- Blizzard_TalentUI is never edited (a modified Blizzard_* addon is refused by signature-checking clients): the tab,
-- the panel and the talent-tree locks are added from outside with hooksecurefunc / HookScript. The panel takes exactly
-- the place of a talent tree pane (PlayerTalentFrameScrollFrame) and replaces the frame's spec header while it is
-- shown. No skin code of its own: a skin (ElvUI_Feats) uses FeatsUI.tab / .frame / .rows / .buttons and the
-- callbacks of FeatsUI.RegisterCallback (see "skin API" below).

local PREFIX = "FEAT"
local FEATS_TITLE = "Feats"
local TAB_ID = 5
local ROW_HEIGHT_MAX = 96
local ROW_HEIGHT_MIN = 52
local LABEL_WIDTH = 92
local ICON_SIZE = 36

FeatsUI = FeatsUI or {}
local F = FeatsUI

F.defs = {}        -- feat id -> { id, tier, col, spell, excl = { { talent, tab, row, col, optionB } }, name, desc }
F.byTier = {}      -- tier -> { def, ... } sorted by col
F.tiers = {}       -- { { id, level, active, name }, ... } in row order
F.picks = {}       -- tier -> feat id (active spec)
F.blocked = {}     -- "tab.row.col" -> { talent = id, feat = id (0 = option B) }
F.state = { spec = 0, numSpecs = 1, freeRespec = false, resetWithTalents = true }
F.ready = false    -- a STATE has arrived

local built = false
local callbacks = {}

F.tab = nil        -- PlayerTalentFrameTab5 once built
F.frame = nil      -- FeatsFrame (the panel) once built
F.rows = {}        -- row frames, in creation order (row.label, row.bg, row.buttons)
F.buttons = {}     -- every feat button ever created (button.icon, .border = picked glow, .lock; state fields below)

-- skin API: fn(event, object) for "BUILT" (tab and panel exist), "ROW_CREATED" (row), "BUTTON_CREATED" (button) and
-- "UPDATED" (panel refreshed: button states set; also after spec swaps and picks). Registering after the build
-- replays "BUILT" and every existing row and button, so load order does not matter.
local function Fire(event, object)
    for _, fn in ipairs(callbacks) do
        pcall(fn, event, object)
    end
end

function F.RegisterCallback(fn)
    table.insert(callbacks, fn)
    if built then
        pcall(fn, "BUILT")
        for _, row in ipairs(F.rows) do
            pcall(fn, "ROW_CREATED", row)
        end
        for _, button in ipairs(F.buttons) do
            pcall(fn, "BUTTON_CREATED", button)
        end
        pcall(fn, "UPDATED")
    end
end
local lastHead
local helloTries, helloTimer = 0, 0
local talentIndex = {} -- "tab.row.col" -> talent index for GetTalentInfo

local ERRORS = {
    locked = "This row is not unlocked yet.",
    taken = "You already chose a feat in this row. A talent reset at your trainer frees it.",
    loading = "Your feats are still loading, try again in a moment.",
    disabled = "Feats are disabled on this realm.",
    unknown = "That feat is not available to you.",
    noreset = "Feats can only be changed with a talent reset.",
    empty = "That row is empty.",
}

local function Send(body)
    SendAddonMessage(PREFIX, body, "WHISPER", UnitName("player"))
end

local function Unescape(s)
    return s and (s:gsub("_", " ")) or ""
end

local function Print(msg)
    DEFAULT_CHAT_FRAME:AddMessage("|cff33ff99Feats:|r " .. msg)
end

-- ------------------------------------------------------------------------------------------------ talent lookup

local function TalentKey(tab, row, col)
    return tab .. "." .. row .. "." .. col
end

local function BuildTalentIndex()
    wipe(talentIndex)
    for tab = 1, GetNumTalentTabs(false, false) do
        for i = 1, GetNumTalents(tab, false, false) do
            local _, _, tier, column = GetTalentInfo(tab, i, false, false)
            if tier then
                talentIndex[TalentKey(tab, tier - 1, column - 1)] = i
            end
        end
    end
end

-- name and current rank (active spec) of the talent at tab/row/col
local function TalentAt(tab, row, col)
    if not next(talentIndex) then
        BuildTalentIndex()
    end
    local index = talentIndex[TalentKey(tab, row, col)]
    if not index then
        return nil, 0
    end
    local name, _, _, _, rank = GetTalentInfo(tab, index, false, false, GetActiveTalentGroup(false, false))
    return name, rank or 0
end

-- ------------------------------------------------------------------------------------------------ state helpers

local function TierById(id)
    for _, tier in ipairs(F.tiers) do
        if tier.id == id then
            return tier
        end
    end
end

function F.MinLevel()
    local level
    for _, tier in ipairs(F.tiers) do
        if not level or tier.level < level then
            level = tier.level
        end
    end
    return level
end

-- why a feat cannot be picked now (nil = it can)
function F.PickBlockReason(def)
    local tier = TierById(def.tier)
    if not tier then
        return "Unknown row."
    end
    if not tier.active then
        return "Requires level " .. tier.level .. "."
    end
    for _, ex in ipairs(def.excl) do
        local name, rank = TalentAt(ex.tab, ex.row, ex.col)
        if rank > 0 then
            return "Known from talents: " .. (name or "?") .. "."
        end
    end
    local picked = F.picks[def.tier]
    if picked and picked ~= def.id and not F.state.freeRespec then
        return "You already chose a feat in this row."
    end
    return nil
end

-- ------------------------------------------------------------------------------------------------ protocol

local handlers = {}

function handlers.DEFS()
    wipe(F.defs)
    wipe(F.byTier)
end

function handlers.DEF(args)
    local id, tier, col, spell = tonumber(args[2]), tonumber(args[3]), tonumber(args[4]), tonumber(args[5])
    if not id then
        return
    end
    local def = { id = id, tier = tier, col = col, spell = spell, excl = {}, name = Unescape(args[7]),
        desc = Unescape(args[8]) }
    if args[6] and args[6] ~= "-" then
        for entry in args[6]:gmatch("[^,]+") do
            local talent, tab, row, c, b = entry:match("^(%d+)%.(%d+)%.(%d+)%.(%d+)%.?(%a*)$")
            if talent then
                table.insert(def.excl, { talent = tonumber(talent), tab = tonumber(tab), row = tonumber(row),
                    col = tonumber(c), optionB = b == "B" })
            end
        end
    end
    F.defs[id] = def
    F.byTier[tier] = F.byTier[tier] or {}
    table.insert(F.byTier[tier], def)
    table.sort(F.byTier[tier], function(a, b) return a.col < b.col end)
end

local function Items(args)
    local list = {}
    if args[#args] ~= "-" then
        for item in (args[#args] or ""):gmatch("[^,]+") do
            table.insert(list, item)
        end
    end
    return list
end

function handlers.TIERS(args, continued)
    local before = {}
    for _, tier in ipairs(F.tiers) do
        before[tier.id] = tier.active
    end
    if not continued then
        wipe(F.tiers)
    end
    for _, item in ipairs(Items(args)) do
        local id, level, active, name = item:match("^(%d+):(%d+):(%d):(.*)$")
        if id then
            table.insert(F.tiers, { id = tonumber(id), level = tonumber(level), active = active == "1",
                name = Unescape(name), wasActive = before[tonumber(id)] })
        end
    end
end

function handlers.STATE(args, continued)
    F.state.spec = tonumber(args[2]) or 0
    F.state.numSpecs = tonumber(args[3]) or 1
    F.state.freeRespec = args[4] == "1"
    F.state.resetWithTalents = args[5] == "1"
    if not continued then
        wipe(F.picks)
    end
    for _, item in ipairs(Items(args)) do
        local tier, feat = item:match("^(%d+):(%d+)$")
        if tier then
            F.picks[tonumber(tier)] = tonumber(feat)
        end
    end

    -- a row that just unlocked and is still empty: tell the player once
    if F.ready then
        for _, tier in ipairs(F.tiers) do
            if tier.active and tier.wasActive == false and not F.picks[tier.id] then
                Print(("New feat row unlocked at level %d. Open your talents (|cffffd100/feats|r)."):format(
                    tier.level))
                if TalentMicroButton then
                    SetButtonPulse(TalentMicroButton, 60, 1)
                end
            end
        end
    end
    F.ready = true
end

function handlers.BLOCK(args, continued)
    if not continued then
        wipe(F.blocked)
    end
    for _, item in ipairs(Items(args)) do
        local talent, tab, row, col, feat = item:match("^(%d+)%.(%d+)%.(%d+)%.(%d+):(%d+)$")
        if talent then
            F.blocked[TalentKey(tab, row, col)] = { talent = tonumber(talent), feat = tonumber(feat) }
        end
    end
    F.Update()
end

function handlers.OK()
    PlaySound("igMainMenuOptionCheckBoxOn")
end

function handlers.ERR(args)
    local code = args[2] or ""
    local text = ERRORS[code]
    if not text and code:match("^talent:") then
        text = "One of your talents blocks that feat."
    end
    UIErrorsFrame:AddMessage(text or ("Feat error: " .. code), 1.0, 0.1, 0.1, 1.0)
end

local function OnAddonMessage(prefix, message, channel, sender)
    if prefix ~= PREFIX or channel ~= "WHISPER" or sender ~= UnitName("player") then
        return
    end
    local args = {}
    for word in message:gmatch("%S+") do
        table.insert(args, word)
    end
    local head = args[1]
    local handler = head and handlers[head]
    if handler then
        handler(args, head == lastHead and (head == "TIERS" or head == "STATE" or head == "BLOCK"))
        lastHead = head
        helloTries = 99
    end
end

-- ------------------------------------------------------------------------------------------------ panel

local function Toggle(region, show)
    if show then
        region:Show()
    else
        region:Hide()
    end
end

local function SetIcon(button, def)
    local _, _, icon = GetSpellInfo(def.spell or 0)
    button.icon:SetTexture(icon or "Interface\\Icons\\INV_Misc_QuestionMark")
end

local function FeatButton_OnEnter(self)
    local def = self.def
    if not def then
        return
    end
    GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
    if def.spell and def.spell > 0 and GetSpellInfo(def.spell) then
        GameTooltip:SetHyperlink("spell:" .. def.spell)
    else
        GameTooltip:SetText(def.name, 1, 1, 1)
    end
    if def.desc ~= "" then
        GameTooltip:AddLine(def.desc, 1, 0.82, 0, true)
    end
    local names = {}
    for _, ex in ipairs(def.excl) do
        local name = TalentAt(ex.tab, ex.row, ex.col)
        if name and not ex.optionB then -- a moved talent gets no note (the row is the feat now)
            table.insert(names, name)
        end
    end
    if #names > 0 then
        GameTooltip:AddLine("Excludes the talent: " .. table.concat(names, ", ") .. " (and talents that need it).",
            1, 0.5, 0.25, true)
    end
    local reason = F.PickBlockReason(def)
    local tier = TierById(def.tier)
    if F.picks[def.tier] == def.id then
        GameTooltip:AddLine("Chosen.", 0.1, 1, 0.1)
    elseif tier and not tier.active then
        -- a locked row shows its level on the row itself; no per-feat level line
    elseif reason then
        GameTooltip:AddLine(reason, 1, 0.1, 0.1, true)
    elseif F.ViewingActiveSpec() then
        GameTooltip:AddLine("Click to choose this feat.", 0.1, 1, 0.1)
    end
    GameTooltip:Show()
end

local function FeatButton_OnClick(self, button)
    local def = self.def
    if not def then
        return
    end
    if IsModifiedClick("CHATLINK") then
        local link = def.spell and GetSpellLink(def.spell)
        if link then
            ChatEdit_InsertLink(link)
        end
        return
    end
    if not F.ViewingActiveSpec() then
        UIErrorsFrame:AddMessage("Activate this specialization to change its feats.", 1, 0.1, 0.1, 1)
        return
    end
    if button == "RightButton" then
        if F.state.freeRespec and F.picks[def.tier] == def.id then
            Send("UNPICK " .. def.tier)
        end
        return
    end
    if F.picks[def.tier] == def.id then
        return
    end
    local reason = F.PickBlockReason(def)
    if reason then
        UIErrorsFrame:AddMessage(reason, 1, 0.1, 0.1, 1)
        return
    end
    local extra = {}
    for _, ex in ipairs(def.excl) do
        local name = TalentAt(ex.tab, ex.row, ex.col)
        if name and not ex.optionB then
            table.insert(extra, name)
        end
    end
    local text = "Learn the feat |cffffd100" .. def.name .. "|r?"
    if #extra > 0 then
        text = text .. "\n\nYou will not be able to learn: " .. table.concat(extra, ", ")
            .. " (and the talents that need it)."
    end
    if not F.state.freeRespec then
        text = text .. "\n\nOnly a talent reset changes it later."
    end
    StaticPopupDialogs.FEATSUI_CONFIRM.text = text
    local dialog = StaticPopup_Show("FEATSUI_CONFIRM")
    if dialog then
        dialog.data = def.id
    end
end

StaticPopupDialogs.FEATSUI_CONFIRM = {
    text = "%s",
    button1 = YES,
    button2 = NO,
    OnAccept = function(self, data)
        Send("PICK " .. tostring(data or self.data))
    end,
    hideOnEscape = 1,
    timeout = 0,
    whileDead = 1,
    exclusive = 1,
}

local function CreateRow(index)
    local frame = FeatsFrame
    local row = CreateFrame("Frame", "FeatsFrameRow" .. index, frame.scrollChild)
    row.buttons = {}
    row.bg = row:CreateTexture(nil, "BACKGROUND")
    row.bg:SetAllPoints()
    row.bg:SetTexture(0, 0, 0, 0.35)
    row.label = row:CreateFontString("$parentLabel", "OVERLAY", "GameFontNormal")
    row.label:SetPoint("LEFT", 6, 0)
    row.label:SetWidth(LABEL_WIDTH - 8)
    row.label:SetJustifyH("LEFT")
    frame.rows[index] = row
    table.insert(F.rows, row)
    Fire("ROW_CREATED", row)
    return row
end

-- an icon-only button the size of a talent button; name and description are in the tooltip
local function CreateButton(row, index)
    local button = CreateFrame("Button", row:GetName() .. "Button" .. index, row)
    button:RegisterForClicks("LeftButtonUp", "RightButtonUp")
    button:SetSize(ICON_SIZE, ICON_SIZE)
    button.icon = button:CreateTexture("$parentIcon", "ARTWORK")
    button.icon:SetAllPoints()
    button.border = button:CreateTexture("$parentBorder", "OVERLAY")
    button.border:SetTexture("Interface\\Buttons\\UI-ActionButton-Border")
    button.border:SetBlendMode("ADD")
    button.border:SetSize(ICON_SIZE * 1.8, ICON_SIZE * 1.8)
    button.border:SetPoint("CENTER", button, "CENTER", 0, 0)
    button.border:SetVertexColor(1, 0.82, 0)
    button.lock = button:CreateTexture("$parentLock", "OVERLAY")
    button.lock:SetTexture("Interface\\LFGFrame\\UI-LFG-ICON-LOCK")
    button.lock:SetSize(16, 16)
    button.lock:SetPoint("BOTTOMRIGHT", button, "BOTTOMRIGHT", 2, -2)
    button:SetHighlightTexture("Interface\\Buttons\\ButtonHilight-Square", "ADD")
    button:GetHighlightTexture():SetAllPoints(button)
    button:SetScript("OnEnter", FeatButton_OnEnter)
    button:SetScript("OnLeave", GameTooltip_Hide)
    button:SetScript("OnClick", FeatButton_OnClick)
    row.buttons[index] = button
    table.insert(F.buttons, button)
    Fire("BUTTON_CREATED", button)
    return button
end

-- picked: full colour + the gold action-button glow (button.border); available: full colour; unavailable (row
-- locked, blocking talent, row already chosen, inactive spec): desaturated and dimmed; the lock icon while the row is
-- locked or a talent blocks it. The state is also left on the button for skins: featPicked, featDim, featLocked.
local function SetButtonState(button, isPicked, dim, locked)
    local shade = dim and 0.6 or 1
    button.featPicked, button.featDim, button.featLocked = isPicked, dim, locked
    button.icon:SetDesaturated(dim)
    button.icon:SetVertexColor(shade, shade, shade)
    Toggle(button.lock, locked)
    Toggle(button.border, isPicked)
end

function F.ViewingActiveSpec()
    if not PlayerTalentFrame then
        return false
    end
    return not PlayerTalentFrame.pet and (PlayerTalentFrame.talentGroup or 1) == GetActiveTalentGroup(false, false)
end

function F.UpdatePanel()
    local frame = FeatsFrame
    if not frame or not frame:IsShown() then
        return
    end

    local active = F.ViewingActiveSpec()
    -- no instruction line; only these two states say something, at the foot of the pane
    if not F.ready then
        frame.info:SetText("Waiting for the server...")
        frame.info:Show()
    elseif not active then
        frame.info:SetText("These are the active specialization's feats.")
        frame.info:Show()
    else
        frame.info:Hide()
    end

    local width = frame.scroll:GetWidth()
    local height = frame.scroll:GetHeight()
    local count = #F.tiers
    local rowHeight = count > 0 and math.max(ROW_HEIGHT_MIN, math.min(ROW_HEIGHT_MAX, math.floor(height / count) - 4))
        or ROW_HEIGHT_MIN
    frame.scrollChild:SetSize(width, math.max(height, count * (rowHeight + 4)))

    for i, tier in ipairs(F.tiers) do
        local row = frame.rows[i] or CreateRow(i)
        row:ClearAllPoints()
        row:SetPoint("TOPLEFT", 0, -(i - 1) * (rowHeight + 4))
        row:SetSize(width, rowHeight)
        local color = tier.active and NORMAL_FONT_COLOR_CODE or GRAY_FONT_COLOR_CODE
        row.label:SetText(color .. "Level " .. tier.level .. "|r")
        row:Show()

        local defs = F.byTier[tier.id] or {}
        local slots = math.max(#defs, 1)
        local slotWidth = (width - LABEL_WIDTH) / slots
        local picked = F.picks[tier.id]
        for j = 1, math.max(#defs, #row.buttons) do
            local button = row.buttons[j] or CreateButton(row, j)
            local def = defs[j]
            button.def = def
            if def then
                button:ClearAllPoints()
                button:SetPoint("CENTER", row, "LEFT", LABEL_WIDTH + (j - 0.5) * slotWidth, 0)
                SetIcon(button, def)
                local reason = F.PickBlockReason(def)
                local isPicked = picked == def.id
                SetButtonState(button, isPicked, not isPicked and (reason ~= nil or not active),
                    not isPicked and reason ~= nil and (not picked or not tier.active))
                button:Show()
            else
                button:Hide()
            end
        end
    end
    for i = count + 1, #frame.rows do
        frame.rows[i]:Hide()
    end
    Fire("UPDATED")
end

-- the stock widgets the Feats panel replaces while it is shown (restored on hide)
local covered = { "PlayerTalentFrameScrollChildFrame", "PlayerTalentFrameScrollFrameScrollBar",
    "PlayerTalentFramePointsBar", "PlayerTalentFramePreviewBar", "PlayerTalentFrameScrollButtonOverlay",
    "PlayerTalentFrameStatusFrame" }
local hiddenByUs = {}

local function CoverStock(cover)
    for _, name in ipairs(covered) do
        local widget = _G[name]
        if widget then
            if cover then
                if widget:IsShown() then
                    hiddenByUs[name] = true
                    widget:Hide()
                end
            elseif hiddenByUs[name] then
                hiddenByUs[name] = nil
                widget:Show()
            end
        end
    end
end

-- the frame title ("Primary Talents" / "Talents") reads "Feats" while the panel is shown
local savedTitle

local function SetHeader(feats)
    local title = PlayerTalentFrameTitleText
    if not title then
        return
    end
    if feats then
        local text = title:GetText()
        if text ~= FEATS_TITLE then
            savedTitle = text
        end
        title:SetText(FEATS_TITLE)
    elseif savedTitle then
        if title:GetText() == FEATS_TITLE then
            title:SetText(savedTitle)
        end
        savedTitle = nil
    end
end

local function ShowPanel()
    FeatsFrame:Show()
    CoverStock(true)
    SetHeader(true)
    F.UpdatePanel()
end

local function HidePanel()
    if FeatsFrame:IsShown() then
        FeatsFrame:Hide()
        CoverStock(false)
        SetHeader(false)
    end
end

-- ------------------------------------------------------------------------------------------------ tab

local function TabEligible()
    if not PlayerTalentFrame or PlayerTalentFrame.pet or #F.tiers == 0 then
        return false
    end
    local minLevel = F.MinLevel()
    return minLevel and UnitLevel("player") >= minLevel
end

function F.UpdateTab()
    local tab = PlayerTalentFrameTab5
    if not tab then
        return
    end
    local glyphTab = PlayerTalentFrameTab4
    if TabEligible() then
        tab:Show()
        glyphTab:ClearAllPoints()
        glyphTab:SetPoint("LEFT", tab, "RIGHT", -15, 0)
        if PanelTemplates_GetSelectedTab(PlayerTalentFrame) == TAB_ID then
            PanelTemplates_SelectTab(tab)
        else
            PanelTemplates_DeselectTab(tab)
        end
    else
        tab:Hide()
        glyphTab:ClearAllPoints()
        glyphTab:SetPoint("LEFT", PlayerTalentFrameTab3, "RIGHT", -15, 0)
        if PanelTemplates_GetSelectedTab(PlayerTalentFrame) == TAB_ID then
            PlayerTalentFrameTab_OnClick(PlayerTalentFrameTab1)
        end
    end
end

function F.Update()
    if not built then
        return
    end
    F.UpdateTab()
    if PlayerTalentFrame:IsShown() then
        F.UpdateTalentButtons()
        if PanelTemplates_GetSelectedTab(PlayerTalentFrame) == TAB_ID then
            F.UpdatePanel()
        end
    end
end

-- ------------------------------------------------------------------------------------------------ talent tree locks

function F.UpdateTalentButtons()
    if not PlayerTalentFrame or not PlayerTalentFrame:IsShown() then
        return
    end
    local tab = PanelTemplates_GetSelectedTab(PlayerTalentFrame)
    local relevant = F.ViewingActiveSpec() and tab and tab <= GetNumTalentTabs(false, false)
    for i = 1, MAX_NUM_TALENTS or 40 do
        local button = _G["PlayerTalentFrameTalent" .. i]
        if not button then
            break
        end
        local block
        if relevant and button:IsShown() then
            local _, _, tier, column = GetTalentInfo(tab, i, false, false, PlayerTalentFrame.talentGroup)
            if tier then
                block = F.blocked[TalentKey(tab, tier - 1, column - 1)]
            end
        end
        button.featBlock = block
        local icon = _G[button:GetName() .. "IconTexture"]
        if block then
            if icon then
                icon:SetDesaturated(true)
            end
            if not button.featLock then
                button.featLock = button:CreateTexture(nil, "OVERLAY")
                button.featLock:SetTexture("Interface\\LFGFrame\\UI-LFG-ICON-LOCK")
                button.featLock:SetSize(16, 16)
                button.featLock:SetPoint("TOPRIGHT", 2, 2)
            end
            button.featLock:Show()
        elseif button.featLock then
            button.featLock:Hide()
        end
    end
end

local function BlockText(block)
    if block.feat == 0 then
        return "This talent is now a feat (Feats tab)."
    end
    local def = F.defs[block.feat]
    return "Blocked by your feat: " .. (def and def.name or "?") .. "."
end

local function WrapTalentButtons()
    for i = 1, MAX_NUM_TALENTS or 40 do
        local button = _G["PlayerTalentFrameTalent" .. i]
        if not button then
            break
        end
        local original = button:GetScript("OnClick")
        button:SetScript("OnClick", function(self, mouse, ...)
            if self.featBlock and not IsModifiedClick("CHATLINK") then
                UIErrorsFrame:AddMessage(BlockText(self.featBlock), 1, 0.1, 0.1, 1)
                return
            end
            if original then
                return original(self, mouse, ...)
            end
        end)
        button:HookScript("OnEnter", function(self)
            if self.featBlock then
                GameTooltip:AddLine(BlockText(self.featBlock), 1, 0.2, 0.2, true)
                GameTooltip:Show()
            end
        end)
    end
end

-- ------------------------------------------------------------------------------------------------ build

local function Build()
    if built or not PlayerTalentFrame then
        return
    end
    built = true

    local tab = CreateFrame("Button", "PlayerTalentFrameTab5", PlayerTalentFrame, "CharacterFrameTabButtonTemplate")
    tab:SetID(TAB_ID)
    tab:SetText("Feats")
    tab:SetFrameLevel(tab:GetFrameLevel() + 2)
    tab:SetPoint("LEFT", PlayerTalentFrameTab3, "RIGHT", -15, 0)
    tab:SetScript("OnClick", function(self)
        PlayerTalentFrameTab_OnClick(self)
    end)
    tab:SetScript("OnEnter", nil)
    tab:SetScript("OnLeave", nil)
    PanelTemplates_TabResize(tab, 0)
    PanelTemplates_DeselectTab(tab)
    tab:Hide()

    -- exactly the talent tree pane: the tree's scroll frame (stock 296x332 under the spec header; ElvUI resizes and
    -- re-anchors it, and this follows), so the frame's background art and ElvUI's pane backdrop frame the rows
    local frame = CreateFrame("Frame", "FeatsFrame", PlayerTalentFrame)
    frame:SetAllPoints(PlayerTalentFrameScrollFrame)
    frame:SetFrameLevel(PlayerTalentFrameScrollFrame:GetFrameLevel() + 2)
    frame:EnableMouse(true)
    frame:Hide()
    frame.rows = {}

    frame.info = frame:CreateFontString("FeatsFrameInfo", "OVERLAY", "GameFontHighlightSmall")
    frame.info:SetPoint("BOTTOMLEFT", 6, 6)
    frame.info:SetPoint("BOTTOMRIGHT", -6, 6)
    frame.info:SetJustifyH("CENTER")
    frame.info:Hide()

    local scroll = CreateFrame("ScrollFrame", "FeatsFrameScroll", frame)
    scroll:SetPoint("TOPLEFT", 4, -4)
    scroll:SetPoint("BOTTOMRIGHT", -4, 4)
    scroll:EnableMouseWheel(true)
    scroll:SetScript("OnMouseWheel", function(self, delta)
        local max = math.max(0, frame.scrollChild:GetHeight() - self:GetHeight())
        self:SetVerticalScroll(math.min(max, math.max(0, self:GetVerticalScroll() - delta * 30)))
    end)
    frame.scroll = scroll
    frame.scrollChild = CreateFrame("Frame", "FeatsFrameScrollChild", scroll)
    frame.scrollChild:SetSize(1, 1)
    scroll:SetScrollChild(frame.scrollChild)
    frame:SetScript("OnShow", F.UpdatePanel)

    hooksecurefunc("PlayerTalentFrame_Refresh", function()
        if PanelTemplates_GetSelectedTab(PlayerTalentFrame) == TAB_ID then
            ShowPanel()
        else
            HidePanel()
        end
    end)
    hooksecurefunc("PlayerTalentFrame_UpdateTabs", F.UpdateTab)
    -- PlayerTalentFrame_Update rewrites the title and re-shows the status frame (spec swaps, talent events)
    hooksecurefunc("PlayerTalentFrame_Update", function()
        if FeatsFrame:IsShown() then
            CoverStock(true)
            SetHeader(true)
        end
    end)
    hooksecurefunc("TalentFrame_Update", function(talentFrame)
        if talentFrame == PlayerTalentFrame then
            F.UpdateTalentButtons()
            if FeatsFrame:IsShown() then
                CoverStock(true)
            end
        end
    end)
    PlayerTalentFrame:HookScript("OnHide", HidePanel)
    WrapTalentButtons()
    F.UpdateTab()

    F.tab, F.frame = tab, frame
    Fire("BUILT")
end

function F.IsBuilt()
    return built
end

-- ------------------------------------------------------------------------------------------------ spell charges

-- Clemency gives Hand of Freedom and Hand of Salvation 2 charges, which 3.3.5a cannot show. The server emulates them
-- and sends "CHARGES <spell>:<charges>:<max>:<ms to next charge>:<ms per charge>,..." (or "CHARGES -") on every
-- change. Each action button holding such a spell (directly or as a macro's spell) gets the charge count in its
-- bottom-right corner and, while a charge is coming back but one is still left, the seconds until the next one in its
-- top-left corner. With no charge left the spell is on a real cooldown, which the button already shows.
-- Blizzard's bars are found by name; other bars (ElvUI's) by their names below. Skins get "CHARGE_OVERLAY_CREATED".

F.charges = {}     -- spell id -> { charges, max, start, duration } (the running recharge in GetTime() terms)
F.chargeOverlays = {} -- action button -> overlay frame (.count, .timer)

local CHARGE_BUTTONS = { "ActionButton", "MultiBarBottomLeftButton", "MultiBarBottomRightButton",
    "MultiBarRightButton", "MultiBarLeftButton", "BonusActionButton" }
for bar = 1, 10 do
    table.insert(CHARGE_BUTTONS, "ElvUI_Bar" .. bar .. "Button")
end

local function ButtonCharges(button)
    local action = button.action or button._state_action
        or (button.GetAttribute and button:GetAttribute("action"))
    if type(action) ~= "number" or not GetActionInfo then
        return nil
    end
    local kind, id, _, spellId = GetActionInfo(action)
    if kind == "spell" then
        return F.charges[spellId]
    elseif kind == "macro" and GetMacroSpell then
        local name = GetMacroSpell(id)
        for spell, state in pairs(F.charges) do
            if name and name == GetSpellInfo(spell) then
                return state
            end
        end
    end
    return nil
end

local function ChargeOverlay(button)
    local overlay = F.chargeOverlays[button]
    if not overlay then
        overlay = CreateFrame("Frame", nil, button)
        overlay:SetAllPoints(button)
        overlay:SetFrameLevel(button:GetFrameLevel() + 3)
        overlay.count = overlay:CreateFontString(nil, "OVERLAY", "NumberFontNormal")
        overlay.count:SetPoint("BOTTOMRIGHT", -2, 2)
        overlay.timer = overlay:CreateFontString(nil, "OVERLAY", "NumberFontNormalSmall")
        overlay.timer:SetPoint("TOPLEFT", 2, -2)
        overlay.timer:SetTextColor(0.8, 0.8, 0.8)
        F.chargeOverlays[button] = overlay
        Fire("CHARGE_OVERLAY_CREATED", overlay)
    end
    return overlay
end

local function UpdateChargeButton(button)
    local state = button and ButtonCharges(button)
    local overlay = button and F.chargeOverlays[button]
    if not state then
        if overlay then
            overlay:Hide()
        end
        return
    end
    overlay = ChargeOverlay(button)
    overlay:Show()
    overlay.count:SetText(state.charges)
    local left = state.duration > 0 and (state.start + state.duration - GetTime()) or 0
    if state.charges > 0 and state.charges < state.max and left > 0 then
        overlay.timer:SetText(math.ceil(left))
        overlay.timer:Show()
    else
        overlay.timer:Hide()
    end
end

function F.UpdateChargeButtons()
    for _, prefix in ipairs(CHARGE_BUTTONS) do
        for i = 1, 12 do
            local button = _G[prefix .. i]
            if button then
                UpdateChargeButton(button)
            end
        end
    end
end

-- GetSpellCharges(spell) in MoP's shape: charges, max charges, recharge start, recharge duration (nil if uncharged).
function F.GetSpellCharges(spell)
    local state = F.charges[spell]
    if state then
        return state.charges, state.max, state.start, state.duration
    end
end

function handlers.CHARGES(args)
    wipe(F.charges)
    local now = GetTime()
    for _, item in ipairs(Items(args)) do
        local spell, charges, max, remaining, duration = item:match("^(%d+):(%d+):(%d+):(%d+):(%d+)$")
        if spell then
            remaining, duration = tonumber(remaining) / 1000, tonumber(duration) / 1000
            F.charges[tonumber(spell)] = { charges = tonumber(charges), max = tonumber(max),
                start = remaining > 0 and (now - (duration - remaining)) or 0,
                duration = remaining > 0 and duration or 0 }
        end
    end
    F.UpdateChargeButtons()
end

if ActionButton_Update then
    hooksecurefunc("ActionButton_Update", function(button)
        UpdateChargeButton(button or this)
    end)
end

-- the recharge countdown, 4 times a second while a charge is coming back
local chargeTicker = CreateFrame("Frame")
local chargeElapsed = 0
chargeTicker:SetScript("OnUpdate", function(self, elapsed)
    chargeElapsed = chargeElapsed + elapsed
    if chargeElapsed < 0.25 then
        return
    end
    chargeElapsed = 0
    for _, state in pairs(F.charges) do
        if state.duration > 0 then
            F.UpdateChargeButtons()
            return
        end
    end
end)

-- ------------------------------------------------------------------------------------------------ events

local events = CreateFrame("Frame", "FeatsUIEventFrame")
events:RegisterEvent("ADDON_LOADED")
events:RegisterEvent("PLAYER_ENTERING_WORLD")
events:RegisterEvent("CHAT_MSG_ADDON")
events:RegisterEvent("PLAYER_LEVEL_UP")
events:RegisterEvent("CHARACTER_POINTS_CHANGED")
events:RegisterEvent("PLAYER_TALENT_UPDATE")
events:RegisterEvent("ACTIVE_TALENT_GROUP_CHANGED")
events:RegisterEvent("ACTIONBAR_SLOT_CHANGED")
events:RegisterEvent("ACTIONBAR_PAGE_CHANGED")
events:RegisterEvent("UPDATE_BONUS_ACTIONBAR")
events:SetScript("OnEvent", function(self, event, arg1, arg2, arg3, arg4)
    if event == "ACTIONBAR_SLOT_CHANGED" or event == "ACTIONBAR_PAGE_CHANGED" or event == "UPDATE_BONUS_ACTIONBAR" then
        F.UpdateChargeButtons()
    elseif event == "CHAT_MSG_ADDON" then
        OnAddonMessage(arg1, arg2, arg3, arg4)
    elseif event == "ADDON_LOADED" then
        if arg1 == "Blizzard_TalentUI" then
            Build()
        end
    elseif event == "PLAYER_ENTERING_WORLD" then
        if helloTries == 0 then
            helloTimer = 2
        end
        if IsAddOnLoaded("Blizzard_TalentUI") then
            Build()
        end
    elseif event == "PLAYER_TALENT_UPDATE" or event == "ACTIVE_TALENT_GROUP_CHANGED"
        or event == "CHARACTER_POINTS_CHANGED" then
        wipe(talentIndex)
        F.Update()
    elseif event == "PLAYER_LEVEL_UP" then
        F.Update()
    end
end)

-- HELLO two seconds after login, retried every 10 s (at most 3 times) until the server answers.
events:SetScript("OnUpdate", function(self, elapsed)
    if helloTries >= 3 or helloTimer <= 0 then
        return
    end
    helloTimer = helloTimer - elapsed
    if helloTimer <= 0 then
        helloTries = helloTries + 1
        Send("HELLO")
        helloTimer = helloTries < 3 and 10 or 0
    end
end)

SLASH_FEATSUI1 = "/feats"
SlashCmdList.FEATSUI = function()
    if not PlayerTalentFrame then
        TalentFrame_LoadUI()
    end
    if not PlayerTalentFrame then
        return
    end
    Build()
    if not PlayerTalentFrame:IsShown() then
        ShowUIPanel(PlayerTalentFrame)
    end
    F.UpdateTab()
    if PlayerTalentFrameTab5:IsShown() then
        PlayerTalentFrameTab_OnClick(PlayerTalentFrameTab5)
    else
        local level = F.MinLevel()
        Print(level and ("Feats unlock at level " .. level .. ".") or "No feat data from the server yet.")
    end
end
