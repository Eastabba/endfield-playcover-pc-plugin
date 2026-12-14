// Read-only texture observation requests and status reporting.
#pragma once

// Included inside UFRPCTexturesV1 after its managed/native helpers. This
// diagnostic only observes originals encountered by the existing sliced
// material scan. It never changes replacement eligibility or material state.
enum class OriginalObservationKind { PCDiffuse,ScenePropDiffuse };
struct OriginalCandidate {
    NSString* name=nil;
    NSDictionary* mapping=nil;
    NSDictionary* unityLayout=nil;
    std::shared_ptr<UFRPCTextureDrawV1::Record> record;
    bool owned=false;
};
struct OriginalObservation {
    bool active=false,limitReached=false,draining=false,finalEvidenceIncomplete=false;
    bool coverageScanStarted=false,coverageCurrentSnapshotComplete=false;
    NSString* coverageScanError=nil;
    double started=0,expires=0;
    double drainDeadline=0;
    NSString* token=nil;
    NSString* phase=@"inactive";
    OriginalObservationKind kind=OriginalObservationKind::PCDiffuse;
    std::unordered_set<std::string> wanted;
    std::vector<OriginalCandidate> candidates;
    uintptr_t coverageMaterialCount=0,coverageMaterialCursor=0;
    uint64_t coverageCompletedSnapshotScans=0;
    NSArray* finalRows=@[];
};
static OriginalObservation originalObservation;
static constexpr size_t OriginalObservationLimit=128;
// Declared here because the observer header is included before the scan
// implementation in UFRPCTextures.hpp. Starting an observation immediately
// requests one bounded material snapshot; the existing 3 ms/64-object scan
// still advances on later ticks and reports partial coverage honestly.
static void RefreshMaterialTextureIndex(void);

static bool OriginalObservationSceneName(NSString* name) {
    // Strict and case-sensitive: T_prop_ + at least one character + _D.
    return name.length>9&&[name hasPrefix:@"T_prop_"]&&[name hasSuffix:@"_D"];
}
static NSString* OriginalObservationKindValue(void) {
    return originalObservation.kind==OriginalObservationKind::ScenePropDiffuse?@"scene-prop-diffuse":@"pc-diffuse";
}
static NSDictionary* OriginalObservationUnityLayout(Il2CppObject* texture) {
    int32_t width=0,height=0,mips=0,format=0;
    if(api.width&&api.height&&api.mips&&api.format&&
       Value(api.width,texture,width)&&Value(api.height,texture,height)&&
       Value(api.mips,texture,mips)&&Value(api.format,texture,format))
        return @{@"width":@(width),@"height":@(height),@"mipCount":@(mips),@"format":@(format)};
    return @{@"available":@NO,@"reason":@"unity-texture-layout-unavailable"};
}
static void OriginalObservationScanProgress(bool began,uintptr_t count,uintptr_t cursor,bool complete) {
    if(!originalObservation.active)return;
    if(began) {
        originalObservation.coverageScanStarted=true;
        originalObservation.coverageScanError=nil;
        originalObservation.coverageMaterialCount=count;
        originalObservation.coverageMaterialCursor=0;
        originalObservation.coverageCurrentSnapshotComplete=false;
        return;
    }
    originalObservation.coverageMaterialCount=count;
    originalObservation.coverageMaterialCursor=cursor;
    originalObservation.coverageCurrentSnapshotComplete=complete;
    if(complete)++originalObservation.coverageCompletedSnapshotScans;
}
static void OriginalObservationScanError(NSString* reason) {
    if(!originalObservation.active)return;
    originalObservation.coverageScanError=[reason copy]?:@"material-scan-failed";
    originalObservation.coverageCurrentSnapshotComplete=false;
    originalObservation.phase=@"scan-failed";
    materialIndexRefreshRequested=false;materialIndexNextRefresh=since_start()+30.0;
}
static NSArray* OriginalObservationRows(void) {
    NSMutableArray* rows=[NSMutableArray array];
    for(const auto& candidate:originalObservation.candidates) {
        id<MTLTexture> native=candidate.record->texture;
        [rows addObject:@{@"name":candidate.name,@"mapping":candidate.mapping,
            @"observerOwned":@(candidate.owned),
            @"unityLayout":candidate.unityLayout?:@{@"available":@NO,@"reason":@"unity-texture-layout-unavailable"},
            @"metal":@{@"width":@(native.width),@"height":@(native.height),
                @"mipCount":@(native.mipmapLevelCount),@"pixelFormat":@(native.pixelFormat)},
            @"gpuDrawEvidence":UFRPCTextureDrawV1::Snapshot(candidate.record)}];
    }
    return rows;
}
static bool OriginalObservationPending(void) {
    for(const auto& candidate:originalObservation.candidates)
        if([UFRPCTextureDrawV1::Snapshot(candidate.record)[@"pendingCommandBuffers"] unsignedLongLongValue])return true;
    return false;
}
static void RefreshStoppedOriginalObservation(void) {
    originalObservation.finalRows=[OriginalObservationRows() copy];
    if(OriginalObservationPending()&&since_start()<originalObservation.drainDeadline)return;
    originalObservation.finalEvidenceIncomplete=OriginalObservationPending();
    originalObservation.candidates.clear();originalObservation.draining=false;
}
static NSDictionary* OriginalObservationSnapshot(void) {
    NSString* interpretation=originalObservation.kind==OriginalObservationKind::ScenePropDiffuse?
        @"Read-only scene prop diffuse originals matched by a strict case-sensitive T_prop_*_D name. Material, slot, name and NativeID do not prove PC pack provenance, shader sampling, visibility, or quality improvement.":
        @"Read-only PC diffuse originals encountered in material slots. Completed explicit bindings or resource declarations do not prove shader sampling, visibility, or quality improvement.";
    return @{@"active":@(originalObservation.active),@"phase":originalObservation.phase,
        @"token":originalObservation.token?:@"",@"started":@(originalObservation.started),
        @"expires":@(originalObservation.expires),@"maximumSeconds":@90,
        @"kind":OriginalObservationKindValue(),
        @"drainingGPUCompletions":@(originalObservation.draining),
        @"finalEvidenceIncomplete":@(originalObservation.finalEvidenceIncomplete),
        @"candidateLimit":@(OriginalObservationLimit),@"limitReached":@(originalObservation.limitReached),
        @"candidates":(originalObservation.active||originalObservation.draining)?OriginalObservationRows():originalObservation.finalRows,
        @"coverage":@{@"scanStarted":@(originalObservation.coverageScanStarted),
            @"materialCount":@(originalObservation.coverageMaterialCount),
            @"materialCursor":@(originalObservation.coverageMaterialCursor),
            @"currentSnapshotComplete":@(originalObservation.coverageCurrentSnapshotComplete),
            @"completedSnapshotScans":@(originalObservation.coverageCompletedSnapshotScans),
            @"scanError":originalObservation.coverageScanError?:@"",
            @"slotDiscovery":@{ @"materialPropertyIDAPI":@(api.texturePropertyIDs&&api.getTextureID&&api.setTextureID),
                @"shaderReflectionAPI":@(api.propertyCount&&api.propertyName&&api.propertyType) },
            @"interpretation":@"Progress is only for scans that notified this observation window. A completed snapshot scan does not prove every world material was covered, and stop/expiry freezes progress facts."},
        @"interpretation":interpretation};
}
static void StopOriginalObservation(NSString* reason) {
    if(!originalObservation.active)return;
    for(const auto& candidate:originalObservation.candidates)
        if(candidate.owned)UFRPCTextureDrawV1::Unregister(candidate.record);
    originalObservation.active=false;originalObservation.phase=reason;
    originalObservation.wanted.clear();originalObservation.draining=true;
    originalObservation.drainDeadline=since_start()+10.0;
    RefreshStoppedOriginalObservation();
}
static NSString* StartOriginalObservation(NSString* token,OriginalObservationKind kind) {
    if(originalObservation.active)return @"original-observation-already-active";
    if(originalObservation.draining)return @"original-observation-draining";
    if(!cfg_mtl()||!cfg_integer("UFR_PC_TEXTURE_DRAW_AUDIT",0,0,1))return @"draw-audit-disabled";
    if(materialScanInProgress)return @"material-scan-busy";
    for(const auto& item:items)if(item.originalRoot||!item.controlRestoreRequested)
        return @"restore-selected-materials-before-observation";
    std::unordered_set<std::string> requestedWanted;
    if(kind==OriginalObservationKind::PCDiffuse) {
        for(NSDictionary* entry in pack.entries) {
            NSString* name=entry[@"name"];
            if([name hasSuffix:@"_D"]&&![entry[@"linear"] boolValue])
                requestedWanted.emplace(name.UTF8String);
        }
        if(requestedWanted.empty())return @"no-pc-diffuse-candidates";
    }
    originalObservation={};originalObservation.kind=kind;
    originalObservation.wanted.swap(requestedWanted);
    originalObservation.active=true;originalObservation.token=[token copy];
    originalObservation.started=since_start();originalObservation.expires=since_start()+90.0;
    originalObservation.phase=@"scanning-material-originals";
    materialIndexRefreshRequested=true;materialIndexNextRefresh=since_start();
    RefreshMaterialTextureIndex();
    return @"original-observation-started";
}
static void ObserveOriginalCandidate(Il2CppObject* texture,NSString* name,Il2CppObject* material,const TextureSlot& slot) {
    if(!originalObservation.active)return;
    if(originalObservation.kind==OriginalObservationKind::ScenePropDiffuse) {
        if(!OriginalObservationSceneName(name))return;
    } else {
        const char* utf8=name.UTF8String;
        if(!utf8||!originalObservation.wanted.count(utf8))return;
    }
    id<MTLTexture> native=Native(texture);if(!native)return;
    auto existing=UFRPCTextureDrawV1::Lookup(native);
    for(const auto& candidate:originalObservation.candidates)
        if(candidate.record==existing||candidate.record->texture==native)return;
    if(originalObservation.candidates.size()>=OriginalObservationLimit){originalObservation.limitReached=true;return;}
    OriginalCandidate candidate;candidate.name=[name copy];candidate.owned=!existing;
    candidate.record=existing?existing:UFRPCTextureDrawV1::Register(native,name);
    if(!candidate.record)return;
    NSString* materialName=Name(material);
    Il2CppObject* shader=nullptr;NSString* shaderName=nil;
    if(api.getShader&&Call(api.getShader,material,nullptr,&shader)&&shader)shaderName=Name(shader);
    candidate.mapping=@{@"material":materialName?:@"UNKNOWN",@"materialAvailable":@(materialName!=nil),
        @"shader":shaderName?:@"UNKNOWN",@"shaderAvailable":@(shaderName!=nil),
        @"byPropertyID":@(slot.byID),@"propertyID":@(slot.id),@"slot":slot.name?:@"",
        @"scope":@"current process diagnostic only"};
    candidate.unityLayout=OriginalObservationUnityLayout(texture);
    originalObservation.candidates.push_back(std::move(candidate));
}
static bool OriginalObservationTick(void) {
    if(originalObservation.draining){RefreshStoppedOriginalObservation();return true;}
    if(!originalObservation.active)return false;
    // Scene props can arrive after the first Resources snapshot.  Rescan at a
    // bounded cadence during this read-only window, while the shared scanner
    // remains sliced and never overlaps an existing scan.
    if(originalObservation.kind==OriginalObservationKind::ScenePropDiffuse&&
       !materialScanInProgress&&since_start()>=materialIndexNextRefresh) {
        materialIndexRefreshRequested=true;materialIndexNextRefresh=since_start();
        RefreshMaterialTextureIndex();
    }
    if(since_start()<originalObservation.expires)return false;
    StopOriginalObservation(@"expired");return true;
}
