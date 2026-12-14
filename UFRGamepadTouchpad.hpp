// Managed touchpad gesture state forwarded from the native device.
#pragma once

// Feed the existing game/Rewired touchpad methods. The PC and iOS game both
// dispatch the same three swipe delegates; no plugin gesture actions are added.
struct UFRDSGameTouchpad {
    ufrds::TouchpadSnapshot sample{};
    ufrds::TouchpadButtonFrame button{};
    bool available=false;
    void* swipeOwner=nullptr; // Identity only; never retain/dereference a former manager.
    uint32_t swipeGeneration=0;
    bool ownsSwipe=false;
};
static UFRDSGameTouchpad& ufr_gamepad_touchpad_frame()
{
    static auto* value=new UFRDSGameTouchpad;
    return *value;
}
static void* g_dsTouchExtensionField=nullptr;
static void* g_dsTouchSwipeFields[5]{}; // start, move, end, swiping, last position
static const MethodInfo* g_dsTouchDelegateInvoke[3]{};
static void (*g_dsFieldSetValue)(void*,void*,void*)=nullptr;
static void (*g_dsTouchRaiseException)(Il2CppObject*)=nullptr;
using UFRDSTouchPosition=bool(*)(void*,int32_t,ufrds::TouchpadPosition*,const MethodInfo*);
static UFRDSTouchPosition g_dsOriginalTouchPosition[2]{};
static UFRInputUpdate g_dsOriginalTouchTick=nullptr;
static const MethodInfo* g_dsTouchInputAllowed=nullptr;
static const MethodInfo* g_dsTouchExtensionEnabled=nullptr;
static void ufr_gamepad_touch_delegate(void*,unsigned,ufrds::TouchpadPosition,ufrds::TouchpadPosition);
static bool ufr_gamepad_touchpad_bool(const MethodInfo* method,void* instance,void** args=nullptr)
{
    if (!method || !f_runtime_invoke || !f_object_unbox) return false;
    Il2CppObject* exception=nullptr;
    Il2CppObject* result=f_runtime_invoke(method,instance,args,&exception);
    void* value=!exception && result?f_object_unbox(result):nullptr;
    return value && *(bool*)value;
}

static bool ufr_gamepad_touchpad_allowed(void* instance)
{
    if (!instance || !g_dsFieldGetValue || !g_dsSuppressActionsField ||
        !ufr_gamepad_current_dualsense(instance)) return false;
    bool suppressed=true;
    g_dsFieldGetValue(instance,g_dsSuppressActionsField,&suppressed);
    int32_t controllerType=2;void* args[]={&controllerType};
    if (suppressed || !ufr_gamepad_touchpad_bool(g_dsTouchInputAllowed,nullptr,args)) return false;
    void* extension=nullptr;
    if (g_dsTouchExtensionField) g_dsFieldGetValue(instance,g_dsTouchExtensionField,&extension);
    return !extension || ufr_gamepad_touchpad_bool(g_dsTouchExtensionEnabled,extension);
}
static void ufr_gamepad_touchpad_update(void* instance)
{
    auto& frame=ufr_gamepad_touchpad_frame();
    frame.available=ufr_hid_touchpad_input(frame.sample) && ufr_gamepad_touchpad_allowed(instance);
    if (frame.ownsSwipe && (frame.swipeOwner!=instance || !frame.available ||
        frame.swipeGeneration!=frame.sample.generation)) {
        bool ours=frame.swipeOwner==instance;frame.ownsSwipe=false;frame.swipeOwner=nullptr;
        if (ours && g_dsFieldSetValue && g_dsTouchSwipeFields[3]) {
            bool swiping=false;g_dsFieldGetValue(instance,g_dsTouchSwipeFields[3],&swiping);
            if (swiping) {
                swiping=false;g_dsFieldSetValue(instance,g_dsTouchSwipeFields[3],&swiping);
                ufr_gamepad_touch_delegate(instance,2,{},{});
            }
        }
    }
    frame.button.advance(frame.sample,frame.available);
}
static bool ufr_gamepad_touchpad_current(void* instance)
{
    auto& frame=ufr_gamepad_touchpad_frame();
    uint64_t now=uint64_t((since_start()+1)*1000);
    ufrds::TouchpadSnapshot live;
    return frame.available && now>=frame.sample.timestampMs && now-frame.sample.timestampMs<=250 &&
        ufr_hid_touchpad_input(live) && live.generation==frame.sample.generation &&
        ufr_gamepad_touchpad_allowed(instance);
}
template<unsigned Extension>
static bool ufr_gamepad_touch_position(void* extension,int32_t index,ufrds::TouchpadPosition* position,const MethodInfo* method)
{
    bool native=g_dsOriginalTouchPosition[Extension](extension,index,position,method);
    Il2CppObject* instance=ufr_gamepad_observed_input();
    if (!position || !g_dsTouchExtensionField || !ufr_gamepad_touchpad_current(instance)) return native;
    void* current=nullptr;g_dsFieldGetValue(instance,g_dsTouchExtensionField,&current);
    if (!current || current!=extension || !ufr_gamepad_touchpad_bool(g_dsTouchExtensionEnabled,extension)) return native;
    ++g_dsTouchPositionReads;
    return ufrds::touchpadPosition(ufr_gamepad_touchpad_frame().sample.state,index,*position);
}
static void ufr_gamepad_touch_delegate(void* instance,unsigned event,ufrds::TouchpadPosition position={},ufrds::TouchpadPosition delta={})
{
    Il2CppObject* callback=nullptr;
    g_dsFieldGetValue(instance,g_dsTouchSwipeFields[event],&callback);
    if (!callback) return;
    void* args[]={event==1?(void*)&delta:(void*)&position,&position};
    Il2CppObject* exception=nullptr;
    f_runtime_invoke(g_dsTouchDelegateInvoke[event],callback,event==2?nullptr:args,&exception);
    if (exception) {
        if (g_dsTouchRaiseException) g_dsTouchRaiseException(exception);
        ULog("[HID-input] original touchpad delegate raised event=%u",event);
        return;
    }
    ++g_dsTouchSwipeEvents[event];
}
static void ufr_gamepad_touch_tick(void* instance,const MethodInfo* method)
{
    // Preserve the game's own tick (including its hotfix dispatch) whenever it
    // has a Rewired extension. GetTouchPosition supplies the missing HID data.
    void* extension=nullptr;
    if (instance && g_dsFieldGetValue && g_dsTouchExtensionField)
        g_dsFieldGetValue(instance,g_dsTouchExtensionField,&extension);
    if (extension || !g_dsFieldSetValue || !ufr_gamepad_touchpad_current(instance)) {
        g_dsOriginalTouchTick(instance,method);
        auto& frame=ufr_gamepad_touchpad_frame();
        if (extension && ufr_gamepad_touchpad_current(instance) &&
            ufr_gamepad_touchpad_bool(g_dsTouchExtensionEnabled,extension)) {
            ufrds::TouchpadPosition position;
            bool swiping=false;g_dsFieldGetValue(instance,g_dsTouchSwipeFields[3],&swiping);
            frame.ownsSwipe=swiping && ufrds::touchpadPosition(frame.sample.state,0,position);
            frame.swipeOwner=frame.ownsSwipe?instance:nullptr;frame.swipeGeneration=frame.sample.generation;
        }
        return;
    }
    // iOS can omit the extension entirely. Mirror the verified PC/iOS tick's
    // existing fields and callbacks, preserving continuity if it appears later.
    bool swiping=false;g_dsFieldGetValue(instance,g_dsTouchSwipeFields[3],&swiping);
    ufrds::TouchpadPosition position{},last{};
    bool touching=ufrds::touchpadPosition(ufr_gamepad_touchpad_frame().sample.state,0,position);
    auto& frame=ufr_gamepad_touchpad_frame();
    frame.ownsSwipe=touching;frame.swipeOwner=touching?instance:nullptr;frame.swipeGeneration=frame.sample.generation;
    if (touching) {
        if (!swiping) {
            swiping=true;g_dsFieldSetValue(instance,g_dsTouchSwipeFields[3],&swiping);
            ufr_gamepad_touch_delegate(instance,0,position);
        } else {
            g_dsFieldGetValue(instance,g_dsTouchSwipeFields[4],&last);
            ufr_gamepad_touch_delegate(instance,1,position,{position.x-last.x,position.y-last.y});
        }
        g_dsFieldSetValue(instance,g_dsTouchSwipeFields[4],&position);
    } else if (swiping) {
        swiping=false;g_dsFieldSetValue(instance,g_dsTouchSwipeFields[3],&swiping);
        ufr_gamepad_touch_delegate(instance,2);
    }
}

static bool ufr_gamepad_vector2_type(const Il2CppType* type,bool reference)
{
    auto byref=(bool(*)(const Il2CppType*))dlsym(RTLD_DEFAULT,"il2cpp_type_is_byref");
    auto fromType=(Il2CppClass*(*)(const Il2CppType*))dlsym(RTLD_DEFAULT,"il2cpp_class_from_type");
    auto name=(const char*(*)(Il2CppClass*))dlsym(RTLD_DEFAULT,"il2cpp_class_get_name");
    auto namesp=(const char*(*)(Il2CppClass*))dlsym(RTLD_DEFAULT,"il2cpp_class_get_namespace");
    if (!type || !byref || !fromType || !name || !namesp || !f_type_get_type ||
        f_type_get_type(type)!=17 || byref(type)!=reference) return false;
    Il2CppClass* cls=fromType(type);
    return cls && !strcmp(name(cls),"Vector2") && !strcmp(namesp(cls),"UnityEngine");
}
static const MethodInfo* ufr_gamepad_touch_position_method(Il2CppClass* cls)
{
    const MethodInfo* method=ufr_gamepad_method_named(cls,"GetTouchPosition",2);
    auto byref=(bool(*)(const Il2CppType*))dlsym(RTLD_DEFAULT,"il2cpp_type_is_byref");
    if (!method || !byref || !f_method_get_flags || !f_method_get_return_type || !f_method_get_param || !f_type_get_type) return nullptr;
    uint32_t implementation=0;
    const Il2CppType* result=f_method_get_return_type(method);
    const Il2CppType* index=f_method_get_param(method,0);
    if ((f_method_get_flags(method,&implementation)&0x10) || !result || !index ||
        f_type_get_type(result)!=2 || byref(result) || f_type_get_type(index)!=8 || byref(index) ||
        !ufr_gamepad_vector2_type(f_method_get_param(method,1),true)) return nullptr;
    return method;
}
static const MethodInfo* ufr_gamepad_touch_delegate_method(Il2CppClass* cls,unsigned event)
{
    const MethodInfo* method=ufr_gamepad_method(cls,"Invoke",1,event==0?std::initializer_list<int>{17}:
        event==1?std::initializer_list<int>{17,17}:std::initializer_list<int>{});
    if (method && event<2) for (unsigned i=0;i<(event==1?2u:1u);++i)
        if (!ufr_gamepad_vector2_type(f_method_get_param(method,i),false)) return nullptr;
    return method;
}
