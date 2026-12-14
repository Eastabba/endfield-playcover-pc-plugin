// Authored Lua adapter that inserts the plugin’s PC settings rows.
#pragma once
// Authored UI adapter for the observed 1.6.3 GameSettingCtrl / GameSettingItemCell.
// It uses the game's own row cache, Toggle, Dropdown and scroll layout. No class hotfix,
// native settings-table mutation, screen-coordinate overlay or global input hook.
static const char* const kUFRFXSettingsLua = R"ufrfxlua(
local ID = 'ufr_metalfx_spatial'
local FG_ID = 'ufr_frame_generation'
-- Steam SettingTabTable / QualitySubSettingTable sort slots. Subslots hold
-- the plugin controls that extend the adjacent native PC setting.
local PC_ROWS = {
    {id = 'ufr_pc_target_resolution', dropdown = true,  order = 111},
    {id = 'ufr_pc_frame_rate',        dropdown = true,  order = 1000},
    {id = 'ufr_pc_background_limit',  dropdown = false, order = 1001},
    {id = 'ufr_pc_render_scale',      dropdown = true,  order = 1010},
    {id = 'ufr_pc_shadow_resolution', dropdown = true,  order = 1041},
    {id = 'ufr_pc_self_shadow',       dropdown = false, order = 1042},
    {id = 'ufr_pc_gtao',              dropdown = false, order = 1090},
    {id = 'ufr_pc_scene_lod',         dropdown = true,  order = 1101},
    {id = 'ufr_pc_actor_lod0',        dropdown = true,  order = 1102},
    {id = 'ufr_pc_scene_features',    dropdown = true,  order = 1111},
    {id = 'ufr_pc_vegetation_density',dropdown = true,  order = 1120},
    {id = 'ufr_pc_ray_tracing',       dropdown = false, order = 1150},
    {id = 'ufr_pc_sharpen',           dropdown = true,  order = 1190},
    {id = 'ufr_pc_contact_shadow',    dropdown = false, order = 1230},
    {id = 'ufr_pc_keyboard_bindings', dropdown = false, order = 1300},
    {id = 'ufr_pc_native_settings',   dropdown = false, order = 1310},
}
local VIDEO_ORDER = {
    video_quality_main = 100,
    video_full_screen = 110,
    video_notch_padding = 120,
    video_quality_effect = 1020,
    teammate_skill_effect_strength = 1021,
    teammate_skill_effect_opacity = 1022,
    video_quality_vsync_v2 = 1030,
    video_quality_shadowmap = 1040,
    video_texture_quality = 1050,
    video_quality_volumetricfog = 1060,
    video_quality_volumetriccloud = 1070,
    video_quality_anisoLevel = 1080,
    video_quality_scene_detail = 1100,
    video_quality_environment_renderfeature = 1110,
    video_quality_chromatic_aberration = 1130,
    video_quality_screenspacereflection = 1140,
    [ID] = 1160,
    [FG_ID] = 1200,
}
for _, spec in ipairs(PC_ROWS) do VIDEO_ORDER[spec.id] = spec.order end
local controllers = setmetatable({}, {__mode = 'k'})
local wrappedInitializers = setmetatable({}, {__mode = 'k'})
local wrappedRefreshTargets = setmetatable({}, {__mode = 'k'})
local wrappedRefreshFns = setmetatable({}, {__mode = 'k'})
local inRefreshSync = setmetatable({}, {__mode = 'k'})
local displayModeBindings = setmetatable({}, {__mode = 'k'})
local dropdownOrigRect = setmetatable({}, {__mode = 'k'})
local protoScanned = false
local choiceRevision = 0
local dropdownBoundCount = 0
local dropdownSortOps = 0
local dropdownFlipUps = 0
local dropdownClamps = 0
local dropdownSelFixes = 0
local hiddenNativeCount = 0
local dropdownLastMiss = ''
local dropdownLastGeo = ''
local activeDropdown = nil

local DUPLICATE_NATIVE_IDS = {
    video_resolution = true,
    video_frame_rate = true,
    video_frame_rate_mobile = true,
    video_rendering_scale_mobile = true,
    video_rendering_scale_pc = true,
    video_quality_upscaler = true,
    video_quality_framegen = true,
    video_quality_dlss_mode = true,
    video_quality_dlssg_mode = true,
    video_quality_fsr3_mode = true,
    video_quality_reflex = true,
    video_quality_framegen_mobile = true,
    video_quality_qnss_framegen = true,
    video_quality_qnss_upscaler = true,
    video_quality_ao = true,
    video_quality_contactshadow = true,
    video_quality_grass_sparsity = true,
    video_quality_sharpness = true,
    video_quality_ray_tracing = true,
}

local function isIndexable(v)
    local t = type(v)
    return t == 'table' or t == 'userdata'
end

local function safeStr(v)
    if type(tostring) == 'function' then return tostring(v) end
    if v == nil then return 'nil' end
    local t = type(v)
    if t == 'boolean' then return v and 'true' or 'false' end
    if t == 'string' or t == 'number' then return '' .. v end
    return t
end

local function safeGet(obj, key)
    if not isIndexable(obj) then return nil end
    if type(pcall) == 'function' then
        local ok, val = pcall(function() return obj[key] end)
        if ok then return val end
        return nil
    end
    return obj[key]
end

local function safeSet(obj, key, val)
    if not isIndexable(obj) then return false end
    if type(pcall) == 'function' then
        local ok = pcall(function() obj[key] = val end)
        return ok
    end
    obj[key] = val
    return true
end

local function isPanelShown(panelId, ctrl)
    if UIManager and type(safeGet(UIManager, 'IsShow')) == 'function' then
        if type(pcall) == 'function' then
            local ok, res = pcall(UIManager.IsShow, UIManager, panelId)
            if ok and res then return true end
        elseif UIManager:IsShow(panelId) then
            return true
        end
    end
    if isIndexable(ctrl) and type(safeGet(ctrl, 'IsShow')) == 'function' then
        if type(pcall) == 'function' then
            local ok, res = pcall(ctrl.IsShow, ctrl)
            if ok and res then return true end
        elseif ctrl:IsShow() then
            return true
        end
    end
    return false
end

local function syncRow(list, lookup, row, existing)
    if not existing then
        table.insert(list, row)
        lookup[row.settingId] = row
        return true
    end
    local changed = false
    if existing.settingText ~= row.settingText then
        existing.settingText = row.settingText
        changed = true
    end
    if existing.settingItemType ~= row.settingItemType then
        existing.settingItemType = row.settingItemType
        changed = true
    end
    if lookup[row.settingId] ~= existing then
        lookup[row.settingId] = existing
        changed = true
    end
    return changed
end

local function applyVideoOrder(list)
    local entries, previousRank = {}, nil
    local reorder = false
    for i, item in ipairs(list) do
        local rank = VIDEO_ORDER[safeGet(item, 'settingId')] or safeGet(item, 'settingSortOrder')
        if type(rank) ~= 'number' then rank = math.huge end
        entries[i] = {item = item, rank = rank, index = i}
        if previousRank and rank < previousRank then reorder = true end
        previousRank = rank
    end
    if not reorder then return false end
    table.sort(entries, function(a, b)
        if a.rank == b.rank then return a.index < b.index end
        return a.rank < b.rank
    end)
    for i, entry in ipairs(entries) do list[i] = entry.item end
    return true
end

local function resolveLabel(id, forDropdown)
    if type(__UFRPCLabel) == 'function' then
        local text = __UFRPCLabel(id, forDropdown == true)
        if type(text) == 'string' and #text > 0 then return text end
    end
    if id == ID then return __UFRPCText('superResolution') end
    if id == FG_ID then return __UFRPCText('frameGeneration') end
    error('Missing PC setting label for ' .. id)
end

local function isPCBridgeAvailable()
    return type(__UFRPCGet) == 'function' and type(__UFRPCSet) == 'function' and type(__UFRPCLabel) == 'function'
end

local function isPCDropdownBridgeAvailable()
    return type(__UFRPCGetIndex) == 'function' and type(__UFRPCSelect) == 'function' and
        type(__UFRPCGetOptions) == 'function'
end

local function isMacFSBridgeAvailable()
    return type(__UFRMacFSGet) == 'function' and type(__UFRMacFSSet) == 'function'
end

local function findPCRowSpec(settingId)
    for _, spec in ipairs(PC_ROWS) do
        if spec.id == settingId then return spec end
    end
    return nil
end

local function isDropdownRowId(settingId)
    if settingId == ID then return true end
    local spec = findPCRowSpec(settingId)
    return spec ~= nil and spec.dropdown == true
end

local function resolveNativeDropdown(cell)
    local ctl = safeGet(cell, 'itemControl')
    if not isIndexable(ctl) then return nil, 'no-itemControl' end
    local candidates = {
        safeGet(ctl, 'dropdown'),
        safeGet(ctl, 'dropDown'),
        safeGet(ctl, 'commonDropdown'),
        safeGet(ctl, 'uiDropdown'),
    }
    for _, raw in ipairs(candidates) do
        if isIndexable(raw) then
            local view = safeGet(raw, 'view')
            local inner = isIndexable(view) and (safeGet(view, 'dropdown') or safeGet(view, 'dropDown')) or nil
            local dd = inner or raw
            if isIndexable(dd) and type(safeGet(dd, 'Init')) == 'function' and
                type(safeGet(dd, 'Refresh')) == 'function' then
                return dd, 'ok'
            end
        end
    end
    if type(pairs) == 'function' and type(ctl) == 'table' then
        for _, v in pairs(ctl) do
            if isIndexable(v) then
                local view = safeGet(v, 'view')
                local inner = isIndexable(view) and (safeGet(view, 'dropdown') or safeGet(view, 'dropDown')) or nil
                local dd = inner or v
                if isIndexable(dd) and type(safeGet(dd, 'Init')) == 'function' and
                    type(safeGet(dd, 'Refresh')) == 'function' then
                    return dd, 'ok-scan'
                end
            end
        end
    end
    return nil, 'no-dropdown-widget'
end

local function optionsSignature(opts)
    if type(opts) ~= 'table' then return '' end
    local acc = ''
    for i = 1, #opts do
        acc = acc .. safeStr(opts[i]) .. '|'
    end
    return acc
end

local function findDropdownListRect(dd)
    local direct = safeGet(dd, '_listContainer')
    if isIndexable(direct) and safeGet(direct, 'pivot') ~= nil then return direct end
    local go = safeGet(dd, 'gameObject')
    local selfTr = safeGet(dd, 'transform')
    if not isIndexable(go) or not CS or type(typeof) ~= 'function' or not CS.UnityEngine then return nil end
    local cgCls = CS.UnityEngine.CanvasGroup
    if cgCls and type(safeGet(go, 'GetComponentsInChildren')) == 'function' then
        local cgs = go:GetComponentsInChildren(typeof(cgCls), true)
        if isIndexable(cgs) then
            local len = safeGet(cgs, 'Length') or 0
            for i = 0, len - 1 do
                local cg = cgs[i]
                local tr = cg and safeGet(cg, 'transform')
                if isIndexable(tr) and tr ~= selfTr and safeGet(tr, 'pivot') ~= nil then
                    return tr
                end
            end
        end
    end
    local uiNS = CS.UnityEngine.UI
    if uiNS and uiNS.ScrollRect and type(safeGet(go, 'GetComponentInChildren')) == 'function' then
        local sr = go:GetComponentInChildren(typeof(uiNS.ScrollRect), true)
        local tr = sr and safeGet(sr, 'transform')
        if isIndexable(tr) and tr ~= selfTr and safeGet(tr, 'pivot') ~= nil then
            return tr
        end
    end
    return nil
end

local function findDropdownLayoutGroup(listRT)
    if not isIndexable(listRT) or not CS or type(typeof) ~= 'function' or not CS.UnityEngine or not CS.UnityEngine.UI then
        return nil
    end
    local lgCls = CS.UnityEngine.UI.LayoutGroup
    local go = safeGet(listRT, 'gameObject')
    if not lgCls or not isIndexable(go) or type(safeGet(go, 'GetComponentInChildren')) ~= 'function' then
        return nil
    end
    return go:GetComponentInChildren(typeof(lgCls), true)
end

local function rebuildDropdownLayout(listRT, lg)
    if not CS or not CS.UnityEngine or not CS.UnityEngine.UI then return end
    local lr = CS.UnityEngine.UI.LayoutRebuilder
    if not lr or type(safeGet(lr, 'ForceRebuildLayoutImmediate')) ~= 'function' then return end
    if isIndexable(lg) then
        local lgTr = safeGet(lg, 'transform')
        if isIndexable(lgTr) then pcall(lr.ForceRebuildLayoutImmediate, lgTr) end
    end
    if isIndexable(listRT) then pcall(lr.ForceRebuildLayoutImmediate, listRT) end
end

local function collectDropdownInsets(listRT)
    local insets = {}
    local seen = {}
    local function consider(rt)
        if not isIndexable(rt) or rt == listRT or seen[rt] then return end
        seen[rt] = true
        local mn = safeGet(rt, 'anchorMin')
        local mx = safeGet(rt, 'anchorMax')
        local oMin = safeGet(rt, 'offsetMin')
        local oMax = safeGet(rt, 'offsetMax')
        if mn and mx and oMin and oMax and mn.y < 0.01 and mx.y > 0.99 then
            local topInset = -oMax.y
            local botInset = oMin.y
            if math.abs(topInset - botInset) > 4 then
                insets[#insets + 1] = {
                    rt = rt,
                    minX = oMin.x, minY = oMin.y,
                    maxX = oMax.x, maxY = oMax.y,
                }
            end
        end
    end
    local count = safeGet(listRT, 'childCount') or 0
    if count > 0 and type(safeGet(listRT, 'GetChild')) == 'function' then
        for i = 0, math.min(count, 16) - 1 do
            consider(listRT:GetChild(i))
        end
    end
    local go = safeGet(listRT, 'gameObject')
    if isIndexable(go) and CS and type(typeof) == 'function' and CS.UnityEngine and
        CS.UnityEngine.UI and CS.UnityEngine.UI.ScrollRect and
        type(safeGet(go, 'GetComponentInChildren')) == 'function' then
        local sr = go:GetComponentInChildren(typeof(CS.UnityEngine.UI.ScrollRect), true)
        if isIndexable(sr) then
            consider(safeGet(sr, 'transform'))
            consider(safeGet(sr, 'viewport'))
        end
    end
    return insets
end

local function findDropdownScrollRect(dd, listRT)
    local direct = safeGet(dd, 'm_listScrollRect')
    if isIndexable(direct) then return direct end
    local go = isIndexable(listRT) and safeGet(listRT, 'gameObject') or nil
    if isIndexable(go) and CS and type(typeof) == 'function' and CS.UnityEngine and
        CS.UnityEngine.UI and CS.UnityEngine.UI.ScrollRect and
        type(safeGet(go, 'GetComponentInChildren')) == 'function' then
        return go:GetComponentInChildren(typeof(CS.UnityEngine.UI.ScrollRect), true)
    end
    return nil
end

local function restoreDropdownListRect(dd, listRT)
    if not isIndexable(listRT) then return end
    local orig = dropdownOrigRect[listRT]
    if not orig or not CS or not CS.UnityEngine or not CS.UnityEngine.Vector2 then return end
    local v2 = CS.UnityEngine.Vector2
    listRT.pivot = v2(orig.pivotX, orig.pivotY)
    listRT.anchorMin = v2(orig.minX, orig.minY)
    listRT.anchorMax = v2(orig.maxX, orig.maxY)
    listRT.anchoredPosition = v2(orig.posX, orig.posY)
    if orig.sizeModified and orig.restoreSizeX ~= nil and orig.restoreSizeY ~= nil then
        safeSet(listRT, 'sizeDelta', v2(orig.restoreSizeX, orig.restoreSizeY))
        orig.sizeModified = false
    end
    if orig.maxHModified and orig.maxH ~= nil and isIndexable(dd) then
        safeSet(dd, '_listContainerMaxHeight', orig.maxH)
        orig.maxHModified = false
    end
    local lg = findDropdownLayoutGroup(listRT)
    if orig.padTop ~= nil and orig.padBottom ~= nil then
        local pad = lg and safeGet(lg, 'padding') or nil
        if isIndexable(pad) then
            pad.top = orig.padTop
            pad.bottom = orig.padBottom
        end
    end
    if orig.insets then
        for _, it in ipairs(orig.insets) do
            it.rt.offsetMin = v2(it.minX, it.minY)
            it.rt.offsetMax = v2(it.maxX, it.maxY)
        end
    end
    rebuildDropdownLayout(listRT, lg)
end

local function applyDropdownHeight(dd, listRT, sr, targetH)
    if not isIndexable(listRT) or type(targetH) ~= 'number' or targetH < 120 then return false end
    if not CS or not CS.UnityEngine or not CS.UnityEngine.Vector2 then return false end
    local orig = dropdownOrigRect[listRT]
    local changed = false
    if isIndexable(dd) then
        local curMax = safeGet(dd, '_listContainerMaxHeight')
        if type(curMax) == 'number' and curMax > 0 and math.abs(curMax - targetH) > 2 then
            if orig and orig.maxH == nil then orig.maxH = curMax end
            if safeSet(dd, '_listContainerMaxHeight', targetH) then
                if orig then orig.maxHModified = true end
                changed = true
            end
        end
    end
    local sd = safeGet(listRT, 'sizeDelta')
    local sdX = sd and safeGet(sd, 'x') or nil
    local sdY = sd and safeGet(sd, 'y') or nil
    if type(sdX) == 'number' and type(sdY) == 'number' and math.abs(sdY - targetH) > 2 then
        if orig and not orig.sizeModified then
            orig.restoreSizeX = sdX
            orig.restoreSizeY = sdY
        end
        if safeSet(listRT, 'sizeDelta', CS.UnityEngine.Vector2(sdX, targetH)) then
            if orig then orig.sizeModified = true end
            changed = true
        end
    end
    if isIndexable(sr) then
        safeSet(sr, 'vertical', true)
        safeSet(sr, 'enabled', true)
    end
    return changed
end

local function updateDropdownDirection(dd, parentCanvas, active, settingId, optCountOverride)
    local listRT = findDropdownListRect(dd)
    if not isIndexable(listRT) then return end
    if not CS or not CS.UnityEngine or not CS.UnityEngine.Vector2 then return end
    local orig = dropdownOrigRect[listRT]
    if not orig then
        local pv = safeGet(listRT, 'pivot')
        local mn = safeGet(listRT, 'anchorMin')
        local mx = safeGet(listRT, 'anchorMax')
        local ap = safeGet(listRT, 'anchoredPosition')
        if not pv or not mn or not mx or not ap then return end
        local maxH = safeGet(dd, '_listContainerMaxHeight')
        local lg = findDropdownLayoutGroup(listRT)
        local pad = lg and safeGet(lg, 'padding') or nil
        orig = {
            pivotX = pv.x, pivotY = pv.y,
            minX = mn.x, minY = mn.y,
            maxX = mx.x, maxY = mx.y,
            posX = ap.x, posY = ap.y,
            maxH = type(maxH) == 'number' and maxH > 0 and maxH or nil,
            sizeModified = false,
            maxHModified = false,
            padTop = pad and safeGet(pad, 'top') or nil,
            padBottom = pad and safeGet(pad, 'bottom') or nil,
            insets = collectDropdownInsets(listRT),
        }
        dropdownOrigRect[listRT] = orig
    end
    if not active then
        if activeDropdown and activeDropdown.dd == dd then activeDropdown = nil end
        restoreDropdownListRect(dd, listRT)
        return
    end
    local tr = safeGet(dd, 'transform')
    local wp = tr and safeGet(tr, 'position') or nil
    local cam = parentCanvas and safeGet(parentCanvas, 'worldCamera') or nil
    local scaleFactor = parentCanvas and safeGet(parentCanvas, 'scaleFactor') or 1.0
    if type(scaleFactor) ~= 'number' or scaleFactor <= 0.01 then scaleFactor = 1.0 end
    local rtu = CS.UnityEngine.RectTransformUtility
    local sp = (wp and rtu and type(safeGet(rtu, 'WorldToScreenPoint')) == 'function')
        and rtu.WorldToScreenPoint(cam, wp) or nil
    local screenH = CS.UnityEngine.Screen and safeGet(CS.UnityEngine.Screen, 'height') or 0
    local listRect = safeGet(listRT, 'rect')
    local listH = (listRect and safeGet(listRect, 'height')) or 0
    local sr = findDropdownScrollRect(dd, listRT)
    local contentRT = isIndexable(sr) and safeGet(sr, 'content') or nil
    local contentRect = isIndexable(contentRT) and safeGet(contentRT, 'rect') or nil
    local contentH = (contentRect and safeGet(contentRect, 'height')) or 0
    local optCount = optCountOverride or safeGet(dd, 'optionCount') or 0
    if type(optCount) ~= 'number' then optCount = 0 end
    local estItemsH = optCount > 0 and (optCount * 58 + 24) or 0
    local allItemsCanvasH = math.max(listH, contentH > 0 and (contentH + 20) or 0, estItemsH)
    if allItemsCanvasH < 120 then allItemsCanvasH = 260 end

    local openUp = false
    local availCanvasH = nil
    if sp ~= nil and screenH > 0 then
        local marginPx = math.max(36, screenH * 0.05)
        local spaceBelowPx = math.max(0, sp.y - marginPx)
        local spaceAbovePx = math.max(0, screenH - sp.y - marginPx)
        local needScreenPx = allItemsCanvasH * scaleFactor
        if spaceBelowPx >= needScreenPx and sp.y >= screenH * 0.44 then
            openUp = false
        elseif spaceAbovePx >= needScreenPx then
            openUp = true
        else
            openUp = spaceAbovePx > spaceBelowPx
        end
        local chosenSpacePx = openUp and spaceAbovePx or spaceBelowPx
        availCanvasH = math.max(180, math.floor(chosenSpacePx / scaleFactor))
    end

    local v2 = CS.UnityEngine.Vector2
    local lg = findDropdownLayoutGroup(listRT)
    if openUp then
        listRT.pivot = v2(orig.pivotX, 1 - orig.pivotY)
        listRT.anchorMin = v2(orig.minX, 1 - orig.minY)
        listRT.anchorMax = v2(orig.maxX, 1 - orig.maxY)
        listRT.anchoredPosition = v2(orig.posX, -orig.posY)
        if orig.padTop ~= nil and orig.padBottom ~= nil then
            local pad = lg and safeGet(lg, 'padding') or nil
            if isIndexable(pad) then
                pad.top = orig.padBottom
                pad.bottom = orig.padTop
            end
        end
        if orig.insets then
            for _, it in ipairs(orig.insets) do
                it.rt.offsetMin = v2(it.minX, -it.maxY)
                it.rt.offsetMax = v2(it.maxX, -it.minY)
            end
        end
        dropdownFlipUps = dropdownFlipUps + 1
    else
        restoreDropdownListRect(dd, listRT)
    end

    local targetH = availCanvasH and math.min(allItemsCanvasH, availCanvasH) or nil
    if targetH and (optCount > 5 or listH > targetH + 2) then
        if applyDropdownHeight(dd, listRT, sr, targetH) then
            dropdownClamps = dropdownClamps + 1
        end
        activeDropdown = {
            dd = dd,
            listRT = listRT,
            sr = sr,
            lg = lg,
            availCanvasH = availCanvasH,
            optCount = optCount,
            targetH = targetH,
            settingId = settingId,
        }
    else
        activeDropdown = nil
    end

    local sdNow = safeGet(listRT, 'sizeDelta')
    local ddSel = safeGet(dd, 'selectedIndex')
    local wantIdx = (settingId and isPCDropdownBridgeAvailable()) and __UFRPCGetIndex(settingId) or -1
    dropdownLastGeo = safeStr(settingId) .. ':n=' .. safeStr(optCount) ..
        ':want=' .. safeStr(wantIdx) .. ':ddSel=' .. safeStr(ddSel) ..
        ':lh=' .. safeStr(math.floor(listH)) .. ':ch=' .. safeStr(math.floor(contentH)) ..
        ':sdY=' .. safeStr(sdNow and math.floor(safeGet(sdNow, 'y') or 0) or -1) ..
        ':tgt=' .. safeStr(targetH and math.floor(targetH) or -1) ..
        ':av=' .. safeStr(availCanvasH or -1) ..
        ':sf=' .. safeStr(math.floor(scaleFactor * 100)) ..
        ':spY=' .. safeStr(sp and math.floor(sp.y) or -1) ..
        ':up=' .. (openUp and '1' or '0')

    rebuildDropdownLayout(listRT, lg)
    if type(safeGet(dd, 'ScrollToSelected')) == 'function' then
        if type(pcall) == 'function' then pcall(dd.ScrollToSelected, dd) else dd:ScrollToSelected() end
    end
end

local function maintainActiveDropdownHeight()
    local ad = activeDropdown
    if not ad then return end
    if safeGet(ad.dd, 'isListActive') ~= true then
        activeDropdown = nil
        return
    end
    local contentRT = isIndexable(ad.sr) and safeGet(ad.sr, 'content') or nil
    local contentRect = isIndexable(contentRT) and safeGet(contentRT, 'rect') or nil
    local contentH = (contentRect and safeGet(contentRect, 'height')) or 0
    local wantH = ad.targetH
    if contentH > 40 and ad.availCanvasH then
        wantH = math.min(contentH + 20, ad.availCanvasH)
        ad.targetH = wantH
    end
    if wantH and applyDropdownHeight(ad.dd, ad.listRT, ad.sr, wantH) then
        rebuildDropdownLayout(ad.listRT, ad.lg)
    end
end

local function applyDropdownSort(dd, active, settingId, optCount)
    if not isIndexable(dd) then return end
    local go = safeGet(dd, 'gameObject')
    if not isIndexable(go) then return end
    if not CS or type(typeof) ~= 'function' or not CS.UnityEngine or not CS.UnityEngine.Canvas then return end
    local canvasType = typeof(CS.UnityEngine.Canvas)
    local cv = go:GetComponent(canvasType)
    if active then
        local tr = safeGet(dd, 'transform')
        local parentTr = tr and safeGet(tr, 'parent')
        local parentGo = parentTr and safeGet(parentTr, 'gameObject')
        local parentCanvas = parentGo and parentGo:GetComponentInParent(canvasType) or nil
        local baseOrder = parentCanvas and safeGet(parentCanvas, 'sortingOrder') or 0
        local baseLayerID = parentCanvas and safeGet(parentCanvas, 'sortingLayerID') or nil
        if not cv then cv = go:AddComponent(canvasType) end
        if cv then
            cv.overrideSorting = true
            if baseLayerID ~= nil then cv.sortingLayerID = baseLayerID end
            cv.sortingOrder = baseOrder + 50
        end
        local uiNS = CS.UnityEngine.UI
        if uiNS and uiNS.GraphicRaycaster then
            local rayType = typeof(uiNS.GraphicRaycaster)
            if not go:GetComponent(rayType) then
                go:AddComponent(rayType)
            end
        end
        updateDropdownDirection(dd, parentCanvas, true, settingId, optCount)
        dropdownSortOps = dropdownSortOps + 1
    else
        updateDropdownDirection(dd, nil, false, settingId, optCount)
        if cv then
            cv.overrideSorting = false
        end
    end
end

local syncVideoController

local function wrapRefreshTarget(target)
    if not isIndexable(target) or wrappedRefreshTargets[target] then return end
    local orig = safeGet(target, '_RefreshCurrentSettingTab')
    if type(orig) ~= 'function' or wrappedRefreshFns[orig] then return end
    local wrapped = function(self, ...)
        if isIndexable(self) and not inRefreshSync[self] and type(syncVideoController) == 'function' then
            inRefreshSync[self] = true
            if type(pcall) == 'function' then
                pcall(syncVideoController, self, nil)
            else
                syncVideoController(self, nil)
            end
            inRefreshSync[self] = false
        end
        local r1, r2 = orig(self, ...)
        local st = isIndexable(self) and controllers[self] or nil
        if st and st.videoIndex ~= nil and safeGet(self, 'm_tabIndex') == st.videoIndex then
            st.refresh = false
            st.lastRefreshRevision = choiceRevision
        end
        return r1, r2
    end
    if safeSet(target, '_RefreshCurrentSettingTab', wrapped) then
        wrappedRefreshTargets[target] = true
        wrappedRefreshFns[wrapped] = true
    end
end

local function hookGameSettingPrototypes(ctrl)
    if isIndexable(ctrl) then
        wrapRefreshTarget(ctrl)
        if type(getmetatable) == 'function' then
            local mt = getmetatable(ctrl)
            local idx = isIndexable(mt) and safeGet(mt, '__index') or nil
            if isIndexable(idx) then wrapRefreshTarget(idx) end
        end
    end
    if not protoScanned and type(package) == 'table' and isIndexable(package.loaded) and type(pairs) == 'function' then
        for _, mod in pairs(package.loaded) do
            if isIndexable(mod) and
                type(safeGet(mod, '_RefreshCurrentSettingTab')) == 'function' and
                type(safeGet(mod, '_InitSettingItemControlToggle')) == 'function' then
                wrapRefreshTarget(mod)
                protoScanned = true
            end
        end
    end
end

syncVideoController = function(ctrl, panelId)
    local tabDataList = safeGet(ctrl, 'm_tabDataList')
    local itemDataList = safeGet(ctrl, 'm_itemDataList')
    local itemDataMap = safeGet(ctrl, 'm_itemDataMap')
    local itemControlConfigs = safeGet(ctrl, 'm_itemControlConfigs')
    if not isIndexable(tabDataList) or not isIndexable(itemDataList) or
        not isIndexable(itemDataMap) or not isIndexable(itemControlConfigs) then
        local diag = 'panelId=' .. safeStr(panelId) .. ' ctrlType=' .. type(ctrl) ..
            ' tabs=' .. type(tabDataList) .. ' items=' .. type(itemDataList) ..
            ' map=' .. type(itemDataMap) .. ' cfg=' .. type(itemControlConfigs)
        return 'waiting-data', diag
    end
    local videoIndex
    for i, tab in ipairs(tabDataList) do
        if isIndexable(tab) and safeGet(tab, 'tabId') == GameSettingConst.TAB_ID_VIDEO then videoIndex = i; break end
    end
    if not videoIndex then
        return 'no-video-tab', 'panelId=' .. safeStr(panelId) .. ' tabCount=' .. safeStr(#tabDataList)
    end
    local list = itemDataList[videoIndex]
    if not isIndexable(list) then
        return 'waiting-video-list', 'panelId=' .. safeStr(panelId) .. ' listType=' .. type(list)
    end
    local language = __UFRPCSyncLanguage()
    local state = controllers[ctrl]
    if state and state.language ~= language then
        state.language = language
        state.refresh = true
    end
    local toggleType = state and state.toggleType
    local dropdownType = state and state.dropdownType
    if not toggleType then
        local init = safeGet(ctrl, '_InitSettingItemControlToggle')
        local env = type(getfenv) == 'function' and type(init) == 'function' and getfenv(init)
        local enums = env and env.GEnums or GEnums
        local sit = enums and enums.SettingItemType
        toggleType = sit and sit.Toggle
        dropdownType = sit and sit.Dropdown
        if not toggleType then return 'missing-toggle-template', 'no-toggle-enum' end
    end
    local config = itemControlConfigs[toggleType]
    if not isIndexable(config) or type(safeGet(config, 'initializer')) ~= 'function' then
        return 'missing-toggle-template', 'cfgType=' .. type(config)
    end
    local ddConfig = dropdownType ~= nil and itemControlConfigs[dropdownType] or nil
    local hasDropdown = isPCDropdownBridgeAvailable() and isIndexable(ddConfig) and
        type(safeGet(ddConfig, 'initializer')) == 'function'
    local hasPC = isPCBridgeAvailable()
    local fxItemType = hasDropdown and dropdownType or toggleType
    if not state then
        state = {
            toggleType = toggleType,
            dropdownType = dropdownType,
            videoIndex = videoIndex,
            language = language,
            lastChoice = __UFRFXGet(),
            lastFGChoice = __UFRFGGet(),
            lastFXIndex = hasDropdown and __UFRPCGetIndex(ID) or nil,
            lastMacFS = isMacFSBridgeAvailable() and __UFRMacFSGet() or nil,
            pcChoices = {},
            pcIndices = {},
            pcOptSigs = {},
            pcLabels = {},
            refresh = false,
        }
        state.item = {
            settingId = ID, settingTabId = GameSettingConst.TAB_ID_VIDEO,
            settingItemType = fxItemType, settingSortOrder = VIDEO_ORDER[ID],
            settingText = resolveLabel(ID, hasDropdown),
            settingGroupTitle = '', settingRedDot = '',
        }
        state.fgItem = {
            settingId = FG_ID, settingTabId = GameSettingConst.TAB_ID_VIDEO,
            settingItemType = toggleType, settingSortOrder = VIDEO_ORDER[FG_ID],
            settingText = resolveLabel(FG_ID, false),
            settingGroupTitle = '', settingRedDot = '',
        }
        state.lastFXLabel = state.item.settingText
        state.lastFGLabel = state.fgItem.settingText
        state.pcItems = {}
        if hasPC then
            for _, spec in ipairs(PC_ROWS) do
                local useDD = hasDropdown and spec.dropdown
                local lbl = resolveLabel(spec.id, useDD)
                state.pcLabels[spec.id] = lbl
                state.pcChoices[spec.id] = __UFRPCGet(spec.id)
                if useDD then
                    state.pcIndices[spec.id] = __UFRPCGetIndex(spec.id)
                    state.pcOptSigs[spec.id] = optionsSignature(__UFRPCGetOptions(spec.id))
                end
                state.pcItems[spec.id] = {
                    settingId = spec.id, settingTabId = GameSettingConst.TAB_ID_VIDEO,
                    settingItemType = useDD and dropdownType or toggleType, settingSortOrder = spec.order,
                    settingText = lbl, settingGroupTitle = '', settingRedDot = '',
                }
            end
        end
        controllers[ctrl] = state
    else
        state.videoIndex = videoIndex
    end

    if not wrappedInitializers[config.initializer] then
        local original = config.initializer
        local function initialize(cell)
            local previousDisplayBinding = displayModeBindings[cell]
            if previousDisplayBinding then
                previousDisplayBinding.active = false
                displayModeBindings[cell] = nil
            end
            local itemData = safeGet(cell, 'itemData')
            local settingId = itemData and safeGet(itemData, 'settingId')
            if settingId == 'video_full_screen' and isMacFSBridgeAvailable() then
                local ctl = safeGet(cell, 'itemControl')
                local toggle = ctl and safeGet(ctl, 'toggle')
                local view = toggle and safeGet(toggle, 'view')
                local nativeToggle = view and safeGet(view, 'toggle')
                if not nativeToggle or type(safeGet(toggle, 'InitCommonToggle')) ~= 'function' then
                    return
                end
                safeSet(nativeToggle, 'checkIsValueValid', nil)
                local binding = {active = false}
                displayModeBindings[cell] = binding
                toggle:InitCommonToggle(function(on)
                    if not binding.active or on == __UFRMacFSGet() then return end
                    __UFRMacFSSet(on)
                    choiceRevision = choiceRevision + 1
                end, __UFRMacFSGet(), true, {__UFRPCText('fullscreen'), __UFRPCText('windowed')})
                binding.active = true
                return
            end
            local pcSpec = isPCBridgeAvailable() and findPCRowSpec(settingId) or nil
            if settingId ~= ID and settingId ~= FG_ID and not pcSpec then return original(cell) end
            local ctl = safeGet(cell, 'itemControl')
            local toggle = ctl and safeGet(ctl, 'toggle')
            local view = toggle and safeGet(toggle, 'view')
            local nativeToggle = view and safeGet(view, 'toggle')
            if not nativeToggle or type(safeGet(toggle, 'InitCommonToggle')) ~= 'function' then
                choiceRevision = choiceRevision + 1
                return
            end
            safeSet(nativeToggle, 'checkIsValueValid', nil)
            if settingId == ID or settingId == FG_ID then
                local getChoice = settingId == ID and __UFRFXGet or __UFRFGGet
                local setChoice = settingId == ID and __UFRFXSet or __UFRFGSet
                toggle:InitCommonToggle(function(on)
                    setChoice(on)
                    choiceRevision = choiceRevision + 1
                end, getChoice(), true, {__UFRPCText('on'), __UFRPCText('off')})
            elseif pcSpec.dropdown then
                toggle:InitCommonToggle(function(on)
                    if not on then
                        __UFRPCSet(settingId, false, true)
                        choiceRevision = choiceRevision + 1
                    end
                end, true, true, {__UFRPCText('current'), __UFRPCText('next')})
            else
                toggle:InitCommonToggle(function(on)
                    __UFRPCSet(settingId, on, false)
                    choiceRevision = choiceRevision + 1
                end, __UFRPCGet(settingId), true, {__UFRPCText('on'), __UFRPCText('off')})
            end
        end
        config.initializer = initialize
        wrappedInitializers[initialize] = true
        state.refresh = true
    end

    if hasDropdown and not wrappedInitializers[ddConfig.initializer] then
        local originalDD = ddConfig.initializer
        local function initializeDropdown(cell)
            local itemData = safeGet(cell, 'itemData')
            local settingId = itemData and safeGet(itemData, 'settingId')
            if not isDropdownRowId(settingId) then return originalDD(cell) end
            local dd, reason = resolveNativeDropdown(cell)
            if not dd then
                dropdownLastMiss = safeStr(settingId) .. ':' .. safeStr(reason)
                choiceRevision = choiceRevision + 1
                return
            end
            local options = __UFRPCGetOptions(settingId)
            if type(options) ~= 'table' or #options == 0 then
                dropdownLastMiss = safeStr(settingId) .. ':empty-opts'
                choiceRevision = choiceRevision + 1
                return
            end
            local selectedIdx = __UFRPCGetIndex(settingId)
            if type(selectedIdx) ~= 'number' or selectedIdx < 0 or selectedIdx >= #options then
                selectedIdx = 0
            end
            local okInit, initErr = true, nil
            local function bindDropdown()
                safeSet(dd, 'onValidateSelectCell', nil)
                for _, evKey in ipairs({'onUpdateCell', 'onSelectCell', 'onUpdateCaption', 'onToggleOptList'}) do
                    local ev = safeGet(dd, evKey)
                    if isIndexable(ev) and type(safeGet(ev, 'RemoveAllListeners')) == 'function' then
                        ev:RemoveAllListeners()
                    end
                end
                applyDropdownSort(dd, false, settingId, #options)
                local evToggle = safeGet(dd, 'onToggleOptList')
                if isIndexable(evToggle) and type(safeGet(evToggle, 'AddListener')) == 'function' then
                    evToggle:AddListener(function(active)
                        local isOpen = active == true
                        if isOpen then
                            local wantIdx = __UFRPCGetIndex(settingId)
                            local curSel = safeGet(dd, 'selectedIndex')
                            if type(wantIdx) == 'number' and wantIdx >= 0 and wantIdx < #options and curSel ~= wantIdx then
                                dropdownSelFixes = dropdownSelFixes + 1
                                if type(pcall) == 'function' then
                                    pcall(dd.Refresh, dd, #options, wantIdx, false)
                                else
                                    dd:Refresh(#options, wantIdx, false)
                                end
                                local capFix = safeGet(dd, 'captionText')
                                if isIndexable(capFix) then safeSet(capFix, 'text', options[wantIdx + 1] or '') end
                            end
                        end
                        if type(pcall) == 'function' then
                            pcall(applyDropdownSort, dd, isOpen, settingId, #options)
                        else
                            applyDropdownSort(dd, isOpen, settingId, #options)
                        end
                    end)
                end
                -- NOTE: Beyond.UI.UIDropdown.Init's 3rd parameter (onUpdateCaption) is optional
                -- and NOT registered in XLua CSharpCallLua; pass only the 2 AOT-bridged callbacks.
                dd:Init(
                    function(csIndex, option, isSelected)
                        local text = options[csIndex + 1] or ''
                        if isIndexable(option) then
                            if type(safeGet(option, 'SetText')) == 'function' then
                                option:SetText(text)
                            else
                                local lbl = safeGet(option, 'label')
                                if isIndexable(lbl) then safeSet(lbl, 'text', text) end
                            end
                            local selNode = safeGet(option, 'selectedNode')
                            if isIndexable(selNode) and type(safeGet(selNode, 'SetActive')) == 'function' then
                                selNode:SetActive(isSelected == true)
                            end
                            local notSelNode = safeGet(option, 'notSelectedNode')
                            if isIndexable(notSelNode) and type(safeGet(notSelNode, 'SetActive')) == 'function' then
                                notSelNode:SetActive(isSelected ~= true)
                            end
                        end
                    end,
                    function(csIndex)
                        if type(csIndex) == 'number' and csIndex >= 0 and csIndex < #options then
                            local saved = __UFRPCSelect(settingId, csIndex)
                            if saved then
                                local capNow = safeGet(dd, 'captionText')
                                if isIndexable(capNow) then safeSet(capNow, 'text', options[csIndex + 1] or '') end
                                choiceRevision = choiceRevision + 1
                            else
                                dropdownLastMiss = safeStr(settingId) .. ':select-rejected:' .. safeStr(csIndex)
                                local trueIdx = __UFRPCGetIndex(settingId)
                                if type(trueIdx) == 'number' and trueIdx >= 0 and trueIdx < #options then
                                    local capNow = safeGet(dd, 'captionText')
                                    if isIndexable(capNow) then safeSet(capNow, 'text', options[trueIdx + 1] or '') end
                                end
                            end
                        end
                    end
                )
                dd:Refresh(#options, selectedIdx, false)
                local cap = safeGet(dd, 'captionText')
                if isIndexable(cap) then safeSet(cap, 'text', options[selectedIdx + 1] or '') end
            end
            if type(pcall) == 'function' then
                okInit, initErr = pcall(bindDropdown)
            else
                bindDropdown()
            end
            if not okInit then
                dropdownLastMiss = safeStr(settingId) .. ':err:' .. safeStr(initErr)
                return
            end
            dropdownBoundCount = dropdownBoundCount + 1
        end
        ddConfig.initializer = initializeDropdown
        wrappedInitializers[initializeDropdown] = true
        state.refresh = true
    end

    local fxLabel = resolveLabel(ID, hasDropdown)
    local fgLabel = resolveLabel(FG_ID, false)
    state.item.settingItemType = fxItemType
    state.item.settingText = fxLabel
    state.fgItem.settingText = fgLabel
    if state.lastFXLabel ~= fxLabel then state.lastFXLabel = fxLabel; state.refresh = true end
    if state.lastFGLabel ~= fgLabel then state.lastFGLabel = fgLabel; state.refresh = true end

    -- Hide duplicate native iOS video rows that are superseded by our PC/Metal rows.
    if hasPC then
        local removedAny = false
        for i = #list, 1, -1 do
            local item = list[i]
            local sid = isIndexable(item) and safeGet(item, 'settingId') or nil
            local isUFR = type(sid) == 'string' and sid:sub(1, 4) == 'ufr_'
            local duplicate = DUPLICATE_NATIVE_IDS[sid]
            if not duplicate and not isUFR and not VIDEO_ORDER[sid] and isIndexable(item) then
                local title = safeGet(item, 'settingText')
                duplicate = type(title) == 'string' and __UFRPCIsNativeDuplicateTitle(title)
            end
            if duplicate then
                table.remove(list, i)
                if sid then itemDataMap[sid] = nil end
                hiddenNativeCount = hiddenNativeCount + 1
                removedAny = true
            end
        end
        if removedAny then state.refresh = true end
    end

    local existingById = {}
    for _, item in ipairs(list) do
        local sid = isIndexable(item) and safeGet(item, 'settingId') or nil
        if sid then existingById[sid] = item end
    end
    local vfsRow = existingById['video_full_screen']
    local vfsType = vfsRow and safeGet(vfsRow, 'settingItemType') or nil
    if vfsRow and isMacFSBridgeAvailable() then
        if vfsType ~= toggleType and safeSet(vfsRow, 'settingItemType', toggleType) then state.refresh = true end
        local title = __UFRPCText('displayMode')
        if safeGet(vfsRow, 'settingText') ~= title and safeSet(vfsRow, 'settingText', title) then
            state.refresh = true
        end
    end
    if syncRow(list, itemDataMap, state.item, existingById[ID]) then state.refresh = true end
    if syncRow(list, itemDataMap, state.fgItem, existingById[FG_ID]) then state.refresh = true end
    if hasDropdown then
        local fxIdx = __UFRPCGetIndex(ID)
        if state.lastFXIndex ~= fxIdx then state.lastFXIndex = fxIdx; state.refresh = true end
    end
    if hasPC then
        for _, spec in ipairs(PC_ROWS) do
            local useDD = hasDropdown and spec.dropdown
            local row = state.pcItems[spec.id]
            if not row then
                row = {
                    settingId = spec.id, settingTabId = GameSettingConst.TAB_ID_VIDEO,
                    settingItemType = useDD and dropdownType or toggleType, settingSortOrder = spec.order,
                    settingText = '', settingGroupTitle = '', settingRedDot = '',
                }
                state.pcItems[spec.id] = row
            end
            row.settingItemType = useDD and dropdownType or toggleType
            local lbl = resolveLabel(spec.id, useDD)
            row.settingText = lbl
            if state.pcLabels[spec.id] ~= lbl then state.pcLabels[spec.id] = lbl; state.refresh = true end
            if syncRow(list, itemDataMap, row, existingById[spec.id]) then state.refresh = true end
            if useDD then
                local idx = __UFRPCGetIndex(spec.id)
                if state.pcIndices[spec.id] ~= idx then state.pcIndices[spec.id] = idx; state.refresh = true end
                local sig = optionsSignature(__UFRPCGetOptions(spec.id))
                if state.pcOptSigs[spec.id] ~= sig then state.pcOptSigs[spec.id] = sig; state.refresh = true end
            else
                local val = __UFRPCGet(spec.id)
                if state.pcChoices[spec.id] ~= val then state.pcChoices[spec.id] = val; state.refresh = true end
            end
        end
    end

    if hasPC and applyVideoOrder(list) then state.refresh = true end

    local choice = __UFRFXGet()
    if choice ~= state.lastChoice then state.lastChoice = choice; state.refresh = true end
    local fgChoice = __UFRFGGet()
    if fgChoice ~= state.lastFGChoice then state.lastFGChoice = fgChoice; state.refresh = true end
    if isMacFSBridgeAvailable() then
        local macFS = __UFRMacFSGet()
        if macFS ~= state.lastMacFS then state.lastMacFS = macFS; state.refresh = true end
    end
    if type(pcall) == 'function' then
        pcall(maintainActiveDropdownHeight)
    else
        maintainActiveDropdownHeight()
    end
    local diag = 'panelId=' .. safeStr(panelId) .. ' ctrlType=' .. type(ctrl) ..
        ' tab=' .. safeStr(ctrl.m_tabIndex) .. '/' .. safeStr(videoIndex) ..
        ' rows=' .. safeStr(#list) .. ' hidden=' .. safeStr(hiddenNativeCount) ..
        ' vfsType=' .. safeStr(vfsType) ..
        ' dd=' .. safeStr(hasDropdown) .. ' ddType=' .. safeStr(dropdownType) ..
        ' ddBound=' .. safeStr(dropdownBoundCount) .. ' ddSort=' .. safeStr(dropdownSortOps) ..
        ' ddFlip=' .. safeStr(dropdownFlipUps) .. ' ddClamp=' .. safeStr(dropdownClamps) ..
        ' ddSelFix=' .. safeStr(dropdownSelFixes) ..
        (#dropdownLastGeo > 0 and (' ddGeo=' .. dropdownLastGeo) or '') ..
        (#dropdownLastMiss > 0 and (' ddMiss=' .. dropdownLastMiss) or '')
    return 'ok', diag, state, videoIndex
end

return function()
    if not UIManager or not isIndexable(safeGet(UIManager, 'm_openedPanels')) or not PanelId or not GameSettingConst then
        return 'waiting-ui', 'ui=' .. safeStr(UIManager ~= nil) .. ' opened=' .. type(UIManager and safeGet(UIManager, 'm_openedPanels'))
    end
    local gsId = safeGet(PanelId, 'GameSetting')
    local panelId = gsId
    local opened = UIManager.m_openedPanels
    local ctrl = gsId ~= nil and opened[gsId] or nil
    hookGameSettingPrototypes(ctrl)
    local showing = isIndexable(ctrl) and isPanelShown(panelId, ctrl)
    if not showing and type(pairs) == 'function' and type(opened) == 'table' then
        for pid, cand in pairs(opened) do
            if isIndexable(cand) and isPanelShown(pid, cand) and
                safeGet(cand, 'm_tabDataList') ~= nil and safeGet(cand, 'm_itemDataList') ~= nil and
                safeGet(cand, 'm_itemControlConfigs') ~= nil and safeGet(cand, '_InitSettingItemControlToggle') ~= nil then
                panelId = pid
                ctrl = cand
                showing = true
                hookGameSettingPrototypes(ctrl)
                break
            end
        end
    end
    if not showing then
        if isIndexable(ctrl) then
            if type(pcall) == 'function' then pcall(syncVideoController, ctrl, panelId)
            else syncVideoController(ctrl, panelId) end
        end
        local openedCount = 0
        if type(pairs) == 'function' and type(opened) == 'table' then
            for _ in pairs(opened) do openedCount = openedCount + 1 end
        end
        local gsRaw = gsId ~= nil and opened[gsId] or nil
        local gsShow = gsId ~= nil and isPanelShown(gsId, gsRaw) or false
        local diag = 'gsId=' .. safeStr(gsId) .. ' ctrlType=' .. type(gsRaw) ..
            ' isShow=' .. safeStr(gsShow) .. ' opened=' .. safeStr(openedCount)
        return 'closed', diag
    end
    local status, diag, state, videoIndex = syncVideoController(ctrl, panelId)
    if status ~= 'ok' then return status, diag end
    if ctrl.m_tabIndex == videoIndex then
        local revision = choiceRevision
        if state.refresh or state.lastRefreshRevision ~= revision then
            inRefreshSync[ctrl] = true
            local ok, err = true, nil
            if type(pcall) == 'function' then
                ok, err = pcall(ctrl._RefreshCurrentSettingTab, ctrl)
            else
                ctrl:_RefreshCurrentSettingTab()
            end
            inRefreshSync[ctrl] = false
            if not ok then error(err) end
            state.refresh = false
            state.lastRefreshRevision = revision
        end
        return 'graphics', diag
    end
    return 'other-tab', diag
end
)ufrfxlua";
