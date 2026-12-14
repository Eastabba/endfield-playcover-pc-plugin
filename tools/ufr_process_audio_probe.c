#include <CoreAudio/CoreAudio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static UInt32 u32(AudioObjectID object, AudioObjectPropertySelector selector) {
    UInt32 value = 0, size = sizeof(value);
    AudioObjectPropertyAddress address = {selector, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    if (AudioObjectGetPropertyData(object, &address, 0, NULL, &size, &value)) return 0xFFFFFFFFu;
    return value;
}

static void bundle(AudioObjectID object, char out[256]) {
    CFStringRef value = NULL; UInt32 size = sizeof(value);
    AudioObjectPropertyAddress address = {kAudioProcessPropertyBundleID, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    out[0] = 0;
    if (!AudioObjectGetPropertyData(object, &address, 0, NULL, &size, &value) && value) {
        CFStringGetCString(value, out, 256, kCFStringEncodingUTF8);
        CFRelease(value);
    }
}

static void devices(AudioObjectID object) {
    AudioObjectPropertyAddress address = {kAudioProcessPropertyDevices, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(object, &address, 0, NULL, &size) || size < sizeof(AudioDeviceID)) {
        printf(" devices=none");
        return;
    }
    AudioDeviceID list[64];
    if (size > sizeof(list)) size = sizeof(list);
    if (AudioObjectGetPropertyData(object, &address, 0, NULL, &size, list)) return;
    printf(" devices=[");
    for (UInt32 i = 0; i < size / sizeof(AudioDeviceID); ++i)
        printf("%s%u", i ? "," : "", list[i]);
    printf("]");
}

int main(int argc, char **argv) {
    pid_t wanted = argc > 1 ? atoi(argv[1]) : 0;
    AudioObjectPropertyAddress address = {kAudioHardwarePropertyProcessObjectList, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &address, 0, NULL, &size)) return 1;
    AudioObjectID objects[512];
    if (size > sizeof(objects)) size = sizeof(objects);
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &address, 0, NULL, &size, objects)) return 2;
    for (UInt32 i = 0; i < size / sizeof(AudioObjectID); ++i) {
        UInt32 pid = u32(objects[i], kAudioProcessPropertyPID);
        if (wanted && pid != (UInt32)wanted) continue;
        char bid[256]; bundle(objects[i], bid);
        printf("object=%u pid=%u bundle='%s' running=%u out=%u in=%u", objects[i], pid, bid,
               u32(objects[i], kAudioProcessPropertyIsRunning),
               u32(objects[i], kAudioProcessPropertyIsRunningOutput),
               u32(objects[i], kAudioProcessPropertyIsRunningInput));
        devices(objects[i]);
        printf("\n");
    }
    AudioDeviceID output = 0; UInt32 outputSize = sizeof(output);
    AudioObjectPropertyAddress defaultAddress = {kAudioHardwarePropertyDefaultOutputDevice,
        kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    if (!AudioObjectGetPropertyData(kAudioObjectSystemObject, &defaultAddress, 0, NULL, &outputSize, &output)) {
        Float32 volume = -1, mute = -1; UInt32 scalarSize = sizeof(Float32), muteSize = sizeof(UInt32);
        AudioObjectPropertyAddress volumeAddress = {kAudioDevicePropertyVolumeScalar,
            kAudioDevicePropertyScopeOutput, kAudioObjectPropertyElementMain};
        AudioObjectPropertyAddress muteAddress = {kAudioDevicePropertyMute,
            kAudioDevicePropertyScopeOutput, kAudioObjectPropertyElementMain};
        AudioObjectGetPropertyData(output, &volumeAddress, 0, NULL, &scalarSize, &volume);
        AudioObjectGetPropertyData(output, &muteAddress, 0, NULL, &muteSize, &mute);
        printf("defaultOutput=%u volume=%.3f mute=%.0f\n", output, volume, (double)(UInt32)mute);
    }
    return 0;
}
