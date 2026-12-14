#import <Foundation/Foundation.h>
#import <CoreAudio/CoreAudio.h>
#import <CoreAudio/AudioHardwareTapping.h>
#import <CoreAudio/CATapDescription.h>
#include <unistd.h>
#include <math.h>

static volatile uint64_t g_frames;
static volatile float g_peak;
static volatile double g_energy;

static OSStatus capture(AudioObjectID, const AudioTimeStamp*, const AudioBufferList* input,
                        const AudioTimeStamp*, AudioBufferList*, const AudioTimeStamp*, void*) {
    if (!input) return noErr;
    uint64_t frames = 0;
    float peak = 0;
    double energy = 0;
    for (UInt32 i = 0; i < input->mNumberBuffers; ++i) {
        const AudioBuffer buffer = input->mBuffers[i];
        if (!buffer.mData || !buffer.mNumberChannels) continue;
        const float* samples = (const float*)buffer.mData;
        size_t count = buffer.mDataByteSize / sizeof(float);
        frames += count / buffer.mNumberChannels;
        for (size_t j = 0; j < count; ++j) {
            float value = fabsf(samples[j]);
            if (value > peak) peak = value;
            energy += value * value;
        }
    }
    g_frames += frames;
    if (peak > g_peak) g_peak = peak;
    g_energy += energy;
    return noErr;
}

int main(int argc, const char** argv) {
    @autoreleasepool {
        if (argc < 2) { fprintf(stderr, "usage: %s <pid> [seconds]\n", argv[0]); return 2; }
        pid_t pid = (pid_t)atoi(argv[1]);
        int seconds = argc > 2 ? atoi(argv[2]) : 3;
        AudioObjectPropertyAddress translate = {kAudioHardwarePropertyTranslatePIDToProcessObject,
            kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
        pid_t qualifier = pid;
        AudioObjectID process = 0;
        UInt32 size = sizeof(process);
        OSStatus status = AudioObjectGetPropertyData(kAudioObjectSystemObject, &translate,
            sizeof(qualifier), &qualifier, &size, &process);
        if (status || !process) { fprintf(stderr, "process object: 0x%x\n", (unsigned)status); return 3; }

        CATapDescription* description = [[CATapDescription alloc]
            initStereoMixdownOfProcesses:@[@(process)]];
        description.name = @"UFR audio probe";
        description.privateTap = YES;
        description.muteBehavior = CATapUnmuted;
        AudioObjectID tap = 0;
        status = AudioHardwareCreateProcessTap(description, &tap);
        if (status || !tap) { fprintf(stderr, "tap create: 0x%x\n", (unsigned)status); return 4; }

        CFStringRef tapUID = NULL;
        UInt32 uidSize = sizeof(tapUID);
        AudioObjectPropertyAddress uidAddress = {kAudioTapPropertyUID,
            kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
        status = AudioObjectGetPropertyData(tap, &uidAddress, 0, NULL, &uidSize, &tapUID);
        if (status || !tapUID) { fprintf(stderr, "tap uid: 0x%x\n", (unsigned)status); AudioHardwareDestroyProcessTap(tap); return 5; }

        NSString* uidString = (__bridge_transfer NSString*)tapUID;
        NSDictionary* tapInfo = @{ @kAudioSubTapUIDKey: uidString };
        NSDictionary* aggregateDescription = @{
            @kAudioAggregateDeviceUIDKey: [NSString stringWithFormat:@"com.ufr.audio-probe.%d", pid],
            @kAudioAggregateDeviceNameKey: @"UFR audio probe",
            @kAudioAggregateDeviceIsPrivateKey: @YES,
            @kAudioAggregateDeviceTapListKey: @[tapInfo],
            @kAudioAggregateDeviceTapAutoStartKey: @YES
        };
        AudioObjectID aggregate = 0;
        status = AudioHardwareCreateAggregateDevice((__bridge CFDictionaryRef)aggregateDescription, &aggregate);
        if (status || !aggregate) { fprintf(stderr, "aggregate create: 0x%x\n", (unsigned)status); AudioHardwareDestroyProcessTap(tap); return 6; }

        AudioDeviceIOProcID proc = NULL;
        status = AudioDeviceCreateIOProcID(aggregate, capture, NULL, &proc);
        if (status || !proc) { fprintf(stderr, "ioproc: 0x%x\n", (unsigned)status); AudioHardwareDestroyAggregateDevice(aggregate); AudioHardwareDestroyProcessTap(tap); return 7; }
        status = AudioDeviceStart(aggregate, proc);
        if (status) { fprintf(stderr, "start: 0x%x\n", (unsigned)status); AudioDeviceDestroyIOProcID(aggregate, proc); AudioHardwareDestroyAggregateDevice(aggregate); AudioHardwareDestroyProcessTap(tap); return 8; }

        sleep((unsigned)seconds);
        AudioDeviceStop(aggregate, proc);
        AudioDeviceDestroyIOProcID(aggregate, proc);
        AudioHardwareDestroyAggregateDevice(aggregate);
        AudioHardwareDestroyProcessTap(tap);
        printf("frames=%llu peak=%.6f energy=%.6f\n",
               (unsigned long long)g_frames, (double)g_peak, g_energy);
    }
    return 0;
}
