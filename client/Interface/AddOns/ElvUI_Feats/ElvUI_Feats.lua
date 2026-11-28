-- ElvUI_Feats: ElvUI skin for FeatsUI (mod-feats' Feats tab in the talent frame).
--
-- Does what ElvUI's own Talent skin (ElvUI/Modules/Skins/Blizzard/Talent.lua) does, for the parts FeatsUI adds:
-- the Feats tab (PlayerTalentFrameTab5) gets S:HandleTab like the four stock tabs, and every feat icon button gets the
-- talent-button treatment (SetTemplate("Default"), StyleButton, icon inset with E.TexCoords). States: picked = gold
-- border (FeatsUI's gold glow is cleared), unavailable = FeatsUI's desaturation, locked = FeatsUI's lock icon.
-- Respects ElvUI's switches for that skin (private.skins.blizzard.enable and .talent).
--
-- Load order: Blizzard_TalentUI is load-on-demand, so the tab and buttons usually appear after this file runs.
-- FeatsUI.RegisterCallback replays what already exists and reports what is created later; anything reported before
-- ElvUI has initialized is skinned at PLAYER_ENTERING_WORLD. Every object is skinned once (flag elvFeatsSkinned);
-- refreshes and spec swaps only recolour borders.

local _G = _G
local unpack = unpack
local ipairs = ipairs

local GOLD = { 1, 0.82, 0 }

local E, S
local pending = false

-- ElvUI initialized and its Talent skin enabled
local function Ready()
    if not E then
        local engine = type(ElvUI) == "table" and unpack(ElvUI)
        if type(engine) ~= "table" or not engine.initialized then
            return false
        end
        E = engine
        S = E:GetModule("Skins")
    end
    local blizzard = E.private and E.private.skins and E.private.skins.blizzard
    return S ~= nil and blizzard ~= nil and blizzard.enable and blizzard.talent and true or false
end

local function SkinTab()
    local tab = FeatsUI.tab
    if tab and not tab.elvFeatsSkinned then
        tab.elvFeatsSkinned = true
        S:HandleTab(tab)
    end
end

local function SkinRow(row)
    if row.elvFeatsSkinned then
        return
    end
    row.elvFeatsSkinned = true
    if row.label and row.label.FontTemplate then
        row.label:FontTemplate(nil, 12)
    end
end

local function SkinButton(button)
    if button.elvFeatsSkinned then
        return
    end
    button.elvFeatsSkinned = true
    button:SetTemplate("Default")
    button:StyleButton()
    button.icon:ClearAllPoints()
    button.icon:SetInside()
    button.icon:SetTexCoord(unpack(E.TexCoords))
    button.icon:SetDrawLayer("ARTWORK")
    button.border:SetTexture(nil) -- the stock picked glow; the backdrop border shows it instead
    button.lock:SetDrawLayer("OVERLAY", 2)
end

local function Colour(button)
    if not button.elvFeatsSkinned then
        return
    end
    if button.featPicked then
        button:SetBackdropBorderColor(unpack(GOLD))
    else
        button:SetBackdropBorderColor(unpack(E.media.bordercolor))
    end
end

local function SkinAll()
    if not Ready() then
        pending = true
        return
    end
    pending = false
    SkinTab()
    if FeatsUI.frame and FeatsUI.frame.info and FeatsUI.frame.info.FontTemplate then
        FeatsUI.frame.info:FontTemplate(nil, 11)
    end
    for _, row in ipairs(FeatsUI.rows) do
        SkinRow(row)
    end
    for _, button in ipairs(FeatsUI.buttons) do
        SkinButton(button)
        Colour(button)
    end
end

local function OnFeats(event, object)
    if not Ready() then
        pending = true
        return
    end
    if pending then
        SkinAll()
    end
    if event == "BUILT" then
        SkinAll()
    elseif event == "ROW_CREATED" then
        SkinRow(object)
    elseif event == "BUTTON_CREATED" then
        SkinButton(object)
        Colour(object)
    elseif event == "UPDATED" then
        for _, button in ipairs(FeatsUI.buttons) do
            Colour(button)
        end
    end
end

local events = CreateFrame("Frame")
events:RegisterEvent("PLAYER_ENTERING_WORLD")
events:SetScript("OnEvent", function()
    if pending then
        SkinAll()
    end
end)

if FeatsUI and FeatsUI.RegisterCallback then
    FeatsUI.RegisterCallback(OnFeats)
end
