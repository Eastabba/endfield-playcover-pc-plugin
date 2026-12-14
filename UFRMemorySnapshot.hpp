// Bounded process-memory snapshot helpers for diagnostics.
#pragma once
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <mach/mach.h>
#include <unistd.h>

namespace UFRMemorySnapshotV1 {
// Read-only process and device gauges. These quantities overlap on unified
// memory and must never be summed to manufacture an apparent memory limit.
static inline NSDictionary* Snapshot(id<MTLDevice> device,NSString* label) {
    task_vm_info_data_t vm{};
    mach_msg_type_number_t count=TASK_VM_INFO_COUNT;
    const kern_return_t result=task_info(mach_task_self(),TASK_VM_INFO,
        reinterpret_cast<task_info_t>(&vm),&count);
    const bool taskOK=result==KERN_SUCCESS;
    const bool footprint=taskOK&&count>=TASK_VM_INFO_REV1_COUNT;
    const bool limit=taskOK&&count>=TASK_VM_INFO_REV4_COUNT;
    return @{@"schema":@"ufr.memory-snapshot.v1",@"pid":@(getpid()),@"label":label?:@"",
        @"timeUnixSeconds":@(NSDate.date.timeIntervalSince1970),
        @"physicalMemoryBytes":@(NSProcessInfo.processInfo.physicalMemory),
        @"taskInfoKernReturn":@(result),@"taskInfoReturnedIntegers":@(count),
        @"residentBytes":taskOK?@(vm.resident_size):(id)[NSNull null],
        @"compressedBytes":taskOK?@(vm.compressed):(id)[NSNull null],
        @"physFootprintBytes":footprint?@(vm.phys_footprint):(id)[NSNull null],
        @"dirtyLimitBytesRemaining":limit?@(vm.limit_bytes_remaining):(id)[NSNull null],
        @"metalCurrentAllocatedBytes":device?@(device.currentAllocatedSize):(id)[NSNull null],
        @"metalRecommendedWorkingSetBytes":device?@(device.recommendedMaxWorkingSetSize):(id)[NSNull null],
        @"hasUnifiedMemory":device?@(device.hasUnifiedMemory):(id)[NSNull null],
        @"fixedProcessLimitVerified":@NO,
        @"interpretation":@"Point-in-time public task_info and Metal gauges. Null is unavailable; zero remaining does not establish an unlimited budget. Metal allocations can overlap process footprint. Recommended working set is a performance guideline, not a process cap."};
}
}
