#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "UFRNativeRenderOpt.hpp"

static void Check(bool cond, const char* msg)
{
    if (!cond) {
        fprintf(stderr, "FAIL tlas cross-frame diag: %s\n", msg);
        std::exit(1);
    }
}

static id<MTLAccelerationStructure> BuildTriangleBLAS(
    id<MTLDevice> device, id<MTLCommandQueue> queue)
{
    const float verts[9] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
    id<MTLBuffer> vb = [device newBufferWithBytes:verts length:sizeof(verts) options:MTLResourceStorageModeShared];
    MTLAccelerationStructureTriangleGeometryDescriptor* g =
        [MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
    g.vertexBuffer = vb;
    g.vertexStride = 12;
    g.triangleCount = 1;
    MTLPrimitiveAccelerationStructureDescriptor* d =
        [MTLPrimitiveAccelerationStructureDescriptor descriptor];
    d.geometryDescriptors = @[g];
    MTLAccelerationStructureSizes sz = [device accelerationStructureSizesWithDescriptor:d];
    id<MTLAccelerationStructure> blas = [device newAccelerationStructureWithSize:sz.accelerationStructureSize];
    id<MTLBuffer> scratch = [device newBufferWithLength:sz.buildScratchBufferSize options:MTLResourceStorageModePrivate];
    id<MTLCommandBuffer> cb = [queue commandBuffer];
    id<MTLAccelerationStructureCommandEncoder> enc = [cb accelerationStructureCommandEncoder];
    [enc buildAccelerationStructure:blas descriptor:d scratchBuffer:scratch scratchBufferOffset:0];
    [enc endEncoding];
    [cb commit];
    [cb waitUntilCompleted];
    Check(cb.status == MTLCommandBufferStatusCompleted, "BLAS build failed");
    return blas;
}

static void WriteInstances(id<MTLBuffer> buf, uint32_t idx0, uint32_t idx1, float tx)
{
    auto* desc = static_cast<MTLAccelerationStructureInstanceDescriptor*>(buf.contents);
    std::memset(desc, 0, 2 * sizeof(MTLAccelerationStructureInstanceDescriptor));
    for (int i = 0; i < 2; ++i) {
        desc[i].transformationMatrix.columns[0] = {1, 0, 0};
        desc[i].transformationMatrix.columns[1] = {0, 1, 0};
        desc[i].transformationMatrix.columns[2] = {0, 0, 1};
        desc[i].transformationMatrix.columns[3] = {tx + float(i), 0, 0};
        desc[i].mask = 0xff;
    }
    desc[0].accelerationStructureIndex = idx0;
    desc[1].accelerationStructureIndex = idx1;
}

int main()
{
    @autoreleasepool {
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        Check(device != nil && device.supportsRaytracing, "Metal RT unavailable");
        id<MTLCommandQueue> queue = [device newCommandQueue];
        Check(queue != nil, "queue unavailable");

        id<MTLAccelerationStructure> blas0 = BuildTriangleBLAS(device, queue);
        id<MTLAccelerationStructure> blas1 = BuildTriangleBLAS(device, queue);
        NSArray<id<MTLAccelerationStructure>>* blasList = @[blas0, blas1];

        id<MTLBuffer> instBuf = [device newBufferWithLength:4096 options:MTLResourceStorageModeShared];
        WriteInstances(instBuf, 0, 1, 0.0f);

        MTLInstanceAccelerationStructureDescriptor* instDesc =
            [MTLInstanceAccelerationStructureDescriptor descriptor];
        instDesc.instanceDescriptorBuffer = instBuf;
        instDesc.instanceCount = 2;
        instDesc.instancedAccelerationStructures = blasList;

        MTLAccelerationStructureSizes tlasSizes = [device accelerationStructureSizesWithDescriptor:instDesc];
        const NSUInteger slotAlign = std::max<NSUInteger>(65536, (tlasSizes.accelerationStructureSize + 4095) & ~4095ul);
        MTLHeapDescriptor* hd = [MTLHeapDescriptor new];
        hd.type = MTLHeapTypePlacement;
        hd.storageMode = MTLStorageModePrivate;
        hd.hazardTrackingMode = MTLHazardTrackingModeTracked;
        hd.size = slotAlign * 4;
        id<MTLHeap> heap = [device newHeapWithDescriptor:hd];
        Check(heap != nil, "placement heap allocation failed");

        UFRNativeRenderOpt::ResetCountersForTest();
        UFRNativeRenderOpt::Configure(0, 30, false, false, true);
        Check(UFRNativeRenderOpt::TLASDiagEnabled() && UFRNativeRenderOpt::TLASRefitMode() == 0,
              "diag config mismatch");

        auto observeFrame = [&](id<MTLAccelerationStructure> tlas,
                                MTLInstanceAccelerationStructureDescriptor* desc,
                                bool commitPrev) {
            id<MTLCommandBuffer> cb = [queue commandBuffer];
            id<MTLAccelerationStructureCommandEncoder> enc = [cb accelerationStructureCommandEncoder];
            UFRNativeRenderOpt::NoteASEncoderCB(enc, cb);
            UFRNativeRenderOpt::ObserveTLASBuild(enc, tlas, desc);
            [enc endEncoding];
            if (commitPrev) {
                UFRNativeRenderOpt::NoteCBCommitted(cb);
            }
            UFRNativeRenderOpt::NotePresent();
        };

        auto allocTLAS = [&](NSUInteger offset) -> id<MTLAccelerationStructure> {
            id<MTLAccelerationStructure> t =
                [heap newAccelerationStructureWithSize:tlasSizes.accelerationStructureSize offset:offset];
            Check(t != nil, "heap TLAS alloc failed");
            UFRNativeRenderOpt::NoteHeapResourceAllocated(
                heap, t, UFRNativeRenderOpt::HeapResKind::AS, offset, tlasSizes.accelerationStructureSize);
            return t;
        };

        // Frame 0: initial build at offset 0 (committed)
        id<MTLAccelerationStructure> tlas0 = allocTLAS(0);
        observeFrame(tlas0, instDesc, true);

        // Frame 1: disjoint offset slotAlign, identical topology & moved transforms -> SAFE out-of-place eligible!
        WriteInstances(instBuf, 0, 1, 1.5f);
        id<MTLAccelerationStructure> tlas1 = allocTLAS(slotAlign);
        observeFrame(tlas1, instDesc, true);
        {
            NSDictionary* st = UFRNativeRenderOpt::StatusDictionary()[@"tlasDiag"];
            Check([st[@"nonEmptyPairs"] unsignedLongLongValue] == 1, "pair 1 count mismatch");
            Check([st[@"topology"][@"topologyAndBlasGenMatched"] unsignedLongLongValue] == 1, "pair 1 topo mismatch");
            Check([st[@"topology"][@"transformsChanged"] unsignedLongLongValue] == 1, "pair 1 transform delta missed");
            Check([st[@"heapSafety"][@"disjointSameHeap"] unsignedLongLongValue] == 1, "pair 1 not disjoint same heap");
            Check([st[@"heapSafety"][@"heapSafe"] unsignedLongLongValue] == 1, "pair 1 should be heapSafe");
            Check([st[@"gpuDepAndSync"][@"gpuDepSafe"] unsignedLongLongValue] == 1, "pair 1 should be gpuDepSafe");
            Check([st[@"composite"][@"safeOutOfPlaceEligible"] unsignedLongLongValue] == 1,
                  "pair 1 should be safeOutOfPlaceEligible");
        }

        // Frame 2: third-party MTLBuffer aliases tlas1's [slotAlign, ...) BEFORE tlas2 builds -> MUST detect overlapBuffer & fail heapSafe!
        id<MTLBuffer> aliasingBuf = [heap newBufferWithLength:4096 options:MTLResourceStorageModePrivate offset:slotAlign];
        Check(aliasingBuf != nil, "aliasing buffer alloc failed");
        UFRNativeRenderOpt::NoteHeapResourceAllocated(
            heap, aliasingBuf, UFRNativeRenderOpt::HeapResKind::Buffer, slotAlign, 4096);
        id<MTLAccelerationStructure> tlas2 = allocTLAS(slotAlign * 2);
        observeFrame(tlas2, instDesc, true);
        {
            NSDictionary* st = UFRNativeRenderOpt::StatusDictionary()[@"tlasDiag"];
            Check([st[@"heapSafety"][@"overlapBuffer"] unsignedLongLongValue] == 1,
                  "third-party buffer overlap was NOT detected!");
            Check([st[@"heapSafety"][@"heapSafe"] unsignedLongLongValue] == 1,
                  "pair 2 should NOT be heapSafe after buffer alias");
            Check([st[@"composite"][@"safeOutOfPlaceEligible"] unsignedLongLongValue] == 1,
                  "pair 2 should NOT be eligible after buffer alias");
        }

        // Frame 3: exact same offset as tlas2 (slotAlign * 2) -> exactSameOffset == 1, NOT disjoint!
        id<MTLAccelerationStructure> tlas3 = allocTLAS(slotAlign * 2);
        observeFrame(tlas3, instDesc, true);
        {
            NSDictionary* st = UFRNativeRenderOpt::StatusDictionary()[@"tlasDiag"];
            Check([st[@"heapSafety"][@"exactSameOffset"] unsignedLongLongValue] == 1,
                  "exactSameOffset not detected");
            Check([st[@"composite"][@"safeOutOfPlaceEligible"] unsignedLongLongValue] == 1,
                  "exactSameOffset must NOT be out-of-place eligible");
        }

        // Frame 4: BLAS0 rebuilt between frames -> topologyMatched increments, topologyAndBlasGenMatched does NOT!
        UFRNativeRenderOpt::NoteBLASBuild(blas0);
        id<MTLAccelerationStructure> tlas4 = allocTLAS(0);
        observeFrame(tlas4, instDesc, true);
        {
            NSDictionary* st = UFRNativeRenderOpt::StatusDictionary()[@"tlasDiag"];
            Check([st[@"topology"][@"blasRebuiltBetween"] unsignedLongLongValue] == 1,
                  "BLAS rebuild generation delta missed");
            Check([st[@"composite"][@"safeOutOfPlaceEligible"] unsignedLongLongValue] == 1,
                  "BLAS rebuild frame must NOT be eligible");
        }

        // Frame 5: instBuf GPU-touched before build -> instBufGpuTouched == 1, NOT eligible!
        UFRNativeRenderOpt::NoteBufferGpuTouched(instBuf);
        id<MTLAccelerationStructure> tlas5 = allocTLAS(slotAlign);
        observeFrame(tlas5, instDesc, true);
        {
            NSDictionary* st = UFRNativeRenderOpt::StatusDictionary()[@"tlasDiag"];
            Check([st[@"gpuDepAndSync"][@"instBufGpuTouched"] unsignedLongLongValue] == 1,
                  "instBufGpuTouched missed");
            Check([st[@"composite"][@"safeOutOfPlaceEligible"] unsignedLongLongValue] == 1,
                  "GPU-touched instBuf must NOT be eligible");
        }

        // Frame 6: instance mapping swapped (1, 0 instead of 0, 1) -> failInstanceMapChanged == 1!
        WriteInstances(instBuf, 1, 0, 1.5f);
        id<MTLAccelerationStructure> tlas6 = allocTLAS(slotAlign * 2);
        observeFrame(tlas6, instDesc, true);
        {
            NSDictionary* st = UFRNativeRenderOpt::StatusDictionary()[@"tlasDiag"];
            Check([st[@"topology"][@"failInstanceMapChanged"] unsignedLongLongValue] == 1,
                  "instance BLAS index swap not detected");
        }

        // Frame 7: prevTLAS released before next build (proves __weak ref doesn't alter lifetime!) -> prevDead == 1!
        tlas6 = nil;
        id<MTLAccelerationStructure> tlas7 = allocTLAS(0);
        observeFrame(tlas7, instDesc, true);
        {
            NSDictionary* st = UFRNativeRenderOpt::StatusDictionary()[@"tlasDiag"];
            Check([st[@"heapSafety"][@"prevDead"] unsignedLongLongValue] == 1,
                  "released prevTLAS was retained or not detected as dead!");
            Check([st[@"overhead"][@"samples"] unsignedLongLongValue] == 8,
                  "unexpected diag overhead sample count");
        }

        // Frame 8->9: Automatic heap + makeAliasable -> MUST mark prevAliasable & reject heapSafe!
        MTLHeapDescriptor* autoHd = [MTLHeapDescriptor new];
        autoHd.type = MTLHeapTypeAutomatic;
        autoHd.storageMode = MTLStorageModePrivate;
        autoHd.hazardTrackingMode = MTLHazardTrackingModeTracked;
        autoHd.size = slotAlign * 4;
        id<MTLHeap> autoHeap = [device newHeapWithDescriptor:autoHd];
        Check(autoHeap != nil, "automatic heap allocation failed");
        WriteInstances(instBuf, 0, 1, 2.0f);
        id<MTLAccelerationStructure> autoT0 = [autoHeap newAccelerationStructureWithSize:tlasSizes.accelerationStructureSize];
        UFRNativeRenderOpt::NoteHeapResourceAllocated(
            autoHeap, autoT0, UFRNativeRenderOpt::HeapResKind::AS, 0, tlasSizes.accelerationStructureSize);
        observeFrame(autoT0, instDesc, true);
        [autoT0 makeAliasable];
        id<MTLAccelerationStructure> autoT1 = [autoHeap newAccelerationStructureWithSize:tlasSizes.accelerationStructureSize];
        UFRNativeRenderOpt::NoteHeapResourceAllocated(
            autoHeap, autoT1, UFRNativeRenderOpt::HeapResKind::AS, 0, tlasSizes.accelerationStructureSize);
        observeFrame(autoT1, instDesc, true);
        {
            NSDictionary* st = UFRNativeRenderOpt::StatusDictionary()[@"tlasDiag"];
            Check([st[@"composite"][@"safeOutOfPlaceEligible"] unsignedLongLongValue] == 1,
                  "Automatic-heap makeAliasable frame must NOT be eligible!");
        }

        printf("PASS: tlas cross-frame read-only diagnostic tests (disjoint, buffer-alias, same-offset, blas-gen, gpu-sync, inst-swap, weak-lifetime, auto-makeAliasable)!\n");
        return 0;
    }
}
