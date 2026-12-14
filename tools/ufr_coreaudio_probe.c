#include <CoreAudio/CoreAudio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void fourcc(UInt32 value, char out[5]) {
    out[0] = (char)(value >> 24); out[1] = (char)(value >> 16);
    out[2] = (char)(value >> 8); out[3] = (char)value; out[4] = 0;
}

static void print_layout(AudioDeviceID device, AudioObjectPropertyScope scope,
                         AudioObjectPropertyElement element) {
    AudioObjectPropertyAddress property = {kAudioDevicePropertyPreferredChannelLayout, scope, element};
    UInt32 size = 0;
    OSStatus status = AudioObjectGetPropertyDataSize(device, &property, 0, NULL, &size);
    if (status || size < sizeof(AudioChannelLayout)) {
        printf("    layout %u/%u unavailable status=%d size=%u\n", scope, element, (int)status, size);
        return;
    }
    AudioChannelLayout* layoutPtr = calloc(1, size);
    UInt32 actualSize = size;
    status = AudioObjectGetPropertyData(device, &property, 0, NULL, &actualSize, layoutPtr);
    if (status == noErr) {
        AudioChannelLayout layout = *layoutPtr;
        char tag[5]; fourcc(layout.mChannelLayoutTag, tag);
        printf("    layout tag=%s channels=%u bitmap=0x%x descriptions=%u\n",
               tag, layout.mChannelLayoutTag == kAudioChannelLayoutTag_UseChannelDescriptions ? 0 :
               AudioChannelLayoutTag_GetNumberOfChannels(layout.mChannelLayoutTag),
               layout.mChannelBitmap, layout.mNumberChannelDescriptions);
        UInt32 needed = sizeof(AudioChannelLayout);
        if (layout.mNumberChannelDescriptions) needed += (layout.mNumberChannelDescriptions - 1) * sizeof(AudioChannelDescription);
        UInt32 count = needed <= actualSize ? layout.mNumberChannelDescriptions : 0;
        for (UInt32 i = 0; i < count; ++i) {
            char label[5]; fourcc(layout.mChannelDescriptions[i].mChannelLabel, label);
            printf("      ch%u label=%s flags=0x%x coords=%.3f %.3f %.3f\n", i, label,
                   layout.mChannelDescriptions[i].mChannelFlags,
                   layout.mChannelDescriptions[i].mCoordinates[0],
                   layout.mChannelDescriptions[i].mCoordinates[1],
                   layout.mChannelDescriptions[i].mCoordinates[2]);
        }
    } else printf("    layout read failed status=%d size=%u\n", (int)status, actualSize);
    free(layoutPtr);
}

int main(void) {
    AudioObjectPropertyAddress address = {kAudioHardwarePropertyDevices,
        kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &address, 0, NULL, &size)) return 1;
    AudioDeviceID devices[128] = {};
    if (size > sizeof(devices)) size = sizeof(devices);
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &address, 0, NULL, &size, devices)) return 2;
    for (UInt32 i = 0; i < size / sizeof(AudioDeviceID); ++i) {
        AudioDeviceID device = devices[i];
        CFStringRef name = NULL;
        UInt32 nameSize = sizeof(name);
        AudioObjectGetPropertyData(device, &(AudioObjectPropertyAddress){
            kAudioObjectPropertyName, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain},
            0, NULL, &nameSize, &name);
        char nameUtf8[256] = "?";
        if (name) { CFStringGetCString(name, nameUtf8, sizeof(nameUtf8), kCFStringEncodingUTF8); CFRelease(name); }
        UInt32 transport = 0;
        double rate = 0;
        AudioObjectGetPropertyData(device, &(AudioObjectPropertyAddress){
            kAudioDevicePropertyTransportType, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain},
            0, NULL, &size, &transport);
        UInt32 rateSize = sizeof(rate);
        OSStatus rateStatus = AudioObjectGetPropertyData(device, &(AudioObjectPropertyAddress){
            kAudioDevicePropertyNominalSampleRate, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain},
            0, NULL, &rateSize, &rate);
        size = 0;
        AudioObjectGetPropertyDataSize(device, &(AudioObjectPropertyAddress){
            kAudioDevicePropertyStreamConfiguration, kAudioDevicePropertyScopeOutput, kAudioObjectPropertyElementMain},
            0, NULL, &size);
        AudioBufferList* buffers = size ? malloc(size) : NULL;
        if (buffers) AudioObjectGetPropertyData(device, &(AudioObjectPropertyAddress){
            kAudioDevicePropertyStreamConfiguration, kAudioDevicePropertyScopeOutput, kAudioObjectPropertyElementMain},
            0, NULL, &size, buffers);
        printf("device %u name='%s' transport=0x%x rate=%.0f (status=%d) outputBuffers=%u\n",
               device, nameUtf8, transport, rate, (int)rateStatus, buffers ? buffers->mNumberBuffers : 0);
        if (buffers) {
            for (UInt32 b = 0; b < buffers->mNumberBuffers; ++b)
                printf("    stream %u channels=%u\n", b, buffers->mBuffers[b].mNumberChannels);
            print_layout(device, kAudioDevicePropertyScopeOutput, kAudioObjectPropertyElementMain);
            for (UInt32 b = 0; b < buffers->mNumberBuffers; ++b)
                print_layout(device, kAudioDevicePropertyScopeOutput, b + 1);
        }
        free(buffers);
    }
    return 0;
}
