#pragma once

struct TouchpadTestManager {
    void* extension=nullptr;
    void* callbacks[3]={(void*)0x31,(void*)0x32,(void*)0x33};
    bool swiping=false;
    ufrds::TouchpadPosition last{};
} touchpadTestManager;
static unsigned touchpadNativeReads=0,touchpadNativeTicks=0,touchpadEvents[3]{};
static ufrds::TouchpadPosition touchpadPositionSeen{},touchpadDeltaSeen{};
static UFRTestBox touchpadInputAllowed{true},touchpadExtensionEnabled{true};
static bool touchpadNativePosition(void* self,int32_t index,ufrds::TouchpadPosition* result,const MethodInfo* method)
{
    check(self==(void*)0x51 && index>=-1 && method==(void*)0x52,"touchpad native bool/out Vector2 ABI preserved");
    ++touchpadNativeReads;if (result) *result={.125f,.25f};return true;
}
static void touchpadBridgeTests()
{
    auto previousInvoke=f_runtime_invoke;
    auto previousGet=g_dsFieldGetValue;
    auto previousSet=g_dsFieldSetValue;
    auto previousDevice=g_hid.device;
    auto previousTransport=g_hid.transport;
    auto& observer=ufr_ds_input_observer();
    auto previousTarget=observer.target;uint32_t previousHandle=observer.handle;
    observer.target=[](uint32_t)->Il2CppObject*{return (Il2CppObject*)7;};observer.handle=1;
    g_dsFieldGetValue=[](void* instance,void* field,void* value) {
        check(instance==(void*)7,"touchpad keeps original InputManager instance");
        if (field==g_dsTouchExtensionField) *(void**)value=touchpadTestManager.extension;
        else if (field==g_dsSuppressActionsField) *(bool*)value=suppressAxes;
        else if (field==g_dsTouchSwipeFields[3]) *(bool*)value=touchpadTestManager.swiping;
        else if (field==g_dsTouchSwipeFields[4]) *(ufrds::TouchpadPosition*)value=touchpadTestManager.last;
        else for (unsigned i=0;i<3;++i) if (field==g_dsTouchSwipeFields[i]) *(void**)value=touchpadTestManager.callbacks[i];
    };
    g_dsFieldSetValue=[](void*,void* field,void* value) {
        if (field==g_dsTouchSwipeFields[3]) touchpadTestManager.swiping=*(bool*)value;
        else if (field==g_dsTouchSwipeFields[4]) touchpadTestManager.last=*(ufrds::TouchpadPosition*)value;
        else check(false,"touchpad only writes the two existing swipe state fields");
    };
    for (unsigned i=0;i<5;++i) g_dsTouchSwipeFields[i]=(void*)(uintptr_t(0x61+i));
    g_dsTouchExtensionField=(void*)0x60;
    for (unsigned i=0;i<3;++i) g_dsTouchDelegateInvoke[i]=(const MethodInfo*)(uintptr_t(0x71+i));
    g_dsTouchInputAllowed=(const MethodInfo*)0x91;g_dsTouchExtensionEnabled=(const MethodInfo*)0x92;
    f_runtime_invoke=[](const MethodInfo* method,void* instance,void** args,Il2CppObject** exception)->Il2CppObject* {
        if (method==g_dsTouchInputAllowed) {
            check(!instance && args && *(int32_t*)args[0]==2,"original ReInput.IsInputAllowed uses joystick type two");
            *exception=nullptr;return (Il2CppObject*)&touchpadInputAllowed;
        }
        if (method==g_dsTouchExtensionEnabled) {
            check(instance==(void*)0x51 && !args,"original Rewired extension enabled getter ABI");
            *exception=nullptr;return (Il2CppObject*)&touchpadExtensionEnabled;
        }
        for (unsigned i=0;i<3;++i) if (method==g_dsTouchDelegateInvoke[i]) {
            check(instance==touchpadTestManager.callbacks[i],"invoke game's actual MultiAction instance");
            *exception=nullptr;++touchpadEvents[i];
            check((i==2)==(args==nullptr),"original swipe callback argument count");
            if (i<2) touchpadPositionSeen=*(ufrds::TouchpadPosition*)args[i==1?1:0];
            if (i==1) touchpadDeltaSeen=*(ufrds::TouchpadPosition*)args[0];
            return nullptr;
        }
        return fakeInvoke(method,instance,args,exception);
    };
    g_dsOriginalTouchPosition[0]=g_dsOriginalTouchPosition[1]=touchpadNativePosition;
    g_dsOriginalTouchTick=[](void* instance,const MethodInfo* method) {
        check(instance==(void*)7 && method==(void*)8,"original touch tick instance/method preserved");
        ++touchpadNativeTicks;
        // Original null-extension branch finishes an outstanding swipe.
        if (!touchpadTestManager.extension && touchpadTestManager.swiping) {
            touchpadTestManager.swiping=false;ufr_gamepad_touch_delegate(instance,2);
        }
    };
    g_dsOriginalGamepadKey=[](void*,int32_t,int32_t,const MethodInfo*)->bool{return nativeMenuKey;};
    g_dsTouchpadBridgeReady=true;g_dsDesktopCompat=false;
    g_dsConnected=true;recognized=true;testBox.value=true;suppressAxes=false;nativeMenuKey=false;
    ufr_hid_focus(true);ufr_ds_touchpad_mailbox().reset();
    ufr_gamepad_touchpad_frame()={};touchpadTestManager={};
    std::array<uint8_t,64> report{};report[0]=1;report[33]=report[37]=0x80;
    auto contact=[&](unsigned index,bool active,uint16_t x,uint16_t y) {
        uint8_t* point=report.data()+33+index*4;
        point[0]=uint8_t(index+4)|(active?0:0x80);
        point[1]=uint8_t(x);point[2]=uint8_t((x>>8)|((y&15)<<4));point[3]=uint8_t(y>>4);
    };
    g_hid.device=(void*)0x81;g_hid.transport=ufrds::Transport::USB;g_hid.stopping=false;
    auto publish=[&] {
        ufr_hid_input(nullptr,0,g_hid.device,0,1,report.data(),report.size());
        ufr_gamepad_touchpad_update((void*)7);
    };
    publish();
    check(ufr_gamepad_touchpad_frame().available && !ufr_gamepad_key((void*)7,22,0,(const MethodInfo*)8),
        "touchpad independent of desktop UI mode and Create fallback");
    report[10]=2;publish();
    check(ufr_gamepad_key((void*)7,22,0,(const MethodInfo*)8) && ufr_gamepad_key((void*)7,22,1,(const MethodInfo*)8),
        "physical touchpad click supplies held and press once per input frame");
    publish();check(!ufr_gamepad_key((void*)7,22,1,(const MethodInfo*)8),"held touchpad does not replay a press");
    report[10]=0;publish();
    check(ufr_gamepad_key((void*)7,22,2,(const MethodInfo*)8),"physical touchpad release uses its own edge");

    contact(0,true,1912,941);contact(1,true,0,0);publish();
    ufr_gamepad_touch_tick((void*)7,(const MethodInfo*)8);
    check(touchpadEvents[0]==1 && touchpadTestManager.swiping && touchpadPositionSeen.x==1 && touchpadPositionSeen.y==0,
        "missing iOS extension starts game's original MultiAction with PC normalized coordinates");
    contact(0,true,956,0);publish();ufr_gamepad_touch_tick((void*)7,(const MethodInfo*)8);
    check(touchpadEvents[1]==1 && touchpadDeltaSeen.x==-.5f && touchpadDeltaSeen.y==1 &&
        touchpadPositionSeen.x==.5f && touchpadPositionSeen.y==1 && touchpadTestManager.last.x==.5f,
        "swipe forwards exact per-frame delta and position while updating original last-position field");
    contact(0,false,956,0);publish();ufr_gamepad_touch_tick((void*)7,(const MethodInfo*)8);
    check(touchpadEvents[2]==1 && !touchpadTestManager.swiping,"slot-zero lift ends swipe even while second finger remains");
    ufr_gamepad_touch_tick((void*)7,(const MethodInfo*)8);check(touchpadEvents[2]==1,"lift invokes original end callback once");

    contact(0,true,1912,941);publish();ufr_gamepad_touch_tick((void*)7,(const MethodInfo*)8);
    suppressAxes=true;ufr_gamepad_touchpad_update((void*)7);
    check(!touchpadTestManager.swiping && touchpadEvents[2]==2,"device suppression ends bridge-owned swipe even when original input skips its tick");
    suppressAxes=false;contact(0,true,0,941);publish();ufr_gamepad_touch_tick((void*)7,(const MethodInfo*)8);
    check(touchpadEvents[0]==3 && touchpadPositionSeen.x==0,"resuming after suppression starts a fresh swipe instead of crossing old delta");
    ufr_hid_focus(false);ufr_gamepad_touchpad_update((void*)7);
    check(!touchpadTestManager.swiping && touchpadEvents[2]==3,"focus loss ends bridge-owned swipe without a touch tick");
    ufr_hid_focus(true);publish();ufr_gamepad_touch_tick((void*)7,(const MethodInfo*)8);
    touchpadInputAllowed.value=false;ufr_gamepad_touchpad_update((void*)7);
    check(!touchpadTestManager.swiping && touchpadEvents[2]==4 && !ufr_gamepad_touchpad_frame().available,
        "Rewired global input disable is preserved and ends only this bridge's swipe");
    touchpadInputAllowed.value=true;contact(0,false,0,941);publish();

    touchpadTestManager.extension=(void*)0x51;
    ufrds::TouchpadPosition point{9,9};
    check(!ufr_gamepad_touch_position<0>((void*)0x51,0,&point,(const MethodInfo*)0x52) && point.x==0 && point.y==0,
        "native getter's stale position is cleared for a lifted physical contact");
    check(ufr_gamepad_touch_position<1>((void*)0x51,1,&point,(const MethodInfo*)0x52) && point.x==0 && point.y==1,
        "both native DualSense/DS4 extension paths expose the second physical contact");
    check(!ufr_gamepad_touch_position<0>((void*)0x51,-1,&point,(const MethodInfo*)0x52),"invalid touch slot cannot alias a real contact");
    touchpadExtensionEnabled.value=false;
    check(ufr_gamepad_touch_position<0>((void*)0x51,1,&point,(const MethodInfo*)0x52) && point.x==.125f,
        "disabled original extension preserves native result rather than enabling HID touch");
    touchpadExtensionEnabled.value=true;
    ufr_gamepad_touch_tick((void*)7,(const MethodInfo*)8);check(touchpadNativeTicks==1,"existing extension keeps original game tick");
    recognized=false;
    check(ufr_gamepad_touch_position<0>((void*)0x51,1,&point,(const MethodInfo*)0x52) && point.x==.125f,
        "another selected controller preserves native touch input");
    recognized=true;suppressAxes=true;nativeMenuKey=true;
    check(ufr_gamepad_key((void*)7,22,0,(const MethodInfo*)8),"device switch suppresses touchpad override");
    suppressAxes=false;publish();ufr_hid_focus(false);
    check(!ufr_gamepad_touchpad_current((void*)7),"focus transition invalidates existing physical swipe snapshot");
    ufr_hid_focus(true);ufr_gamepad_touchpad_update((void*)7);
    check(!ufr_gamepad_touchpad_frame().available,"refocus waits for a new physical report");
    publish();g_dsConnected=false;
    check(!ufr_gamepad_touchpad_current((void*)7),"disconnect disables native touchpad override immediately");
    g_dsConnected=true;auto stale=ufr_gamepad_touchpad_frame().sample;
    ufr_ds_touchpad_mailbox().reset();
    check(!ufr_gamepad_touchpad_current((void*)7) && stale.hasReport,"new HID generation cannot reuse an old frame");
    check(touchpadNativeReads==5,"native bool/out getter is called exactly once for each query");
    g_dsTouchpadBridgeReady=false;g_dsConnected=false;g_dsOriginalGamepadKey=nullptr;
    g_dsOriginalTouchPosition[0]=g_dsOriginalTouchPosition[1]=nullptr;g_dsOriginalTouchTick=nullptr;
    g_dsFieldGetValue=previousGet;g_dsFieldSetValue=previousSet;f_runtime_invoke=previousInvoke;
    observer.target=previousTarget;observer.handle=previousHandle;
    g_hid.device=previousDevice;g_hid.transport=previousTransport;nativeMenuKey=false;
    g_dsTouchExtensionField=nullptr;std::fill(std::begin(g_dsTouchSwipeFields),std::end(g_dsTouchSwipeFields),nullptr);
    g_dsTouchInputAllowed=g_dsTouchExtensionEnabled=nullptr;
    ufr_gamepad_touchpad_frame()={};ufr_ds_touchpad_mailbox().reset();
}
