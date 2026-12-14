-- Extended PC/Metal Lua adapter fixture: verifies native Dropdown controls for
-- multi-choice settings, Toggle controls for binary settings + macOS fullscreen,
-- userdata controller/tab/item support, and failed-save rollback.
local desiredFX, desiredFG, macFS = true, false, true
local macFSSets = 0
local pcState = {
    ufr_pc_ray_tracing = true,
    ufr_pc_background_limit = true,
    ufr_pc_self_shadow = true,
    ufr_pc_gtao = true,
    ufr_pc_contact_shadow = true,
    ufr_pc_keyboard_bindings = true,
    ufr_pc_native_settings = true,
}
local ddIndices = {
    ufr_pc_target_resolution = 0,
    ufr_metalfx_spatial = 1,
    ufr_pc_render_scale = 1,
    ufr_pc_frame_rate = 4,
    ufr_pc_scene_lod = 1,
    ufr_pc_actor_lod0 = 0,
    ufr_pc_scene_features = 1,
    ufr_pc_shadow_resolution = 3,
    ufr_pc_vegetation_density = 3,
    ufr_pc_sharpen = 0,
}
local ddOptions = {
    ufr_pc_target_resolution = {'原生（3928×2466）', '1600p（2548×1600）', '2K（2294×1440）', '1K（1720×1080）', '面板最高（3928×2520）'},
    ufr_metalfx_spatial = {'关闭（原生 TAAU）', 'MetalFX Spatial', 'MetalFX Temporal（仅偏好）'},
    ufr_pc_render_scale = {'原生 100% (3928×2466)', '超高 75% (2946×1850)', '质量 66.7% (2618×1644)', '平衡 58.8% (2310×1450)', '性能 50% (1964×1232)'},
    ufr_pc_frame_rate = {'游戏默认', '30 FPS', '60 FPS', '90 FPS', '120 FPS'},
    ufr_pc_scene_lod = {'手机默认', 'PC 中档（128/384m）', 'PC 高档（160/512m）', 'PC 极高（256/640m）'},
    ufr_pc_actor_lod0 = {'关闭', '仅角色', '角色与怪物'},
    ufr_pc_scene_features = {'关闭（手机默认）', '标准 PC（地表/植被/水雨/光影）', '完整 PC（含体积雾）'},
    ufr_pc_shadow_resolution = {'游戏默认', '1024', '2048', '4096'},
    ufr_pc_vegetation_density = {'游戏默认', '50%', '70%', '100%'},
    ufr_pc_sharpen = {'游戏默认', '关闭 TAAU 锐化', '关闭全部锐化'},
}
local allowPCWrites = true
local pcWrites = 0
local controls = {}
local dropdowns = {}
local refreshes = 0
local language = 'CN'
local languageText = {
    CN = {on = '开启', off = '关闭', fullscreen = '全屏', windowed = '窗口',
          current = '当前', next = '下一档', displayMode = '显示模式', vegetation = '植被密度'},
    EN = {on = 'On', off = 'Off', fullscreen = 'Fullscreen', windowed = 'Windowed',
          displayMode = 'Display Mode', vegetation = 'Vegetation Density'},
    JP = {on = 'ON', off = 'OFF', fullscreen = 'フルスクリーン', windowed = 'ウィンドウ',
          displayMode = '表示モード', vegetation = '植物の密度'},
}

local function makeToggle(id)
    local row = {id = id, view = {toggle = {checkIsValueValid = function() return false end}}}
    function row:InitCommonToggle(callback, value, _, texts)
        if id == 'video_full_screen' then
            if self.callback then self.callback(not value) end
            callback(not value)
        end
        self.callback, self.value, self.texts = callback, value, texts
    end
    controls[id] = row
    return row
end

local function makeDropdown(id)
    local comps = {}
    local parentCanvas = {sortingOrder = 100, sortingLayerID = 7, worldCamera = 'cam'}
    local go = {}
    function go:GetComponent(t) return comps[t] end
    function go:AddComponent(t)
        local c = {overrideSorting = false, sortingOrder = 0, sortingLayerID = 0}
        comps[t] = c
        return c
    end
    local parentGo = {GetComponentInParent = function(_, _) return parentCanvas end}
    local layoutGroup = {padding = {top = 56, bottom = 10}, transform = {}}
    local viewportRT = {
        anchorMin = {x = 0, y = 0},
        anchorMax = {x = 1, y = 1},
        offsetMin = {x = 0, y = 8},
        offsetMax = {x = 0, y = -52},
    }
    local listGo = {
        GetComponentInChildren = function(_, t)
            if t == 'LayoutGroup' then return layoutGroup end
            if t == 'ScrollRect' then return {transform = viewportRT, viewport = viewportRT} end
            return nil
        end,
    }
    local listRT = {
        gameObject = listGo,
        pivot = {x = 0.5, y = 1},
        anchorMin = {x = 0, y = 0},
        anchorMax = {x = 1, y = 0},
        anchoredPosition = {x = 0, y = -8},
        rect = {height = 240},
        childCount = 1,
        GetChild = function(_, idx) return idx == 0 and viewportRT or nil end,
    }
    local toggleListener = nil
    local dd = {
        id = id,
        gameObject = go,
        transform = {position = {x = 500, y = 180, z = 0}, parent = {gameObject = parentGo}},
        _listContainer = listRT,
        captionText = {text = ''},
        onValidateSelectCell = function() return false end,
        onUpdateCell = {RemoveAllListeners = function() end},
        onSelectCell = {RemoveAllListeners = function() end},
        onUpdateCaption = {RemoveAllListeners = function() end},
        onToggleOptList = {
            RemoveAllListeners = function() toggleListener = nil end,
            AddListener = function(_, fn) toggleListener = fn end,
            Invoke = function(_, active) if toggleListener then toggleListener(active) end end,
        },
    }
    dd._comps = comps
    dd._listRT = listRT
    dd._layoutGroup = layoutGroup
    dd._viewportRT = viewportRT
    function dd:Init(onUpdateCell, onSelectCell, onUpdateCaption)
        assert(onUpdateCaption == nil, 'onUpdateCaption is not in XLua CSharpCallLua and must be omitted')
        self.cbUpdate, self.cbSelect, self.cbCaption = onUpdateCell, onSelectCell, onUpdateCaption
    end
    function dd:Refresh(count, selectedIndex, needNotify)
        self.count, self.selectedIndex, self.needNotify = count, selectedIndex, needNotify
        self.optionTexts = {}
        self.optionSelected = {}
        for i = 0, count - 1 do
            local selActive, notSelActive = false, true
            local opt = {
                text = '',
                selectedNode = {SetActive = function(_, v) selActive = v end},
                notSelectedNode = {SetActive = function(_, v) notSelActive = v end},
            }
            function opt:SetText(t) self.text = t end
            if self.cbUpdate then self.cbUpdate(i, opt, i == selectedIndex) end
            self.optionTexts[i + 1] = opt.text
            self.optionSelected[i + 1] = {sel = selActive, notSel = notSelActive}
        end
        if self.cbCaption then self.cbCaption(selectedIndex, self) end
    end
    dropdowns[id] = dd
    return dd
end

local env = {
    setmetatable = setmetatable, type = type, ipairs = ipairs, pairs = pairs,
    pcall = pcall, tostring = tostring, table = table, math = math,
    typeof = function(t) return t end,
    CS = {
        UnityEngine = {
            Canvas = 'Canvas',
            CanvasGroup = 'CanvasGroup',
            Screen = {height = 1080},
            Vector2 = function(x, y) return {x = x, y = y} end,
            RectTransformUtility = {WorldToScreenPoint = function(_, pos) return {x = pos.x, y = pos.y} end},
            UI = {
                GraphicRaycaster = 'GraphicRaycaster',
                ScrollRect = 'ScrollRect',
                LayoutGroup = 'LayoutGroup',
                LayoutRebuilder = {ForceRebuildLayoutImmediate = function() end},
            },
        },
    },
    getfenv = function() return {GEnums = {SettingItemType = {Dropdown = 0, Toggle = 3}}} end,
    PanelId = {GameSetting = 533}, GameSettingConst = {TAB_ID_VIDEO = 'video'},
    __UFRFXGet = function() return desiredFX end,
    __UFRFXSet = function(v) desiredFX = v; return true end,
    __UFRFGGet = function() return desiredFG end,
    __UFRFGSet = function(v) desiredFG = v; return true end,
    __UFRMacFSGet = function() return macFS end,
    __UFRMacFSSet = function(v) macFS = v; macFSSets = macFSSets + 1; return true end,
    __UFRPCSyncLanguage = function() return language end,
    __UFRPCText = function(key) return languageText[language][key] end,
    __UFRPCIsNativeDuplicateTitle = function(title) return title == languageText[language].vegetation end,
    __UFRPCGet = function(id) return pcState[id] == true end,
    __UFRPCSet = function(id, val)
        if not allowPCWrites then return false end
        pcWrites = pcWrites + 1
        pcState[id] = val
        return true
    end,
    __UFRPCGetIndex = function(id) return ddIndices[id] or -1 end,
    __UFRPCGetOptions = function(id) return ddOptions[id] or {} end,
    __UFRPCSelect = function(id, idx)
        if not allowPCWrites then return false end
        pcWrites = pcWrites + 1
        ddIndices[id] = idx
        if id == 'ufr_metalfx_spatial' then desiredFX = (idx ~= 0) end
        if id == 'ufr_pc_target_resolution' then
            if idx == 1 then
                ddOptions.ufr_pc_render_scale = {'原生 100% (2548×1600)', '超高 75% (1910×1200)', '质量 66.7% (1698×1066)', '平衡 58.8% (1498×942)', '性能 50% (1274×800)'}
            elseif idx == 2 then
                ddOptions.ufr_pc_render_scale = {'原生 100% (2294×1440)', '超高 75% (1720×1080)', '质量 66.7% (1530×960)', '平衡 58.8% (1350×848)', '性能 50% (1146×720)'}
            elseif idx == 3 then
                ddOptions.ufr_pc_render_scale = {'原生 100% (1720×1080)', '超高 75% (1290×810)', '质量 66.7% (1146×720)', '平衡 58.8% (1012×636)', '性能 50% (860×540)'}
            elseif idx == 4 then
                ddOptions.ufr_pc_render_scale = {'原生 100% (3928×2520)', '超高 75% (2946×1890)', '质量 66.7% (2618×1680)', '平衡 58.8% (2310×1482)', '性能 50% (1964×1260)'}
            else
                ddOptions.ufr_pc_render_scale = {'原生 100% (3928×2466)', '超高 75% (2946×1850)', '质量 66.7% (2618×1644)', '平衡 58.8% (2310×1450)', '性能 50% (1964×1232)'}
            end
        end
        return true
    end,
    __UFRPCLabel = function(id, forDD)
        if id == 'ufr_pc_target_resolution' then return forDD and '分辨率' or '分辨率  原生' end
        if id == 'ufr_metalfx_spatial' then
            if ddIndices.ufr_metalfx_spatial == 0 and ddIndices.ufr_pc_target_resolution == 4 then
                return ddIndices.ufr_pc_render_scale == 0 and '原生 TAAU（3928×2520）'
                    or '原生 TAAU  2946×1890 → 3928×2520'
            end
            local pair = '2946×1850 → 3928×2466'
            if ddIndices.ufr_pc_target_resolution == 1 then pair = '1910×1200 → 2548×1600'
            elseif ddIndices.ufr_pc_target_resolution == 2 then pair = '1720×1080 → 2294×1440'
            elseif ddIndices.ufr_pc_target_resolution == 3 then pair = '1290×810 → 1720×1080'
            elseif ddIndices.ufr_pc_target_resolution == 4 then pair = '2946×1890 → 3928×2520' end
            return forDD and ('MetalFX 超分辨率  ' .. pair) or ('MetalFX 超分辨率  MetalFX Spatial  ' .. pair)
        end
        if id == 'ufr_pc_scene_lod' then return forDD and '场景 LOD 距离' or '场景 LOD 距离  PC 中档' end
        return 'PC:' .. id
    end,
}
env.UIManager = {m_openedPanels = {}, IsShow = function() return true end}
local nativeShadow = {settingId = 'video_quality_shadowmap', settingItemType = 0, settingText = '阴影质量'}
local ctrl = {
    m_tabDataList = {{tabId = 'video'}},
    m_itemDataList = {{
        nativeShadow,
        {settingId = 'video_quality_main', settingItemType = 0, settingText = '画面品质'},
        {settingId = 'video_full_screen', settingItemType = 3, settingText = '显示模式'},
        {settingId = 'video_resolution', settingItemType = 0, settingText = '分辨率'},
        {settingId = 'video_frame_rate_mobile', settingItemType = 0, settingText = '帧率'},
        {settingId = 'native_grass_dup', settingItemType = 0, settingText = '植被密度'},
        {settingId = 'video_quality_dlss_mode', settingItemType = 0, settingText = 'DLSS'},
        {settingId = 'video_quality_fsr3_mode', settingItemType = 0, settingText = 'FSR 3'},
        {settingId = 'video_quality_dlssg_mode', settingItemType = 0, settingText = 'DLSS 帧生成'},
        {settingId = 'video_quality_reflex', settingItemType = 0, settingText = 'Reflex'},
    }},
    m_itemDataMap = {video_quality_shadowmap = nativeShadow},
    m_itemControlConfigs = {
        [0] = {initializer = function() end},
        [3] = {initializer = function() end},
    },
    _InitSettingItemControlToggle = function() end,
    m_tabIndex = 1,
}
function ctrl:_RefreshCurrentSettingTab()
    self.cells = self.cells or {}
    refreshes = refreshes + 1
    for _, data in ipairs(self.m_itemDataList[1]) do
        if data.settingItemType == 0 then
            local d = dropdowns[data.settingId] or makeDropdown(data.settingId)
            self.m_itemControlConfigs[0].initializer({itemData = data, itemControl = {dropdown = d}})
        else
            local t = controls[data.settingId] or makeToggle(data.settingId)
            local cell = self.cells[data.settingId] or {itemData = data, itemControl = {toggle = t}}
            self.cells[data.settingId] = cell
            self.m_itemControlConfigs[3].initializer(cell)
        end
    end
end
env.UIManager.m_openedPanels[533] = ctrl

local function makeAdapter()
    local _ENV = env
    -- UFR_PRODUCTION_ADAPTER
end
local tick = makeAdapter()
assert(tick() == 'graphics')
local expectedOrder = {
    'video_quality_main', 'video_full_screen', 'ufr_pc_target_resolution', 'ufr_pc_frame_rate',
    'ufr_pc_background_limit', 'ufr_pc_render_scale', 'video_quality_shadowmap',
    'ufr_pc_shadow_resolution', 'ufr_pc_self_shadow', 'ufr_pc_gtao', 'ufr_pc_scene_lod',
    'ufr_pc_actor_lod0', 'ufr_pc_scene_features', 'ufr_pc_vegetation_density', 'ufr_pc_ray_tracing',
    'ufr_metalfx_spatial', 'ufr_pc_sharpen', 'ufr_frame_generation', 'ufr_pc_contact_shadow',
    'ufr_pc_keyboard_bindings', 'ufr_pc_native_settings',
}
local function assertVideoOrder()
    local rows = ctrl.m_itemDataList[1]
    assert(#rows == #expectedOrder, 'unexpected number of graphics rows: ' .. tostring(#rows))
    for index, id in ipairs(expectedOrder) do
        assert(rows[index].settingId == id, id .. ' missing from PC slot ' .. index)
    end
    assert(ctrl.m_itemDataMap.video_quality_shadowmap == nativeShadow and rows[7] == nativeShadow,
        'sorting must preserve native row identity and lookup')
end
assertVideoOrder()
assert(ctrl.m_itemDataMap.video_resolution == nil, 'duplicate native video_resolution must be hidden')
-- Multi-choice rows use native Dropdown (settingItemType == 0)
for id, opts in pairs(ddOptions) do
    local row = ctrl.m_itemDataMap[id]
    assert(row and row.settingItemType == 0, id .. ' must use Dropdown itemType')
    local d = dropdowns[id]
    assert(d and d.count == #opts and d.selectedIndex == ddIndices[id], id .. ' dropdown initialized')
    assert(d.onValidateSelectCell == nil, id .. ' cleared stale validator')
    assert(d.captionText.text == opts[ddIndices[id] + 1], id .. ' caption matches active option')
end
-- Binary toggles remain Toggle (settingItemType == 3)
assert(controls.ufr_pc_gtao.texts[1] == '开启' and controls.ufr_pc_gtao.texts[2] == '关闭')
assert(controls.video_full_screen.texts[1] == '全屏' and controls.video_full_screen.texts[2] == '窗口')
assert(controls.video_full_screen.value == true)
assert(macFSSets == 0, 'initial binding must not request a fullscreen transition')

-- Select the high PC SceneLOD option (index 2) through the native dropdown callback
local beforeRefreshes = refreshes
assert(dropdowns.ufr_pc_scene_lod.optionSelected[2].sel == true and
    dropdowns.ufr_pc_scene_lod.optionSelected[1].sel == false,
    'selected option activates selectedNode')
dropdowns.ufr_pc_scene_lod.onToggleOptList:Invoke(true)
assert(dropdowns.ufr_pc_scene_lod._comps.Canvas.overrideSorting == true and
    dropdowns.ufr_pc_scene_lod._comps.Canvas.sortingOrder == 150 and
    dropdowns.ufr_pc_scene_lod._comps.Canvas.sortingLayerID == 7 and
    dropdowns.ufr_pc_scene_lod._comps.GraphicRaycaster ~= nil,
    'opening dropdown lifts Canvas sorting above sibling rows with GraphicRaycaster')
assert(dropdowns.ufr_pc_scene_lod._listRT.pivot.y == 0 and
    dropdowns.ufr_pc_scene_lod._listRT.anchorMin.y == 1 and
    dropdowns.ufr_pc_scene_lod._listRT.anchoredPosition.y == 8 and
    dropdowns.ufr_pc_scene_lod._layoutGroup.padding.top == 10 and
    dropdowns.ufr_pc_scene_lod._layoutGroup.padding.bottom == 56 and
    dropdowns.ufr_pc_scene_lod._viewportRT.offsetMin.y == 52 and
    dropdowns.ufr_pc_scene_lod._viewportRT.offsetMax.y == -8,
    'bottom-positioned dropdown flips upward and swaps top/bottom padding and viewport inset')
dropdowns.ufr_pc_scene_lod.onToggleOptList:Invoke(false)
assert(dropdowns.ufr_pc_scene_lod._comps.Canvas.overrideSorting == false and
    dropdowns.ufr_pc_scene_lod._listRT.pivot.y == 1 and
    dropdowns.ufr_pc_scene_lod._listRT.anchoredPosition.y == -8 and
    dropdowns.ufr_pc_scene_lod._layoutGroup.padding.top == 56 and
    dropdowns.ufr_pc_scene_lod._layoutGroup.padding.bottom == 10 and
    dropdowns.ufr_pc_scene_lod._viewportRT.offsetMin.y == 8 and
    dropdowns.ufr_pc_scene_lod._viewportRT.offsetMax.y == -52,
    'closing dropdown restores normal scroll sorting, downward rect, padding and viewport inset')
dropdowns.ufr_pc_scene_lod.cbSelect(2)
assert(tick() == 'graphics' and refreshes == beforeRefreshes + 1)
assert(dropdowns.ufr_pc_scene_lod.selectedIndex == 2)
assert(dropdowns.ufr_pc_scene_lod.captionText.text == 'PC 高档（160/512m）')

dropdowns.ufr_pc_actor_lod0.cbSelect(2)
assert(tick() == 'graphics' and ddIndices.ufr_pc_actor_lod0 == 2)
assert(dropdowns.ufr_pc_actor_lod0.captionText.text == '角色与怪物')

dropdowns.ufr_pc_scene_features.cbSelect(2)
assert(tick() == 'graphics' and ddIndices.ufr_pc_scene_features == 2)
assert(dropdowns.ufr_pc_scene_features.captionText.text == '完整 PC（含体积雾）')

-- Switching target resolution to 1600p/2K/1K dynamically updates MetalFX title and relative scale options
dropdowns.ufr_pc_target_resolution.cbSelect(1)
assert(tick() == 'graphics' and ddIndices.ufr_pc_target_resolution == 1)
assert(dropdowns.ufr_pc_target_resolution.captionText.text == '1600p（2548×1600）')
assert(ctrl.m_itemDataMap.ufr_metalfx_spatial.settingText == 'MetalFX 超分辨率  1910×1200 → 2548×1600')
assert(dropdowns.ufr_pc_render_scale.optionTexts[2] == '超高 75% (1910×1200)')
dropdowns.ufr_pc_target_resolution.cbSelect(2)
assert(tick() == 'graphics' and ddIndices.ufr_pc_target_resolution == 2)
assert(dropdowns.ufr_pc_target_resolution.captionText.text == '2K（2294×1440）')
assert(ctrl.m_itemDataMap.ufr_metalfx_spatial.settingText == 'MetalFX 超分辨率  1720×1080 → 2294×1440')
assert(dropdowns.ufr_pc_render_scale.optionTexts[2] == '超高 75% (1720×1080)')
dropdowns.ufr_pc_target_resolution.cbSelect(3)
assert(tick() == 'graphics' and ddIndices.ufr_pc_target_resolution == 3)
assert(ctrl.m_itemDataMap.ufr_metalfx_spatial.settingText == 'MetalFX 超分辨率  1290×810 → 1720×1080')
assert(dropdowns.ufr_pc_render_scale.optionTexts[2] == '超高 75% (1290×810)')

dropdowns.ufr_pc_target_resolution.cbSelect(4)
assert(tick() == 'graphics' and ddIndices.ufr_pc_target_resolution == 4)
assert(dropdowns.ufr_pc_target_resolution.captionText.text == '面板最高（3928×2520）')
assert(ctrl.m_itemDataMap.ufr_metalfx_spatial.settingText == 'MetalFX 超分辨率  2946×1890 → 3928×2520')
assert(dropdowns.ufr_pc_render_scale.optionTexts[2] == '超高 75% (2946×1890)')
dropdowns.ufr_metalfx_spatial.cbSelect(0)
assert(tick() == 'graphics' and ctrl.m_itemDataMap.ufr_metalfx_spatial.settingText == '原生 TAAU  2946×1890 → 3928×2520')
dropdowns.ufr_pc_render_scale.cbSelect(0)
assert(tick() == 'graphics' and ctrl.m_itemDataMap.ufr_metalfx_spatial.settingText == '原生 TAAU（3928×2520）')

-- Clicking Windowed invokes the native macOS fullscreen toggle
controls.video_full_screen.callback(false)
assert(tick() == 'graphics' and macFSSets == 1 and macFS == false and controls.video_full_screen.value == false)
assertVideoOrder()

-- A change can arrive on the same controller without any preference change.
-- Here only the newly exposed Toggle labels change.
local beforeLocaleRefresh = refreshes
local writesBeforeLocale = pcWrites
language = 'EN'
assert(tick() == 'graphics' and refreshes == beforeLocaleRefresh + 1)
assert(controls.ufr_pc_gtao.texts[1] == 'On' and controls.video_full_screen.texts[2] == 'Windowed')
assert(ctrl.m_itemDataList[1][2].settingText == 'Display Mode')
assertVideoOrder()
assert(tick() == 'graphics' and refreshes == beforeLocaleRefresh + 1)

-- The game can also rebuild its row list. Keep order and drop both
-- the vendor row by ID and a synthetic native row by its localized title.
language = 'JP'
env.__UFRPCGetOptions = function(id)
    if id == 'ufr_metalfx_spatial' then return {'OFF（ネイティブ TAAU）', 'MetalFX Spatial', 'MetalFX Temporal'} end
    return ddOptions[id] or {}
end
local legacyLabel = env.__UFRPCLabel
env.__UFRPCLabel = function(id, forDropdown)
    if id == 'ufr_pc_target_resolution' then return '解像度' end
    return legacyLabel(id, forDropdown)
end
local vendor = {settingId = 'video_quality_reflex', settingItemType = 3, settingText = 'NVIDIA Reflex 低遅延'}
local vegetation = {settingId = 'native_grass_dup', settingItemType = 0, settingText = '植物の密度'}
local rows = {vendor, vegetation}
for i = #ctrl.m_itemDataList[1], 1, -1 do table.insert(rows, ctrl.m_itemDataList[1][i]) end
ctrl.m_itemDataList[1] = rows
ctrl.m_itemDataMap[vendor.settingId] = vendor
ctrl.m_itemDataMap[vegetation.settingId] = vegetation
ctrl:_RefreshCurrentSettingTab()
assert(tick() == 'graphics')
assertVideoOrder()
assert(controls.video_full_screen.texts[1] == 'フルスクリーン')
assert(dropdowns.ufr_metalfx_spatial.captionText.text == 'OFF（ネイティブ TAAU）')
assert(ctrl.m_itemDataMap.ufr_pc_target_resolution.settingText == '解像度')
assert(not ctrl.m_itemDataMap[vendor.settingId] and not ctrl.m_itemDataMap[vegetation.settingId])
local afterRebuildRefreshes = refreshes
assert(tick() == 'graphics' and refreshes == afterRebuildRefreshes)
assert(pcWrites == writesBeforeLocale and macFSSets == 1)

-- Failed save preserves state and restores toggle
allowPCWrites = false
controls.ufr_pc_gtao.value = false
controls.ufr_pc_gtao.callback(false)
assert(tick() == 'graphics' and pcState.ufr_pc_gtao == true and controls.ufr_pc_gtao.value == true)

-- Regression: userdata-typed ctrl/tab/item + non-matching strict userdata panel in m_openedPanels
local realType = type
local strictOther = setmetatable({}, {
    __index = function(_, k) error("member '" .. tostring(k) .. "' not found in 'LevelCameraCtrl'") end
})
local udTab = {tabId = 'video'}
local udVfs = {settingId = 'video_full_screen', settingItemType = 3}
local udCtrl = {
    m_tabDataList = {udTab},
    m_itemDataList = {{{settingId = 'quality', settingItemType = 0}, udVfs}},
    m_itemDataMap = {},
    m_itemControlConfigs = {
        [0] = {initializer = function() end},
        [3] = {initializer = function() end},
    },
    _InitSettingItemControlToggle = function() end,
    m_tabIndex = 1,
}
function udCtrl:_RefreshCurrentSettingTab()
    for _, data in ipairs(self.m_itemDataList[1]) do
        if data.settingItemType == 0 then
            local d = makeDropdown('ud_' .. data.settingId)
            self.m_itemControlConfigs[0].initializer({itemData = data, itemControl = {dropdown = {view = {dropdown = d}}}})
        else
            local t = makeToggle('ud_' .. data.settingId)
            self.m_itemControlConfigs[3].initializer({itemData = data, itemControl = {toggle = t}})
        end
    end
end
env.type = function(v)
    if v == udCtrl or v == udTab or v == udVfs or v == strictOther then return 'userdata' end
    return realType(v)
end
env.UIManager.m_openedPanels = {[101] = strictOther, [999] = udCtrl}
local page, diag = tick()
assert(page == 'graphics', 'expected graphics for userdata alt-panelId with strict sibling, got ' .. tostring(page) .. ' diag=' .. tostring(diag))
assert(#udCtrl.m_itemDataList[1] == 20)
print('PASS: Steam PC row order, in-place and rebuilt locale changes, translated dedup, fullscreen rebind and rejected writes')
