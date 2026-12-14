-- CPU-only Lua lifecycle fixture; no game objects, rendering or native preferences.
local desired, writes, legacyCalls, refreshes = false, 0, 0, 0
local desiredFG, fgWrites = false, 0
local failRefresh = false
local allowWrites = true
local allowFGWrites = true
local missingFGControl = false
local ctrl, showing = nil, true
local function makeToggle()
    local row = {view = {toggle = {checkIsValueValid = function() return false end}}}
    function row:InitCommonToggle(callback, value, _, texts)
        self.callback, self.value = callback, value
        assert(texts[1] == '开启' and texts[2] == '关闭')
    end
    return row
end
local toggle, fgToggle = makeToggle(), makeToggle()
local uiText = {on = '开启', off = '关闭', superResolution = 'MetalFX 超分辨率', frameGeneration = 'MetalFX 帧生成'}
local env = {
    setmetatable = setmetatable, type = type, ipairs = ipairs, table = table, math = math,
    getfenv = function() return {GEnums = {SettingItemType = {Toggle = 3}}} end,
    PanelId = {GameSetting = 533}, GameSettingConst = {TAB_ID_VIDEO = 'video'},
    __UFRPCSyncLanguage = function() return 'CN' end,
    __UFRPCText = function(key) return uiText[key] end,
    __UFRFXGet = function() return desired end,
    __UFRFXSet = function(v)
        assert(type(v) == 'boolean')
        if not allowWrites then return false end
        desired = v; writes = writes + 1; return true
    end,
    __UFRFGGet = function() return desiredFG end,
    __UFRFGSet = function(v)
        assert(type(v) == 'boolean')
        if not allowFGWrites then return false end
        desiredFG = v; fgWrites = fgWrites + 1; return true
    end,
}
env.UIManager = {m_openedPanels = {}, IsShow = function() return showing end}
local function makeController()
    local c = {m_tabDataList = {{tabId = 'video'}, {tabId = 'audio'}},
        m_itemDataList = {{{settingId = 'quality'}, {settingId = 'resolution'}, {settingId = 'last-original'}},
            {{settingId = 'audio'}}}, m_itemDataMap = {},
        m_itemControlConfigs = {[3] = {initializer = function() legacyCalls = legacyCalls + 1 end}},
        _InitSettingItemControlToggle = function() end, m_tabIndex = 1}
    function c:_RefreshCurrentSettingTab()
        refreshes = refreshes + 1
        if failRefresh then failRefresh = false; error('native row temporarily unavailable') end
        for _, data in ipairs(self.m_itemDataList[1]) do
            local row = data.settingId == 'ufr_frame_generation' and fgToggle or toggle
            local cell = {itemData = data, itemControl = {toggle = row}}
            if row == fgToggle and missingFGControl then cell.itemControl = nil end
            self.m_itemControlConfigs[3].initializer(cell)
        end
    end
    return c
end

-- The runner substitutes the production raw string at this exact marker.
local function makeAdapter()
    local _ENV = env
    -- UFR_PRODUCTION_ADAPTER
end
local tick = makeAdapter()
assert(tick() == 'closed' and writes == 0)
ctrl = makeController(); env.UIManager.m_openedPanels[533] = ctrl
assert(tick() == 'graphics' and #ctrl.m_itemDataList[1] == 5)
assert(refreshes == 1 and legacyCalls == 3 and writes == 0 and toggle.value == false)
assert(ctrl.m_itemDataList[1][4].settingId == 'ufr_metalfx_spatial', 'FX must follow every original graphics option')
assert(ctrl.m_itemDataList[1][1].settingId == 'quality' and ctrl.m_itemDataList[1][3].settingId == 'last-original')
assert(ctrl.m_itemDataList[1][5].settingId == 'ufr_frame_generation')
assert(toggle.view.toggle.checkIsValueValid == nil and fgToggle.view.toggle.checkIsValueValid == nil)
for _ = 1, 8 do assert(tick() == 'graphics') end
assert(#ctrl.m_itemDataList[1] == 5 and refreshes == 1)
toggle.callback(true); assert(desired and writes == 1)
assert(tick() == 'graphics' and toggle.value == true and refreshes == 2)
toggle.callback(false); assert(not desired and writes == 2)
tick(); assert(toggle.value == false)
ctrl.m_tabIndex = 2; local before = refreshes
ctrl.m_itemDataList[1] = {{settingId = 'rebuilt-original'}}
assert(tick() == 'other-tab' and #ctrl.m_itemDataList[1] == 3 and refreshes == before)
assert(#ctrl.m_itemDataList[2] == 1 and ctrl.m_itemDataList[2][1].settingId == 'audio')
ctrl.m_tabIndex = 1; assert(tick() == 'graphics' and refreshes == before + 1)
showing = false; assert(tick() == 'closed' and writes == 2)
showing = true; env.UIManager.m_openedPanels[533] = makeController()
assert(tick() == 'graphics' and #env.UIManager.m_openedPanels[533].m_itemDataList[1] == 5)
assert(#ctrl.m_itemDataList[1] == 3 and writes == 2)
local recover = makeController(); env.UIManager.m_openedPanels[533] = recover
failRefresh = true
local failed = pcall(tick)
assert(not failed)
local attempts = refreshes
assert(tick() == 'graphics' and refreshes == attempts + 1, 'failed native refresh must retry next tick')
assert(recover.m_itemDataList[1][4].settingId == 'ufr_metalfx_spatial')
attempts = refreshes; tick(); assert(refreshes == attempts, 'successful refresh must not repeat')
allowWrites = false; toggle.callback(true)
assert(not desired and writes == 2, 'rejected save preserves previous choice')
tick(); assert(toggle.value == false, 'rejected save restores the visible toggle')
fgToggle.callback(true); tick()
assert(desiredFG and fgToggle.value and fgWrites == 1 and not toggle.value, 'FG choice changes independently')
allowFGWrites = false
fgToggle.value = false; fgToggle.callback(false); tick()
assert(desiredFG and fgToggle.value and fgWrites == 1, 'rejected save restores the FG toggle')
desiredFG = false; tick()
assert(not fgToggle.value and fgWrites == 1, 'runtime readback refreshes FG without writing it')
allowFGWrites = true
fgToggle.callback(true); tick(); fgToggle.callback(false); tick()
assert(not desiredFG and not fgToggle.value and fgWrites == 3, 'FG on and off round trip')

local replacementCalls = 0
local rebuiltTemplate = {initializer = function() replacementCalls = replacementCalls + 1 end}
recover.m_itemControlConfigs[3] = rebuiltTemplate
recover.m_itemDataMap = {}
toggle.callback, fgToggle.callback = nil, nil
attempts = refreshes
assert(tick() == 'graphics' and refreshes == attempts + 1 and replacementCalls == 3,
    'rebuilding the template on the same controller refreshes both UFR rows')
assert(recover.m_itemDataMap.ufr_metalfx_spatial == recover.m_itemDataList[1][4] and
    recover.m_itemDataMap.ufr_frame_generation == recover.m_itemDataList[1][5],
    'rebuilding the lookup restores the exact existing row objects')
assert(toggle.callback and fgToggle.callback, 'regenerated rows use both preference handlers')

local shared = makeController()
shared.m_itemControlConfigs[3] = rebuiltTemplate
env.UIManager.m_openedPanels[533] = shared
local wrapper = rebuiltTemplate.initializer
assert(tick() == 'graphics' and rebuiltTemplate.initializer == wrapper,
    'a shared native template is wrapped only once')
allowFGWrites = false
fgToggle.value = true; fgToggle.callback(true); tick()
assert(not fgToggle.value and fgWrites == 3, 'a rejected save refreshes the current panel using a shared template')

fgToggle.callback = nil
local shallow = makeController(); env.UIManager.m_openedPanels[533] = shallow
missingFGControl = true
assert(tick() == 'graphics' and fgToggle.callback == nil, 'a cell without a native control does not abort refresh')
missingFGControl = false
assert(tick() == 'graphics' and fgToggle.callback, 'the next refresh binds the control once available')

env.getfenv = nil
env.GEnums = {SettingItemType = {Toggle = 3}}
env.UIManager.m_openedPanels[533] = makeController()
assert(tick() == 'graphics', 'a globally exposed toggle enum works without getfenv')
print('PASS: production Lua adapter executes FX and FG toggles, independent readback, page rebuild, and failed save recovery')
