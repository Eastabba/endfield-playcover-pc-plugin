// Read-only CoreAudio process tap: measures whether a running app outputs
// non-zero PCM. Does not modify the app or its audio route; CATapUnmuted keeps
// normal playback intact. Requires the Audio Capture privacy permission.
#import <Foundation/Foundation.h>
#import <CoreAudio/CoreAudio.h>
#import <CoreAudio/AudioHardwareTapping.h>
#import <CoreAudio/CATapDescription.h>

static AudioObjectID processObject(pid_t pid) {
    AudioObjectPropertyAddress address = {kAudioHardwarePropertyProcessObjectList,
        kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &address, 0, NULL, &size)) return 0;
    AudioObjectID list[512];
    if (size > sizeof(list)) size = sizeof(list);
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &address, 0, NULL, &size, list)) return 0;
    for (UInt32 i = 0; i < size / sizeof(AudioObjectID); ++i) {
        AudioObjectPropertyAddress pidAddress = {kAudioProcessPropertyPID,
            kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
        pid_t value = 0; UInt32 valueSize = sizeof(value);
        if (!AudioObjectGetPropertyData(list[i], &pidAddress, 0, NULL, &valueSize, &value) && value == pid)
            return list[i];
    }
    return 0;
}

int main(int argc, char** argv) {
    @autoreleasepool {
        if (argc < 2) { fprintf(stderr, "usage: %s <pid> [seconds]\n", argv[0]); return 2; }
        pid_t pid = (pid_t)atoi(argv[1]);
        double seconds = argc > 2 ? atof(argv[2]) : 3.0;
        AudioObjectID process = processObject(pid);
        if (!process) { fprintf(stderr, "no CoreAudio process object for pid %d\n", pid); return 3; }
        CATapDescription* description =
            [[CATapDescription alloc] initStereoMixdownOfProcesses:@[@(process)]];
        description.name = @"UFR PCM probe";
        description.privateTap = YES;
        description.muteBehavior = CATapUnmuted;
        AudioObjectID tap = 0;
        OSStatus status = AudioHardwareCreateProcessTap(description, &tap);
        if (status || !tap) { fprintf(stderr, "create tap failed status=%d\n", (int)status); return 4; }
        NSDictionary* aggregate = @{
            [NSString stringWithUTF8String:kAudioAggregateDeviceNameKey]: @"UFR PCM probe",
            [NSString stringWithUTF8String:kAudioAggregateDeviceUIDKey]: [NSString stringWithFormat:@"com.ufr.pcm.%@", description.UUID.UUIDString],
            [NSString stringWithUTF8String:kAudioAggregateDeviceIsPrivateKey]: @YES,
            [NSString stringWithUTF8String:kAudioAggregateDeviceTapAutoStartKey]: @YES,
            [NSString stringWithUTF8String:kAudioAggregateDeviceTapListKey]: @[@{
                [NSString stringWithUTF8String:kAudioSubTapUIDKey]: description.UUID.UUIDString,
                [NSString stringWithUTF8String:kAudioSubTapDriftCompensationKey]: @YES }]
        };
        AudioObjectID device = 0;
        status = AudioHardwareCreateAggregateDevice((__bridge CFDictionaryRef)aggregate, &device);
        if (status || !device) { fprintf(stderr, "create aggregate failed status=%d\n", (int)status);
            AudioHardwareDestroyProcessTap(tap); return 5; }
        __block double peak = 0, sum = 0;
        __block uint64_t samples = 0;
        __block uint64_t callbacks = 0;
        AudioDeviceIOProcID proc = NULL;
        status = AudioDeviceCreateIOProcIDWithBlock(&proc, device, NULL,
            ^(const AudioTimeStamp* now, const AudioBufferList* input,
              const AudioTimeStamp* inputTime, AudioBufferList* output, const AudioTimeStamp* outputTime) {
                (void)now; (void)inputTime; (void)output; (void)outputTime;
                if (!input) return;
                for (UInt32 b = 0; b < input->mNumberBuffers; ++b) {
                    const AudioBuffer* buffer = &input->mBuffers[b];
                    if (!buffer->mData || buffer->mDataByteSize < sizeof(float)) continue;
                    const float* values = (const float*)buffer->mData;
                    UInt32 count = buffer->mDataByteSize / sizeof(float);
                    for (UInt32 i = 0; i < count; ++i) {
                        double v = fabs(values[i]);
                        if (v > peak) peak = v;
                        sum += v; ++samples;
                    }
                }
                ++callbacks;
            });
        if (status || !proc) { fprintf(stderr, "create IOProc failed status=%d\n", (int)status);
            AudioHardwareDestroyAggregateDevice(device); AudioHardwareDestroyProcessTap(tap); return 6; }
        status = AudioDeviceStart(device, proc);
        if (status) { fprintf(stderr, "start failed status=%d\n", (int)status);
            AudioDeviceDestroyIOProcID(device, proc); AudioHardwareDestroyAggregateDevice(device);
            AudioHardwareDestroyProcessTap(tap); return 7; }
        [NSThread sleepForTimeInterval:seconds];
        AudioDeviceStop(device, proc);
        AudioDeviceDestroyIOProcID(device, proc);
        AudioHardwareDestroyAggregateDevice(device);
        AudioHardwareDestroyProcessTap(tap);
        printf("pid=%d callbacks=%llu samples=%llu peak=%.6f mean=%.6f\n", pid,
               (unsigned long long)callbacks, (unsigned long long)samples, peak,
               samples ? sum / (double)samples : 0.0);
    }
    return 0;
}
