// Bounded shader-factory timing records and diagnostics.
#pragma once

#import <Foundation/Foundation.h>
#import <objc/message.h>
#import <objc/runtime.h>

#include <objc/message.h>
#include <objc/runtime.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <pthread.h>
#include <time.h>
#include <vector>

namespace UFRShaderTimingV1 {

constexpr uint32_t kMaxFactoryRecords = 1024;
constexpr uint32_t kDefaultFactoryRecords = 512;
constexpr double kMaxSeconds = 300.0;
constexpr uint32_t kMaxEventSnapshot = 16;

// Bounded timing configuration captured before hooks are installed.
struct Config {
    bool enabled = false;
    double maxSeconds = 120.0;
    uint32_t maxRecords = kDefaultFactoryRecords;
    bool includeFunctions = false;
};

// One factory event with enough identity to correlate async completion.
struct Record {
    uint64_t id = 0;
    char factory[128] = {};
    char inputKind[32] = {};
    uint32_t binaryArchives = 0;
    bool async = false;
    bool completionExpected = true;
    bool reflection = false;
    bool success = false;
    bool submitDone = false;
    bool completionDone = false;
    bool completed = false;
    bool entryMainThread = false;
    bool submitMainThread = false;
    bool completionMainThread = false;
    uint64_t entryThreadID = 0;
    uint64_t submitThreadID = 0;
    uint64_t completionThreadID = 0;
    uint64_t entryMonotonicNs = 0;
    uint64_t submitMonotonicNs = 0;
    uint64_t completionMonotonicNs = 0;
    char outcome[24] = {};
    char errorDomain[64] = {};
    int64_t errorCode = 0;
};

inline uint64_t monotonic_ns()
{
    struct timespec ts = {};
    clock_gettime(CLOCK_UPTIME_RAW, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

inline void current_thread(uint64_t& threadID, bool& mainThread)
{
    threadID = 0;
    mainThread = pthread_main_np() != 0;
    pthread_threadid_np(nullptr, &threadID);
}

inline void copy_string(char* destination, size_t capacity, const char* source)
{
    if (!destination || capacity == 0) return;
    if (!source) { destination[0] = '\0'; return; }
    snprintf(destination, capacity, "%s", source);
}

inline uint32_t binary_archive_count(id descriptor)
{
    if (!descriptor || ![descriptor respondsToSelector:@selector(binaryArchives)]) return 0;
    id archives = ((id(*)(id, SEL))objc_msgSend)(descriptor, @selector(binaryArchives));
    return [archives isKindOfClass:[NSArray class]] ? (uint32_t)[archives count] : 0;
}

inline const char* selector_name(SEL selector)
{
    return selector ? sel_getName(selector) : nullptr;
}

namespace detail {

inline std::atomic<bool>& enabled()
{
    static std::atomic<bool> value{false};
    return value;
}

inline std::atomic<bool>& stopped()
{
    static std::atomic<bool> value{false};
    return value;
}
inline std::atomic<bool>& include_functions() { static std::atomic<bool> value{false};return value; }

inline std::atomic<uint64_t>& capture_token()
{
    static std::atomic<uint64_t> value{0};
    return value;
}

inline std::atomic<uint64_t>& started_ns()
{
    static std::atomic<uint64_t> value{0};
    return value;
}

inline std::atomic<uint32_t>& admitted_records()
{
    static std::atomic<uint32_t> value{0};
    return value;
}

inline std::atomic<uint32_t>& dropped_records()
{
    static std::atomic<uint32_t> value{0};
    return value;
}

inline std::atomic<uint64_t>& next_token()
{
    static std::atomic<uint64_t> value{1};
    return value;
}

inline std::atomic<double>& max_seconds()
{
    static std::atomic<double> value{120.0};
    return value;
}

inline std::atomic<uint32_t>& max_records()
{
    static std::atomic<uint32_t> value{kDefaultFactoryRecords};
    return value;
}

inline const char*& stop_reason()
{
    static const char* reason = nullptr;
    return reason;
}

inline void set_stop_reason(const char* reason)
{
    stop_reason() = reason;
}

inline std::mutex& records_mutex()
{
    // The injected dylib's atexit handler and late Metal callbacks can run
    // after C++ function-static destructors. Keep bounded state alive until
    // process exit, as the existing runtime hook registries do.
    static auto* value = new std::mutex;
    return *value;
}

inline std::map<uint64_t, Record>& records()
{
    static auto* value = new std::map<uint64_t, Record>;
    return *value;
}

inline std::deque<uint64_t>& completed_order()
{
    static auto* value = new std::deque<uint64_t>;
    return *value;
}

inline void reset_state(const Config& config)
{
    std::lock_guard<std::mutex> lock(records_mutex());
    records().clear();
    completed_order().clear();
    enabled().store(config.enabled, std::memory_order_release);
    stopped().store(false, std::memory_order_release);
    include_functions().store(config.includeFunctions,std::memory_order_release);
    capture_token().store(0, std::memory_order_release);
    started_ns().store(0, std::memory_order_release);
    admitted_records().store(0, std::memory_order_release);
    dropped_records().store(0, std::memory_order_release);
    // IDs never repeat: a late callback from a prior test/capture cannot
    // complete an unrelated record after reinitialization.
    max_seconds().store(std::isfinite(config.maxSeconds) ? std::min(std::max(config.maxSeconds, 0.001), kMaxSeconds) : 120.0, std::memory_order_release);
    max_records().store(std::min(std::max(config.maxRecords, 1u), kMaxFactoryRecords), std::memory_order_release);
    set_stop_reason(nullptr);
}

inline void finalize_record(Record& record)
{
    record.completed = true;
    completed_order().push_back(record.id);
    while (completed_order().size() > max_records().load(std::memory_order_relaxed)) {
        uint64_t oldID = completed_order().front();
        completed_order().pop_front();
        records().erase(oldID);
    }
}

inline void set_error(Record& record, NSError* error)
{
    if (!error) {
        record.errorDomain[0] = '\0';
        record.errorCode = 0;
        return;
    }
    copy_string(record.errorDomain, sizeof(record.errorDomain), error.domain.UTF8String);
    record.errorCode = error.code;
}

} // namespace detail

inline void Initialize(const Config& config)
{
    detail::reset_state(config);
}

inline void Stop()
{
    std::lock_guard<std::mutex> lock(detail::records_mutex());
    detail::stopped().store(true, std::memory_order_release);
    detail::set_stop_reason("manual");
}

inline bool Enabled()
{
    return detail::enabled().load(std::memory_order_acquire) && !detail::stopped().load(std::memory_order_acquire);
}
inline bool FunctionsEnabled() {return detail::include_functions().load(std::memory_order_acquire);}

inline uint64_t CaptureToken()
{
    return detail::capture_token().load(std::memory_order_acquire);
}

inline uint64_t Begin(const char* factory, const char* inputKind, uint32_t binaryArchives,
                      bool async, bool completionExpected)
{
    if (!factory || !inputKind || !Enabled()) return 0;
    const uint64_t now = monotonic_ns();
    std::lock_guard<std::mutex> lock(detail::records_mutex());
    if (!Enabled()) return 0;
    if (detail::started_ns().load(std::memory_order_relaxed) == 0) {
        detail::started_ns().store(now, std::memory_order_release);
        detail::capture_token().store(detail::next_token().fetch_add(1, std::memory_order_relaxed), std::memory_order_release);
    }
    const uint64_t started = detail::started_ns().load(std::memory_order_relaxed);
    const double limit = detail::max_seconds().load(std::memory_order_relaxed);
    if ((double)(now - started) / 1000000000.0 > limit) {
        detail::dropped_records().fetch_add(1, std::memory_order_relaxed);
        detail::stopped().store(true, std::memory_order_release);
        detail::set_stop_reason("expiry");
        return 0;
    }
    if (detail::admitted_records().load(std::memory_order_relaxed) >= detail::max_records().load(std::memory_order_relaxed)) {
        detail::dropped_records().fetch_add(1, std::memory_order_relaxed);
        detail::stopped().store(true, std::memory_order_release);
        detail::set_stop_reason("capacity");
        return 0;
    }
    Record record;
    record.id = detail::next_token().fetch_add(1, std::memory_order_relaxed);
    record.async = async;
    record.completionExpected = completionExpected;
    record.binaryArchives = std::min(binaryArchives, 1024u);
    record.entryMonotonicNs = now;
    current_thread(record.entryThreadID, record.entryMainThread);
    copy_string(record.factory, sizeof(record.factory), factory);
    copy_string(record.inputKind, sizeof(record.inputKind), inputKind);
    detail::records().emplace(record.id, record);
    detail::admitted_records().fetch_add(1, std::memory_order_relaxed);
    return record.id;
}

inline uint64_t Begin(SEL selector, const char* inputKind, id descriptor,
                      bool async, bool completionExpected)
{
    return Begin(selector_name(selector), inputKind, binary_archive_count(descriptor), async, completionExpected);
}

inline void SyncEnd(uint64_t token, bool success, NSError* error, bool reflectionPresent)
{
    if (!token) return;
    const uint64_t now = monotonic_ns();
    bool submitMainThread = false;
    uint64_t submitThreadID = 0;
    current_thread(submitThreadID, submitMainThread);
    std::lock_guard<std::mutex> lock(detail::records_mutex());
    auto found = detail::records().find(token);
    if (found == detail::records().end()) return;
    Record& record = found->second;
    record.submitMonotonicNs = now;
    record.completionMonotonicNs = now;
    record.submitThreadID = submitThreadID;
    record.completionThreadID = submitThreadID;
    record.submitMainThread = submitMainThread;
    record.completionMainThread = submitMainThread;
    record.submitDone = true;
    record.completionDone = true;
    record.success = success;
    record.reflection = reflectionPresent;
    // A successful Metal call need not clear the caller's old NSError.
    // Never dereference or report that stale value as this call's failure.
    detail::set_error(record, success ? nil : error);
    copy_string(record.outcome, sizeof(record.outcome), success ? "success" : "error");
    detail::finalize_record(record);
}

inline void AsyncSubmitEnd(uint64_t token, bool success, NSError* error, bool reflectionPresent)
{
    if (!token) return;
    const uint64_t now = monotonic_ns();
    bool submitMainThread = false;
    uint64_t submitThreadID = 0;
    current_thread(submitThreadID, submitMainThread);
    std::lock_guard<std::mutex> lock(detail::records_mutex());
    auto found = detail::records().find(token);
    if (found == detail::records().end()) return;
    Record& record = found->second;
    record.submitMonotonicNs = now;
    record.submitThreadID = submitThreadID;
    record.submitMainThread = submitMainThread;
    record.submitDone = true;
    if (!record.completionExpected) {
        record.completionDone = true;
        record.success = success;
        record.reflection = reflectionPresent;
        detail::set_error(record, error);
        copy_string(record.outcome, sizeof(record.outcome), success ? "nilHandler" : "error");
        detail::finalize_record(record);
    } else if (record.completionDone) {
        detail::finalize_record(record);
    } else {
        copy_string(record.outcome, sizeof(record.outcome), "submitted");
    }
}

inline void AsyncCompletionEnd(uint64_t token, bool success, NSError* error, bool reflectionPresent)
{
    if (!token) return;
    const uint64_t now = monotonic_ns();
    bool completionMainThread = false;
    uint64_t completionThreadID = 0;
    current_thread(completionThreadID, completionMainThread);
    std::lock_guard<std::mutex> lock(detail::records_mutex());
    auto found = detail::records().find(token);
    if (found == detail::records().end()) return;
    Record& record = found->second;
    record.completionMonotonicNs = now;
    record.completionThreadID = completionThreadID;
    record.completionMainThread = completionMainThread;
    record.completionDone = true;
    record.success = success;
    record.reflection = reflectionPresent;
    detail::set_error(record, error);
    copy_string(record.outcome, sizeof(record.outcome), success ? "success" : "error");
    if (record.submitDone) detail::finalize_record(record);
}

inline NSDictionary* Status()
{
    std::lock_guard<std::mutex> lock(detail::records_mutex());
    NSMutableArray* events = [NSMutableArray array];
    auto describe=[](const Record& record) -> NSDictionary* {
        const uint64_t submit=record.submitMonotonicNs>=record.entryMonotonicNs?record.submitMonotonicNs-record.entryMonotonicNs:0;
        const uint64_t completion=record.completionMonotonicNs>=record.entryMonotonicNs?record.completionMonotonicNs-record.entryMonotonicNs:0;
        return @{@"id":@(record.id),@"factory":@(record.factory),@"inputKind":@(record.inputKind),
            @"binaryArchives":@(record.binaryArchives),@"async":@(record.async),
            @"entryMonotonicNs":@(record.entryMonotonicNs),@"entryMainThread":@(record.entryMainThread),@"entryThreadID":@(record.entryThreadID),
            @"submitMonotonicNs":record.submitDone?@(record.submitMonotonicNs):(id)NSNull.null,
            @"submitMainThread":@(record.submitMainThread),@"submitThreadID":@(record.submitThreadID),
            @"submitDurationNs":record.submitDone?@(submit):(id)NSNull.null,
            @"completionMonotonicNs":record.completionThreadID?@(record.completionMonotonicNs):(id)NSNull.null,
            @"completionMainThread":record.completionThreadID?@(record.completionMainThread):(id)NSNull.null,
            @"completionThreadID":record.completionThreadID?@(record.completionThreadID):(id)NSNull.null,
            @"completionDurationNs":record.completionThreadID?@(completion):(id)NSNull.null,
            @"reflection":@(record.reflection),@"outcome":@(record.outcome),
            @"errorDomain":record.errorDomain[0]?@(record.errorDomain):(id)NSNull.null,@"errorCode":@(record.errorCode)};
    };
    auto iterator = detail::records().rbegin();
    for (uint32_t index = 0; index < kMaxEventSnapshot && iterator != detail::records().rend(); ++index, ++iterator) {
        const Record& record = iterator->second;
        [events addObject:describe(record)];
    }
    std::vector<const Record*> slow;
    for(const auto& entry:detail::records())if(entry.second.completed)slow.push_back(&entry.second);
    auto duration=[](const Record* record) {return std::max(record->submitMonotonicNs,record->completionMonotonicNs)-record->entryMonotonicNs;};
    std::sort(slow.begin(),slow.end(),[&](const Record* a,const Record* b){return duration(a)>duration(b);});
    NSMutableArray* slowEvents=[NSMutableArray array];
    for(size_t i=0;i<std::min(slow.size(),(size_t)kMaxEventSnapshot);++i)[slowEvents addObject:describe(*slow[i])];
    uint32_t pending = 0;
    for (const auto& item : detail::records()) if (!item.second.completed) ++pending;
    return @{
        @"enabled": @(detail::enabled().load(std::memory_order_relaxed)),
        @"stopped": @(detail::stopped().load(std::memory_order_relaxed)),
        @"stopReason": detail::stop_reason() ? [NSString stringWithUTF8String:detail::stop_reason()] : [NSNull null],
        @"coverage": @[@"library", @"computePipeline", @"renderPipeline", @"compiler"],
        @"functionFactoriesEnabled": @(FunctionsEnabled()),
        @"gaps": @[@"stitchedLibrary", @"intersectionFunctionTable", @"asyncFunctionConstantValues"],
        @"clock": @"CLOCK_UPTIME_RAW",
        @"clockCorrelation": @"entry/submit/completionMonotonicNs divided by 1e9 share mach_absolute_time uptime with MTLDrawable.presentedTime; API elapsed is not pure compiler CPU time",
        @"captureToken": @(detail::capture_token().load(std::memory_order_relaxed)),
        @"startedMonotonicNs": @(detail::started_ns().load(std::memory_order_relaxed)),
        @"configuredSeconds": @(detail::max_seconds().load(std::memory_order_relaxed)),
        @"capacity": @(detail::max_records().load(std::memory_order_relaxed)),
        @"recordsAdmitted": @(detail::admitted_records().load(std::memory_order_relaxed)),
        @"recordsCompleted": @((uint32_t)detail::completed_order().size()),
        @"recordsPending": @(pending),
        @"recordsDropped": @(detail::dropped_records().load(std::memory_order_relaxed)),
        @"events": [events copy],
        @"slowEvents": [slowEvents copy]
    };
}

} // namespace UFRShaderTimingV1
