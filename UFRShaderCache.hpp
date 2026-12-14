// Shader-cache observation and bounded archive policy.
#pragma once
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <sys/stat.h>
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>

// Device-built binary archives supplement Metal's own cache. Only copies of
// supported descriptors are changed. The game keeps its exact factory options,
// results, reflection and NSError handling; production never requires a hit.
namespace UFRShaderCacheV1 {
static thread_local bool internal = false;
struct InternalScope {
    bool previous=internal;
    InternalScope() { internal=true; }
    ~InternalScope() { internal=previous; }
};
struct Config {
    bool enabled=false;
    bool recordEnabled=true;
    // Actual Endfield compute archive addition hit dispatch_retain(nullptr)
    // inside Metal. Pipeline success is not a qualification for archival.
    // Keep those original factories intact unless a source is explicitly
    // qualified in an isolated experiment (the standalone tests do this).
    bool allowCompute=false;
    NSString* directory=nil;
    uint64_t maxArchiveBytes=128ull*1024*1024;
    uint32_t maxPending=16;
    uint32_t maxRecords=512;
    bool verifyLoaded=false;
    void (*enterObserverScope)()=nullptr;
    void (*leaveObserverScope)()=nullptr;
};
struct ObservationScope {
    InternalScope cacheScope;
    const Config& config;
    explicit ObservationScope(const Config& value):config(value) {
        if(config.enterObserverScope&&config.leaveObserverScope)config.enterObserverScope();
    }
    ~ObservationScope() {
        if(config.enterObserverScope&&config.leaveObserverScope)config.leaveObserverScope();
    }
};
class Store;
struct Ticket {
    id descriptor=nil;
    bool compute=false;
    std::atomic<bool> consumed{false};
    std::atomic<bool> pendingReleased{false};
    std::weak_ptr<Store> owner;
};
struct Prepared {
    id submitted=nil;
    std::shared_ptr<Ticket> ticket;
};
class Store : public std::enable_shared_from_this<Store> {
    Config config_;
    id<MTLDevice> device_=nil;
    dispatch_queue_t queue_;
    int writerLock_=-1;
    mutable std::mutex mutex_;
    id<MTLBinaryArchive> readArchive_=nil; // immutable after initialization
    id<MTLBinaryArchive> writeArchive_=nil; // utility queue only
    uint32_t admitted_=0,pending_=0;
    NSString* loadError_=@"";
    NSString* recordError_=@"";
    NSMutableArray<NSDictionary*>* recentRecords_=[NSMutableArray array];
    NSMutableArray<NSDictionary*>* strictProbes_=[NSMutableArray array];
    NSArray<NSDictionary*>* failedSerializationRecords_=@[];
    bool dirty_=false; uint32_t dirtyCount_=0; // utility queue only
    std::atomic<bool> ready_{false},loaded_{false};
    std::atomic<bool> writable_{false},storageStopped_{false};
    std::atomic<uint64_t> attached_{0},rejected_{0},failed_{0},added_{0},addFailed_{0};
    std::atomic<uint64_t> writes_{0},writeFailed_{0},sizeRejected_{0},bytes_{0};
    std::atomic<uint64_t> probeHits_{0},probeMisses_{0},probeAttempts_{0};
    std::atomic<uint64_t> temporaryBytes_{0},spaceRejected_{0};
    std::atomic<uint64_t> computeBypassed_{0};
    std::atomic<uint64_t> diagnosticBypassed_{0};

    Store(id<MTLDevice> device,Config config):config_(config),device_(device) {
        config_.enabled=config_.enabled&&device_&&config_.directory.length;
        config_.maxPending=std::clamp(config_.maxPending,1u,32u);
        config_.maxRecords=std::clamp(config_.maxRecords,1u,4096u);
        config_.maxArchiveBytes=std::clamp(config_.maxArchiveBytes,1024ull,256ull*1024*1024);
        queue_=dispatch_queue_create("com.ufr.local-metal-cache",DISPATCH_QUEUE_SERIAL);
        dispatch_set_target_queue(queue_,dispatch_get_global_queue(QOS_CLASS_UTILITY,0));
    }
    void Error(bool loading,NSString* message) {
        std::lock_guard<std::mutex> lock(mutex_);
        NSString* bounded=message?:@"unknown-error";
        if(bounded.length>1024)bounded=[bounded substringToIndex:1024];
        if(loading)loadError_=bounded;else recordError_=bounded;
    }
    static bool RegularSize(NSString* path,uint64_t& size) {
        struct stat info={};
        if(lstat(path.fileSystemRepresentation,&info)||!S_ISREG(info.st_mode)||info.st_size<=0)return false;
        size=(uint64_t)info.st_size;return true;
    }
    static NSDictionary* Describe(const std::shared_ptr<Ticket>& ticket) {
        auto name=[](NSString* value)->NSString* {
            value=value?:@"";return value.length>160?[value substringToIndex:160]:value;
        };
        if(ticket->compute) {
            auto d=(MTLComputePipelineDescriptor*)ticket->descriptor;
            return @{@"kind":@"compute",@"label":name(d.label),@"computeName":name(d.computeFunction.name),
                @"computeType":@(d.computeFunction?d.computeFunction.functionType:0)};
        }
        auto d=(MTLRenderPipelineDescriptor*)ticket->descriptor;
        NSMutableArray* formats=[NSMutableArray arrayWithCapacity:8];
        for(NSUInteger i=0;i<8;++i)[formats addObject:@(d.colorAttachments[i].pixelFormat)];
        return @{@"kind":@"render",@"label":name(d.label),@"vertexName":name(d.vertexFunction.name),
            @"fragmentName":name(d.fragmentFunction.name),@"vertexType":@(d.vertexFunction?d.vertexFunction.functionType:0),
            @"fragmentType":@(d.fragmentFunction?d.fragmentFunction.functionType:0),@"colorFormats":formats,
            @"depthFormat":@(d.depthAttachmentPixelFormat),@"stencilFormat":@(d.stencilAttachmentPixelFormat),
            @"sampleCount":@(d.rasterSampleCount),@"rasterizationEnabled":@(d.rasterizationEnabled)};
    }
    static bool IsMetalHUD(id descriptor,bool compute) {
        // The game's factory hooks also see system HUD work. Its observed
        // built-in functions are not game shaders. Keep those descriptors
        // outside game archive ownership, irrespective of serializer errors.
        if(compute) {
            auto d=(MTLComputePipelineDescriptor*)descriptor;
            return [d.label hasPrefix:@"libMTLHUD:"]||[d.computeFunction.name hasPrefix:@"libMTLHud_"];
        }
        auto d=(MTLRenderPipelineDescriptor*)descriptor;
        return [d.label hasPrefix:@"libMTLHUD:"]||[d.vertexFunction.name hasPrefix:@"libMTLHud_"]||
            [d.fragmentFunction.name hasPrefix:@"libMTLHud_"];
    }
    void Initialize() { @autoreleasepool { ObservationScope scope(config_);
        if(!config_.enabled) { ready_=true;return; }
        NSError* error=nil;
        if(config_.recordEnabled&&![NSFileManager.defaultManager createDirectoryAtPath:config_.directory withIntermediateDirectories:YES
            attributes:@{NSFilePosixPermissions:@0700} error:&error]) {
            Error(true,error.localizedDescription);ready_=true;return;
        }
        if(config_.recordEnabled) {
            NSString* lockPath=[config_.directory stringByAppendingPathComponent:@"writer.lock"];
            writerLock_=open(lockPath.fileSystemRepresentation,O_CREAT|O_RDWR|O_NOFOLLOW,0600);
            if(writerLock_>=0&&flock(writerLock_,LOCK_EX|LOCK_NB)==0)writable_=true;
            else {
                if(writerLock_>=0)close(writerLock_);writerLock_=-1;
                Error(false,@"writer-lock-unavailable-read-only-cache");
            }
        }
        auto descriptor=[MTLBinaryArchiveDescriptor new];
        uint64_t size=0;
        const bool exists=[NSFileManager.defaultManager fileExistsAtPath:ArchivePath()];
        if(exists&&RegularSize(ArchivePath(),size)&&size<=config_.maxArchiveBytes) {
            descriptor.url=[NSURL fileURLWithPath:ArchivePath()];
            id<MTLBinaryArchive> loaded=[device_ newBinaryArchiveWithDescriptor:descriptor error:&error];
            if(loaded) {
                { std::lock_guard<std::mutex> lock(mutex_);readArchive_=loaded; }
                loaded_=true;bytes_=size;
                // A separate writer prevents additions from mutating the
                // archive object attached to live factory calls.
                if(writable_) {error=nil;writeArchive_=[device_ newBinaryArchiveWithDescriptor:descriptor error:&error];}
            } else Error(true,error.localizedDescription?:@"archive-load-failed");
        } else if(exists)Error(true,@"archive-is-not-a-bounded-regular-file");
        if(writable_&&!writeArchive_) {
            error=nil;descriptor.url=nil;
            writeArchive_=[device_ newBinaryArchiveWithDescriptor:descriptor error:&error];
            if(!writeArchive_)Error(false,error.localizedDescription?:@"archive-create-failed");
        }
        ready_.store(true,std::memory_order_release);
    } }
    void FlushOnQueue() { @autoreleasepool { ObservationScope scope(config_);
        if(!dirty_||!writeArchive_)return;
        // The public serializer writes a complete temporary archive before
        // its size can be inspected. Reserve disk headroom and report the
        // observed temporary size separately from the published-file cap.
        NSDictionary* filesystem=[NSFileManager.defaultManager attributesOfFileSystemForPath:config_.directory error:nil];
        if(!filesystem||[filesystem[NSFileSystemFreeSize] unsignedLongLongValue]<2*config_.maxArchiveBytes+64ull*1024*1024) {
            ++spaceRejected_;storageStopped_=true;dirty_=false;Error(false,@"insufficient-serialization-disk-headroom");return;
        }
        NSString* temporary=[config_.directory stringByAppendingPathComponent:
            [NSString stringWithFormat:@".ufr-cache-%d-%@.metallib",getpid(),NSUUID.UUID.UUIDString]];
        NSError* error=nil;
        bool serialized=[writeArchive_ serializeToURL:[NSURL fileURLWithPath:temporary] error:&error];
        uint64_t size=0;
        bool valid=serialized&&RegularSize(temporary,size);
        if(valid)temporaryBytes_=size;
        if(valid&&size>config_.maxArchiveBytes) {
            ++sizeRejected_;storageStopped_=true;valid=false;dirty_=false;dirtyCount_=0;
        }
        if(valid&&rename(temporary.fileSystemRepresentation,ArchivePath().fileSystemRepresentation)==0) {
            bytes_=size;++writes_;dirty_=false;dirtyCount_=0;
        } else {
            ++writeFailed_;storageStopped_=true;dirty_=false;dirtyCount_=0;
            { std::lock_guard<std::mutex> lock(mutex_);failedSerializationRecords_=[recentRecords_ copy]; }
            Error(false,error.localizedDescription?:@"archive-write-size-or-atomic-rename-failed");
        }
        // Only this operation's exact, plugin-owned temporary file is removed.
        [NSFileManager.defaultManager removeItemAtPath:temporary error:nil];
    } }
    void ReleasePending(const std::shared_ptr<Ticket>& ticket) {
        if(ticket->pendingReleased.exchange(true))return;
        std::lock_guard<std::mutex> lock(mutex_);if(pending_)--pending_;
    }
    void Process(std::shared_ptr<Ticket> ticket) { @autoreleasepool { ObservationScope scope(config_);
        if(storageStopped_.load()) {
            ++rejected_;ReleasePending(ticket);return;
        }
        id<MTLBinaryArchive> read=nil;
        { std::lock_guard<std::mutex> lock(mutex_);read=readArchive_; }
        if(config_.verifyLoaded&&read&&probeAttempts_.fetch_add(1)<16) {
            // An independent bounded probe requires OUR loaded archive. It
            // never changes the options/error/reflection of the game's call.
            id descriptor=[ticket->descriptor copy];NSError* error=nil;id pipeline=nil;
            if(ticket->compute) {
                auto d=(MTLComputePipelineDescriptor*)descriptor;d.binaryArchives=@[read];
                pipeline=[device_ newComputePipelineStateWithDescriptor:d
                    options:MTLPipelineOptionFailOnBinaryArchiveMiss reflection:nil error:&error];
            } else {
                auto d=(MTLRenderPipelineDescriptor*)descriptor;d.binaryArchives=@[read];
                pipeline=[device_ newRenderPipelineStateWithDescriptor:d
                    options:MTLPipelineOptionFailOnBinaryArchiveMiss reflection:nil error:&error];
            }
            if(pipeline)++probeHits_;else ++probeMisses_;
            NSMutableDictionary* evidence=[Describe(ticket) mutableCopy];
            evidence[@"hit"]=@(pipeline!=nil);evidence[@"errorDomain"]=error.domain?:@"";evidence[@"errorCode"]=@(error.code);
            { std::lock_guard<std::mutex> lock(mutex_);[strictProbes_ addObject:evidence]; }
        }
        NSError* error=nil;bool success=false;
        if(writable_&&writeArchive_) {
            success=ticket->compute ? [writeArchive_ addComputePipelineFunctionsWithDescriptor:ticket->descriptor error:&error]
                : [writeArchive_ addRenderPipelineFunctionsWithDescriptor:ticket->descriptor error:&error];
        }
        if(success) {
            ++added_;dirty_=true;++dirtyCount_;
            auto evidence=Describe(ticket);
            std::lock_guard<std::mutex> lock(mutex_);[recentRecords_ addObject:evidence];
            if(recentRecords_.count>16)[recentRecords_ removeObjectAtIndex:0];
        }
        else if(writable_) { ++addFailed_;Error(false,error.localizedDescription?:@"archive-add-unavailable"); }
        bool last=false;
        ReleasePending(ticket);
        { std::lock_guard<std::mutex> lock(mutex_);last=pending_==0; }
        if(last||dirtyCount_>=8)FlushOnQueue();
    } }
public:
    ~Store() { if(writerLock_>=0)close(writerLock_); }
    static std::shared_ptr<Store> Create(id<MTLDevice> device,Config config) {
        auto store=std::shared_ptr<Store>(new Store(device,config));
        dispatch_async(store->queue_,^{
            @try {store->Initialize();}
            @catch(NSException* exception) {store->Error(true,exception.reason?:exception.name);store->storageStopped_=true;store->ready_=true;}
        });return store;
    }
    NSString* ArchivePath() const { return [config_.directory stringByAppendingPathComponent:@"pipelines.binary.metallib"]; }
    Prepared Prepare(id descriptor,bool canObserveCompletion=true) {
        Prepared result{descriptor,{}};
        if(!config_.enabled||internal||!ready_.load(std::memory_order_acquire))return result;
        const bool compute=[descriptor isKindOfClass:MTLComputePipelineDescriptor.class];
        if(!compute&&![descriptor isKindOfClass:MTLRenderPipelineDescriptor.class])return result;
        if(IsMetalHUD(descriptor,compute)) {++diagnosticBypassed_;return result;}
        if(compute&&!config_.allowCompute) {++computeBypassed_;return result;}
        id<MTLBinaryArchive> archive=nil;bool admitted=false;
        { std::lock_guard<std::mutex> lock(mutex_);
            archive=readArchive_;
            if(canObserveCompletion&&!storageStopped_.load()&&(writable_.load()||(config_.verifyLoaded&&archive))&&pending_<config_.maxPending&&admitted_<config_.maxRecords) {++pending_;++admitted_;admitted=true;}
            else if(canObserveCompletion)++rejected_;
        }
        if(!archive&&!admitted)return result;
        id copy=[descriptor copy];
        if(admitted) {
            result.ticket=std::make_shared<Ticket>();result.ticket->descriptor=copy;
            result.ticket->compute=compute;result.ticket->owner=shared_from_this();
        }
        if(archive) {
            // Keep the capture copy separate from the submitted copy so the
            // writer never inherits this store's read-only archive attachment.
            id submitted=[copy copy];
            if(compute) {
                auto d=(MTLComputePipelineDescriptor*)submitted;
                d.binaryArchives=[(d.binaryArchives?:@[]) arrayByAddingObject:archive];
            } else {
                auto d=(MTLRenderPipelineDescriptor*)submitted;
                d.binaryArchives=[(d.binaryArchives?:@[]) arrayByAddingObject:archive];
            }
            result.submitted=submitted;++attached_;
        }
        return result;
    }
    void Complete(const Prepared& prepared,id result) {
        auto ticket=prepared.ticket;
        if(!ticket||ticket->owner.lock().get()!=this||ticket->consumed.exchange(true))return;
        if(!result) { ++failed_;ReleasePending(ticket);return; }
        auto self=shared_from_this();dispatch_async(queue_,^{
            @try {self->Process(ticket);}
            @catch(NSException* exception) {self->Error(false,exception.reason?:exception.name);self->storageStopped_=true;self->dirty_=false;self->ReleasePending(ticket);}
        });
    }
    void Wait() {
        // Test/explicit shutdown synchronization only. Factory hooks never wait.
        dispatch_sync(queue_,^{
            @try {FlushOnQueue();}
            @catch(NSException* exception) {Error(false,exception.reason?:exception.name);storageStopped_=true;dirty_=false;}
        });
    }
    NSDictionary* Status() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return @{@"schema":@"ufr.shader-cache.v1",@"enabled":@(config_.enabled),@"ready":@(ready_.load()),
            @"recordEnabled":@(config_.recordEnabled),
            @"computeAllowed":@(config_.allowCompute),@"computeFactoriesBypassed":@(computeBypassed_.load()),
            @"diagnosticPipelinesBypassed":@(diagnosticBypassed_.load()),
            @"loadedArchive":@(loaded_.load()),@"archivePath":ArchivePath()?:@"",
            @"writable":@(writable_.load()),@"recordingStoppedForStorage":@(storageStopped_.load()),
            @"archiveBytes":@(bytes_.load()),@"maxArchiveBytes":@(config_.maxArchiveBytes),
            @"recordsAdmitted":@(admitted_),@"pending":@(pending_),@"maxPending":@(config_.maxPending),
            @"maxRecords":@(config_.maxRecords),@"recordsRejected":@(rejected_.load()),
            @"descriptorAttachments":@(attached_.load()),@"failedFactoriesSkipped":@(failed_.load()),
            @"archiveAddsSucceeded":@(added_.load()),@"archiveAddsFailed":@(addFailed_.load()),
            @"writesSucceeded":@(writes_.load()),@"writesFailed":@(writeFailed_.load()),
            @"writesRejectedSize":@(sizeRejected_.load()),@"strictProbeHits":@(probeHits_.load()),
            @"writesRejectedHeadroom":@(spaceRejected_.load()),@"lastSerializedTemporaryBytes":@(temporaryBytes_.load()),
            @"strictProbeMisses":@(probeMisses_.load()),@"loadError":loadError_,@"recordError":recordError_,
            @"recentRecords":[recentRecords_ copy],@"strictProbes":[strictProbes_ copy],
            @"failedSerializationRecords":failedSerializationRecords_,
            @"interpretation":@"Local device-built Metal archives. maxArchiveBytes limits published files; the Metal serializer may transiently exceed it once, then recording stops. Attachments/additions/writes are not cache hits; only bounded FailOnBinaryArchiveMiss probes establish hits. No game source/VFS changes."};
    }
};
}
