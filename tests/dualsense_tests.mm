#define UFR_TESTING 1
#include "../UnityFPSResolutionUnlocker.mm"
#include <cassert>

static void check(bool condition, const char* message)
{
    if (!condition) { fprintf(stderr, "FAIL: %s\n", message); exit(1); }
}
static std::vector<unsigned> patchThreadOperations;
static void patchThreadReleaseTests()
{
    thread_act_t threads[]={10,11,12,13};
    std::vector<bool> suspended={true,false,true,true};
    ufr_release_patch_threads(threads,4,suspended,
        +[](thread_act_t thread)->kern_return_t {patchThreadOperations.push_back(100+thread);return KERN_SUCCESS;},
        +[](ipc_space_t,mach_port_name_t thread)->kern_return_t {patchThreadOperations.push_back(200+thread);return KERN_SUCCESS;});
    check(patchThreadOperations==std::vector<unsigned>({110,112,113,210,211,212,213}),
          "native hook cleanup resumes every thread it suspended before releasing any Mach port right");
}
using MotionRelayFixture = uint32_t(*)(void*, void*);
static MotionRelayFixture motionRelayOriginal = nullptr;
static unsigned motionRelayCalls = 0;
static uint32_t motionRelayReplacement(void* self, void* buffer)
{
    ++motionRelayCalls;
    return 100 + motionRelayOriginal(self, buffer);
}
static void motionRelayTests()
{
    // Execute both relocated CBZ paths and the fall-through continuation.
    // A relay pointing the entry at its trampoline bypasses the replacement
    // and fails this test even though the original function still works.
    mach_vm_address_t page = 0;
    check(mach_vm_allocate(mach_task_self(), &page, getpagesize(), VM_FLAGS_ANYWHERE) == KERN_SUCCESS,
          "allocate executable Motion relay fixture");
    const uint32_t code[] = {
        0x39402028, 0x340000e8, 0x7940202b, 0xb40000eb,
        0x52800420, 0xd65f03c0, 0xd503201f, 0xd503201f,
        0x52800160, 0xd65f03c0, 0x528002c0, 0xd65f03c0
    };
    memcpy((void*)page, code, sizeof(code));
    sys_icache_invalidate((void*)page, sizeof(code));
    check(mprotect((void*)page, getpagesize(), PROT_READ | PROT_EXEC) == 0, "make relay fixture executable");
    auto entry = (MotionRelayFixture)page;
    alignas(8) uint8_t buffer[24]{};
    check(entry(nullptr, buffer) == 11, "unhooked first CBZ fixture");
    buffer[8] = 1;
    check(entry(nullptr, buffer) == 22, "unhooked second CBZ fixture");
    buffer[16] = 1;
    check(entry(nullptr, buffer) == 33, "unhooked fall-through fixture");
    check(ufr_trace_entry_motion_consume((void*)entry, (void*)motionRelayReplacement,
                                        (void**)&motionRelayOriginal), "install Motion branch relay");
    check(entry(nullptr, buffer) == 133, "Motion entry reaches replacement and original continuation");
    buffer[16] = 0;
    check(entry(nullptr, buffer) == 122, "Motion relay preserves second CBZ destination");
    buffer[8] = 0;
    check(entry(nullptr, buffer) == 111 && motionRelayCalls == 3, "Motion relay preserves first CBZ and wrapper calls");
    mach_vm_deallocate(mach_task_self(), (mach_vm_address_t)motionRelayOriginal, getpagesize());
    mach_vm_deallocate(mach_task_self(), page, getpagesize());
    motionRelayOriginal = nullptr;
}
__attribute__((constructor)) static void verifyConstructorInitialization()
{
    // Exercise symbol binding from the same early constructor phase as the real
    // injected library. Does not open any HID manager or physical device.
    check(ufr_hid_load_api(), "early Catalyst constructor retains all IOKit bindings");
    check(g_hid.library && g_hid.api.create && g_hid.api.setReport, "runtime initialized before async work");
}
static std::vector<ufrds::Report> reports;
static int outputResult = 0, closeCalls = 0, originalCalls = 0;
static float originalDuration = 0, originalLevel = 0;
static UFRSceTriggerEffect originalEffect;
static uint8_t originalPriority;
static uint32_t nativeEffectHandle = 0;
static int32_t nativePadHandle = -1;

struct UFRTestBox { bool value; } testBox{true};
static const uint16_t dsName[] = {'D','u','a','l','S','e','n','s','e',' ','W','i','r','e','l','e','s','s',' ','C','o','n','t','r','o','l','l','e','r'};
static bool recognized = true;
static Il2CppObject* fakeInvoke(const MethodInfo* method, void*, void**, Il2CppObject** exception)
{
    *exception = nullptr;
    if (method == g_dsJoystickGetter) return (Il2CppObject*)0x12340;
    if (method == g_dsControllerName) return recognized ? (Il2CppObject*)dsName : nullptr;
    return (Il2CppObject*)&testBox;
}
static void fakeVibrate(void*, float duration, float level, const MethodInfo*)
{ ++originalCalls; originalDuration = duration; originalLevel = level; }
static uint32_t fakeTrigger(void*, UFRSceTriggerEffect effect, uint8_t priority, const MethodInfo*)
{ ++originalCalls; originalEffect = effect; originalPriority = priority; return nativeEffectHandle; }
static void fakeEnd(void*, uint32_t, const MethodInfo*) { ++originalCalls; }
static int32_t fakePadHandle(void*, const MethodInfo*) { return nativePadHandle; }
static bool fakeTryFind(void*, const MethodInfo*) { return false; }
struct UFRPadBox { uint64_t header[2]; int32_t handle; };
static float nativeAxis = 0;
static bool suppressAxes = false, originalAxisIsLeft = false;
static void* originalAxisInstance = nullptr;
static const MethodInfo* originalAxisMethod = nullptr;
static float fakeAxis(void* instance, bool isLeft, const MethodInfo* method)
{ ++originalCalls; originalAxisInstance=instance; originalAxisIsLeft=isLeft; originalAxisMethod=method; return nativeAxis; }

static void protocolTests()
{
    ufrds::Output output{44, 88, ufrds::weapon(2,6,3), ufrds::feedback(1,2)};
    auto usb = ufrds::report(ufrds::Transport::USB, output, 0);
    check(usb.length == 48 && usb.bytes[0] == 2 && usb.bytes[1] == 0x0f && usb.bytes[2] == 0, "USB report length/flags preserve LEDs/audio");
    check(usb.bytes[3] == 44 && usb.bytes[4] == 88, "right/left motor order");
    check(usb.bytes[11] == 0x25 && usb.bytes[12] == 0x44 && usb.bytes[14] == 2, "R2 weapon wire fixture");
    const uint8_t leftFixture[] = {0x21,0xfe,3,0x48,0x92,0x24,9,0,0,0,0};
    check(!memcmp(usb.bytes.data()+22,leftFixture,11), "L2 starts at 22, all 11 bytes, independent feedback fixture");
    auto bt = ufrds::report(ufrds::Transport::Bluetooth, {}, 15);
    check(bt.length == 78 && bt.bytes[0] == 0x31 && bt.bytes[1] == 0xf0 && bt.bytes[2] == 0x10, "BT framing and sequence");
    check(ufrds::read32(bt.bytes.data()+74) == 0x7f7d904bu, "BT checksum independently computed by Python zlib");
    auto audioBT = ufrds::report(ufrds::Transport::Bluetooth, {}, 15, false);
    check(audioBT.bytes[3] == 0x0c && ufrds::read32(audioBT.bytes.data()+74) == 0xca46f532u,
          "BT trigger-only flag and independent CRC preserve native audio haptics");
    auto audioUSB = ufrds::report(ufrds::Transport::USB, output, 0, false);
    check(audioUSB.bytes[1] == 0x0c && !memcmp(audioUSB.bytes.data()+11,usb.bytes.data()+11,22),
          "USB trigger bytes unchanged without selecting classic rumble");
    auto speakerUSB = ufrds::speaker(ufrds::Transport::USB, 0);
    check(speakerUSB.bytes[1] == 0xf0 && speakerUSB.bytes[2]==0x40 && speakerUSB.bytes[5]==99 &&
          speakerUSB.bytes[6]==100 && speakerUSB.bytes[7]==0 && speakerUSB.bytes[8]==0x30 &&
          speakerUSB.bytes[37]==0,
          "PC USB speaker gain/path packet includes the default AudioControl2");
    check(ufrds::report(ufrds::Transport::Bluetooth, {}, 16).bytes[1] == 0, "BT sequence wraps at 16");
    check(ufrds::feedback(10,2) == ufrds::off() && ufrds::weapon(1,6,3) == ufrds::off() && ufrds::vibration(2,9,30) == ufrds::off(), "invalid effects release trigger");
    std::array<uint8_t,64> in{}; in[0]=1; in[5]=64; in[6]=192; in[8]=0x28; in[9]=3;
    ufrds::Input parsed;
    check(ufrds::input(ufrds::Transport::USB,1,in.data(),64,parsed) && parsed.leftTrigger==64 && parsed.rightTrigger==192 && parsed.buttons==0x320, "USB input fixture and d-pad excluded from button presses");
    check(ufrds::input(ufrds::Transport::USB,1,in.data()+1,63,parsed) && parsed.rightTrigger==192, "IOHID separately supplied report ID");
    in[8]=8;in[9]=0x10;
    check(ufrds::input(ufrds::Transport::USB,1,in.data(),64,parsed) && parsed.buttons==0x1000, "Create screenshot button has its own report bit");
    in[9]=0x20;
    check(ufrds::input(ufrds::Transport::USB,1,in.data(),64,parsed) && parsed.buttons==0x2000, "Options menu button differs from Create");
    check(!ufrds::input(ufrds::Transport::USB,1,in.data(),20,parsed) && !ufrds::input(ufrds::Transport::USB,49,in.data(),64,parsed), "short and wrong reports rejected");
    std::array<uint8_t,78> wireless{}; wireless[0]=0x31; wireless[6]=65; wireless[7]=192; wireless[9]=0x28; wireless[10]=3;
    const uint32_t checksum=0x4bc9b8e3u;
    for(unsigned i=0;i<4;++i)wireless[74+i]=uint8_t(checksum>>(8*i));
    check(ufrds::input(ufrds::Transport::Bluetooth,49,wireless.data(),78,parsed) && parsed.leftTrigger==65 && parsed.rightTrigger==192, "independent BT input/checksum fixture");
    wireless[30]^=1;
    check(!ufrds::input(ufrds::Transport::Bluetooth,49,wireless.data(),78,parsed), "corrupt BT input rejected");
    uint8_t simple[10]={1,128,128,128,128,0x28,3,0,64,192};
    check(ufrds::input(ufrds::Transport::Bluetooth,1,simple,10,parsed) && parsed.leftTrigger==64 && parsed.rightTrigger==192, "BT simple input before enhanced mode");
}
static void mixerTests()
{
    UFRDSRequests state; state.motion=true; state.adaptive=true;
    state.motor(0,.8f,.3,false,10); state.motor(1,.5f,.6,false,10);
    check(state.output(10.1,1).leftMotor==204 && state.output(10.1,1).rightMotor==128, "independent motor intensity");
    check(state.output(10.4,1).leftMotor==0 && state.output(10.4,1).rightMotor==128, "independent durations");
    state.motor(0,.2f,0,true,20);
    check(state.output(25.1,1).leftMotor==51 && state.output(20.1,1).rightMotor==0,
          "untimed native motor remains active until an explicit stop");
    state.motor(0,NAN,1,false,20); state.motor(0,1,-1,false,20);
    check(state.output(20.1,1).leftMotor==51, "invalid requests leave valid state intact");
    state.motor(0,.8f,12,false,30);
    check(state.output(40,1).leftMotor==204 && state.output(42.1,1).leftMotor==0,
          "long native duration is not replaced by a five-second cutoff");
    state.motors[0]={};state.motors[1]={};
    uint32_t low=state.trigger((void*)1,0,1,3,ufrds::feedback(1,2));
    uint32_t high=state.trigger((void*)1,0,3,2,ufrds::weapon(2,6,4));
    check(low && high && low!=high && state.output(30,1).rightTrigger[0]==0x25 && state.output(30,1).leftTrigger[0]==0x21, "opaque handles, priority and separate trigger masks");
    state.end((void*)2,high);
    check(state.output(30,1).rightTrigger[0]==0x25, "foreign owner cannot release another request");
    state.end((void*)1,high);
    check(state.output(30,1).rightTrigger[0]==0x21, "ending effect restores previous priority");
    state.end((void*)1,low); check(!state.output(30,1).active(), "ending final effect releases both triggers");
    UFRDSRequests priorities;priorities.adaptive=true;
    uint32_t first=priorities.trigger((void*)1,0,9,1,ufrds::feedback(1,2));
    uint32_t lower=priorities.trigger((void*)1,0,1,2,ufrds::weapon(2,6,4));
    check(priorities.output(0,1).rightTrigger==ufrds::off(),
          "PC global priority suppresses a lower-priority command even on the other trigger");
    uint32_t clamped=priorities.trigger((void*)1,0,255,2,ufrds::weapon(2,6,4));
    uint32_t newest=priorities.trigger((void*)1,0,9,2,ufrds::feedback(2,5));
    check(priorities.output(0,1).rightTrigger==ufrds::feedback(2,5) &&
          priorities.output(0,1).leftTrigger==ufrds::feedback(1,2),
          "PC clamps priority to nine, newest equal priority wins and unmasked trigger state persists");
    priorities.end((void*)1,newest);priorities.end((void*)1,clamped);priorities.end((void*)1,first);
    check(priorities.output(0,1).rightTrigger==ufrds::weapon(2,6,4),
          "ending global winner reapplies the newest command in the highest remaining bucket");
    priorities.end((void*)1,lower);
    check(!priorities.output(0,1).active(),"final PC trigger release sends OFF to both sides");
    UFRDSRequests directChannel;
    directChannel.adaptive = true;
    uint32_t highNative = directChannel.trigger((void*)1, 0, 9, 2, ufrds::weapon(2, 6, 4));
    directChannel.end((void*)1, highNative);
    const uint32_t directNextHandle = directChannel.nextHandle;
    const uint64_t directSequence = directChannel.triggerSequence;
    directChannel.applyDirectTrigger(2, ufrds::feedback(1, 3));
    check(directChannel.triggers.empty() && directChannel.maxPriority == 9 &&
          directChannel.nextHandle == directNextHandle && directChannel.appliedTriggers[1] == ufrds::feedback(1, 3) &&
          directChannel.triggerSequence == directSequence + 1,
          "Rewired direct trigger bypasses historical ScePad priority and handle state");
    directChannel.applyDirectTrigger(2, ufrds::off());
    check(directChannel.appliedTriggers[1] == ufrds::off() && directChannel.maxPriority == 9 &&
          directChannel.nextHandle == directNextHandle,
          "Rewired direct Off releases the selected side without changing ScePad priority");
    UFRDSRequests zeroPriority;zeroPriority.adaptive=true;
    auto zero=zeroPriority.trigger((void*)1,0,0,3,ufrds::feedback(1,2));
    auto winner=zeroPriority.trigger((void*)1,0,5,3,ufrds::weapon(2,6,4));
    zeroPriority.end((void*)1,winner);
    check(zeroPriority.output(0,1).leftTrigger==ufrds::weapon(2,6,4),
          "PC Update scans priorities nine through one and does not restore the zero bucket");
    zeroPriority.trigger((void*)1,0,4,3,ufrds::feedback(2,3));
    check(zeroPriority.output(0,1).leftTrigger==ufrds::weapon(2,6,4),
          "PC retains max priority when the update scan finds only priority zero");
    zeroPriority.end((void*)1,zero);zeroPriority.clear();
    zeroPriority.trigger((void*)1,0,0,3,ufrds::feedback(1,2));
    check(zeroPriority.output(0,1).leftTrigger==ufrds::feedback(1,2),
          "controller reset clears the retained PC max priority");
    state.trigger((void*)1,0,1,1,ufrds::feedback(1,3)); state.focused=false;
    check(!state.output(30,1).active(), "background output is fully neutral");
    UFRSceTriggerEffect effect{};effect.mask=3;
    ufrds::Trigger decoded;
    for (uint32_t mode=0;mode<7;++mode) {
        effect.mode=mode; effect.parameters[0]=2; effect.parameters[1]=6; effect.parameters[2]=4; effect.parameters[3]=5; effect.parameters[10]=30;
        check(ufr_gamepad_effect(effect,decoded), "all seven native trigger modes decoded");
    }
    effect.mode=99;check(!ufr_gamepad_effect(effect,decoded), "unknown native modes skipped");

    UFRRewiredTriggerEffectData rewired{};
    rewired.type = 1; rewired.values[0] = 1; rewired.values[1] = 4;
    check(ufr_gamepad_rewired_effect(rewired, decoded) && decoded == ufrds::feedback(1, 4),
          "Rewired Feedback maps to the native R2 resistance positions");
    rewired = {}; rewired.type = 2; rewired.values[0] = 2; rewired.values[1] = 6; rewired.values[2] = 3;
    check(ufr_gamepad_rewired_effect(rewired, decoded) && decoded == ufrds::weapon(2, 6, 3),
          "Rewired Weapon maps to the native trigger endpoints");
    rewired = {}; rewired.type = 3; rewired.values[0] = 2; rewired.values[1] = 5; rewired.frequency = 30;
    check(ufr_gamepad_rewired_effect(rewired, decoded) && decoded == ufrds::vibration(2, 5, 30),
          "Rewired Vibration preserves amplitude and frequency");
    rewired = {}; rewired.type = 4;
    for (unsigned i = 0; i < 10; ++i) rewired.values[i] = uint8_t(i % 9);
    std::array<uint8_t, 10> positions{};
    std::copy(std::begin(rewired.values), std::end(rewired.values), positions.begin());
    check(ufr_gamepad_rewired_effect(rewired, decoded) && decoded == ufrds::positions(positions),
          "Rewired MultiplePositionFeedback preserves all ten zones");
    rewired = {}; rewired.type = 5; rewired.values[0] = 2; rewired.values[1] = 7;
    rewired.values[2] = 3; rewired.values[3] = 6;
    check(ufr_gamepad_rewired_effect(rewired, decoded) && decoded == ufrds::slope(2, 7, 3, 6),
          "Rewired SlopeFeedback preserves both endpoint strengths");
    rewired = {}; rewired.type = 6; rewired.frequency = 30;
    for (unsigned i = 0; i < 10; ++i) rewired.values[i] = uint8_t((i + 1) % 9);
    std::copy(std::begin(rewired.values), std::end(rewired.values), positions.begin());
    check(ufr_gamepad_rewired_effect(rewired, decoded) && decoded == ufrds::positions(positions, 30),
          "Rewired MultiplePositionVibration preserves frequency and zones");
    rewired = {}; check(ufr_gamepad_rewired_effect(rewired, decoded) && decoded == ufrds::off(),
                        "Rewired Off releases the selected trigger");
    rewired.type = 99; check(!ufr_gamepad_rewired_effect(rewired, decoded),
                              "unknown Rewired trigger effects are skipped");
    rewired = {}; rewired.type = 1; rewired.values[0] = 10; rewired.values[1] = 4;
    check(!ufr_gamepad_rewired_effect(rewired, decoded), "Rewired Feedback rejects an out-of-range position");
    rewired = {}; rewired.type = 2; rewired.values[0] = 2; rewired.values[1] = 6;
    check(!ufr_gamepad_rewired_effect(rewired, decoded), "Rewired Weapon rejects zero strength");
    rewired = {}; rewired.type = 3; rewired.values[0] = 2; rewired.values[1] = 5;
    check(!ufr_gamepad_rewired_effect(rewired, decoded), "Rewired Vibration rejects zero frequency");
    rewired = {}; rewired.type = 6; rewired.frequency = 0;
    check(!ufr_gamepad_rewired_effect(rewired, decoded),
          "Rewired MultiplePositionVibration rejects zero frequency");
    size_t positionDataOffset = 99;
    check(ufr_gamepad_rewired_positions_data_offset(2 * sizeof(void*), 2 * sizeof(void*) + 9, 0, 0,
                                                    positionDataOffset) && positionDataOffset == 0,
          "Rewired PositionValueSet accepts boxed field offsets relative to the object header");
    check(ufr_gamepad_rewired_positions_data_offset(0, 9, 0, 0, positionDataOffset) && positionDataOffset == 0,
          "Rewired PositionValueSet accepts unboxed value-type field offsets");
    check(!ufr_gamepad_rewired_positions_data_offset(4, 13, 0, 0, positionDataOffset) &&
          !ufr_gamepad_rewired_positions_data_offset(0, 9, 0x10, 0, positionDataOffset),
          "Rewired PositionValueSet rejects unverified or static field layouts");
}
static float (*floatOriginal)(float,float);
static float floatReplacement(float a,float b) { return floatOriginal(a,b)*2; }
static void floatHookTests()
{
    const uint32_t fixture[]={0x6dbd23e9,0xa9014ff4,0xa9027bfd,0x910083fd,0x1e212800,0xa9427bfd,0xa9414ff4,0x6cc323e9,0xd65f03c0};
    void* memory=mmap(nullptr,getpagesize(),PROT_READ|PROT_WRITE,MAP_ANON|MAP_PRIVATE,-1,0);
    check(memory!=MAP_FAILED,"allocate float ABI fixture");
    memcpy(memory,fixture,sizeof(fixture));memcpy((uint8_t*)memory+256,fixture,sizeof(fixture));
    sys_icache_invalidate(memory,512);check(!mprotect(memory,getpagesize(),PROT_READ|PROT_EXEC),"float fixture RX");
    for (unsigned far=0;far<2;++far) {
        auto function=(float(*)(float,float))((uint8_t*)memory+far*256);floatOriginal=nullptr;
        check(function(1.25f,2.5f)==3.75f,"unmodified float ABI fixture");
        check(ufr_trace_entry((void*)function,(void*)floatReplacement,(void**)&floatOriginal,"DualSense float ABI",!far),"real game FP prologue accepted for near/far hook");
        check(function(1.25f,2.5f)==7.5f,"float arguments/result and saved FP registers preserved");
    }
    munmap(memory,getpagesize());
}
static void runtimeTests()
{
    g_hid.api.property=[](void* d,CFStringRef key)->CFTypeRef{return CFDictionaryGetValue((CFDictionaryRef)d,key);};
    g_hid.api.deviceOpen=[](void*,uint32_t options)->int32_t{check(options==0,"never seize input device");return 0;};
    g_hid.api.deviceClose=[](void*,uint32_t)->int32_t{++closeCalls;return 0;};
    g_hid.api.setReport=[](void*,uint32_t type,CFIndex id,const uint8_t* data,CFIndex length)->int32_t{
        check(type==1 && id==data[0],"IOHID output report type and ID");
        ufrds::Report r;r.length=(size_t)length;memcpy(r.bytes.data(),data,r.length);reports.push_back(r);return outputResult;
    };
    NSDictionary* device=@{@"Transport":@"USB"};
    ufr_hid_attach(nullptr,0,nullptr,(__bridge void*)device);
    check(g_dsConnected && g_dsOutputReady && reports.size()==1 && reports[0].bytes[11]==5 && reports[0].bytes[22]==5,"connected device starts neutral with successful output capability");
    uint8_t input[64]={1};input[5]=64;input[6]=192;
    ufr_hid_input(nullptr,0,(__bridge void*)device,0,1,input,64);
    check(g_hid.inputs==1 && g_hid.input.rightTrigger==192,"real callback dispatch to active controller");
    g_dsCrossSnapshot=0; input[8]=0x28;
    ufr_hid_input(nullptr,0,(__bridge void*)device,0,1,input,64);
    ufr_hid_input(nullptr,0,(__bridge void*)device,0,1,input,64);
    check(uint32_t(g_dsCrossSnapshot.load())==1 && g_dsPhysicalButtons==0x20,
          "physical Cross press observed once across held reports with timestamp");
    input[8]=8; ufr_hid_input(nullptr,0,(__bridge void*)device,0,1,input,64);
    input[8]=0x28; ufr_hid_input(nullptr,0,(__bridge void*)device,0,1,input,64);
    check(uint32_t(g_dsCrossSnapshot.load())==2, "brief release and re-press remain visible between trace samples");
    ufr_hid_settings(true,true);
    g_dsJoystickGetter=(const MethodInfo*)1;g_dsUsingController=(const MethodInfo*)2;g_dsControllerName=(const MethodInfo*)3;
    f_runtime_invoke=fakeInvoke;
    f_object_unbox=[](Il2CppObject* o)->void*{return &((UFRTestBox*)o)->value;};
    f_string_length=[](Il2CppObject*)->int32_t{return sizeof(dsName)/sizeof(*dsName);};
    f_string_chars=[](Il2CppObject*)->uint16_t*{return const_cast<uint16_t*>(dsName);};
    g_dsOriginalVibrateController=fakeVibrate;
    ufr_gamepad_vibrate((void*)1,.2f,.7f,nullptr);
    check(originalCalls==1 && originalDuration==.2f && originalLevel==.7f,"original game vibration function called once with unchanged parameters");
    check(g_dsRequests.output(since_start(),1).leftMotor==178,"native game vibration forwarded to HID state");
    recognized=false;ufr_hid_stop_motors();ufr_gamepad_vibrate((void*)1,.2f,.7f,nullptr);
    check(originalCalls==2 && !g_dsRequests.output(since_start(),1).active(),"other controllers receive original call without DualSense output");
    recognized=true;g_dsActiveJoystick=true;
    g_dsOriginalSetTrigger=fakeTrigger;g_dsOriginalEndTrigger=fakeEnd;
    UFRSceTriggerEffect effect{{2,6,3},2,2};
    uint32_t handle=ufr_gamepad_trigger((void*)7,effect,4,nullptr);
    check(handle && originalPriority==4 && !memcmp(&effect,&originalEffect,16),"native 16-byte trigger ABI and original parameters preserved");
    check(g_dsRequests.output(since_start(),1).rightTrigger[0]==0x25,"native trigger event forwarded");
    ufr_gamepad_end_trigger((void*)7,handle,nullptr);check(!g_dsRequests.output(since_start(),1).active(),"native EndTriggerEffect releases virtual handle");
    UFRSceTriggerEffect slope{{2,7,3,6},2,5};
    uint32_t slopeHandle=ufr_gamepad_trigger((void*)8,slope,4,nullptr);
    auto slopeWire=g_dsRequests.output(since_start(),1).rightTrigger;
    check(slopeWire[0]==0x22 && slopeWire[1]==0x84 && slopeWire[2]==0 && slopeWire[3]==0x2a,
          "slopeFeedback maps to native 0x22 endpoint zones and packed strengths");
    ufr_gamepad_end_trigger((void*)8,slopeHandle,nullptr);
    nativeEffectHandle=42; handle=ufr_gamepad_trigger((void*)7,effect,4,nullptr);
    check(handle==42,"preserve nonzero native effect handle");
    g_dsOriginalPadHandle=fakePadHandle;
    check(ufr_gamepad_pad_handle((void*)7,nullptr)==0,"connected implemented HID backend supplies missing ScePad handle");
    nativePadHandle=12;check(ufr_gamepad_pad_handle((void*)7,nullptr)==12,"valid original ScePad handle unchanged");
    nativePadHandle=-1;g_dsConnected=false;
    check(ufr_gamepad_pad_handle((void*)7,nullptr)==-1,"no bridge handle without a physical controller");
    g_dsConnected=true;g_dsActiveJoystick=false;
    check(ufr_gamepad_pad_handle((void*)7,nullptr)==-1,"other selected controllers keep original missing handle");
    g_dsActiveJoystick=true;g_dsOriginalEndTrigger=nullptr;
    check(ufr_gamepad_pad_handle((void*)7,nullptr)==-1,"no capability without matching trigger release hook");
    g_dsOriginalEndTrigger=fakeEnd;
    UFRPadBox padBox{{0,0},-1};
    g_dsOriginalTryFindPad=fakeTryFind;g_dsPadHandleField=(void*)1;g_dsPadHandleOffset=offsetof(UFRPadBox,handle);
    g_dsConnected=true;g_dsActiveJoystick=true;
    unsetenv("UFR_HID_SPEAKER");unsetenv("UFR_HID_AUDIO");
    check(!ufr_gamepad_try_find_pad(&padBox,nullptr) && padBox.handle==-1,
          "default does not fabricate an internal ScePad speaker handle");
    setenv("UFR_HID_AUDIO","1",1);
    setenv("UFR_HID_AUDIO","1",1); setenv("UFR_HID_SPEAKER","1",1);
    g_audioSpeakerBackendReady=false;
    check(!ufr_gamepad_try_find_pad(&padBox,nullptr) && padBox.handle==-1,
          "speaker opt-in waits for the verified native speaker backend");
    g_audioSpeakerBackendReady=true;
    check(ufr_gamepad_try_find_pad(&padBox,nullptr) && padBox.handle==0,
          "verified speaker backend permits the internal fallback handle");
    g_audioSpeakerBackendReady=false;
    unsetenv("UFR_HID_SPEAKER");unsetenv("UFR_HID_AUDIO");
    padBox.handle=12;
    check(!ufr_gamepad_try_find_pad(&padBox,nullptr) && padBox.handle==12,"valid internal ScePad handle is preserved");
    padBox.handle=-1;g_dsConnected=false;
    check(!ufr_gamepad_try_find_pad(&padBox,nullptr) && padBox.handle==-1,"TryFindSensePadHandle does not invent a disconnected handle");
    g_dsConnected=true;g_dsPadHandleField=nullptr;
    testBox.value=false;check(!ufr_gamepad_current_dualsense((void*)1),"keyboard input detected");
    check(!g_dsRequests.output(since_start(),1).active(),"switching away releases previous trigger effects");
    testBox.value=true;g_dsActiveJoystick=true;
    ufr_hid_motor(0,1,.5);ufr_hid_settings(false,false);
    check(!g_dsRequests.output(since_start(),1).active(),"game settings off clear effects");
    ufr_hid_settings(true,true);ufr_hid_motor(0,1,.5);ufr_hid_focus(false);
    check(!g_dsRequests.output(since_start(),1).active(),"losing focus clears requests");
    auto before=g_hid.writes;outputResult=-1;
    check(!ufr_hid_write({}) && !g_dsOutputReady && g_hid.writes==before && g_hid.writeErrors==1,"failed writes revoke output capability and are not counted as success");
    outputResult=0;
    g_dsMotionEngine=true;
    ufr_hid_write({0,0,ufrds::weapon(2,6,3),ufrds::off()});
    check(g_dsOutputReady && reports.back().bytes[1]==0x0c,"successful retry restores output capability and preserves active native audio haptics");
    ufr_hid_write({22,0,ufrds::off(),ufrds::off()});
    check(reports.back().bytes[1]==0x0f,"nonzero legacy motor request still selects rumble");
    ufr_hid_write({});
    check(reports.back().bytes[1]==0x0c,"motor stop immediately restores audio haptics mode");
    ufr_hid_write({});
    check(reports.back().bytes[1]==0x0c,"later trigger-only report no longer forces rumble but keeps audio haptics selected");
    // A live four-channel stream is accepted silently by a muted controller.
    // Exercise the actual HID timer: unchanged neutral effects must still
    // restore the hardware audio path, without inventing motor commands.
    setenv("UFR_HID_AUDIO","1",1);setenv("UFR_HID_HAPTICS_PCM","1",1);
    auto& pcm=ufr_haptics_runtime();pcm.state=2;g_dsMotionPcmReady=true;
    ufr_hid_focus(true);ufr_hid_selection(true);ufr_hid_settings(true,true);
    g_dsRequests.clear();g_hid.retryAfter=0;g_hid.lastInput=since_start();
    ufr_hid_write({});g_hid.triggerSequence=g_dsRequests.triggerSequence;
    size_t pcmReports=reports.size();ufr_hid_tick();
    check(reports.size()==pcmReports+1 && reports.back().length==48 &&
          reports.back().bytes[0]==2 && reports.back().bytes[1]==0 &&
          reports.back().bytes[2]==2 && reports.back().bytes[10]==0,
          "first qualified USB PCM timer tick unmutes the physical audio actuators even when effects are unchanged");
    for(size_t i=3;i<48;++i)check(reports.back().bytes[i]==0,
          "PCM hardware refresh never enables fabricated motors, trigger updates, audio gain or preamp changes");
    pcmReports=reports.size();ufr_hid_tick();
    check(reports.size()==pcmReports,"PCM power refresh is bounded instead of sent on every HID tick");
    usleep(260000);g_hid.lastInput=since_start();ufr_hid_tick();
    check(reports.size()==pcmReports+1 && reports.back().bytes[2]==2,
          "unchanged live PCM session periodically recovers hardware mute or mode changes");
    pcmReports=reports.size();++g_dsPcmHardwareEpoch;ufr_hid_tick();
    check(reports.size()==pcmReports+1 && reports.back().length==48,
          "native sink reinitialization forces PCM re-arm before the periodic deadline");
    auto noPcmRefresh=[](const char* reason) {
        size_t before=reports.size();ufr_hid_tick();
        check(std::none_of(reports.begin()+before,reports.end(),[](const auto& r){return r.length==48;}),reason);
    };
    ufr_hid_focus(false);noPcmRefresh("focus loss cannot keep a controller audio session powered");
    ufr_hid_focus(true);pcmReports=reports.size();ufr_hid_tick();
    check(reports.size()==pcmReports+1 && reports.back().length==48,"focus recovery immediately restores the eligible PCM path");
    ufr_hid_selection(false);noPcmRefresh("another selected controller cannot acquire USB PCM mode");
    ufr_hid_selection(true);ufr_hid_tick();
    ufr_hid_settings(false,true);noPcmRefresh("disabled game motion setting stops Motion-only PCM refreshes");
    ufr_hid_settings(true,true);ufr_hid_tick();
    g_hid.transport=ufrds::Transport::Bluetooth;
    noPcmRefresh("USB PCM power report is never sent to a Bluetooth controller");
    g_hid.transport=ufrds::Transport::USB;ufr_hid_tick();
    g_hid.lastInput=since_start()-2;
    noPcmRefresh("stale HID input cannot keep the physical audio path claimed");
    g_hid.lastInput=since_start();ufr_hid_tick();
    auto trigger=g_dsRequests.trigger((void*)7,0,4,2,ufrds::weapon(2,6,3));
    ufr_hid_tick();pcmReports=reports.size();++g_dsPcmHardwareEpoch;ufr_hid_tick();
    check(reports.size()==pcmReports+1 && reports.back().bytes[1]==0 &&
          reports.back().bytes[11]==0 && reports.back().bytes[22]==0 &&
          g_hid.last.rightTrigger[0]==0x25,
          "PCM re-arm does not validate or replace an authored adaptive trigger effect");
    g_dsRequests.motor(0,.5f,0,false,since_start());pcmReports=reports.size();ufr_hid_tick();
    check(reports.size()==pcmReports+1 && reports.back().length==48 && reports.back().bytes[1]==0x0f,
          "authored nonzero classic motor event retains exclusive actuator mode");
    ++g_dsPcmHardwareEpoch;noPcmRefresh("PCM reinitialization cannot override an active classic motor request");
    g_dsRequests.motor(0,0,0,false,since_start());pcmReports=reports.size();ufr_hid_tick();
    check(reports.size()==pcmReports+2 && reports[pcmReports].bytes[1]==0x0c && reports.back().length==48,
          "classic motor stop restores original PCM immediately without waiting for another effect");
    g_dsRequests.end((void*)7,trigger);ufr_hid_tick();
    g_dsMotionPcmReady=false;noPcmRefresh("unqualified Motion sink cannot unmute the USB path");
    setenv("UFR_HID_SPEAKER","1",1);g_audioSpeakerSourceActive=true;ufr_hid_settings(false,true);
    pcmReports=reports.size();ufr_hid_tick();
    check(reports.size()>pcmReports && reports.back().length==48,
          "qualified original speaker PCM remains available with game vibration disabled");
    g_audioSpeakerSourceActive=false;unsetenv("UFR_HID_SPEAKER");
    ufr_hid_settings(true,true);g_dsMotionPcmReady=true;ufr_hid_tick();
    ++g_dsPcmHardwareEpoch;outputResult=-1;pcmReports=reports.size();auto errors=g_hid.writeErrors;ufr_hid_tick();
    check(reports.size()==pcmReports+1 && !g_dsOutputReady && g_hid.writeErrors==errors+1,
          "failed PCM hardware report revokes readiness and records the device error");
    pcmReports=reports.size();ufr_hid_tick();
    check(reports.size()==pcmReports,"PCM hardware errors obey the normal device retry backoff");
    outputResult=0;g_hid.retryAfter=0;ufr_hid_tick();
    check(g_dsOutputReady && reports.back().length==48 && g_hid.pcmHardwareEpoch==g_dsPcmHardwareEpoch,
          "successful retry restores the current PCM generation instead of accepting a failed enable");
    pcm.state=0;g_dsMotionPcmReady=false;
    noPcmRefresh("stopped CoreAudio output cannot refresh controller PCM power");
    unsetenv("UFR_HID_HAPTICS_PCM");unsetenv("UFR_HID_AUDIO");
    g_dsMotionEngine=false;
    ufr_hid_detach(nullptr,0,nullptr,(__bridge void*)device);
    check(!g_dsConnected && !g_dsOutputReady && !g_hid.device && closeCalls==1,"disconnect revokes capability, closes and releases retained device");
    ufr_hid_attach(nullptr,0,nullptr,(__bridge void*)device);check(g_dsConnected,"reconnect after first discovery succeeds");
    ufr_hid_detach(nullptr,0,nullptr,(__bridge void*)device);
}
static void capabilityOutputTests()
{
    NSDictionary* device=@{ @"Transport": @"USB" };
    ufr_hid_attach(nullptr,0,nullptr,(__bridge void*)device);
    g_dsActiveJoystick=true; ufr_hid_focus(true); outputResult=0;
    check(ufr_hid_set_lightbar(0x11,0x22,0x33) && ufr_hid_set_player_leds(0x15) && ufr_hid_set_mute_led(true),
          "connected selected DualSense accepts lightbar/player/mute LED requests");
    auto output=g_dsRequests.output(since_start(),1);
    check(output.lightbar.lightbar && output.lightbar.player && output.lightbar.muteLed,
          "LED requests remain in one coherent output snapshot");
    check(ufr_hid_write(output) && reports.back().bytes[2] == (ufrds::kValidFlag1MuteButtonLed | ufrds::kValidFlag1Lightbar | ufrds::kValidFlag1PlayerLeds) &&
          reports.back().bytes[43] == 2 && reports.back().bytes[44] == 0x15 && reports.back().bytes[45] == 0x11 &&
          reports.back().bytes[46] == 0x22 && reports.back().bytes[47] == 0x33,
          "HID output merges PC lightbar/player/mute fields without losing flags");
    ufr_hid_clear();
    auto releaseOutput=g_dsRequests.output(since_start(),1);
    check(releaseOutput.lightbar.releaseLeds && ufr_hid_write(releaseOutput) &&
          (reports.back().bytes[2] & ufrds::kValidFlag1ReleaseLeds),
          "clearing focus state emits one hardware LED release report");
    setenv("UFR_HID_AUDIO","1",1); setenv("UFR_HID_SPEAKER","1",1);
    check(ufr_hid_set_volume_gain(14,9,8), "PC volume-gain request accepts three logical hardware fields");
    auto volumeOutput=g_dsRequests.output(since_start(),1); ufr_hid_write(volumeOutput);
    check(reports.back().bytes[5] == ufrds::headphoneVolumeLUT[9] && reports.back().bytes[6] == ufrds::speakerVolumeLUT[14] &&
          reports.back().bytes[7] == ufrds::microphoneVolumeLUT[8], "volume-gain request maps to native independent LUT bytes");
    // A sentinel speaker field must not suppress a changed headphone/mic
    // update from the HID tick scheduler.
    g_dsSpeakerVolume.store(127); g_dsHeadphoneVolume.store(127); g_dsMicrophoneVolume.store(0);
    g_hid.speakerVolume=127; g_hid.sentAudioPath=g_hid.audioPath; g_hid.sentVolumeGainSequence=g_dsVolumeGainSequence.load();
    g_hid.lastInput=since_start(); g_hid.sent=true; g_dsOutputReady.store(true);
    auto beforeGainReports=reports.size();
    check(ufr_hid_set_volume_gain(255,9,8), "partial volume-gain request is accepted");
    ufr_hid_tick();
    check(reports.size()>beforeGainReports && g_hid.sentVolumeGainSequence==g_dsVolumeGainSequence.load(),
          "partial volume-gain update schedules a HID report even when speaker volume is unchanged");
    g_dsOriginalSpeakerVolume=+[](void*, uint8_t, const MethodInfo*) {};
    ufr_gamepad_speaker_volume(nullptr, 255, nullptr);
    g_dsOriginalSpeakerVolume=nullptr;
    check(g_dsSpeakerVolume.load()==127 && g_dsHeadphoneVolume.load()==9 && g_dsMicrophoneVolume.load()==0,
          "PC speaker sentinel keeps both output gains and clears mic gain");
    // A physical headset route is automatic until the game explicitly asks
    // for a path; the periodic tick must not erase the automatic route.
    g_dsAudioPathExplicit.store(false); g_dsJackKnown.store(1); g_dsJackConnected.store(1);
    g_dsAudioPathRequested.store(3); ufr_hid_tick();
    check(g_hid.audioPath==0, "headset insertion keeps the automatic controller audio path");
    unsetenv("UFR_HID_SPEAKER"); unsetenv("UFR_HID_AUDIO");
    g_hid.input.motionKnown=true; g_hid.input.gyro={100,-200,300}; g_hid.input.accel={400,-500,600};
    g_dsCurrentGyro[0].store(100); g_dsCurrentGyro[1].store(-200); g_dsCurrentGyro[2].store(300);
    g_dsCurrentAccel[0].store(400); g_dsCurrentAccel[1].store(-500); g_dsCurrentAccel[2].store(600);
    g_dsCurrentMotionKnown.store(true);
    check(ufr_hid_reset_orientation() && g_dsOrientationResets.load() != 0,
          "ResetOrientation captures current sensor offsets only after a real motion report");
    check(ufr_hid_set_motion_sensor(false) && !g_dsMotionSensorEnabled.load(),
          "motion sensor state setter records the requested state");
    g_dsActiveJoystick=false; g_dsConnected=false;
    check(!ufr_hid_set_lightbar(1,2,3), "LED requests reject without a connected DualSense");
    g_dsConnected=true;
    g_dsMotionPcmReady.store(true); g_audioSpeakerSourceActive.store(true);
    ufr_hid_detach(nullptr,0,nullptr,(__bridge void*)device); g_dsActiveJoystick=false;
    check(!g_hid.input.motionKnown && g_dsJackKnown.load()==-1 && !g_dsMotionPcmReady.load() &&
          !g_audioSpeakerSourceActive.load(), "disconnect clears sensor, route and PCM source state");
}
static void triggerInputTests()
{
    g_dsOriginalTriggerAxis=fakeAxis;g_dsDesktopCompat=true;
    g_dsSuppressActionsField=(void*)4;
    g_dsFieldGetValue=[](void*,void*,void* value){*(bool*)value=suppressAxes;};
    g_dsConnected=true;recognized=true;testBox.value=true;ufr_hid_focus(true);
    uint64_t time=uint64_t((since_start()+1)*1000);
    g_dsInputSnapshot=(time<<16)|(uint64_t(64)<<8)|255;
    void* instance=(void*)7;const MethodInfo* method=(const MethodInfo*)8;
    int before=originalCalls;
    check(ufr_gamepad_trigger_axis(instance,false,method)==1,"desktop R2 reads a real fresh physical press when native axis is zero");
    check(originalCalls==before+1 && originalAxisInstance==instance && !originalAxisIsLeft && originalAxisMethod==method,
          "original analog-axis ABI, direction and method preserved exactly once");
    check(std::fabs(ufr_gamepad_trigger_axis(instance,true,method)-64.f/255)<1e-6 && originalAxisIsLeft,"L2 and R2 remain independent");
    nativeAxis=.4f;check(ufr_gamepad_trigger_axis(instance,false,method)==.4f,"valid calibrated native trigger value unchanged");
    nativeAxis=NAN;check(std::isnan(ufr_gamepad_trigger_axis(instance,false,method)),"invalid native result is not silently replaced");
    nativeAxis=0;suppressAxes=true;
    check(ufr_gamepad_trigger_axis(instance,false,method)==0,"device-switch suppression blocks physical trigger input");
    suppressAxes=false;testBox.value=false;
    check(ufr_gamepad_trigger_axis(instance,false,method)==0,"keyboard mode cannot trigger controller actions");
    testBox.value=true;recognized=false;
    check(ufr_gamepad_trigger_axis(instance,false,method)==0,"unrelated selected controllers never receive DualSense axes");
    recognized=true;g_dsDesktopCompat=false;
    check(ufr_gamepad_trigger_axis(instance,false,method)==0,"unmodified UI input path remains original");
    g_dsDesktopCompat=true;g_dsInputSnapshot=0;
    check(ufr_gamepad_trigger_axis(instance,false,method)==0,"missing and stale HID snapshots cannot synthesize an action");
    g_dsInputSnapshot=(time<<16)|255;g_dsConnected=false;
    check(ufr_gamepad_trigger_axis(instance,false,method)==0,"disconnected device cannot contribute an axis");
    g_dsConnected=true;ufr_hid_focus(false);
    check(ufr_gamepad_trigger_axis(instance,false,method)==0,"background controller input remains suppressed");
    ufr_hid_focus(true);g_dsInputSnapshot=(time<<16);
    check(ufr_gamepad_trigger_axis(instance,false,method)==0,"released physical trigger returns zero without a latched press");
    g_dsConnected=false;g_dsDesktopCompat=false;
}
static void inputObserverTests()
{
    auto& observer = ufr_ds_input_observer();
    static Il2CppObject* observed = nullptr;
    static unsigned allocations = 0, releases = 0;
    observer.weak = [](Il2CppObject* object, bool resurrection)->uint32_t {
        check(!resurrection, "input observation does not keep disposed managers alive");
        observed = object; return ++allocations;
    };
    observer.target = [](uint32_t)->Il2CppObject* { return observed; };
    observer.release = [](uint32_t) { ++releases; };
    g_dsDesktopCompat = true;
    ufr_gamepad_remember_input((void*)1); ufr_gamepad_remember_input((void*)1);
    check(allocations == 1 && releases == 0, "frame observation reuses its weak handle");
    ufr_gamepad_remember_input((void*)2);
    check(allocations == 2 && releases == 1 && ufr_gamepad_observed_input() == (void*)2,
          "replaced input manager releases the old weak handle");
    observed = nullptr;
    check(!ufr_gamepad_observed_input(), "collected input manager is never dereferenced");
    g_dsOriginalInputCheck = [](void* instance, const MethodInfo* method) {
        check(instance == (void*)3 && method == (void*)4, "input checker parameters preserved"); ++originalCalls;
    };
    g_dsOriginalInputUpdate = g_dsOriginalInputCheck;
    int before = originalCalls;
    ufr_gamepad_input_update((void*)3, (const MethodInfo*)4);
    ufr_gamepad_input_check((void*)3, (const MethodInfo*)4);
    check(originalCalls == before + 2 && g_dsInputUpdateCalls == 1 && g_dsInputCheckCalls == 1,
          "read-only observers call each original update exactly once");
    observer.weak = nullptr; observer.target = nullptr; observer.release = nullptr; observer.handle = 0;
    g_dsDesktopCompat = false;
}
static void luaReaderTests()
{
    struct ReaderData { unsigned calls = 0; } data;
    auto reader = +[](void* state, void* user, size_t* size)->const char* {
        check(state == (void*)7, "Lua reader state remains unchanged");
        auto& value = *(ReaderData*)user;
        static const char* chunks[] = {"first", "second", nullptr};
        const char* bytes = chunks[value.calls++];
        *size = bytes ? strlen(bytes) : 0;
        return bytes;
    };
    UFRLuaReadObservation observation{reader, &data, [NSMutableData data]};
    size_t size = 0;
    check(!strcmp(ufr_gamepad_lua_observe_reader((void*)7, &observation, &size), "first") && size == 5,
          "decoded reader preserves original pointer and length");
    check(!strcmp(ufr_gamepad_lua_observe_reader((void*)7, &observation, &size), "second") && size == 6,
          "decoded reader preserves subsequent chunks");
    check(!ufr_gamepad_lua_observe_reader((void*)7, &observation, &size) && size == 0 && data.calls == 3,
          "decoded reader invokes each original read exactly once including EOF");
    check(observation.bytes.length == 11 && !memcmp(observation.bytes.bytes, "firstsecond", 11),
          "observation concatenates without altering Lua bytes");
    g_dsOriginalLuaLoadNative = [](void* state, UFRLuaReader supplied, void* user, const char* name, const char* mode)->int {
        check(state == (void*)7 && !strcmp(mode, "bt"), "native Lua load parameters preserved");
        size_t length = 0;
        const char* bytes = supplied(state, user, &length);
        if (!strcmp(name, "@ufr-readonly-gacha-inspect") && g_dsFixedLuaInspection)
            check(bytes == kUFRGachaLuaInspection && length == strlen(kUFRGachaLuaInspection), "only compiled diagnostic chunk supplied directly");
        else check(bytes && !strcmp(bytes, "first") && length == 5, "ordinary game reader retained");
        ++originalCalls; return 77;
    };
    int before = originalCalls;
    data.calls = 0;
    check(ufr_gamepad_lua_native_load((void*)7, reader, &data, "@ufr-readonly-gacha-inspect", "bt") == 77 && data.calls == 1,
          "diagnostic name alone cannot replace a game's decoder");
    ++g_dsFixedLuaInspection; data.calls = 0;
    check(ufr_gamepad_lua_native_load((void*)7, reader, &data, "other-game-chunk", "bt") == 77 && data.calls == 1,
          "inspection scope leaves other chunks unchanged");
    check(ufr_gamepad_lua_native_load((void*)7, reader, &data, "@ufr-readonly-gacha-inspect", "bt") == 77 && data.calls == 1,
          "fixed inspection uses its own reader without invoking a game decoder");
    --g_dsFixedLuaInspection;
    check(originalCalls == before + 3, "native Lua load invoked exactly once with original return value");
}
static bool nativeMenuKey = false;
static int32_t nativeTouchIndex = -1;
static void menuKeyTests()
{
    auto packet = [](unsigned held, unsigned create, unsigned options)->uint64_t {
        return (uint64_t((since_start() + 1) * 1000) << 32) | held |
               (uint64_t(create & 0x7fff) << 2) | (uint64_t(options & 0x7fff) << 17);
    };
    UFRDSMenuFrame frame;
    frame.advance(packet(0,0,0), true);
    frame.advance(packet(1,1,0), true);
    check(frame.get(0,0) && frame.get(0,1) && !frame.get(0,2) && !frame.get(1,0) && !frame.get(1,1),
          "Create has its own held/press states and cannot press Options");
    frame.advance(packet(1,1,0), true);
    check(frame.get(0,0) && !frame.get(0,1), "held menu button never repeats its press edge");
    frame.advance(packet(3,1,1), true);
    check(frame.get(0,0) && !frame.get(0,1) && frame.get(1,0) && frame.get(1,1),
          "Options can be pressed independently while Create is held");
    frame.advance(packet(2,1,1), true);
    check(!frame.get(0,0) && frame.get(0,2) && frame.get(1,0) && !frame.get(1,2),
          "release affects only the matching menu button");
    frame.advance(packet(2,2,1), true);
    check(!frame.get(0,0) && frame.get(0,1) && frame.get(0,2), "tap entirely between frames retains both press and release");
    frame.advance(0, false);
    frame.advance(packet(1,3,1), true);
    check(frame.get(0,0) && !frame.get(0,1) && !frame.get(0,2), "reconnect or refocus never replays old press edges");
    frame.advance(packet(0,32767,1), true);
    frame.advance(packet(1,0,1), true);
    check(frame.get(0,1), "press counter wrap still detects a new press");

    g_dsOriginalGamepadKey = [](void* instance, int32_t, int32_t, const MethodInfo* method)->bool {
        check(instance == (void*)7 && method == (void*)8, "menu key ABI retains instance and method");
        ++originalCalls; return nativeMenuKey;
    };
    g_dsDesktopCompat = true; g_dsConnected = true; recognized = true; testBox.value = true;
    g_dsTouchPanelIndexField = (void*)5;
    g_dsFieldGetValue = [](void*, void* field, void* value) {
        if (field == g_dsTouchPanelIndexField) *(int32_t*)value = nativeTouchIndex;
        else *(bool*)value = suppressAxes;
    };
    suppressAxes = false; ufr_hid_focus(true);
    auto& live = ufr_gamepad_menu_frame(); live = {};
    live.advance(packet(0,0,0), true);
    g_dsMenuSnapshot = packet(1,1,0); live.advance(g_dsMenuSnapshot.load(), true);
    int before = originalCalls;
    check(ufr_gamepad_key((void*)7,19,1,(const MethodInfo*)8), "real Create supplies the game's left menu press");
    check(!ufr_gamepad_key((void*)7,22,1,(const MethodInfo*)8), "touchpad without a physical report preserves the native query");
    nativeTouchIndex = 4;
    check(!ufr_gamepad_key((void*)7,22,1,(const MethodInfo*)8), "valid dedicated touchpad index preserves original input");
    nativeTouchIndex = -1;
    nativeMenuKey = true;
    check(!ufr_gamepad_key((void*)7,20,1,(const MethodInfo*)8), "aliased native Options press removed when only Create is down");
    check(originalCalls == before + 4, "each original key query runs exactly once including touchpad fallback");
    check(ufr_gamepad_key((void*)7,18,1,(const MethodInfo*)8), "R2 and all other key mappings remain original");
    recognized = false;
    check(ufr_gamepad_key((void*)7,20,1,(const MethodInfo*)8), "other selected controllers keep native menu input");
    recognized = true; suppressAxes = true;
    check(ufr_gamepad_key((void*)7,20,1,(const MethodInfo*)8), "device-switch suppression preserves original query result");
    suppressAxes = false; g_dsMenuSnapshot = 0;
    check(ufr_gamepad_key((void*)7,20,1,(const MethodInfo*)8), "missing or stale report never overrides native menu input");
    g_dsMenuSnapshot = packet(1,1,0); ufr_hid_focus(false);
    check(ufr_gamepad_key((void*)7,20,1,(const MethodInfo*)8), "background input keeps original suppression behavior");
    ufr_hid_focus(true); g_dsConnected = false;
    check(ufr_gamepad_key((void*)7,20,1,(const MethodInfo*)8), "disconnected device cannot override menu input");
    g_dsDesktopCompat = false; live = {}; g_dsOriginalGamepadKey = nullptr;
}
static void audioRouteTests()
{
    check(ufr_audio_controller_device_id(-1,1)==1,"sole unassigned DualSense resolves to Apple player zero");
    check(ufr_audio_controller_device_id(-1,2)==UINT32_MAX,"ambiguous controllers are never guessed");
    check(ufr_audio_controller_device_id(2,2)==3,"assigned multi-controller index is preserved");
    check(ufr_audio_motion_device(@"Wwise_Motion",0,1)==1,"Apple player zero uses Motion device one");
    check(ufr_audio_motion_device(@"Wwise_Motion",0x80000000u,4)==4,"observed PS4 default becomes verified Apple controller index");
    check(ufr_audio_motion_device(@"Wwise_Motion",0,UINT32_MAX)==0,"no controller/localities leaves default unchanged");
    check(ufr_audio_motion_device(@"Wwise_Motion",2,1)==2,"explicit nondefault Motion devices are preserved");
    check(ufr_audio_motion_device(@"Controller_Speaker",0,1)==0,"Motion repair never changes speaker or main audio devices");
    alignas(8) uint8_t format[16]{};
    *(uint32_t*)format=48000; *(uint32_t*)(format+4)=1;
    check(!ufr_audio_motion_pcm_format(format,90,1,true) && *(uint32_t*)(format+4)==1,
          "failed native Motion Init keeps its original format");
    check(!ufr_audio_motion_pcm_format(format,1,0,true) && *(uint32_t*)(format+4)==1,
          "phone Motion sink is never retargeted to controller stereo");
    check(!ufr_audio_motion_pcm_format(format,1,1,false) && *(uint32_t*)(format+4)==1,
          "disabled PCM keeps the native mono sink");
    check(ufr_audio_motion_pcm_format(format,1,1,true) && *(uint32_t*)(format+4)==2 && *(uint32_t*)format==48000,
          "controller PCM requests two anonymous channels before Wwise mixes the authored left/right waveforms");
    g_dsConnected=false;
    g_audioOriginalAddOutput=[](Il2CppObject*,uint32_t device,uint64_t* output,const MethodInfo*)->bool {
        ++originalCalls;check(device==9,"audio AddOutput preserves unrelated device");*output=0x123456789;return true;
    };
    int before=originalCalls;uint64_t output=0;
    check(ufr_audio_add_output(nullptr,9,&output,nullptr) && output==0x123456789 && originalCalls==before+1,
          "audio AddOutput forwards original once and retains success/output");
    auto savedLength=f_string_length; auto savedChars=f_string_chars;
    f_string_length=[](Il2CppObject*)->int32_t{return 18;};
    f_string_chars=[](Il2CppObject*)->uint16_t*{static uint16_t name[18]={'C','o','n','t','r','o','l','l','e','r','_','S','p','e','a','k','e','r'};return name;};
    setenv("UFR_HID_AUDIO","1",1);
    setenv("UFR_HID_SPEAKER","1",1);
    g_audioOriginalAddOutput=[](Il2CppObject*,uint32_t,uint64_t* out,const MethodInfo*)->bool{++originalCalls;*out=0;return false;};
    before=originalCalls;output=0;
    check(!ufr_audio_add_output((Il2CppObject*)1,9,&output,nullptr) && output==0 && originalCalls==before+1,
          "speaker output cannot report fabricated success when Wwise creates no device");
    g_audioSpeakerBackendReady=true;g_dsConnected=true;g_dsActiveJoystick=true;
    g_hid.transport=ufrds::Transport::USB;
    g_audioStringNew=[](const char* value)->Il2CppObject* {
        check(!strcmp(value,"No_Output"),"speaker bridge uses the ShareSet actually bound by the iOS speaker bus");
        return (Il2CppObject*)2;
    };
    g_audioOriginalAddOutput=[](Il2CppObject* name,uint32_t device,uint64_t* out,const MethodInfo*)->bool {
        ++originalCalls;
        check(name==(Il2CppObject*)2 && device==kUFRSpeakerSinkDevice,
              "only the dedicated speaker output receives the private sink identity");
        *out=0x1122334455667788ull;return true;
    };
    before=originalCalls;output=0;
    check(ufr_audio_add_output((Il2CppObject*)1,9,&output,nullptr) && output==0x1122334455667788ull &&
          originalCalls==before+1,"speaker creation retains the real Wwise output handle");
    g_audioOriginalGetOutput=[](Il2CppObject* name,uint32_t device,const MethodInfo*)->uint64_t {
        check(name==(Il2CppObject*)2 && device==kUFRSpeakerSinkDevice,
              "speaker output lookup uses the same real identity as creation");return 0x1122334455667788ull;
    };
    check(ufr_audio_get_output((Il2CppObject*)1,9,nullptr)==output,
          "speaker output lookup agrees with its real Wwise creation");
    g_audioSpeakerBackendReady=false;g_dsConnected=false;g_audioStringNew=nullptr;
    f_string_length=savedLength;f_string_chars=savedChars;unsetenv("UFR_HID_SPEAKER");unsetenv("UFR_HID_AUDIO");
    alignas(8) unsigned char sink[104]{};float peak=.3f;memcpy(sink+0x30,&peak,4);
    g_audioOriginalMotionFrame=[](void*){++originalCalls;};
    g_audioMotionInstance=sink;auto active=g_dsMotionActiveFrames.load();before=originalCalls;
    ufr_audio_motion_frame(sink);
    check(g_dsMotionActiveFrames==active+1 && originalCalls==before+1,"native feedback peak observed with original frame callback once");
    g_dsFeedbackTraceActive=true; g_dsFeedbackTracePeak=0;
    ufr_audio_motion_frame(sink);
    check(g_dsFeedbackTracePeak==.3f, "capture samples native Motion peak without changing its frame callback");
    peak=NAN;memcpy(sink+0x30,&peak,4);ufr_audio_motion_frame(sink);
    check(g_dsFeedbackTracePeak==.3f, "invalid native peaks do not contaminate the diagnostic window");
    g_dsFeedbackTraceActive=false;g_dsFeedbackTracePeak=0;
    g_audioMotionInstance=nullptr;
}
static void hapticPcmTests()
{
    auto& rt=ufr_haptics_runtime();
    g_dsPcmPolicy=7;rt.epoch=g_dsPcmEpoch.load();rt.hapticsEnabled=true;
    AudioStreamBasicDescription format{48000,kAudioFormatLinearPCM,kAudioFormatFlagsNativeFloatPacked,
                                       16,1,16,4,32,0};
    check(ufr_coreaudio_pcm_format(format),"USB audio endpoint preserves native 48k Float32 four-channel PCM");
    format.mSampleRate=44100;
    check(!ufr_coreaudio_pcm_format(format),"unsupported sample rate cannot silently change authored PCM timing");
    format.mSampleRate=48000;format.mChannelsPerFrame=2;
    check(!ufr_coreaudio_pcm_format(format),"a stereo endpoint cannot receive the haptic pair");
    format.mChannelsPerFrame=4;format.mFormatFlags=kAudioFormatFlagIsSignedInteger|kAudioFormatFlagIsPacked;
    check(!ufr_coreaudio_pcm_format(format),"integer stream cannot be interpreted as float PCM");
    rt.state.store(2);rt.ring.assign(16*2,0.f);rt.write.store(0);rt.read.store(0);
    alignas(8) unsigned char sink[0x40]{};alignas(8) unsigned char buffer[0x20]{};
    float planar[8]={.1f,.2f,.3f,.4f,.5f,.6f,.7f,.8f};
    *(float**)buffer=planar;buffer[8]=2;
    *(uint16_t*)(buffer+0x10)=4;*(uint16_t*)(buffer+0x12)=4;
    // Native Motion's +0x20/+0x24 are envelope subdivision counts, not
    // AkAudioBuffer channel/frame counts. They must not size the PCM copy.
    *(uint32_t*)(sink+0x20)=17;*(uint32_t*)(sink+0x24)=99;
    ufr_haptics_push_pcm(sink,buffer,1.f,1.f);
    check(rt.pushed==4 && rt.ring[0]==.1f && rt.ring[1]==.5f && rt.ring[6]==.4f && rt.ring[7]==.8f,
          "deinterleaved Motion PCM maps left/right planes into the interleaved haptics ring");
    rt.write.store(0);rt.read.store(0);rt.pushed.store(0);
    ufr_haptics_push_pcm(sink,buffer,.5f,1.f);
    check(std::fabs(rt.ring[0]-.05f)<1e-6f && std::fabs(rt.ring[7]-.7f)<1e-6f,
          "native Motion gain ramp is retained in copied PCM");
    rt.write.store(0);rt.read.store(0);rt.pushed.store(0);
    *(uint16_t*)(buffer+0x12)=2;
    ufr_haptics_push_pcm(sink,buffer,.5f,1.f);
    check(rt.pushed==4 && std::fabs(rt.ring[2]-.2f*.75f)<1e-6f &&
          std::fabs(rt.ring[3]-.6f*.75f)<1e-6f && rt.ring[4]==0.f && rt.ring[5]==0.f &&
          rt.ring[6]==0.f && rt.ring[7]==0.f,
          "PC Motion ramps across valid frames and keeps planar stride and silent padding");
    *(uint16_t*)(buffer+0x12)=4;
    rt.write.store(0);rt.read.store(0);rt.pushed.store(0);
    float mono[4]={.1f,.2f,.3f,.4f};
    *(float**)buffer=mono;buffer[8]=1;
    ufr_haptics_push_pcm(sink,buffer,1.f,1.f);
    check(rt.ring[0]==.1f&&rt.ring[1]==.1f&&rt.ring[6]==.4f&&rt.ring[7]==.4f,
          "mono Motion PCM feeds both voice-coil channels");
    rt.state.store(0);
    uint64_t idlePushed=rt.pushed.load();
    g_audioMotionInstance=sink;
    g_audioMotionPcmInstance=nullptr;
    g_audioOriginalMotionConsume=[](void*,void*,float start,float end) {
        ++originalCalls;
        check(start==.25f&&end==.75f,"native Consume receives the original gain ramp");
    };
    int before=originalCalls;
    ufr_haptics_push_pcm(sink,buffer,1.f,1.f);
    check(rt.pushed==idlePushed,"PCM is not queued while the CoreAudio output is idle");
    rt.write.store(0);rt.read.store(0);rt.pushed.store(0);
    rt.state.store(2);
    float stereo[4]={.1f,.2f,.3f,.4f};
    *(float**)buffer=stereo;buffer[8]=2;
    *(uint16_t*)(buffer+0x10)=2;*(uint16_t*)(buffer+0x12)=2;
    ufr_audio_motion_consume(sink,buffer,.25f,.75f);
    check(originalCalls==before+1 && rt.pushed==0,
          "unqualified Motion retains its native callback without a parallel PCM approximation");
    g_audioMotionPcmInstance=sink;
    ufr_audio_motion_consume(sink,buffer,.25f,.75f);
    check(originalCalls==before+2&&rt.pushed==2&&std::fabs(rt.ring[0]-.025f)<1e-6f&&
          std::fabs(rt.ring[1]-.075f)<1e-6f,
          "native Consume runs unchanged before PCM capture");
    g_audioOriginalMotionConsume=nullptr;g_audioMotionInstance=nullptr;g_audioMotionPcmInstance=nullptr;
    rt.write.store(0);rt.read.store(0);rt.pushed.store(0);
    *(float**)buffer=planar;buffer[8]=2;
    *(uint16_t*)(buffer+0x10)=4;*(uint16_t*)(buffer+0x12)=4;
    ufr_haptics_push_pcm(sink,buffer,1.f,1.f);
    alignas(8) float samples[16]{};
    AudioBufferList list{};list.mNumberBuffers=1;list.mBuffers[0].mNumberChannels=4;
    list.mBuffers[0].mDataByteSize=sizeof(samples);list.mBuffers[0].mData=samples;
    OSStatus result=ufr_haptics_io_proc(0,nullptr,nullptr,nullptr,&list,nullptr,nullptr);
    check(result==noErr && samples[0]==0 && samples[1]==0 && samples[2]==.1f && samples[3]==.5f &&
          samples[4]==0 && samples[5]==0 && samples[6]==.2f && samples[7]==.6f,
          "DualSense CoreAudio maps haptics to rear channels and leaves the speaker pair untouched");
    list.mBuffers[0].mNumberChannels=2;
    std::fill(std::begin(samples),std::end(samples),1.f);
    ufr_haptics_io_proc(0,nullptr,nullptr,nullptr,&list,nullptr,nullptr);
    check(std::all_of(std::begin(samples),std::end(samples),[](float v){return v==0;}),
          "unexpected stereo callback is silent instead of making the haptic waveform audible");
    list.mBuffers[0].mNumberChannels=4;
    rt.write=4;rt.read=0;g_dsPcmPolicy=0;
    ufr_haptics_io_proc(0,nullptr,nullptr,nullptr,&list,nullptr,nullptr);
    check(std::all_of(std::begin(samples),std::end(samples),[](float v){return v==0;}) && rt.read==rt.write,
          "focus loss silences and drains queued controller PCM without blocking the audio callback");
    g_dsPcmPolicy=7;
    rt.write=4;rt.read=0;
    ufr_hid_focus(false);ufr_hid_focus(true);
    ufr_haptics_io_proc(0,nullptr,nullptr,nullptr,&list,nullptr,nullptr);
    check(rt.read==rt.write && std::all_of(std::begin(samples),std::end(samples),[](float v){return v==0;}),
          "a focus loss between HAL callbacks permanently discards its queued PCM");
    rt.write=4;rt.read=0;ufr_hid_selection(false);
    ufr_haptics_io_proc(0,nullptr,nullptr,nullptr,&list,nullptr,nullptr);
    check(rt.read==rt.write && std::all_of(std::begin(samples),std::end(samples),[](float v){return v==0;}),
          "switching away from the DualSense silences and drains both PCM paths");
    ufr_hid_selection(true);
    rt.write.store(0);rt.read.store(0);rt.pushed.store(0);
    rt.ring.assign(512*2,0.f);
    rt.speakerRing.assign(kUFRHapticsSpeakerFrames*2,0.f);rt.speakerEnabled=true;
    rt.speakerWrite=0;rt.speakerRead=0;g_dsSpeakerVolumeCalls=0;
    float speakerPlanar[8]={.5f,2.f,.25f,9.f,-.5f,-2.f,-.25f,9.f};
    *(float**)buffer=speakerPlanar;buffer[8]=2;
    *(uint16_t*)(buffer+16)=4;*(uint16_t*)(buffer+18)=3;
    ufr_haptics_push_speaker_pcm(buffer,.5f,1.5f);
    const float expectedSpeaker[8]={.25f,-.25f,1.5f,-1.5f,.25f,-.25f,0.f,0.f};
    check(rt.speakerWrite==4 && std::equal(std::begin(expectedSpeaker),std::end(expectedSpeaker),rt.speakerRing.begin()),
          "speaker PCM preserves the matched stereo ramp, finite float samples, and the shared HAL block length");
    rt.speakerRing.clear();rt.speakerEnabled=false;
    rt.ring.clear();rt.write.store(0);rt.read.store(0);rt.state.store(0);
    g_hapticsRealPcmFrames.store(0);g_hapticsSynthFrames.store(0);
}
static void rumbleOverloadTests()
{
    g_dsConnected=true;ufr_hid_focus(true);ufr_hid_settings(true,true);recognized=true;
    g_dsOriginalJoystickVibrate=[](void*,int,float,float,bool,const MethodInfo*) { ++originalCalls; };
    g_dsOriginalMotorLevel=[](void* joystick,int motor,float level,const MethodInfo* method) {
        ++originalCalls;
        // Model the real overload calling the already bridged common overload.
        ufr_gamepad_motor(joystick,motor,level,0,false,method);
    };
    auto requests=g_dsGameRumble.load();int before=originalCalls;
    ufr_gamepad_motor_level((void*)1,0,.7f,nullptr);
    check(originalCalls==before+2 && g_dsGameRumble==requests+1,"nested vibration overload forwards each original once without duplicate feedback");
    g_dsOriginalStereoTimed=[](void*,float left,float right,float leftTime,float rightTime,const MethodInfo*) {
        ++originalCalls;check(left==.8f && right==.2f && leftTime==.15f && rightTime==.8f,"stereo float ABI retains independent duration and level");
    };
    ufr_gamepad_stereo_timed((void*)1,.8f,.2f,.15f,.8f,nullptr);
    auto now=since_start();
    check(g_dsRequests.output(now,1).leftMotor==204 && g_dsRequests.output(now,1).rightMotor==51,"stereo overload preserves asymmetric motors");
    check(g_dsRequests.output(now+.2,1).leftMotor==0 && g_dsRequests.output(now+.2,1).rightMotor==51,"stereo durations expire independently");
    ufr_hid_clear();g_dsConnected=false;
}
static void vibrationCapabilityTests()
{
    auto& observer = ufr_ds_input_observer();
    observer.target = [](uint32_t)->Il2CppObject* { return (Il2CppObject*)7; };
    observer.handle = 1;
    g_dsRumbleBridgeComplete = true; g_dsConnected = true; g_dsOutputReady = true; recognized = true;
    uint64_t now = uint64_t((since_start() + 1) * 1000);
    g_dsInputSnapshot = now << 16;
    static bool supports = false;
    static int32_t motors = 0;
    static void* expectedJoystick = (void*)0x12340;
    const MethodInfo* method = (const MethodInfo*)8;
    g_dsOriginalSupportsVibration = [](void* joystick, const MethodInfo* supplied)->bool {
        check(joystick == expectedJoystick && supplied == (const MethodInfo*)8, "supportsVibration retains original joystick and MethodInfo");
        ++originalCalls; return supports;
    };
    g_dsOriginalMotorCount = [](void* joystick, const MethodInfo* supplied)->int32_t {
        check(joystick == expectedJoystick && supplied == (const MethodInfo*)8, "motor count retains original joystick and MethodInfo");
        ++originalCalls; return motors;
    };
    int before = originalCalls;
    check(ufr_gamepad_supports_vibration(expectedJoystick, method) && ufr_gamepad_motor_count(expectedJoystick, method) == 2,
          "working selected HID backend exposes two motors even when Rewired reports none");
    check(originalCalls == before + 2 && g_dsNativeSupportsVibration == 0 && g_dsNativeMotorCount == 0,
          "capability augmentation calls original getters exactly once and records original values");
    for (std::atomic<bool>* prerequisite : {&g_dsRumbleBridgeComplete, &g_dsConnected, &g_dsOutputReady}) {
        *prerequisite = false;
        check(!ufr_gamepad_supports_vibration(expectedJoystick, method) && ufr_gamepad_motor_count(expectedJoystick, method) == 0,
              "incomplete bridge, unplugged controller or failed output never advertises HID capabilities");
        *prerequisite = true;
    }
    recognized = false;
    check(!ufr_gamepad_supports_vibration(expectedJoystick, method), "unrecognized selected controller retains native capability");
    recognized = true; expectedJoystick = (void*)0x22340;
    check(!ufr_gamepad_supports_vibration(expectedJoystick, method), "another joystick with the same name cannot inherit selected HID capabilities");
    expectedJoystick = (void*)0x12340; observer.handle = 0;
    check(!ufr_gamepad_supports_vibration(expectedJoystick, method), "missing or collected manager does not expose capability");
    observer.handle = 1;
    for (uint64_t time : {uint64_t(0), now - 251, now + 1000}) {
        g_dsInputSnapshot = time << 16;
        check(!ufr_gamepad_supports_vibration(expectedJoystick, method), "missing, stale and future reports cannot expose capability");
    }
    g_dsInputSnapshot = uint64_t((since_start() + 1) * 1000) << 16;
    supports = true; motors = 4;
    check(ufr_gamepad_supports_vibration(expectedJoystick, method) && ufr_gamepad_motor_count(expectedJoystick, method) == 4,
          "native vibration capability and larger native motor count are preserved");
    motors = -1; check(ufr_gamepad_motor_count(expectedJoystick, method) == -1, "native motor-count error remains unchanged");
    supports = false; motors = 1;
    check(ufr_gamepad_motor_count(expectedJoystick, method) == 2, "HID supplies both motors when native count is one");
    ufr_hid_settings(false, true); ufr_hid_focus(true);
    ufr_gamepad_motor(expectedJoystick, 0, .8f, .2f, false, method);
    check(ufr_gamepad_supports_vibration(expectedJoystick, method) && !g_dsRequests.output(since_start(), 1).leftMotor,
          "hardware capability is independent of game setting while disabled vibration stays silent");
    ufr_hid_settings(true, true); ufr_hid_focus(false);
    ufr_gamepad_motor(expectedJoystick, 0, .8f, .2f, false, method);
    check(!g_dsRequests.output(since_start(), 1).leftMotor, "foreground gating still blocks motor requests after capability exposure");
    ufr_hid_focus(true);

    // Execute the actual four-instruction getter prologue through near and far
    // hooks, including original trampolines. This catches boolean/int ABI errors.
    const uint32_t getter[] = {0xa9bd57f6,0xa9014ff4,0xa9027bfd,0x910083fd,0x52800000,
                               0xa9427bfd,0xa9414ff4,0xa8c357f6,0xd65f03c0};
    void* memory = mmap(nullptr, getpagesize(), PROT_READ|PROT_WRITE, MAP_ANON|MAP_PRIVATE, -1, 0);
    check(memory != MAP_FAILED, "allocate real capability getter fixtures");
    for (unsigned i = 0; i < 4; ++i) memcpy((char*)memory + i * 256, getter, sizeof(getter));
    sys_icache_invalidate(memory, 1024); check(!mprotect(memory, getpagesize(), PROT_READ|PROT_EXEC), "capability fixture RX");
    for (unsigned far = 0; far < 2; ++far) {
        void* address = (char*)memory + far * 256;
        g_dsOriginalSupportsVibration = nullptr;
        check(ufr_trace_entry(address, (void*)ufr_gamepad_supports_vibration, (void**)&g_dsOriginalSupportsVibration,
                              "DualSense supportsVibration ABI", !far), "native capability getter near/far hooks installed");
        check(((UFRJoystickSupportsVibration)address)(expectedJoystick, method) && !g_dsOriginalSupportsVibration(expectedJoystick, method),
              "bool capability hook calls and retains original false getter");
        address = (char*)memory + (far + 2) * 256;
        g_dsOriginalMotorCount = nullptr;
        check(ufr_trace_entry(address, (void*)ufr_gamepad_motor_count, (void**)&g_dsOriginalMotorCount,
                              "DualSense motor count ABI", !far), "native motor-count near/far hooks installed");
        check(((UFRJoystickMotorCount)address)(expectedJoystick, method) == 2 && g_dsOriginalMotorCount(expectedJoystick, method) == 0,
              "integer capability hook calls and retains original zero getter");
    }
    munmap(memory, getpagesize());
    g_dsOriginalSupportsVibration = nullptr; g_dsOriginalMotorCount = nullptr;
    observer.target = nullptr; observer.handle = 0;
    g_dsRumbleBridgeComplete = false; g_dsConnected = false; g_dsOutputReady = false; ufr_hid_clear();
}
static void speakerSinkTests()
{
    check(ufr_audio_speaker_sink_identity(kUFRSpeakerSinkDevice,0x00b50007u) &&
          !ufr_audio_speaker_sink_identity(0,0x00b50007u) &&
          !ufr_audio_speaker_sink_identity(kUFRSpeakerSinkDevice,0x00ae0007u),
          "speaker qualification requires both the dedicated output device and native No_Output plugin");
    static void* nativeTable[17]{};
    nativeTable[2+2]=(void*)+[](void* self,void*)->int {++originalCalls;free(self);return 1;};
    nativeTable[2+9]=(void*)+[](void*) {++originalCalls;};
    nativeTable[2+14]=(void*)+[](void*,void*,float start,float end) {
        ++originalCalls;check(start==.5f && end==1.f,"speaker native Consume retains original ramp");
    };
    g_audioSpeakerNativeVtable=nativeTable+2;
    g_audioOriginalSpeakerFactory=+[](void*)->void* {
        auto** self=(void**)calloc(1,24);*self=nativeTable+2;return self;
    };
    void* self=ufr_audio_speaker_sink_factory(nullptr);
    check(self && *(void***)self!=nativeTable+2,"speaker factory gives each native object its own vtable");
    auto& rt=ufr_haptics_runtime();rt.state=2;rt.speakerEnabled=true;
    rt.speakerRing.assign(kUFRHapticsSpeakerFrames*2,0.f);rt.speakerRead=0;rt.speakerWrite=0;
    alignas(8) uint8_t buffer[24]{};float pcm[4]={.2f,-.2f,.4f,-.4f};
    *(float**)buffer=pcm;buffer[8]=2;*(uint16_t*)(buffer+16)=2;*(uint16_t*)(buffer+18)=2;
    int before=originalCalls;
    auto consume=(void(*)(void*,void*,float,float))(*(void***)self)[14];
    consume(self,buffer,.5f,1.f);
    check(originalCalls==before+1 && rt.speakerWrite==0,
          "an unrelated No_Output instance retains native behavior and cannot feed the speaker");
    ufr_audio_speaker_sink_state(self)->qualified=true;
    ufr_audio_speaker_sink_state(self)->quantum=4;
    consume(self,buffer,.5f,1.f);
    check(originalCalls==before+2 && rt.speakerWrite==2 && std::fabs(rt.speakerRing[0]-.1f)<1e-6f &&
          std::fabs(rt.speakerRing[1]-.2f)<1e-6f,
          "qualified speaker instance sends its own planar PCM after the unchanged native callback");
    auto frame=(void(*)(void*))(*(void***)self)[9];
    frame(self);check(rt.speakerWrite==2,"speaker frame supplied by Consume has no duplicate silent block");
    frame(self);
    check(rt.speakerWrite==6 && std::all_of(rt.speakerRing.begin()+4,rt.speakerRing.begin()+12,[](float value){return value==0;}),
          "speaker frame without Consume retains exact silent quantum in its timeline");
    g_audioSpeakerSinkInstance=self;g_audioSpeakerSourceActive=true;g_audioSpeakerOutput=0x1234;g_audioSpeakerOutputState=2;
    check(((int(*)(void*,void*))(*(void***)self)[2])(self,nullptr)==1 && originalCalls==before+5 &&
          !g_audioSpeakerSourceActive && g_audioSpeakerOutput==0 && g_audioSpeakerOutputState==0,
          "speaker Term preserves native object release and clears only its real output lifecycle");
    rt.speakerRing.clear();rt.speakerEnabled=false;rt.state=0;
    g_audioOriginalSpeakerFactory=nullptr;g_audioSpeakerNativeVtable=nullptr;
}
static void vibrationAliasTests()
{
    uint32_t code[16]{};
    code[0] = 0x1e2703e1; code[1] = 0x52800002; code[2] = 0x14000004;
    check(ufr_gamepad_motor_alias(code, code+6, {0x1e2703e1,0x52800002}), "exact level stub reaches hooked common overload");
    check(!ufr_gamepad_motor_alias(code, code+7, {0x1e2703e1,0x52800002}), "another branch target cannot count as coverage");
    code[2] = 0x94000004;
    check(!ufr_gamepad_motor_alias(code, code+6, {0x1e2703e1,0x52800002}), "BL is rejected rather than treated as a tail alias");
    code[8] = 0x52800002; code[9] = 0x17fffffd;
    check(ufr_gamepad_motor_alias(code+8, code+6, {0x52800002}), "duration stub accepts signed backward B target");
    code[8] = 0x1e2703e1;
    check(ufr_gamepad_motor_alias(code+8, code+6, {0x1e2703e1}), "stopOthers stub preserves its native boolean argument");
    check(!ufr_gamepad_motor_alias(code+8, code+6, {0x52800002}) && !ufr_gamepad_motor_alias(nullptr, code+6, {}),
          "unknown setup and unreadable code fail closed without any patch");
}
static void feedbackTraceTests()
{
    const MethodInfo* method = (const MethodInfo*)0x12345678;
    uint64_t object = 0xfedcba9876543210ull;
    Il2CppObject* callback = (Il2CppObject*)0x4321;
    Il2CppObject* cookie = (Il2CppObject*)0x5678;
    Il2CppObject* external = (Il2CppObject*)0x8765;
    static unsigned forwarded = 0;
    g_dsFeedbackOriginal[9] = (void*)+[](uint32_t id, uint64_t obj, uint32_t flags, Il2CppObject* cb,
        Il2CppObject* data, uint32_t count, Il2CppObject* array, uint32_t playing, const MethodInfo* mi)->uint32_t {
        ++forwarded;
        check(id == 0xe1234567 && obj == 0xfedcba9876543210ull && flags == 0x87654321 &&
              cb == (Il2CppObject*)0x4321 && data == (Il2CppObject*)0x5678 && count == 3 &&
              array == (Il2CppObject*)0x8765 && playing == 0xf1234567 && mi == (const MethodInfo*)0x12345678,
              "event observer preserves all eight arguments, 64-bit object, callbacks and stack MethodInfo");
        return 0xf7654321;
    };
    auto post = [&] { return ufr_feedback_post<9>(uint32_t(0xe1234567), object, uint32_t(0x87654321), callback,
        cookie, uint32_t(3), external, uint32_t(0xf1234567), method); };
    check(post() == 0xf7654321 && forwarded == 1 && !g_dsFeedbackTraceActive,
          "inactive event observation only forwards original once and preserves high-bit playing ID");
    unsigned reportsBefore = (unsigned)reports.size();
    double start = since_start() - .001;
    ufr_feedback_begin(start);
    auto& state = ufr_feedback_state();
    NSString* firstPath = state.path;
    check(post() == 0xf7654321 && state.events.count == 1 && forwarded == 2,
          "active event observation retains ID and native result without posting another event");
    g_dsFeedbackOriginal[0] = (void*)+[](Il2CppObject* event, const MethodInfo* mi)->uint32_t {
        check(event == (Il2CppObject*)dsName && mi == (const MethodInfo*)0x12345678,
              "string event and hidden metadata unchanged");
        return 0;
    };
    check(ufr_feedback_post<0>((Il2CppObject*)dsName, method) == 0 && state.events.count == 2,
          "failed native event result stays zero in a named observation");
    ufr_feedback_begin(start + 1);
    check([state.path isEqualToString:firstPath] && state.events.count == 2,
          "repeated capture request cannot erase an active observation");
    g_dsPhysicalButtons = 0x20;
    g_dsInputSnapshot = (1234ull << 16) | (17 << 8) | 231;
    g_dsCrossSnapshot = (uint64_t((start + 1.004) * 1000) << 32) | 7;
    g_dsFeedbackTracePeak = .75f;
    ufr_feedback_tick(start + .1);
    NSDictionary* sample = state.samples.firstObject;
    check([sample[@"buttons"] unsignedIntValue] == 0x20 && [sample[@"L2"] unsignedIntValue] == 17 &&
          [sample[@"R2"] unsignedIntValue] == 231 && [sample[@"crossPresses"] unsignedIntValue] == 7 &&
          [sample[@"motionPeakSinceSample"] floatValue] == .75f && g_dsFeedbackTracePeak == 0,
          "trace separates button and trigger bytes, preserves short press counter and samples native peak");
    for (unsigned i = 0; i < 2050; ++i) ufr_feedback_event(9, start + .2, nil, i, 1);
    check(state.events.count == 2048 && state.dropped == 4, "bounded event storage records overflow");
    ufr_feedback_tick(start + 121);
    NSDictionary* saved = [NSJSONSerialization JSONObjectWithData:[NSData dataWithContentsOfFile:firstPath] options:0 error:nullptr];
    check(saved && ![saved[@"active"] boolValue] && [saved[@"events"] count] == 2048 && !state.timer,
          "finished capture saves valid JSON, disables sampling and cancels its timer");
    unsigned endedCount = (unsigned)state.events.count;
    check(post() == 0xf7654321 && state.events.count == endedCount, "expired capture keeps original forwarding and stops storing");
    ufr_feedback_begin(since_start());
    check(![state.path isEqualToString:firstPath] && state.events.count == 0 &&
          [[NSFileManager defaultManager] fileExistsAtPath:firstPath], "later capture preserves previous evidence in a new file");
    NSString* secondPath = state.path;
    ufr_feedback_tick(state.until + .1);
    [[NSFileManager defaultManager] removeItemAtPath:firstPath error:nullptr];
    [[NSFileManager defaultManager] removeItemAtPath:secondPath error:nullptr];
    check(reports.size() == reportsBefore, "read-only capture never submits HID output");

    // Execute a real AArch64 entry hook with the ninth (hidden) argument on the
    // stack. The fixture returns event + playing + the metadata pointer's low word.
    const uint32_t fixture[] = {0xa9be4ff4,0xa9017bfd,0x910043fd,0xd503201f,0xb94023e8,
        0x0b080000,0x0b070000,0xa9417bfd,0xa8c24ff4,0xd65f03c0};
    void* memory = mmap(nullptr, getpagesize(), PROT_READ|PROT_WRITE, MAP_ANON|MAP_PRIVATE, -1, 0);
    check(memory != MAP_FAILED, "allocate nine-argument event ABI fixture");
    memcpy(memory, fixture, sizeof(fixture)); memcpy((char*)memory + 256, fixture, sizeof(fixture));
    sys_icache_invalidate(memory, 512); check(!mprotect(memory, getpagesize(), PROT_READ|PROT_EXEC), "event fixture RX");
    using Post = uint32_t(*)(uint32_t,uint64_t,uint32_t,Il2CppObject*,Il2CppObject*,uint32_t,Il2CppObject*,uint32_t,const MethodInfo*);
    for (unsigned far = 0; far < 2; ++far) {
        void* address = (char*)memory + far * 256; g_dsFeedbackOriginal[9] = nullptr;
        check(ufr_trace_entry(address, (void*)ufr_feedback_post<9,uint32_t,uint64_t,uint32_t,Il2CppObject*,Il2CppObject*,uint32_t,Il2CppObject*,uint32_t,const MethodInfo*>,
            &g_dsFeedbackOriginal[9], "read-only event ABI", !far), "event native near/far entry hooks installed");
        uint32_t result = ((Post)address)(5, object, 3, callback, cookie, 2, external, 11, method);
        check(result == 5u + 11u + 0x12345678u, "real event trampoline retains the ninth stack argument and playing ID");
    }
    munmap(memory, getpagesize()); g_dsFeedbackOriginal[9] = g_dsFeedbackOriginal[0] = nullptr;
    g_dsPhysicalButtons = 0; g_dsCrossSnapshot = 0;
}
static bool iconTestNonSupport = true;
static int32_t iconTestControllerType = 1;
static bool iconTestNameFlag = true;
static unsigned iconTestRefreshInvokes = 0;
static bool iconTestShouldThrow = false;
static void iconTestStaticGet(void*, void* value) { *(bool*)value = iconTestNonSupport; }
static void iconTestStaticSet(void*, void* value) { iconTestNonSupport = *(bool*)value; }
static Il2CppObject* iconTestInvoke(const MethodInfo* method, void*, void**, Il2CppObject** exception)
{
    if (exception) *exception = nullptr;
    if (method == g_dsIconControllerType) return (Il2CppObject*)&iconTestControllerType;
    if (method == g_dsIconRefresh) {
        ++iconTestRefreshInvokes;
        if (iconTestShouldThrow && exception) *exception = (Il2CppObject*)0x99;
        return nullptr;
    }
    return nullptr;
}
static void iconTestNameChanged(void*, void*, void*, UFRIconControllerType, bool nonSupport, const MethodInfo*)
{
    iconTestNameFlag = nonSupport;
}
static uint32_t iconTestNativeLightbar(void*, UFRUnityColor, uint8_t, const MethodInfo*) { return 777; }
static void lightbarEffectAndIconTests()
{
    UFRDSRequests requests;
    requests.setDirectLightbar(1, 2, 3);
    uint32_t low = requests.beginLightbarEffect((void*)1, 2, 10, 20, 30);
    check(requests.lightbar.red == 10 && requests.lightbar.green == 20 && requests.lightbar.blue == 30,
          "low-priority LightBarEffect becomes the active color");
    uint32_t high = requests.beginLightbarEffect((void*)1, 8, 40, 50, 60);
    check(high != low && requests.lightbar.red == 40 && requests.lightbar.green == 50 && requests.lightbar.blue == 60,
          "higher-priority LightBarEffect wins the stack");
    requests.endLightbarEffect((void*)1, high);
    check(requests.lightbar.red == 10 && requests.lightbar.green == 20 && requests.lightbar.blue == 30,
          "ending the top LightBarEffect restores the lower priority effect");
    requests.endLightbarEffect((void*)1, low);
    check(requests.lightbar.red == 1 && requests.lightbar.green == 2 && requests.lightbar.blue == 3,
          "ending all LightBarEffects restores the direct LightBar color");
    check(ufr_gamepad_color_channel(-1.f) == 0 && ufr_gamepad_color_channel(.5f) == 128 &&
          ufr_gamepad_color_channel(2.f) == 255, "Unity Color channels clamp to exact HID bytes");

    auto oldNativeLightbar = g_dsOriginalSetLightBarEffect;
    bool oldActiveJoystick = g_dsActiveJoystick.load(std::memory_order_acquire);
    bool oldTouchpadReady = g_dsTouchpadBridgeReady.load(std::memory_order_acquire);
    bool oldConnected = g_dsConnected.load(std::memory_order_acquire);
    bool oldFocused = g_dsRequests.focused;
    g_dsOriginalSetLightBarEffect = iconTestNativeLightbar;
    g_dsActiveJoystick.store(true, std::memory_order_release);
    g_dsTouchpadBridgeReady.store(false, std::memory_order_release);
    g_dsConnected.store(true, std::memory_order_release);
    g_dsRequests.focused = true;
    uint64_t effectCalls = g_dsLightbarEffectCalls.load(std::memory_order_acquire);
    uint32_t bridgedHandle = ufr_gamepad_lightbar_effect((void*)2, UFRUnityColor{.25f, .5f, .75f, 1.f}, 3, nullptr);
    check(bridgedHandle != 777 && g_dsLightbarEffectCalls.load(std::memory_order_acquire) == effectCalls + 1,
          "LightBarEffect remains bridged with an active joystick when the touchpad bridge is unavailable");
    g_dsOriginalSetLightBarEffect = oldNativeLightbar;
    g_dsActiveJoystick.store(oldActiveJoystick, std::memory_order_release);
    g_dsTouchpadBridgeReady.store(oldTouchpadReady, std::memory_order_release);
    g_dsConnected.store(oldConnected, std::memory_order_release);
    g_dsRequests.focused = oldFocused;

    auto oldRuntimeInvoke = f_runtime_invoke;
    auto oldObjectUnbox = f_object_unbox;
    auto oldIconController = g_dsIconControllerType;
    auto oldIconRefresh = g_dsIconRefresh;
    auto oldIconField = g_dsIconNonSupportField;
    auto oldIconGet = g_dsIconStaticGet;
    auto oldIconSet = g_dsIconStaticSet;
    auto oldIconNameChanged = g_dsOriginalIconNameChangedInstance;
    bool oldIconConnected = g_dsConnected.load(std::memory_order_acquire);
    bool oldIconTouchpadReady = g_dsTouchpadBridgeReady.load(std::memory_order_acquire);
    g_dsIconControllerType = (const MethodInfo*)0x101;
    g_dsIconRefresh = (const MethodInfo*)0x102;
    g_dsIconNonSupportField = (void*)0x103;
    g_dsIconStaticGet = iconTestStaticGet;
    g_dsIconStaticSet = iconTestStaticSet;
    g_dsOriginalIconNameChangedInstance = iconTestNameChanged;
    g_dsConnected.store(true, std::memory_order_release);
    g_dsTouchpadBridgeReady.store(true, std::memory_order_release);
    f_runtime_invoke = iconTestInvoke;
    f_object_unbox = [](Il2CppObject* object)->void* { return object; };
    g_dsPsIconSupportFixed.store(false, std::memory_order_release);
    g_dsPsIconRefreshCalls.store(0, std::memory_order_release);
    iconTestNonSupport = true; iconTestRefreshInvokes = 0;
    check(ufr_gamepad_icon_refresh_succeeded(nullptr) &&
          !ufr_gamepad_icon_refresh_succeeded((Il2CppObject*)0x99) &&
          ufr_gamepad_icon_refresh_on_main_thread(true) && !ufr_gamepad_icon_refresh_on_main_thread(false),
          "void key-hint refresh uses exception state and refuses background-thread invocation");
    g_dsPsIconRefreshPending.store(false, std::memory_order_release);
    g_dsPsIconRefreshForcePending.store(false, std::memory_order_release);
    iconTestNonSupport = true; iconTestRefreshInvokes = 0;
    dispatch_semaphore_t backgroundRefreshDone = dispatch_semaphore_create(0);
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0), ^{
        ufr_gamepad_icon_refresh(true);
        dispatch_semaphore_signal(backgroundRefreshDone);
    });
    for (unsigned i = 0; i < 1000 && dispatch_semaphore_wait(backgroundRefreshDone, DISPATCH_TIME_NOW); ++i)
        [[NSRunLoop mainRunLoop] runMode:NSDefaultRunLoopMode
                              beforeDate:[NSDate dateWithTimeIntervalSinceNow:.001]];
    for (unsigned i = 0; i < 1000 && !iconTestRefreshInvokes; ++i)
        [[NSRunLoop mainRunLoop] runMode:NSDefaultRunLoopMode
                              beforeDate:[NSDate dateWithTimeIntervalSinceNow:.001]];
    check(!iconTestNonSupport && iconTestRefreshInvokes == 1,
          "background icon refresh is deferred and executed once on the main run loop");
    iconTestRefreshInvokes = 0;
    g_dsPsIconRefreshCalls.store(0, std::memory_order_release);
    ufr_gamepad_icon_refresh(true);
    check(!iconTestNonSupport && iconTestRefreshInvokes == 1 && g_dsPsIconSupportFixed.load() &&
          g_dsPsIconRefreshCalls.load() == 1,
          "successful void _RefreshAllKeyHints invocation records a real icon refresh");
    iconTestNonSupport = true; iconTestNameFlag = true; iconTestRefreshInvokes = 0;
    ufr_gamepad_icon_name_changed_instance((void*)1, (void*)2, (void*)dsName, 1, true, nullptr);
    check(!iconTestNameFlag && !iconTestNonSupport && iconTestRefreshInvokes == 1,
          "DualSense name hook passes false once to the original and performs one post-update refresh");
    iconTestNonSupport = true; iconTestShouldThrow = true; iconTestRefreshInvokes = 0;
    g_dsPsIconSupportFixed.store(false, std::memory_order_release);
    ufr_gamepad_icon_refresh(false);
    check(iconTestNonSupport && !g_dsPsIconSupportFixed.load() && iconTestRefreshInvokes == 1,
          "a managed void refresh exception restores non-support state for a later retry");
    iconTestShouldThrow = false;
    g_dsIconControllerType = oldIconController;
    g_dsIconRefresh = oldIconRefresh;
    g_dsIconNonSupportField = oldIconField;
    g_dsIconStaticGet = oldIconGet;
    g_dsIconStaticSet = oldIconSet;
    g_dsOriginalIconNameChangedInstance = oldIconNameChanged;
    f_runtime_invoke = oldRuntimeInvoke;
    f_object_unbox = oldObjectUnbox;
    g_dsConnected.store(oldIconConnected, std::memory_order_release);
    g_dsTouchpadBridgeReady.store(oldIconTouchpadReady, std::memory_order_release);

    check(ufr_gamepad_icon_should_fix(true, true, 1, true, true),
          "DualSense with a ready touchpad clears non-support state");
    check(!ufr_gamepad_icon_should_fix(false, true, 1, true, true) &&
          !ufr_gamepad_icon_should_fix(true, false, 1, true, true) &&
          !ufr_gamepad_icon_should_fix(true, true, 0, true, true) &&
          !ufr_gamepad_icon_should_fix(true, true, 1, false, true),
          "non-DualSense, unavailable touchpad and non-PS5 paths preserve original state");
}
namespace {
struct TriggerCfgFakeLua {
    int top = 7;
    int loadResult = 0;
    int pcallResult = 0;
    int okType = 1;
    int okBool = 1;
    int reasonType = 4;
    const char* reason = "installed";
    const char* errorMessage = "boom";
    unsigned loadCalls = 0;
    unsigned pcallCalls = 0;
    std::string chunk;
    int (*closure)(void*) = nullptr;
    const char* global = nullptr;
    const char* path = nullptr;
    long long index = 0;
    long long returnedInteger = 0;
};
static int triggerCfgGetTop(void* s) { return static_cast<TriggerCfgFakeLua*>(s)->top; }
static void triggerCfgSetTop(void* s, int value) { static_cast<TriggerCfgFakeLua*>(s)->top = value; }
static int triggerCfgLoad(void* s, UFRLuaReader reader, void* ctx, const char*, const char*)
{
    auto* lua = static_cast<TriggerCfgFakeLua*>(s);
    ++lua->loadCalls;
    lua->chunk.clear();
    for (;;) {
        size_t length = 0;
        const char* bytes = reader(s, ctx, &length);
        if (!bytes || !length) break;
        lua->chunk.append(bytes, length);
    }
    lua->top += 1;
    return lua->loadResult;
}
static int triggerCfgPCall(void* s, int, int nresults, int, intptr_t, void*)
{
    auto* lua = static_cast<TriggerCfgFakeLua*>(s);
    ++lua->pcallCalls;
    lua->top += (lua->pcallResult == 0 ? nresults - 1 : 0);
    return lua->pcallResult;
}
static int triggerCfgType(void* s, int index)
{
    auto* lua = static_cast<TriggerCfgFakeLua*>(s);
    if (index == 1) return 4;
    return index == -2 ? lua->okType : lua->reasonType;
}
static int triggerCfgToBool(void* s, int) { return static_cast<TriggerCfgFakeLua*>(s)->okBool; }
static const char* triggerCfgToStr(void* s, int index, size_t* size)
{
    auto* lua = static_cast<TriggerCfgFakeLua*>(s);
    const char* text = index == 1 ? lua->path :
                       lua->pcallResult || lua->loadResult ? lua->errorMessage : lua->reason;
    if (size) *size = text ? strlen(text) : 0;
    return text;
}
static void triggerCfgPushClosure(void* s, int (*fn)(void*), int)
{
    auto& lua = *static_cast<TriggerCfgFakeLua*>(s);
    lua.closure = fn;
    ++lua.top;
}
static void triggerCfgSetGlobal(void* s, const char* name)
{
    auto& lua = *static_cast<TriggerCfgFakeLua*>(s);
    lua.global = name;
    --lua.top;
}
static long long triggerCfgToInteger(void* s, int, int* integer)
{
    *integer = 1;
    return static_cast<TriggerCfgFakeLua*>(s)->index;
}
static void triggerCfgPushInteger(void* s, long long value)
{
    auto& lua = *static_cast<TriggerCfgFakeLua*>(s);
    lua.returnedInteger = value;
    ++lua.top;
}
}
static void triggerCfgCompatTests()
{
    auto* cfgClass = reinterpret_cast<Il2CppClass*>(0x1001);
    auto* unionClass = reinterpret_cast<Il2CppClass*>(0x1002);
    auto* field = reinterpret_cast<void*>(0x1003);
    auto* getter = reinterpret_cast<const MethodInfo*>(0x1004);
    check(ufr_gamepad_trigger_cfg_compat_needed(true, cfgClass, nullptr, nullptr, unionClass),
          "desktop mode with missing PSTriggerEffectCfg.commands and valid TriggerEffectCommandUnion needs compat shim");
    check(!ufr_gamepad_trigger_cfg_compat_needed(false, cfgClass, nullptr, nullptr, unionClass) &&
          !ufr_gamepad_trigger_cfg_compat_needed(true, nullptr, nullptr, nullptr, unionClass) &&
          !ufr_gamepad_trigger_cfg_compat_needed(true, cfgClass, field, nullptr, unionClass) &&
          !ufr_gamepad_trigger_cfg_compat_needed(true, cfgClass, nullptr, getter, unionClass) &&
          !ufr_gamepad_trigger_cfg_compat_needed(true, cfgClass, nullptr, nullptr, nullptr),
          "mobile mode, native commands field/getter, or missing C# types skip compat shim");

    void* savedState = g_dsTriggerCfgLuaState;
    bool savedInstalled = g_dsTriggerCfgCompatInstalled.load(std::memory_order_acquire);
    const auto savedAPI = g_dsTriggerCfgLuaAPI;
    const auto savedHint = g_dsTriggerCfgHint;
    g_dsTriggerCfgLuaState = nullptr;
    g_dsTriggerCfgCompatInstalled.store(false, std::memory_order_release);

    UFRTriggerCfgLuaAPI api{
        triggerCfgGetTop, triggerCfgSetTop, triggerCfgLoad, triggerCfgPCall,
        triggerCfgType, triggerCfgToBool, triggerCfgToStr,
        triggerCfgPushClosure, triggerCfgSetGlobal, triggerCfgToInteger, triggerCfgPushInteger
    };
    TriggerCfgFakeLua luaA;
    std::string status;

    // Load failure restores stack and stays uninstalled for retry.
    luaA.loadResult = 3;
    check(!ufr_gamepad_run_trigger_cfg_lua(&luaA, api, status) && luaA.top == 7 &&
          status == "boom" && !g_dsTriggerCfgLuaState && !g_dsTriggerCfgCompatInstalled.load(),
          "Lua load error restores stack and does not mark trigger-cfg shim installed");
    check(luaA.chunk.find("PSTriggerEffectCfg") != std::string::npos &&
          luaA.chunk.find("TriggerEffectCommandUnion") != std::string::npos,
          "trigger-cfg compat chunk references both verified C# types");
    check(luaA.closure == ufr_gamepad_lua_trigger_cfg_hint &&
          std::string_view(luaA.global) == "__UFRTriggerCfgHint" &&
          luaA.chunk.find("local hint = _G.__UFRTriggerCfgHint") != std::string::npos &&
          luaA.chunk.find("if key ~= 'commands' or value ~= nil then") != std::string::npos &&
          luaA.chunk.find("local okPath, path = pcall(function()") != std::string::npos &&
          luaA.chunk.find("hint('')\n        return nil") != std::string::npos &&
          luaA.chunk.find("origIndex(obj, 'transform').parent") != std::string::npos &&
          luaA.chunk.find("Length = count, Count = count") != std::string::npos &&
          luaA.chunk.find("hint(path, idx)\n            return neutralCmd") != std::string::npos,
          "Lua shim preserves native commands and forwards indexed reads of the real object path");

    // Retryable false return (e.g. xlua not ready yet) restores stack and allows retry.
    luaA.loadResult = 0; luaA.pcallResult = 0; luaA.okBool = 0; luaA.reason = "xlua-unavailable";
    check(!ufr_gamepad_run_trigger_cfg_lua(&luaA, api, status) && luaA.top == 7 &&
          status == "xlua-unavailable" && !g_dsTriggerCfgLuaState && !g_dsTriggerCfgCompatInstalled.load(),
          "retryable Lua false result keeps shim pending without caching state");

    // Successful install marks state cached and skips redundant reloads on same LuaEnv.
    luaA.okBool = 1; luaA.reason = "installed";
    unsigned loadsBefore = luaA.loadCalls;
    check(ufr_gamepad_run_trigger_cfg_lua(&luaA, api, status) && luaA.top == 7 &&
          status == "installed" && g_dsTriggerCfgLuaState == &luaA && g_dsTriggerCfgCompatInstalled.load() &&
          luaA.loadCalls == loadsBefore + 1,
          "successful trigger-cfg shim install caches current LuaEnv and sets status flag");
    check(ufr_gamepad_run_trigger_cfg_lua(&luaA, api, status) && status == "cached" &&
          luaA.loadCalls == loadsBefore + 1,
          "repeated sync on the same LuaEnv is a zero-cost cached no-op");

    // New LuaEnv triggers fresh install.
    TriggerCfgFakeLua luaB;
    luaB.reason = "installed";
    check(ufr_gamepad_run_trigger_cfg_lua(&luaB, api, status) && luaB.top == 7 &&
          status == "installed" && g_dsTriggerCfgLuaState == &luaB && luaB.loadCalls == 1,
          "recreated LuaEnv reinstalls trigger-cfg shim");

    g_dsTriggerCfgLuaState = savedState;
    g_dsTriggerCfgCompatInstalled.store(savedInstalled, std::memory_order_release);

    const char* archeryPath = "UI/Combat/TyphoeaArcheryHudPanel/Main/StartLockingNode/PSTriggerEffectCfg";
    TriggerCfgFakeLua call;
    call.top = 1;
    call.path = archeryPath;
    check(luaB.closure(&call) == 1 && call.returnedInteger == 2,
          "archery child profile reports two commands under the active UI hierarchy");
    call.top = 2;

    UFRSceTriggerEffect emptyReq{};
    UFRTriggerCfgHint substituted;
    auto resolve = [&](const UFRSceTriggerEffect& request, double now) {
        return ufr_gamepad_resolve_trigger_request(request, now, &substituted);
    };
    auto hint = [&](const char* path, long long index) {
        call.path = path;
        call.index = index;
        luaB.closure(&call);
    };
    auto neutral = [&](double now) {
        const auto resolved = resolve(emptyReq, now);
        return !substituted.profile && memcmp(&resolved, &emptyReq, sizeof(resolved)) == 0;
    };
    check(neutral(10.0), "blank request without a hint remains neutral");

    struct TriggerCase {
        const char* path;
        size_t index;
        const char* source;
        UFRSceTriggerEffect expected;
        ufrds::Trigger decoded;
    };
    const TriggerCase cases[] = {
        {archeryPath, 0, "pc-archery-cfg", {{1, 1, 1, 2, 2, 2, 0, 0, 0, 0}, 2, 4},
         ufrds::positions({1, 1, 1, 2, 2, 2, 0, 0, 0, 0})},
        {archeryPath, 1, "pc-archery-cfg", {{0, 0, 1, 1, 1, 1, 1, 2, 2, 2, 50}, 2, 6},
         ufrds::positions({0, 0, 1, 1, 1, 1, 1, 2, 2, 2}, 50)},
        {"GachaLauncher", 0, "pc-gacha-cfg", {{1, 4}, 2, 1}, ufrds::feedback(1, 4)},
        {"WaterDroneAimPanel", 0, "pc-water-drone-cfg", {{2, 7, 160}, 2, 3}, ufrds::vibration(2, 7, 160)},
        {"InnMainHudPanel", 0, "pc-inn-rush-cfg", {{8, 8, 8, 8}, 2, 4},
         ufrds::positions({8, 8, 8, 8, 0, 0, 0, 0, 0, 0})},
    };
    for (const auto& test : cases) {
        hint(test.path, static_cast<long long>(test.index));
        g_dsTriggerCfgHint.observedAt = 10.0;
        const auto resolved = resolve(emptyReq, 10.1);
        ufrds::Trigger decoded{};
        check(substituted.profile && std::string_view(substituted.profile->source) == test.source &&
              substituted.index == test.index && memcmp(&resolved, &test.expected, sizeof(resolved)) == 0 &&
              ufr_gamepad_effect(resolved, decoded) && decoded == test.decoded,
              "each verified hint substitutes the complete PC command and decodes to its exact HID effect");
        check(neutral(10.2), "each hint is consumed at most once");
    }

    UFRSceTriggerEffect explicitReq{{2, 6, 3}, 2, 2};
    UFRSceTriggerEffect offReq{{}, 2, 0};
    UFRSceTriggerEffect modeOnlyReq{{}, 0, 1};
    UFRSceTriggerEffect payloadOnlyReq{{7}, 0, 0};
    hint(archeryPath, 1);
    g_dsTriggerCfgHint.observedAt = 10.0;
    for (const auto& request : {explicitReq, offReq, modeOnlyReq, payloadOnlyReq}) {
        const auto resolved = resolve(request, 10.1);
        check(!substituted.profile && memcmp(&resolved, &request, sizeof(resolved)) == 0 &&
              g_dsTriggerCfgHint.profile, "nonzero requests retain their bytes and leave the pending hint intact");
    }
    check(neutral(11.01) && !g_dsTriggerCfgHint.profile, "expired hint is discarded");

    hint(archeryPath, 0);
    hint("UI/OtherPanel/Main/StartLockingNode/PSTriggerEffectCfg", 0);
    check(neutral(since_start()), "same-named child under another panel stays neutral and clears the previous hint");
    hint(archeryPath, 2);
    check(neutral(since_start()), "out-of-range command index remains neutral");
    hint(archeryPath, 0);
    hint(archeryPath, 1);
    check(resolve(emptyReq, since_start()).mode == 6 && neutral(since_start()),
          "only the latest indexed read can supply the next blank request");

    // End-to-end trigger/end lifecycle with active DualSense sends Feedback(1,4) on R2 and clears on end.
    auto savedSetTrigger = g_dsOriginalSetTrigger;
    auto savedEndTrigger = g_dsOriginalEndTrigger;
    auto savedActive = g_dsActiveJoystick.load(std::memory_order_acquire);
    auto savedConnected = g_dsConnected.load(std::memory_order_acquire);
    auto savedAdaptive = g_dsRequests.adaptive;
    auto savedFocused = g_dsRequests.focused;
    g_dsOriginalSetTrigger = fakeTrigger;
    g_dsOriginalEndTrigger = fakeEnd;
    nativeEffectHandle = 77;
    g_dsActiveJoystick.store(true, std::memory_order_release);
    g_dsConnected.store(true, std::memory_order_release);
    { std::lock_guard<std::mutex> guard(g_dsMutex); g_dsRequests.clear(); g_dsRequests.adaptive = true; g_dsRequests.focused = true; }
    hint("GachaLauncher", 0);
    uint32_t handle = ufr_gamepad_trigger((void*)0x9001, emptyReq, 10, nullptr);
    check(handle == 77, "GachaLauncher trigger forwards native handle");
    {
        std::lock_guard<std::mutex> guard(g_dsMutex);
        check(g_dsRequests.appliedTriggers[1] == ufrds::feedback(1, 4) &&
              g_dsRequests.appliedTriggers[0] == ufrds::off(),
              "GachaLauncher trigger applies PC Feedback(1,4) strictly to R2");
    }
    ufr_gamepad_end_trigger((void*)0x9001, handle, nullptr);
    {
        std::lock_guard<std::mutex> guard(g_dsMutex);
        check(g_dsRequests.appliedTriggers[1] == ufrds::off(),
              "EndTriggerEffect clears GachaLauncher R2 resistance");
        g_dsRequests.clear();
        g_dsRequests.adaptive = savedAdaptive;
        g_dsRequests.focused = savedFocused;
    }
    g_dsOriginalSetTrigger = savedSetTrigger;
    g_dsOriginalEndTrigger = savedEndTrigger;
    g_dsActiveJoystick.store(savedActive, std::memory_order_release);
    g_dsConnected.store(savedConnected, std::memory_order_release);
    g_dsTriggerCfgLuaAPI = savedAPI;
    g_dsTriggerCfgHint = savedHint;
    puts("PASS: trigger-cfg Lua bridge, exact PC archery and Gacha effects, blank-only one-shot hints and native release");
    fflush(stdout);
}
#include "dualsense_port_tests.hpp"
#include "dualsense_media_bridge_tests.hpp"
#include "dualsense_file_bank_tests.hpp"
#include "dualsense_prepare_tests.hpp"
#include "dualsense_touchpad_bridge_tests.hpp"
int main()
{
    @autoreleasepool {
        clock_gettime(CLOCK_MONOTONIC,&g_startTS);
        patchThreadReleaseTests();
        motionRelayTests();
        protocolTests();mixerTests();floatHookTests();runtimeTests();capabilityOutputTests();triggerInputTests();inputObserverTests();luaReaderTests();menuKeyTests();audioRouteTests();hapticPcmTests();speakerSinkTests();rumbleOverloadTests();
        vibrationCapabilityTests();vibrationAliasTests();feedbackTraceTests();
        lightbarEffectAndIconTests();
        triggerCfgCompatTests();
        pcFileBankEarlyHookBridgeTests();pcBankBridgeTests();pcControllerStateTests();silentMotionFrameTests();pcmLifecycleRaceTests();
        pcMediaBridgeTests();
        pcFileBankBridgeTests();
        pcPrepareBridgeTests();
        touchpadBridgeTests();
        puts("PASS: DualSense USB/BT wire fixtures, CRC, all native trigger modes, durations/priority/release, float native-hook ABI, game forwarding/handle guards/settings/focus, IOKit disconnect/reconnect/write failures, input observer weak lifetime and unchanged callbacks");
        puts("PASS: selected live HID vibration capability, native bool/int getter ABI (near/far), all motor alias paths, stale/disconnected/error fallback, original result preservation and settings/focus gating");
        puts("PASS: bounded read-only event capture, names/results/callback preservation, real nine-argument native near/far ABI, peak/input sampling, expiry/overflow and retained evidence");
        puts("PASS: exact PC bank view/copy ownership, asynchronous callbacks/unload identity, PS state selection, silent Motion/Speaker timeline and concurrent HAL start/stop");
        puts("PASS: all 2208 original PC WEM hashes, 19 exact prefetch conversions, native-table reconciliation after partial failure, pending release and failed-Set rollback, caller-address reuse and resident-stream lifecycle");
        puts("PASS: all 1835 full PC file banks and hashes, readonly VFS package provenance, Init Motion bus conversion, real ID-load routing, callback identity/immediate completion/failure, complete original media preload/retry/clear");
        puts("PASS: original PC event preparation avoids verified iOS short reads, retains native owned-buffer identity, preserves other readers/failures, nested and concurrent thread scopes, and published-source lifetime across setting changes");
        puts("PASS: physical two-contact touchpad, PC normalized coordinates, native bool/out Vector2 hooks, original MultiAction start/delta/end, independent click edges and selected/focus/disconnect gates");
        puts("PASS: LightBarEffect priority stack, Unity Color byte mapping, and DualSense PlayStation icon gating");
    }
}
